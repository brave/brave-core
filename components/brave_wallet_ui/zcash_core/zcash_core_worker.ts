// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Dedicated Worker hosting the ZCash wallet core wasm, off the page's main
// thread. Runs one call at a time. A call's secret comes in its message, with
// its buffer transferred; it is copied into the core's secret buffer and
// wiped here.

import * as core from 'gen/brave/components/brave_wallet/browser/zcash/rust/wasm/pkg/index.js'

export type WorkerCall = {
  type: 'call'
  id: number
  method: string
  args: unknown[]
  secret?: Uint8Array
}

export type WorkerMessage =
  | { type: 'ready' }
  | { type: 'result'; id: number; value: unknown }
  | { type: 'error'; id: number; message: string }

const post = (message: WorkerMessage) => self.postMessage(message)

// Secret of the call in progress.
let callSecret: Uint8Array | undefined

// Moves the call's secret into the core's secret buffer; returns its size.
function loadSecret(): number {
  const secret = callSecret
  callSecret = undefined
  if (!secret) {
    throw new Error('secret unavailable')
  }
  try {
    const memory = core.wasm_memory() as WebAssembly.Memory
    const target = new Uint8Array(
      memory.buffer,
      core.secret_buf_ptr(),
      core.secret_buf_size(),
    )
    if (secret.length > target.length) {
      throw new Error('secret too large')
    }
    target.set(secret)
    return secret.length
  } finally {
    secret.fill(0)
  }
}

function checkWiped<T>(result: { value: T; secretWiped: boolean }): T {
  if (!result.secretWiped) {
    throw new Error('secret not wiped')
  }
  return result.value
}

// Whether `pattern` occurs anywhere in the core's linear memory. Scanned
// here so the pattern itself never enters that memory.
function memoryContains(pattern: number[]): boolean {
  const memory = new Uint8Array(
    (core.wasm_memory() as WebAssembly.Memory).buffer,
  )
  if (pattern.length === 0) {
    return false
  }
  for (
    let i = memory.indexOf(pattern[0]);
    i !== -1 && i + pattern.length <= memory.length;
    i = memory.indexOf(pattern[0], i + 1)
  ) {
    let j = 1
    while (j < pattern.length && memory[i + j] === pattern[j]) {
      ++j
    }
    if (j === pattern.length) {
      return true
    }
  }
  return false
}

const handlers: Record<string, (...args: any[]) => unknown> = {
  deriveOrchardAccounts: (testnet: boolean, accounts: number[]) =>
    checkWiped(
      core.derive_orchard_accounts_with_secret(
        loadSecret(),
        testnet,
        Uint32Array.from(accounts),
      ),
    ),
  memoryContainsForTesting: (pattern: number[]) => memoryContains(pattern),
}

self.onmessage = (event: MessageEvent<WorkerCall>) => {
  const call = event.data
  if (call.type !== 'call') {
    return
  }
  callSecret = call.secret
  try {
    const handler = handlers[call.method]
    if (!handler) {
      throw new Error(`unknown method ${call.method}`)
    }
    post({ type: 'result', id: call.id, value: handler(...call.args) })
  } catch (e) {
    post({
      type: 'error',
      id: call.id,
      message: e instanceof Error ? e.message : String(e),
    })
  } finally {
    // A secret the core did not take (e.g. the call failed early).
    callSecret?.fill(0)
    callSecret = undefined
  }
}

// Messages sent before this module (and the wasm) finished loading could be
// lost, so the page waits for this.
post({ type: 'ready' })
