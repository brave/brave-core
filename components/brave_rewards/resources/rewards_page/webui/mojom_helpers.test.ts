/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { convertMojoTime } from './mojom_helpers'

describe('convertMojoTime', () => {
  it('converts the Unix epoch correctly', () => {
    expect(convertMojoTime({
      internalValue: 11644473600000000n,
    })).toBe(0)
  })

  it('converts a modern timestamp correctly', () => {
    const expected = Date.UTC(2026, 7, 13, 12)
    const internalValue =
      BigInt(expected) * 1000n + 11644473600000000n

    expect(convertMojoTime({ internalValue })).toBe(expected)
  })

  it('returns zero for missing time values', () => {
    expect(convertMojoTime(undefined)).toBe(0)
    expect(convertMojoTime(null)).toBe(0)
  })
})
