// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// PocketTTS on ONNX Runtime Web, for the ONNX export of
// brave-experiments/brave-brain TTS/PocketTTS (four graphs):
//   text_conditioner: text_token_ids [1, n] -> text_embeddings [1, n, 1024]
//   flow_lm_transformer: sequence [1, s, 32] (NaN = BOS), text_embeddings
//     [1, t, 1024] and the LM states -> conditioning [1, 1024], out_eos_raw
//     [1, 1] and the states "<name>_updated"
//   flow_net: c, s, t, x -> flow_dir (the flow head, LSD decode)
//   mimi_decoder: latent [1, 1, 32] (denormalized) and the decoder states ->
//     audio [1, 1, 1920] and the states "<name>_updated"
// The voices are the voice states of pocket-tts (<voice>.safetensors). The
// generation rules are the ones of the C++ LiteRT engine: the same chunks,
// EOS rule, fade-in and word time estimate.

import type { Ort, OrtSession, OrtTensor } from '../speech_worker/ort_env'
import { releaseBytes } from '../speech_worker/utils'
import { estimateWordTimes, splitIntoChunks } from './text'
import type { TextChunk } from './text'
import { PocketTtsTokenizer } from './tokenizer'

export const SAMPLE_RATE = 24000
const SAMPLES_PER_FRAME = 1920
const LATENT_DIM = 32
const EMB_DIM = 1024
const TEMPERATURE = 0.3
const EOS_THRESHOLD = -4.0
// pocket-tts ignores the EOS logit in the first frames of a chunk.
const MIN_FRAMES_BEFORE_EOS = 6
const MAX_TOKENS_PER_CHUNK = 50
const TOKENS_PER_SECOND = 3.0
const GENERATION_PADDING_SECONDS = 2.0
const FRAME_RATE = 12.5
const FLOW_STEPS = 1
// 5 ms at 24 kHz.
const FADE_IN_SAMPLES = 120
// Decoder positions for each frame.
const MIMI_POSITIONS_PER_FRAME = 16
// Frames of audio for each piece to the browser. The first piece of an
// utterance has one frame, for a short time to the first audio.
const FRAMES_PER_PIECE = 4

export interface ModelBytes {
  textConditioner: Uint8Array
  textConditionerData?: Uint8Array
  flowLm: Uint8Array
  flowLmData?: Uint8Array
  flowNet: Uint8Array
  flowNetData?: Uint8Array
  mimiDecoder: Uint8Array
  mimiDecoderData?: Uint8Array
  // latent_stats.json: {"emb_std": [32], "emb_mean": [32]}
  latentStats: Uint8Array
  // tokenizer.json
  tokenizer: Uint8Array
  // <voice id> -> <voice>.safetensors
  voices: Map<string, Uint8Array>
}

export interface Word {
  startChar: number
  endChar: number
  // Seconds from the start of the utterance audio.
  startSec: number
}

export type PieceCallback = (samples: Float32Array, words: Word[]) => void

type StateMap = Map<string, OrtTensor>

function gaussian(): number {
  const u1 = Math.max(Math.random(), 1e-12)
  const u2 = Math.random()
  return Math.sqrt(-2 * Math.log(u1)) * Math.cos(2 * Math.PI * u2)
}

function product(dims: readonly number[]): number {
  return dims.reduce((a, b) => a * b, 1)
}

export class PocketTtsOnnx {
  private readonly voices = new Map<string, StateMap>()
  private embStd = new Float32Array(LATENT_DIM)
  private embMean = new Float32Array(LATENT_DIM)

  private constructor(
    private readonly ort: Ort,
    private readonly textConditioner: OrtSession,
    private readonly flowLm: OrtSession,
    private readonly flowNet: OrtSession,
    private readonly mimiDecoder: OrtSession,
    private readonly tokenizer: PocketTtsTokenizer,
  ) {}

  static async create(ort: Ort, bytes: ModelBytes): Promise<PocketTtsOnnx> {
    // ORT copies a graph and its external data into its Wasm heap, so the
    // bytes from the browser are freed after each session, as the speech
    // recognition worker does.
    const session = async (
      graph: Uint8Array,
      data: Uint8Array | undefined,
      dataName: string,
    ) => {
      const created = await ort.InferenceSession.create(graph, {
        executionProviders: ['wasm'],
        graphOptimizationLevel: 'all',
        ...(data ? { externalData: [{ path: dataName, data }] } : {}),
      })
      releaseBytes(graph)
      if (data) {
        releaseBytes(data)
      }
      return created
    }
    const decoder = new TextDecoder()
    const engine = new PocketTtsOnnx(
      ort,
      await session(
        bytes.textConditioner,
        bytes.textConditionerData,
        'text_conditioner.onnx.data',
      ),
      await session(
        bytes.flowLm,
        bytes.flowLmData,
        'flow_lm_transformer.onnx.data',
      ),
      await session(bytes.flowNet, bytes.flowNetData, 'flow_net.onnx.data'),
      await session(
        bytes.mimiDecoder,
        bytes.mimiDecoderData,
        'mimi_decoder.onnx.data',
      ),
      PocketTtsTokenizer.fromJson(decoder.decode(bytes.tokenizer)),
    )
    const stats = JSON.parse(decoder.decode(bytes.latentStats)) as {
      emb_std: number[]
      emb_mean: number[]
    }
    if (
      stats.emb_std?.length !== LATENT_DIM
      || stats.emb_mean?.length !== LATENT_DIM
    ) {
      throw new Error('latent_stats.json: wrong size')
    }
    engine.embStd = Float32Array.from(stats.emb_std)
    engine.embMean = Float32Array.from(stats.emb_mean)
    for (const [id, voice] of bytes.voices) {
      // readVoice() copies the tensors.
      engine.voices.set(id, engine.readVoice(voice))
      releaseBytes(voice)
    }
    if (engine.voices.size === 0) {
      throw new Error('no voices')
    }
    return engine
  }

  voiceIds(): string[] {
    return [...this.voices.keys()]
  }

  // Synthesizes `text` and sends its audio in pieces. Returns false on
  // failure. Stops early and returns true when `isCancelled()`.
  async synthesize(
    text: string,
    voiceId: string,
    onPiece: PieceCallback,
    isCancelled: () => boolean,
  ): Promise<boolean> {
    const voice = this.voices.get(voiceId)
    if (!voice) {
      return false
    }
    const chunks = splitIntoChunks(text, this.tokenizer, MAX_TOKENS_PER_CHUNK)
    const tokenIds = chunks.map((chunk) => this.tokenizer.encode(chunk.prompt))
    const maxFrames = tokenIds.map((ids) =>
      Math.ceil(
        (ids.length / TOKENS_PER_SECOND + GENERATION_PADDING_SECONDS)
          * FRAME_RATE,
      ),
    )
    // The decoder state goes on over the chunks of the utterance. Each call
    // copies the whole cache in and out, so the cache grows one chunk at a
    // time (generateChunk()), not to the size of the whole utterance.
    let mimiStates = this.initMimiStates(
      maxFrames[0] * MIMI_POSITIONS_PER_FRAME,
    )
    let offsetSec = 0
    const fade = { done: 0 }
    for (let i = 0; i < chunks.length; i++) {
      if (isCancelled()) {
        return true
      }
      const result = await this.generateChunk(
        text,
        chunks[i],
        tokenIds[i],
        maxFrames[i],
        voice,
        mimiStates,
        i === 0,
        offsetSec,
        fade,
        onPiece,
        isCancelled,
      )
      mimiStates = result.mimiStates
      offsetSec += result.durationSec
    }
    return true
  }

  private async generateChunk(
    text: string,
    chunk: TextChunk,
    ids: number[],
    maxFrames: number,
    voice: StateMap,
    mimiStatesIn: StateMap,
    firstChunk: boolean,
    offsetSec: number,
    fade: { done: number },
    onPiece: PieceCallback,
    isCancelled: () => boolean,
  ): Promise<{ mimiStates: StateMap; durationSec: number }> {
    const ort = this.ort
    const started = performance.now()
    const tokens = new ort.Tensor(
      'int64',
      BigInt64Array.from(ids.map((id) => BigInt(id))),
      [1, ids.length],
    )
    const textEmbeddings = (
      await this.textConditioner.run({ text_token_ids: tokens })
    )['text_embeddings']

    // Each chunk starts from the voice state, with room for the text and the
    // frames, as pocket-tts does.
    let states = this.voiceStates(voice, ids.length + maxFrames)
    let outputs = await this.flowLm.run(
      this.flowLmFeeds(
        new ort.Tensor('float32', new Float32Array(0), [1, 0, LATENT_DIM]),
        textEmbeddings,
        states,
      ),
    )
    states = this.updatedStates(this.flowLm, outputs, 2)
    const prefillMs = performance.now() - started

    const noText = new ort.Tensor('float32', new Float32Array(0), [
      1,
      0,
      EMB_DIM,
    ])
    let sequence = new ort.Tensor(
      'float32',
      new Float32Array(LATENT_DIM).fill(NaN),
      [1, 1, LATENT_DIM],
    )
    // Room in the decoder cache for the frames of this chunk.
    let mimiStates = this.withCacheRoom(
      mimiStatesIn,
      maxFrames * MIMI_POSITIONS_PER_FRAME,
    )
    const pending: Float32Array[] = []
    let frames = 0
    let sentFirstPiece = false
    const flush = () => {
      if (pending.length === 0) {
        return
      }
      const samples = new Float32Array(pending.length * SAMPLES_PER_FRAME)
      pending.forEach((frame, i) => samples.set(frame, i * SAMPLES_PER_FRAME))
      pending.length = 0
      const words: Word[] = []
      if (!sentFirstPiece && chunk.words.length > 0) {
        // The first word starts with the chunk. The others follow at the
        // end, when the duration of the chunk is known.
        words.push({
          startChar: chunk.words[0].begin,
          endChar: chunk.words[0].end,
          startSec: offsetSec,
        })
      }
      sentFirstPiece = true
      onPiece(samples, words)
    }

    let eosFrame = -1
    const noiseScale = Math.sqrt(TEMPERATURE)
    // Milliseconds in each graph, for the log.
    const ms = { flowLm: 0, flowNet: 0, mimi: 0 }
    let mark = performance.now()
    const lap = (key: keyof typeof ms) => {
      const now = performance.now()
      ms[key] += now - mark
      mark = now
    }
    for (let frame = 0; frame < maxFrames; frame++) {
      if (isCancelled()) {
        return { mimiStates, durationSec: 0 }
      }
      mark = performance.now()
      outputs = await this.flowLm.run(
        this.flowLmFeeds(sequence, noText, states),
      )
      lap('flowLm')
      const conditioning = outputs['conditioning']
      const eosLogit = Number(outputs['out_eos_raw'].data[0])
      states = this.updatedStates(this.flowLm, outputs, 2)
      if (
        eosLogit > EOS_THRESHOLD
        && eosFrame < 0
        && frame >= MIN_FRAMES_BEFORE_EOS
      ) {
        eosFrame = frame
      }
      if (eosFrame >= 0 && frame >= eosFrame + chunk.framesAfterEos) {
        break
      }

      // The flow head: from noise to the latent.
      const latent = new Float32Array(LATENT_DIM)
      for (let i = 0; i < LATENT_DIM; i++) {
        latent[i] = gaussian() * noiseScale
      }
      for (let step = 0; step < FLOW_STEPS; step++) {
        const flow = await this.flowNet.run({
          c: conditioning,
          s: new ort.Tensor('float32', [step / FLOW_STEPS], [1, 1]),
          t: new ort.Tensor('float32', [(step + 1) / FLOW_STEPS], [1, 1]),
          x: new ort.Tensor('float32', latent.slice(), [1, LATENT_DIM]),
        })
        const direction = flow['flow_dir'].data as Float32Array
        for (let i = 0; i < LATENT_DIM; i++) {
          latent[i] += direction[i] / FLOW_STEPS
        }
      }
      lap('flowNet')
      sequence = new ort.Tensor('float32', latent, [1, 1, LATENT_DIM])

      // The decoder takes latent x std + mean.
      const denormalized = new Float32Array(LATENT_DIM)
      for (let i = 0; i < LATENT_DIM; i++) {
        denormalized[i] = latent[i] * this.embStd[i] + this.embMean[i]
      }
      const feeds: Record<string, OrtTensor> = {
        latent: new ort.Tensor('float32', denormalized, [1, 1, LATENT_DIM]),
      }
      for (const [name, tensor] of mimiStates) {
        feeds[name] = tensor
      }
      const decoded = await this.mimiDecoder.run(feeds)
      mimiStates = this.updatedStates(this.mimiDecoder, decoded, 1)
      lap('mimi')
      const audio = Float32Array.from(decoded['audio'].data as Float32Array)
      for (let i = 0; i < audio.length && fade.done < FADE_IN_SAMPLES; i++) {
        audio[i] *= fade.done / (FADE_IN_SAMPLES - 1)
        fade.done++
      }
      pending.push(audio)
      frames++
      const want = firstChunk && !sentFirstPiece ? 1 : FRAMES_PER_PIECE
      if (pending.length >= want) {
        flush()
      }
    }
    flush()

    const durationSec = (frames * SAMPLES_PER_FRAME) / SAMPLE_RATE
    if (chunk.words.length > 1) {
      const starts = estimateWordTimes(
        text,
        chunk.words,
        offsetSec,
        durationSec,
      )
      onPiece(
        new Float32Array(0),
        chunk.words.slice(1).map((word, i) => ({
          startChar: word.begin,
          endChar: word.end,
          startSec: starts[i + 1],
        })),
      )
    }
    const perFrame = (value: number) => (value / Math.max(frames, 1)).toFixed(1)
    console.info(
      `[tts-worker] ${ids.length} tokens, ${frames} frames (${durationSec} s):`
        + ` prefill ${prefillMs.toFixed(0)} ms, total`
        + ` ${(performance.now() - started).toFixed(0)} ms; for each frame:`
        + ` flow_lm ${perFrame(ms.flowLm)} ms, flow_net ${perFrame(ms.flowNet)} ms,`
        + ` mimi ${perFrame(ms.mimi)} ms`,
    )
    return { mimiStates, durationSec }
  }

  private flowLmFeeds(
    sequence: OrtTensor,
    textEmbeddings: OrtTensor,
    states: StateMap,
  ): Record<string, OrtTensor> {
    const feeds: Record<string, OrtTensor> = {
      sequence,
      text_embeddings: textEmbeddings,
    }
    for (const [name, tensor] of states) {
      feeds[name] = tensor
    }
    return feeds
  }

  // The states that a run gave, under the input names: "<name>_updated" is
  // the next "<name>". The first `skip` inputs are not states.
  private updatedStates(
    session: OrtSession,
    outputs: Record<string, OrtTensor>,
    skip: number,
  ): StateMap {
    const states: StateMap = new Map()
    for (const name of session.inputNames.slice(skip)) {
      const tensor = outputs[`${name}_updated`]
      if (!tensor) {
        throw new Error(`no output ${name}_updated`)
      }
      states.set(name, tensor)
    }
    return states
  }

  // The LM states of a voice, with `extra` more cache positions after the
  // voice prompt.
  private voiceStates(voice: StateMap, extra: number): StateMap {
    return this.withCacheRoom(voice, extra)
  }

  // `states` with `extra` free cache positions after the used ones (the
  // `.offset` states). The new positions are NaN, as pocket-tts makes them.
  private withCacheRoom(input: StateMap, extra: number): StateMap {
    let offset = 0
    for (const [name, tensor] of input) {
      if (name.endsWith('.offset')) {
        offset = Math.max(offset, Number(tensor.data[0]))
      }
    }
    const capacity = offset + extra
    const states: StateMap = new Map()
    for (const [name, tensor] of input) {
      if (!name.endsWith('.cache') || tensor.dims[2] >= capacity) {
        states.set(name, tensor)
        continue
      }
      // [2, B, capacity, heads, head dim]
      const oldDims = tensor.dims
      const newDims = [...oldDims]
      newDims[2] = capacity
      const inner = product(oldDims.slice(3))
      const outer = product(oldDims.slice(0, 2))
      const oldBlock = oldDims[2] * inner
      const newBlock = capacity * inner
      const oldData = tensor.data as Float32Array
      const newData = new Float32Array(outer * newBlock).fill(NaN)
      for (let i = 0; i < outer; i++) {
        newData.set(
          oldData.subarray(i * oldBlock, (i + 1) * oldBlock),
          i * newBlock,
        )
      }
      states.set(name, new this.ort.Tensor('float32', newData, newDims))
    }
    return states
  }

  // The first decoder states of an utterance: empty caches (NaN) with
  // `capacity` positions, `first` true, the rest zero.
  private initMimiStates(capacity: number): StateMap {
    const states: StateMap = new Map()
    for (const meta of this.mimiDecoder.inputMetadata.slice(1)) {
      if (!meta.isTensor) {
        throw new Error(`state ${meta.name} is not a tensor`)
      }
      const isCache = meta.name.endsWith('.cache')
      const isFirst = meta.name.endsWith('.first')
      const dims = meta.shape.map((dim, i) => {
        if (isCache && i === 2) {
          return capacity
        }
        if (typeof dim !== 'number' || dim < 0) {
          throw new Error(`state ${meta.name} has an open dimension`)
        }
        return dim
      })
      const size = product(dims)
      let tensor: OrtTensor
      switch (meta.type) {
        case 'float32':
          tensor = new this.ort.Tensor(
            'float32',
            new Float32Array(size).fill(isCache ? NaN : isFirst ? 1 : 0),
            dims,
          )
          break
        case 'int64':
          tensor = new this.ort.Tensor(
            'int64',
            new BigInt64Array(size).fill(BigInt(isFirst ? 1 : 0)),
            dims,
          )
          break
        case 'bool':
          tensor = new this.ort.Tensor(
            'bool',
            new Uint8Array(size).fill(isFirst ? 1 : 0),
            dims,
          )
          break
        default:
          throw new Error(`state ${meta.name} has type ${meta.type}`)
      }
      states.set(meta.name, tensor)
    }
    return states
  }

  // A voice state file (safetensors): "<module>/<state>" keys. The LM inputs
  // are "<module>.<state>".
  private readVoice(bytes: Uint8Array): StateMap {
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
    const headerLength = Number(view.getBigUint64(0, true))
    const header = JSON.parse(
      new TextDecoder().decode(bytes.subarray(8, 8 + headerLength)),
    ) as Record<
      string,
      { dtype: string; shape: number[]; data_offsets: [number, number] }
    >
    const dataStart = 8 + headerLength
    const byKey = new Map<string, OrtTensor>()
    for (const [key, info] of Object.entries(header)) {
      if (key === '__metadata__') {
        continue
      }
      const [start, end] = info.data_offsets
      // A copy, so that the typed array is aligned.
      const data = bytes.slice(dataStart + start, dataStart + end).buffer
      switch (info.dtype) {
        case 'F32':
          byKey.set(
            key,
            new this.ort.Tensor('float32', new Float32Array(data), info.shape),
          )
          break
        case 'I64':
          byKey.set(
            key,
            new this.ort.Tensor('int64', new BigInt64Array(data), info.shape),
          )
          break
        case 'BOOL':
          byKey.set(
            key,
            new this.ort.Tensor('bool', new Uint8Array(data), info.shape),
          )
          break
        default:
          throw new Error(`voice: dtype ${info.dtype} of ${key}`)
      }
    }
    const states: StateMap = new Map()
    for (const name of this.flowLm.inputNames.slice(2)) {
      const dot = name.lastIndexOf('.')
      const key = `${name.slice(0, dot)}/${name.slice(dot + 1)}`
      const tensor = byKey.get(key)
      if (!tensor) {
        throw new Error(`voice: no state ${key}`)
      }
      states.set(name, tensor)
    }
    return states
  }
}
