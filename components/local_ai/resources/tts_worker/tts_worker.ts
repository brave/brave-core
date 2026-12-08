// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Prototype. The page chrome-untrusted://on-device-speech-synthesis-worker/:
// PocketTTS on ONNX Runtime Web for Brave's on-device voices. The browser
// gives the model files and the utterances; the worker sends back the audio.

import {
  OrtTtsModelFiles,
  OrtTtsSinkRemote,
  SpeechSynthesisWorkerHost,
  SpeechSynthesisWorkerInterface,
  SpeechSynthesisWorkerReceiver,
} from 'gen/brave/components/local_ai/core/on_device_speech_synthesis_worker.mojom.m.js'
import type { BigBuffer } from 'gen/mojo/public/mojom/base/big_buffer.mojom-webui.js'

import { ensureOrt, installTrustedTypesPolicy } from '../speech_worker/ort_env'
import { readBigBuffer } from '../speech_worker/utils'
import { PocketTtsOnnx } from './pocket_tts_onnx'
import type { ModelBytes } from './pocket_tts_onnx'

function optionalBuffer(
  buffer: BigBuffer | null | undefined,
  name: string,
): Uint8Array | undefined {
  return buffer ? readBigBuffer(buffer, name) : undefined
}

class SpeechSynthesisWorkerImpl implements SpeechSynthesisWorkerInterface {
  private readonly receiver = new SpeechSynthesisWorkerReceiver(this)
  private engine: PocketTtsOnnx | null = null
  // One utterance at a time, in order.
  private queue: Promise<void> = Promise.resolve()

  getPendingRemote() {
    return this.receiver.$.bindNewPipeAndPassRemote()
  }

  async init(files: OrtTtsModelFiles) {
    try {
      const started = performance.now()
      const bytes: ModelBytes = {
        textConditioner: readBigBuffer(
          files.textConditioner,
          'TextConditioner',
        ),
        textConditionerData: optionalBuffer(
          files.textConditionerData,
          'TextConditionerData',
        ),
        flowLm: readBigBuffer(files.flowLm, 'FlowLm'),
        flowLmData: optionalBuffer(files.flowLmData, 'FlowLmData'),
        flowNet: readBigBuffer(files.flowNet, 'FlowNet'),
        flowNetData: optionalBuffer(files.flowNetData, 'FlowNetData'),
        mimiDecoder: readBigBuffer(files.mimiDecoder, 'MimiDecoder'),
        mimiDecoderData: optionalBuffer(
          files.mimiDecoderData,
          'MimiDecoderData',
        ),
        latentStats: readBigBuffer(files.latentStats, 'LatentStats'),
        tokenizer: readBigBuffer(files.tokenizer, 'Tokenizer'),
        voices: new Map(
          files.voices.map((voice) => [
            voice.voiceId,
            readBigBuffer(voice.state, `Voice ${voice.voiceId}`),
          ]),
        ),
      }
      this.engine = await PocketTtsOnnx.create(await ensureOrt(), bytes)
      console.info(
        `[tts-worker] model loaded in ${(performance.now() - started).toFixed(0)} ms,`
          + ` voices: ${this.engine.voiceIds().join(', ')}`,
      )
      return { success: true }
    } catch (error) {
      console.error('[tts-worker] init failed:', error)
      return { success: false }
    }
  }

  synthesize(text: string, voiceId: string, sink: OrtTtsSinkRemote) {
    let cancelled = false
    sink.onConnectionError.addListener(() => {
      cancelled = true
    })
    this.queue = this.queue.then(async () => {
      let success = false
      if (this.engine && !cancelled) {
        try {
          success = await this.engine.synthesize(
            text,
            voiceId,
            (samples, words) => {
              if (!cancelled) {
                sink.onPiece({
                  samples: Array.from(samples),
                  words: words.map((word) => ({
                    startChar: word.startChar,
                    endChar: word.endChar,
                    startSec: word.startSec,
                  })),
                })
              }
            },
            () => cancelled,
          )
        } catch (error) {
          console.error('[tts-worker] synthesis failed:', error)
        }
      }
      if (!cancelled) {
        sink.onFinished(success)
      }
      sink.$.close()
    })
  }
}

installTrustedTypesPolicy()
const host = SpeechSynthesisWorkerHost.getRemote()
const worker = new SpeechSynthesisWorkerImpl()
host.registerWorker(worker.getPendingRemote())
