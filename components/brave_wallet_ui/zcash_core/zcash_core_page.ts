// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Main thread of chrome-untrusted://zcash-core/. Owns the mojo endpoints and
// forwards ZCashCore calls to the Worker running the wasm core.

import {
  ZCashCoreHost,
  ZCashCoreReceiver,
} from 'gen/brave/components/brave_wallet/common/zcash_core.mojom.m.js'
import type { WorkerCall, WorkerMessage } from './zcash_core_worker'

type Pending = {
  resolve: (value: unknown) => void
  reject: (error: Error) => void
}

// Copies a secret received over mojo and wipes the received array. The copy
// is the caller's to wipe.
function takeSecret(source: number[]): Uint8Array {
  const bytes = Uint8Array.from(source)
  source.fill(0)
  return bytes
}

// Only our own worker bundle may be loaded as a worker script. Older WebKit
// has no Trusted Types.
const kWorkerUrl = 'zcash_core_worker.bundle.js'
function workerScriptUrl() {
  const trustedTypes = (self as any).trustedTypes
  if (!trustedTypes) {
    return kWorkerUrl
  }
  return trustedTypes
    .createPolicy('zcash-core-worker', {
      createScriptURL: (url: string) => {
        if (url !== kWorkerUrl) {
          throw new Error('unexpected worker url')
        }
        return url
      },
    })
    .createScriptURL(kWorkerUrl)
}

class CoreWorker {
  private readonly worker: Worker
  private readonly pending = new Map<number, Pending>()
  private nextId = 1
  private readonly ready: Promise<void>

  constructor() {
    this.worker = new Worker(workerScriptUrl(), { type: 'module' })
    this.ready = new Promise((resolve, reject) => {
      this.worker.onerror = (e) => reject(new Error(e.message))
      this.worker.onmessage = (event: MessageEvent<WorkerMessage>) => {
        if (event.data.type === 'ready') {
          this.worker.onmessage = (e) => this.onMessage(e.data)
          resolve()
        }
      }
    })
  }

  whenReady(): Promise<void> {
    return this.ready
  }

  // `secret`, if any, is wiped whatever happens. Its copy goes to the Worker
  // with the buffer transferred, so this thread keeps none.
  async call(method: string, args: unknown[], secret?: number[]) {
    let bytes: Uint8Array | undefined
    try {
      if (secret) {
        bytes = takeSecret(secret)
      }
      await this.ready
    } catch (e) {
      bytes?.fill(0)
      throw e
    }
    const id = this.nextId++
    const message: WorkerCall = {
      type: 'call',
      id,
      method,
      args,
      secret: bytes,
    }
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject })
      this.worker.postMessage(message, bytes ? [bytes.buffer] : [])
    })
  }

  private onMessage(message: WorkerMessage) {
    if (message.type !== 'result' && message.type !== 'error') {
      return
    }
    const pending = this.pending.get(message.id)
    if (!pending) {
      return
    }
    this.pending.delete(message.id)
    if (message.type === 'result') {
      pending.resolve(message.value)
    } else {
      pending.reject(new Error(message.message))
    }
  }
}

const errorMessage = (e: unknown) =>
  e instanceof Error ? e.message : String(e)

// ZCashCore implementation: every reply is `{<value>, error}`.
class ZCashCoreImpl {
  constructor(private readonly worker: CoreWorker) {}

  async deriveOrchardAccounts(
    seed: number[],
    testnet: boolean,
    accounts: number[],
  ) {
    try {
      const keys = await this.worker.call(
        'deriveOrchardAccounts',
        [testnet, accounts],
        seed,
      )
      return { keys, error: null }
    } catch (e) {
      return { keys: null, error: errorMessage(e) }
    }
  }
}

async function main() {
  const worker = new CoreWorker()
  await worker.whenReady()

  // For browser tests checking that secrets do not linger in the core.
  ;(globalThis as any).zcashCoreMemoryContainsForTesting = (
    pattern: number[],
  ) => worker.call('memoryContainsForTesting', [pattern])

  const receiver = new ZCashCoreReceiver(new ZCashCoreImpl(worker) as any)
  ZCashCoreHost.getRemote().bindCore(receiver.$.bindNewPipeAndPassRemote())
}

main().catch((e) => console.error('zcash-core:', errorMessage(e)))
