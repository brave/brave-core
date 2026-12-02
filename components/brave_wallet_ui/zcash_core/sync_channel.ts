// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Synchronous request channel from the Worker (where the wasm core runs and
// may not yield) to the page's main thread (where mojo lives). The Worker
// writes a request, blocks on Atomics.wait, the main thread serves it
// asynchronously and wakes the Worker. One request is in flight at a time.
//
// Layout of the SharedArrayBuffer: Int32 header [state, length], then data.

export const enum ChannelState {
  kIdle = 0,
  kRequest = 1,
  kResponseJson = 2,
  kResponseBytes = 3,
  kResponseError = 4,
}

const kHeaderBytes = 8
// Large enough for the biggest shard tree record (a full shard) as JSON.
export const kChannelBytes = 32 * 1024 * 1024

export type ChannelRequest =
  | { kind: 'shard'; tree: unknown; request: unknown }
  // Secrets are pulled when a call needs them, as raw bytes.
  | { kind: 'secret'; callId: number }

export function createChannelBuffer(): SharedArrayBuffer {
  return new SharedArrayBuffer(kHeaderBytes + kChannelBytes)
}

class ChannelView {
  protected readonly header: Int32Array
  protected readonly data: Uint8Array

  constructor(buffer: SharedArrayBuffer) {
    this.header = new Int32Array(buffer, 0, 2)
    this.data = new Uint8Array(buffer, kHeaderBytes)
  }

  protected writeJson(value: unknown): number {
    const encoded = new TextEncoder().encode(JSON.stringify(value))
    if (encoded.length > this.data.length) {
      throw new Error('channel overflow')
    }
    this.data.set(encoded)
    return encoded.length
  }

  protected readJson(length: number): unknown {
    // TextDecoder does not accept views of shared memory.
    return JSON.parse(new TextDecoder().decode(this.data.slice(0, length)))
  }
}

// Worker side.
export class ChannelClient extends ChannelView {
  constructor(
    buffer: SharedArrayBuffer,
    private readonly notifyHost: () => void,
  ) {
    super(buffer)
  }

  private call(request: ChannelRequest): ChannelState {
    if (Atomics.load(this.header, 0) !== ChannelState.kIdle) {
      throw new Error('channel busy')
    }
    this.header[1] = this.writeJson(request)
    Atomics.store(this.header, 0, ChannelState.kRequest)
    this.notifyHost()
    Atomics.wait(this.header, 0, ChannelState.kRequest)
    return Atomics.load(this.header, 0)
  }

  private finish() {
    this.data.fill(0, 0, this.header[1])
    Atomics.store(this.header, 0, ChannelState.kIdle)
  }

  requestJson(request: ChannelRequest): unknown {
    const state = this.call(request)
    try {
      const value = this.readJson(this.header[1])
      if (state === ChannelState.kResponseError) {
        throw new Error(String(value))
      }
      if (state !== ChannelState.kResponseJson) {
        throw new Error('unexpected channel response')
      }
      return value
    } finally {
      this.finish()
    }
  }

  // Copies the secret straight into `target` and wipes the channel; the
  // bytes never exist in a JS heap object.
  requestSecretInto(callId: number, target: Uint8Array): number {
    const state = this.call({ kind: 'secret', callId })
    const length = this.header[1]
    try {
      if (state !== ChannelState.kResponseBytes || length > target.length) {
        throw new Error('secret unavailable')
      }
      target.set(this.data.subarray(0, length))
      return length
    } finally {
      this.finish()
    }
  }
}

// Main-thread side.
export class ChannelHost extends ChannelView {
  readRequest(): ChannelRequest {
    if (Atomics.load(this.header, 0) !== ChannelState.kRequest) {
      throw new Error('no pending request')
    }
    return this.readJson(this.header[1]) as ChannelRequest
  }

  private respond(state: ChannelState, length: number) {
    this.header[1] = length
    Atomics.store(this.header, 0, state)
    Atomics.notify(this.header, 0)
  }

  respondJson(value: unknown) {
    this.respond(ChannelState.kResponseJson, this.writeJson(value))
  }

  respondError(message: string) {
    this.respond(ChannelState.kResponseError, this.writeJson(message))
  }

  // Copies `secret` into the channel; the caller wipes its own copy.
  respondSecret(secret: Uint8Array) {
    if (secret.length > this.data.length) {
      this.respondError('secret too large')
      return
    }
    this.data.set(secret)
    this.respond(ChannelState.kResponseBytes, secret.length)
  }
}
