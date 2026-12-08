// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Page of the iOS Zcash core spike (zcash_core_spike_inttest.mm). The test
// starts a job with spike.run(name, job, argsJson) and polls
// spike.result(name), which is a JSON string once the job settled.

const kWorkerUrl = 'zcash_spike_worker.bundle.js'
const kWorkerLoadTimeoutMs = 120000

function sharedMemoryProbe() {
  try {
    new WebAssembly.Memory({initial: 1, maximum: 1, shared: true})
    return 'ok'
  } catch (e) {
    return String(e)
  }
}

function trustedTypesProbe() {
  if (typeof self.trustedTypes === 'undefined') {
    return 'undefined'
  }
  try {
    self.trustedTypes.createPolicy('zcash-spike-probe', {
      createScriptURL: (url) => url,
    })
    return 'ok'
  } catch (e) {
    return String(e)
  }
}

function workerScriptUrl() {
  if (typeof self.trustedTypes === 'undefined') {
    return kWorkerUrl
  }
  return self.trustedTypes
      .createPolicy('zcash-spike-worker', {
        createScriptURL: (url) => {
          if (url !== kWorkerUrl) {
            throw new Error('unexpected worker url')
          }
          return url
        },
      })
      .createScriptURL(kWorkerUrl)
}

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))

class SpikeWorker {
  constructor() {
    this.pending = new Map()
    this.nextId = 1
    this.pingCell = null
    const start = performance.now()
    this.worker = new Worker(workerScriptUrl(), {type: 'module'})
    this.loaded = new Promise((resolve, reject) => {
      const timer = setTimeout(
          () => reject(new Error('worker did not load')), kWorkerLoadTimeoutMs)
      this.worker.onerror = (e) => {
        clearTimeout(timer)
        reject(new Error(`worker error: ${e.message || 'no message'} ` +
                         `(${e.filename || '?'}:${e.lineno || 0})`))
      }
      this.worker.onmessage = (event) => {
        if (event.data.type === 'loaded') {
          clearTimeout(timer)
          this.worker.onmessage = (e) => this.onMessage(e.data)
          resolve({loadMs: performance.now() - start})
        }
      }
    })
  }

  onMessage(message) {
    if (message.type === 'tick') {
      Atomics.store(this.pingCell, 0, message.round)
      Atomics.notify(this.pingCell, 0)
      return
    }
    const pending = this.pending.get(message.id)
    if (!pending) {
      return
    }
    this.pending.delete(message.id)
    if (message.type === 'result') {
      pending.resolve({
        value: message.value,
        workerMs: message.ms,
        wasmMemoryBytes: message.wasmMemoryBytes,
      })
    } else {
      pending.reject(new Error(message.message))
    }
  }

  call(method, args) {
    const id = this.nextId++
    return new Promise((resolve, reject) => {
      this.pending.set(id, {resolve, reject})
      this.worker.postMessage({id, method, args})
    })
  }
}

let worker = null
let echo = null

function getWorker() {
  if (!worker) {
    throw new Error('worker not started')
  }
  return worker
}

function getEcho() {
  if (!echo) {
    echo = new brave.zcashSpike.mojom.SpikeEchoPtr()
    Mojo.bindInterface(brave.zcashSpike.mojom.SpikeEcho.name,
                       mojo.makeRequest(echo).handle)
  }
  return echo
}

async function timed(fn) {
  const start = performance.now()
  const value = await fn()
  return {ms: performance.now() - start, value}
}

const jobs = {
  environment: async () => ({
    href: location.href,
    isSecureContext: self.isSecureContext,
    crossOriginIsolated: self.crossOriginIsolated ?? null,
    sharedArrayBuffer: typeof SharedArrayBuffer,
    sharedWasmMemory: sharedMemoryProbe(),
    trustedTypes: trustedTypesProbe(),
    visibilityState: document.visibilityState,
    hardwareConcurrency: navigator.hardwareConcurrency,
    userAgent: navigator.userAgent,
  }),

  // Whether timers and animation frames run while the WebState has no
  // window.
  timers: async () => {
    const rounds = 20
    const start = performance.now()
    for (let i = 0; i < rounds; ++i) {
      await sleep(10)
    }
    const timeoutsMs = performance.now() - start
    let frames = 0
    let counting = true
    const onFrame = () => {
      if (counting) {
        ++frames
        requestAnimationFrame(onFrame)
      }
    }
    requestAnimationFrame(onFrame)
    await sleep(1000)
    counting = false
    return {timeoutRounds: rounds, timeoutsMs, animationFramesIn1s: frames}
  },

  startWorker: async () => {
    worker = new SpikeWorker()
    return await worker.loaded
  },

  workerProbe: () => getWorker().call('probe', []),

  pingPong: async (rounds) => {
    if (typeof SharedArrayBuffer === 'undefined') {
      return {skipped: 'no SharedArrayBuffer'}
    }
    const w = getWorker()
    const buffer = new SharedArrayBuffer(4)
    w.pingCell = new Int32Array(buffer)
    return (await w.call('pingPong', [buffer, rounds])).value
  },

  warmup: () => timed(() => getWorker().call('warmup', [])),

  // `request` is a TxRequest with one transparent input and the template of
  // one Ironwood output; the output is repeated `outputs` times and the
  // transparent value split between them after the ZIP 317 fee.
  prove: async (request, outputs) => {
    const w = getWorker()
    const fee = (await w.call('calculateFee', [{
      transparentInputs: request.transparentInputs.length,
      transparentOutputs: 0,
      orchardSpends: 0,
      orchardOutputs: 0,
      ironwoodSpends: 0,
      ironwoodOutputs: outputs,
    }])).value
    const total = request.transparentInputs[0].value - fee
    const template = request.ironwood.outputs[0]
    request.fee = fee
    request.ironwood.outputs = []
    for (let i = 0; i < outputs; ++i) {
      const value = Math.floor(total / outputs) +
          (i === 0 ? total % outputs : 0)
      request.ironwood.outputs.push({...template, value})
    }
    const result = await timed(() => w.call('prove', [request]))
    return {fee, outputs, ...result}
  },

  decode: (request) => timed(() => getWorker().call('decode', [request])),

  // Small-message round trips over MojoFacade.
  mojoRoundTrip: async (rounds) => {
    const e = getEcho()
    const data = new Uint8Array(16)
    await e.echo(data)
    const start = performance.now()
    for (let i = 0; i < rounds; ++i) {
      await e.echo(data)
    }
    return {rounds, totalMs: performance.now() - start}
  },

  // Cost of one `size` byte message in each direction.
  mojoSize: async (size) => {
    const e = getEcho()
    const data = new Uint8Array(size)
    for (let i = 0; i < size; ++i) {
      data[i] = i & 0xff
    }
    const upload = await timed(() => e.upload(data))
    if (upload.value.size !== size) {
      throw new Error(`upload size ${upload.value.size}`)
    }
    const download = await timed(() => e.download(size))
    if (download.value.data.length !== size) {
      throw new Error(`download size ${download.value.data.length}`)
    }
    const echoed = await timed(() => e.echo(data))
    if (echoed.value.data.length !== size) {
      throw new Error(`echo size ${echoed.value.data.length}`)
    }
    return {size, uploadMs: upload.ms, downloadMs: download.ms,
            echoMs: echoed.ms}
  },
}

const results = {}

// BigInts from the core can't go through JSON.
const toJson = (value) => JSON.stringify(
    value, (_key, v) => typeof v === 'bigint' ? Number(v) : v)

self.spike = {
  run(name, job, argsJson) {
    delete results[name]
    const args = argsJson ? JSON.parse(argsJson) : []
    Promise.resolve()
        .then(() => jobs[job](...args))
        .then((value) => {
          results[name] = toJson({ok: true, value})
        })
        .catch((e) => {
          results[name] = toJson({ok: false, error: String(e && e.message || e)})
        })
    return true
  },
  result(name) {
    return results[name] || ''
  },
}
