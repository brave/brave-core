// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Worker of the iOS Zcash core spike (see zcash_core_spike_inttest.mm): runs
// the real wasm core and the platform probes, and reports timings.

import * as core from 'gen/brave/components/brave_wallet/browser/zcash/rust/wasm/bundler/pkg/index.js'

const wasmMemoryBytes = () =>
  (core.wasm_memory() as WebAssembly.Memory).buffer.byteLength

function sharedMemoryProbe(): string {
  try {
    new WebAssembly.Memory({ initial: 1, maximum: 1, shared: true } as any)
    return 'ok'
  } catch (e) {
    return String(e)
  }
}

// Blocks on Atomics.wait `rounds` times; the page wakes it on every tick.
function pingPong(buffer: SharedArrayBuffer, rounds: number) {
  const cell = new Int32Array(buffer, 0, 1)
  const start = performance.now()
  for (let round = 1; round <= rounds; ++round) {
    self.postMessage({ type: 'tick', round })
    if (Atomics.wait(cell, 0, round - 1, 5000) === 'timed-out') {
      throw new Error(`Atomics.wait timed out at round ${round}`)
    }
  }
  return { rounds, ms: performance.now() - start }
}

const handlers: Record<string, (...args: any[]) => unknown> = {
  probe: () => ({
    location: self.location.href,
    crossOriginIsolated: (self as any).crossOriginIsolated ?? null,
    sharedArrayBuffer: typeof SharedArrayBuffer,
    sharedWasmMemory: sharedMemoryProbe(),
    ping: core.ping(),
  }),
  pingPong,
  warmup: () => core.warmup(),
  calculateFee: (shape) => Number(core.calculate_fee(shape)),
  prove: (request) => ({
    provenTxBytes: core.create_proven_transaction(request).provenTx.length,
  }),
  decode: (request) => {
    const result = core.decode_actions(request)
    return {
      notes: result.notes.length,
      commitments: result.commitments.length,
    }
  },
}

self.onmessage = (event: MessageEvent) => {
  const { id, method, args } = event.data
  const start = performance.now()
  try {
    const handler = handlers[method]
    if (!handler) {
      throw new Error(`unknown method ${method}`)
    }
    const value = handler(...args)
    self.postMessage({
      type: 'result',
      id,
      value,
      ms: performance.now() - start,
      wasmMemoryBytes: wasmMemoryBytes(),
    })
  } catch (e) {
    self.postMessage({
      type: 'error',
      id,
      message: e instanceof Error ? e.message : String(e),
    })
  }
}

self.postMessage({ type: 'loaded' })
