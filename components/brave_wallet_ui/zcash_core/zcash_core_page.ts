// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Main thread of chrome-untrusted://zcash-core/. Owns the mojo endpoints,
// forwards ZCashCore calls to the Worker running the wasm core and serves the
// Worker's synchronous storage and secret requests.

import {
  ZCashCoreHost,
  ZCashCoreReceiver,
  ZCashShardStoreRemote,
} from 'gen/brave/components/brave_wallet/common/zcash_core.mojom.m.js'
import {
  ChannelHost,
  ChannelRequest,
  createChannelBuffer,
} from './sync_channel'
import type { WorkerMessage } from './zcash_core_worker'

type Pending = {
  resolve: (value: any) => void
  reject: (error: Error) => void
}

type RegionHandle = {
  mapBuffer: (offset: number, size: number) => any
  close: () => void
}

// ZCashCoreSecret as received over mojo: a shared memory region, or bytes
// on iOS, whose MojoFacade has no shared memory.
type MojoSecret = {
  region?: { buffer: RegionHandle }
  bytes?: number[]
}

// A call's secret, wiped and released after its one use.
class Secret {
  constructor(
    private readonly source: MojoSecret,
    private readonly size: number,
  ) {}

  // Runs `use` on the secret's bytes, then wipes them and the source.
  use<T>(use: (bytes: Uint8Array) => T): T {
    const region = this.source.region
    if (region) {
      try {
        const bytes = mapRegion(region.buffer, this.size)
        try {
          return use(bytes)
        } finally {
          bytes.fill(0)
        }
      } finally {
        region.buffer.close()
      }
    }
    const source = this.source.bytes ?? []
    const bytes = Uint8Array.from(source)
    source.fill(0)
    try {
      if (bytes.length !== this.size) {
        throw new Error('bad secret size')
      }
      return use(bytes)
    } finally {
      bytes.fill(0)
    }
  }

  // Wipes the secret unread.
  release() {
    this.use(() => undefined)
  }
}

// Only our own worker bundle may be loaded as a worker script. Older WebKit
// (iOS) has no Trusted Types.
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

// The synchronous channel needs SharedArrayBuffer, which only cross-origin
// isolated pages get; WKWebView never isolates a chrome-untrusted:// page.
// Without it secrets travel in the call message and tree storage is not
// reachable mid-call.
const kUseChannel =
  !!(self as any).crossOriginIsolated && typeof SharedArrayBuffer === 'function'
// Worker methods that reach tree storage through the channel.
const kTreeMethods = new Set(['treeInsert', 'treeWitness', 'treeTruncate'])

class CoreWorker {
  private readonly worker: Worker
  private readonly channel?: ChannelHost
  private readonly pending = new Map<number, Pending>()
  private readonly secrets = new Map<number, Secret>()
  private nextId = 1
  private readonly ready: Promise<void>

  constructor(private readonly shardStore: ZCashShardStoreRemote) {
    const buffer = kUseChannel ? createChannelBuffer() : null
    if (buffer) {
      this.channel = new ChannelHost(buffer)
    }
    this.worker = new Worker(workerScriptUrl(), { type: 'module' })
    this.ready = new Promise((resolve, reject) => {
      this.worker.onerror = (e) => reject(new Error(e.message))
      this.worker.onmessage = (event: MessageEvent<WorkerMessage>) => {
        const message = event.data
        if (message.type === 'loaded') {
          this.worker.postMessage({ type: 'init', buffer })
        } else if (message.type === 'ready') {
          this.worker.onmessage = (e) => this.onMessage(e.data)
          resolve()
        }
      }
    })
  }

  whenReady(): Promise<void> {
    return this.ready
  }

  async call(method: string, args: unknown[], secret?: Secret) {
    try {
      await this.ready
    } catch (e) {
      secret?.release()
      throw e
    }
    const id = this.nextId++
    if (!this.channel) {
      if (kTreeMethods.has(method)) {
        throw new Error('no storage channel')
      }
      return this.callWithInlineSecret(id, method, args, secret)
    }
    if (secret) {
      this.secrets.set(id, secret)
    }
    try {
      return await new Promise((resolve, reject) => {
        this.pending.set(id, { resolve, reject })
        this.worker.postMessage({ type: 'call', id, method, args })
      })
    } finally {
      // Wipe a secret the core did not pull (e.g. the call failed early).
      this.releaseSecret(id)
    }
  }

  // Without the channel the secret is copied into the message and its buffer
  // transferred, so this thread keeps no copy; the Worker wipes it.
  private callWithInlineSecret(
    id: number,
    method: string,
    args: unknown[],
    secret?: Secret,
  ) {
    const bytes = secret?.use((b) => b.slice())
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject })
      this.worker.postMessage(
        { type: 'call', id, method, args, secret: bytes },
        bytes ? [bytes.buffer] : [],
      )
    })
  }

  private onMessage(message: WorkerMessage) {
    if (message.type === 'channel') {
      const channel = this.channel
      if (channel) {
        this.serveChannel().catch((e) =>
          channel.respondError(e instanceof Error ? e.message : String(e)),
        )
      }
      return
    }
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

  private async serveChannel() {
    const channel = this.channel!
    const request: ChannelRequest = channel.readRequest()
    if (request.kind === 'secret') {
      this.serveSecret(channel, request.callId)
      return
    }
    channel.respondJson(
      await serveShardStore(this.shardStore, request.tree, request.request),
    )
  }

  private serveSecret(channel: ChannelHost, callId: number) {
    const secret = this.secrets.get(callId)
    if (!secret) {
      channel.respondError('no secret for call')
      return
    }
    this.secrets.delete(callId)
    secret.use((bytes) => channel.respondSecret(bytes))
  }

  private releaseSecret(id: number) {
    const secret = this.secrets.get(id)
    if (!secret) {
      return
    }
    this.secrets.delete(id)
    secret.release()
  }
}

// MOJO_RESULT_OK.
const kMojoResultOk = 0

function mapRegion(handle: RegionHandle, size: number): Uint8Array {
  const mapped = handle.mapBuffer(0, size)
  if (mapped.result !== kMojoResultOk) {
    throw new Error('cannot map secret')
  }
  return new Uint8Array(mapped.buffer)
}

// Executes one storage request of the wasm core (shard_store.rs) against the
// browser and returns the value the core expects.
async function serveShardStore(
  store: ZCashShardStoreRemote,
  tree: any,
  request: any,
): Promise<unknown> {
  const check = <T extends { success: boolean }>(r: T): T => {
    if (!r.success) {
      throw new Error('storage error')
    }
    return r
  }
  switch (request.op) {
    case 'lastShard':
      return check(await store.lastShard(tree, request.shardLevel)).shard
    case 'getShard':
      return check(await store.getShard(tree, request.address)).shard
    case 'putShard':
      return check(await store.putShard(tree, request.shard)).success
    case 'getShardRoots':
      return check(await store.getShardRoots(tree, request.shardLevel)).roots
    case 'truncateShards':
      return check(await store.truncateShards(tree, request.address)).success
    case 'getCap':
      return check(await store.getCap(tree)).cap
    case 'putCap':
      return check(await store.putCap(tree, request.data)).success
    case 'minCheckpointId':
      return check(await store.minCheckpointId(tree)).id
    case 'maxCheckpointId':
      return check(await store.maxCheckpointId(tree)).id
    case 'addCheckpoint':
      return check(
        await store.addCheckpoint(tree, request.id, request.checkpoint),
      ).success
    case 'updateCheckpoint':
      return check(
        await store.updateCheckpoint(tree, request.id, request.checkpoint),
      ).updated
    case 'checkpointCount':
      return check(await store.checkpointCount(tree)).count
    case 'checkpointAtDepth':
      return check(await store.checkpointAtDepth(tree, request.depth)).entry
    case 'getCheckpoint':
      return check(await store.getCheckpoint(tree, request.id)).checkpoint
    case 'removeCheckpoint':
      return check(await store.removeCheckpoint(tree, request.id)).success
    case 'truncateCheckpoints':
      return check(await store.truncateCheckpoints(tree, request.id)).success
    case 'getCheckpoints':
      return check(await store.getCheckpoints(tree, request.limit)).checkpoints
    case 'addRetainedCheckpoint':
      return check(await store.addRetainedCheckpoint(tree, request.id)).success
    case 'removeRetainedCheckpoint':
      return check(await store.removeRetainedCheckpoint(tree, request.id))
        .success
    case 'retainedCheckpoints':
      return check(await store.retainedCheckpoints(tree)).ids
  }
  throw new Error(`unknown storage op ${request.op}`)
}

const errorMessage = (e: unknown) =>
  e instanceof Error ? e.message : String(e)

// ZCashCore implementation: every reply is `{<value>, error}`.
class ZCashCoreImpl {
  constructor(private readonly worker: CoreWorker) {}

  private async reply<K extends string>(
    key: K,
    method: string,
    args: unknown[],
    secret?: Secret,
  ) {
    try {
      const value = await this.worker.call(method, args, secret)
      return { [key]: value, error: null } as Record<K | 'error', any>
    } catch (e) {
      return { [key]: null, error: errorMessage(e) } as Record<K | 'error', any>
    }
  }

  async warmup() {
    await this.worker.call('warmup', [])
    return {}
  }

  calculateFee(shape: unknown) {
    return this.reply('fee', 'calculateFee', [shape])
  }

  propose(request: unknown) {
    return this.reply('proposal', 'propose', [request])
  }

  createProvenTransaction(request: unknown) {
    return this.reply('transaction', 'createProvenTransaction', [request])
  }

  finalize(
    provenTx: number[],
    transparentSignatures: number[][],
    orchardSk: MojoSecret | null,
  ) {
    const secret = orchardSk ? new Secret(orchardSk, 32) : undefined
    return this.reply(
      'transaction',
      'finalize',
      [provenTx, transparentSignatures, !!secret],
      secret,
    )
  }

  deriveOrchardAccounts(
    seed: MojoSecret,
    seedSize: number,
    testnet: boolean,
    accounts: number[],
  ) {
    return this.reply(
      'keys',
      'deriveOrchardAccounts',
      [testnet, accounts],
      new Secret(seed, seedSize),
    )
  }

  decodeActions(request: unknown) {
    return this.reply('result', 'decodeActions', [request])
  }

  async treeInsert(tree: unknown, request: unknown) {
    try {
      await this.worker.call('treeInsert', [tree, request])
      return { error: null }
    } catch (e) {
      return { error: errorMessage(e) }
    }
  }

  treeWitness(tree: unknown, position: number, checkpoint: number) {
    return this.reply('authPath', 'treeWitness', [tree, position, checkpoint])
  }

  // Snapshot mode (see ZCashCore.TreeInsertWithSnapshot). The core replies
  // {value, writes, incompleteSnapshot}.
  private async snapshotCall(method: string, args: unknown[]) {
    try {
      const reply: any = await this.worker.call(method, args)
      return { reply, error: null }
    } catch (e) {
      return { reply: null, error: errorMessage(e) }
    }
  }

  async treeInsertWithSnapshot(snapshot: unknown, request: unknown) {
    const { reply, error } = await this.snapshotCall('treeInsertWithSnapshot', [
      snapshot,
      request,
    ])
    return {
      writes: reply?.writes ?? null,
      incompleteSnapshot: !!reply?.incompleteSnapshot,
      error,
    }
  }

  async treeWitnessWithSnapshot(
    snapshot: unknown,
    position: number,
    checkpoint: number,
  ) {
    const { reply, error } = await this.snapshotCall(
      'treeWitnessWithSnapshot',
      [snapshot, position, checkpoint],
    )
    return {
      authPath: reply?.value ?? null,
      incompleteSnapshot: !!reply?.incompleteSnapshot,
      error,
    }
  }

  async treeTruncateWithSnapshot(snapshot: unknown, checkpoint: number) {
    const { reply, error } = await this.snapshotCall(
      'treeTruncateWithSnapshot',
      [snapshot, checkpoint],
    )
    return {
      existed: !!reply?.value,
      writes: reply?.writes ?? null,
      incompleteSnapshot: !!reply?.incompleteSnapshot,
      error,
    }
  }

  async treeTruncate(tree: unknown, checkpoint: number) {
    try {
      const existed = await this.worker.call('treeTruncate', [tree, checkpoint])
      return { existed: !!existed, error: null }
    } catch (e) {
      return { existed: false, error: errorMessage(e) }
    }
  }
}

async function main() {
  const shardStore = new ZCashShardStoreRemote()
  const shardStoreReceiver = shardStore.$.bindNewPipeAndPassReceiver()
  const worker = new CoreWorker(shardStore)
  await worker.whenReady()

  // For browser tests checking that secrets do not linger in the core.
  ;(globalThis as any).zcashCoreMemoryContainsForTesting = (
    pattern: number[],
  ) => worker.call('memoryContainsForTesting', [pattern])

  const receiver = new ZCashCoreReceiver(new ZCashCoreImpl(worker) as any)
  ZCashCoreHost.getRemote().bindCore(
    receiver.$.bindNewPipeAndPassRemote(),
    shardStoreReceiver,
  )
}

main().catch((e) => console.error('zcash-core:', errorMessage(e)))
