/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as mojom from './mojom'
import { convertMojoTime, mapNotification } from './mojom_helpers'

const testDate = Date.UTC(
  /*year=*/ 2026,
  /*monthIndex=*/ 7,
  /*date=*/ 13,
  /*hours=*/ 12,
)

describe('convertMojoTime', () => {
  it('returns zero for Unix epoch', () => {
    expect(
      convertMojoTime({
        internalValue: 11644473600000000n,
      }),
    ).toBe(0)
  })

  it('converts Windows epoch microseconds to Unix epoch milliseconds', () => {
    expect(
      convertMojoTime({
        internalValue: 13431096000000000n,
      }),
    ).toBe(testDate)
  })

  it.each([undefined, null])('returns zero for %s time', (time) => {
    expect(convertMojoTime(time)).toBe(0)
  })

  it('returns zero for empty Mojo time', () => {
    expect(
      convertMojoTime({
        internalValue: 0n,
      }),
    ).toBe(0)
  })

  it('truncates sub-millisecond precision', () => {
    expect(
      convertMojoTime({
        internalValue: 13431096000123456n,
      }),
    ).toBe(
      Date.UTC(
        /*year=*/ 2026,
        /*monthIndex=*/ 7,
        /*date=*/ 13,
        /*hours=*/ 12,
        /*minutes=*/ 0,
        /*seconds=*/ 0,
        /*ms=*/ 123,
      ),
    )
  })

  it('returns negative milliseconds for dates before Unix epoch', () => {
    expect(
      convertMojoTime({
        internalValue: 11644473599000000n,
      }),
    ).toBe(-1000)
  })

  it('returns zero for maximum base::Time', () => {
    expect(
      convertMojoTime({
        internalValue: 9223372036854775807n,
      }),
    ).toBe(0)
  })
})

describe('mapNotification', () => {
  it('converts timestamp of completed monthly tip notification', () => {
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
      timeStamp: testDate,
    })
  })
})
