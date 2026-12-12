/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as mojom from './mojom'
import { convertMojoTime, mapNotification } from './mojom_helpers'

describe('convertMojoTime', () => {
  it('returns zero for the Unix epoch', () => {
    expect(
      convertMojoTime({
        internalValue: 11644473600000000n,
      }),
    ).toBe(0)
  })

  it('returns milliseconds since the Unix epoch for a modern timestamp', () => {
    expect(
      convertMojoTime({
        internalValue: 13431096000000000n,
      }),
    ).toBe(Date.UTC(2026, 7, 13, 12))
  })

  it('returns zero for undefined time', () => {
    expect(convertMojoTime(undefined)).toBe(0)
  })

  it('returns zero for null time', () => {
    expect(convertMojoTime(null)).toBe(0)
  })

  it('returns the Windows epoch for a zero-valued Mojo time', () => {
    expect(
      convertMojoTime({
        internalValue: 0n,
      }),
    ).toBe(Date.UTC(1601, 0, 1))
  })

  it('preserves millisecond precision', () => {
    expect(
      convertMojoTime({
        internalValue: 13431096000123000n,
      }),
    ).toBe(Date.UTC(2026, 7, 13, 12, 0, 0, 123))
  })

  it('returns negative milliseconds for a date before the Unix epoch', () => {
    expect(
      convertMojoTime({
        internalValue: 11644473599000000n,
      }),
    ).toBe(-1000)
  })
})

describe('mapNotification', () => {
  it('converts the timestamp of a completed monthly tip notification', () => {
    const notification: mojom.RewardsNotification = {
      id: 'test-notification',
      type: mojom.RewardsNotificationType.kTipsProcessed,
      timestamp: {
        internalValue: 13431096000000000n,
      },
      args: [],
    }

    expect(mapNotification(notification)).toEqual({
      id: 'test-notification',
      type: 'monthly-tip-completed',
      timeStamp: Date.UTC(2026, 7, 13, 12),
    })
  })
})
