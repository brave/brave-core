// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Dedicated Worker hosting the Zcash wallet core wasm. Runs one call at a
// time; storage and secrets are fetched synchronously from the page through
// the shared channel (see sync_channel.ts). Without SharedArrayBuffer (iOS)
// there is no channel: a call's secret comes in its message, and tree storage
// is unreachable.

import * as core from 'gen/brave/components/brave_wallet/browser/zcash/rust/wasm/bundler/pkg/index.js'
import { ChannelClient } from './sync_channel'

export type WorkerCall = {
  type: 'call'
  id: number
  method: string
  args: unknown[]
  // Only without the channel; its buffer is transferred and wiped here.
  secret?: Uint8Array
}

export type WorkerMessage =
  | { type: 'loaded' }
  | { type: 'ready' }
  | { type: 'channel' }
  | { type: 'result'; id: number; value: unknown }
  | { type: 'error'; id: number; message: string }

const post = (message: WorkerMessage) => self.postMessage(message)

let channel: ChannelClient | undefined
// Secret of the call in progress when there is no channel.
let inlineSecret: Uint8Array | undefined

function getChannel(): ChannelClient {
  if (!channel) {
    throw new Error('no storage channel')
  }
  return channel
}

// Imported by the wasm glue by name.
;(globalThis as any).zcashShardStoreCall = (tree: unknown, request: unknown) =>
  getChannel().requestJson({ kind: 'shard', tree, request })

// Puts the secret of call `callId` into the core's secret buffer.
function loadSecret(callId: number): number {
  const memory = core.wasm_memory() as WebAssembly.Memory
  const target = new Uint8Array(
    memory.buffer,
    core.secret_buf_ptr(),
    core.secret_buf_size(),
  )
  if (channel) {
    return channel.requestSecretInto(callId, target)
  }
  const secret = inlineSecret
  inlineSecret = undefined
  if (!secret) {
    throw new Error('secret unavailable')
  }
  try {
    if (secret.length > target.length) {
      throw new Error('secret unavailable')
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

const handlers: Record<string, (id: number, ...args: any[]) => unknown> = {
  warmup: () => core.warmup(),
  calculateFee: (_id, shape) => core.calculate_fee(shape),
  propose: (_id, request) => core.propose(request),
  createProvenTransaction: (_id, request) =>
    core.create_proven_transaction(request),
  finalize: (id, provenTx: number[], signatures: number[][], hasSk: boolean) =>
    checkWiped(
      core.finalize_with_secret(
        Uint8Array.from(provenTx),
        signatures,
        hasSk ? loadSecret(id) : 0,
      ),
    ),
  deriveOrchardAccounts: (id, testnet: boolean, accounts: number[]) =>
    checkWiped(
      core.derive_orchard_accounts_with_secret(
        loadSecret(id),
        testnet,
        Uint32Array.from(accounts),
      ),
    ),
  decodeActions: (_id, request) => core.decode_actions(request),
  treeInsert: (_id, tree, request) => core.tree_insert(tree, request),
  treeWitness: (_id, tree, position: number, checkpoint: number) =>
    core.tree_witness(tree, position, checkpoint),
  treeTruncate: (_id, tree, checkpoint: number) =>
    core.tree_truncate(tree, checkpoint),
  // Snapshot mode: no storage access, the writes come back in the reply.
  treeInsertWithSnapshot: (_id, snapshot, request) =>
    core.tree_insert_with_snapshot(snapshot, request),
  treeWitnessWithSnapshot: (_id, snapshot, position: number, checkpoint: number) =>
    core.tree_witness_with_snapshot(snapshot, position, checkpoint),
  treeTruncateWithSnapshot: (_id, snapshot, checkpoint: number) =>
    core.tree_truncate_with_snapshot(snapshot, checkpoint),
  memoryContainsForTesting: (_id, pattern: number[]) => memoryContains(pattern),
}

self.onmessage = (event: MessageEvent) => {
  const message = event.data
  if (message.type === 'init') {
    if (message.buffer) {
      channel = new ChannelClient(message.buffer, () =>
        post({ type: 'channel' }),
      )
    }
    post({ type: 'ready' })
    return
  }
  if (message.type !== 'call') {
    return
  }
  const call = message as WorkerCall
  inlineSecret = call.secret
  try {
    const handler = handlers[call.method]
    if (!handler) {
      throw new Error(`unknown method ${call.method}`)
    }
    post({ type: 'result', id: call.id, value: handler(call.id, ...call.args) })
  } catch (e) {
    post({
      type: 'error',
      id: call.id,
      message: e instanceof Error ? e.message : String(e),
    })
  } finally {
    // A secret the core did not take (e.g. the call failed early).
    inlineSecret?.fill(0)
    inlineSecret = undefined
  }
}

// Messages sent before this module (and the wasm) finished loading could be
// lost, so the page waits for this.
post({ type: 'loaded' })
