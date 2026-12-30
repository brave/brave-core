// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import net from 'node:net'

// An emulator that a service, such as tools/docker/android_emulator.py, runs
// for this test run. The service stops it when `release()` closes the
// connection, or when this process exits.
export interface ServiceEmulator {
  // For ADB_SERVER_SOCKET: the adb server that has the emulator.
  adbServerSocket: string
  release(): void
}

function readLine(socket: net.Socket): Promise<string> {
  return new Promise((resolve, reject) => {
    let received = ''
    const onData = (data: Buffer) => {
      received += data.toString('utf8')
      const end = received.indexOf('\n')
      if (end >= 0) {
        cleanup()
        resolve(received.slice(0, end))
      }
    }
    const onEnd = () => {
      cleanup()
      reject(new Error('the service closed the connection without replying'))
    }
    const onError = (error: Error) => {
      cleanup()
      reject(error)
    }
    const cleanup = () => {
      socket.off('data', onData)
      socket.off('end', onEnd)
      socket.off('error', onError)
    }
    socket.on('data', onData)
    socket.on('end', onEnd)
    socket.on('error', onError)
  })
}

// Asks the service at `address` (host:port) for an emulator with the AVD
// config `avdConfig`, from tools/android/avd/proto, and waits until it's up.
export async function startServiceEmulator(
  address: string,
  avdConfig: string,
): Promise<ServiceEmulator> {
  const separator = address.lastIndexOf(':')
  const host = address.slice(0, separator)
  const port = Number(address.slice(separator + 1))
  if (separator <= 0 || !Number.isInteger(port)) {
    throw new Error(
      `android_emulator_service must be host:port, not ${address}`,
    )
  }
  const socket = net.createConnection({ host, port })
  try {
    await new Promise<void>((resolve, reject) => {
      socket.once('connect', resolve)
      socket.once('error', reject)
    })
    socket.write(JSON.stringify({ config: avdConfig }) + '\n')
    const reply = JSON.parse(await readLine(socket))
    if (reply.error) {
      throw new Error(reply.error)
    }
    // The connection stays open for the test run; losing it later only means
    // the emulator is gone, which the tests report themselves.
    socket.on('error', () => {})
    return {
      adbServerSocket: `tcp:${host}:${reply.adb_port}`,
      release: () => socket.destroy(),
    }
  } catch (error) {
    socket.destroy()
    throw new Error(
      `The Android emulator service at ${address} couldn't start `
        + `${avdConfig}: ${(error as Error).message}`,
    )
  }
}
