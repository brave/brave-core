// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { act, renderHook } from '@testing-library/react'

import {
  CONFIRMATION_DISABLED_DELAY_MS,
  useDisabledDelay,
} from './use_disabled_delay'

describe('useDisabledDelay', () => {
  beforeEach(() => {
    jest.useFakeTimers()
  })

  afterEach(() => {
    jest.useRealTimers()
  })

  it('ignores clicks until the delay elapses', () => {
    const { result } = renderHook(() => useDisabledDelay('tx-1'))

    expect(result.current).toBe(true)

    act(() => {
      jest.advanceTimersByTime(CONFIRMATION_DISABLED_DELAY_MS - 1)
    })
    expect(result.current).toBe(true)

    act(() => {
      jest.advanceTimersByTime(1)
    })
    expect(result.current).toBe(false)
  })

  it('starts the delay again when a new request is shown', () => {
    const { result, rerender } = renderHook(
      ({ id }: { id: string }) => useDisabledDelay(id),
      { initialProps: { id: 'tx-1' } },
    )

    act(() => {
      jest.advanceTimersByTime(CONFIRMATION_DISABLED_DELAY_MS)
    })
    expect(result.current).toBe(false)

    rerender({ id: 'tx-2' })
    expect(result.current).toBe(true)

    act(() => {
      jest.advanceTimersByTime(CONFIRMATION_DISABLED_DELAY_MS - 1)
    })
    expect(result.current).toBe(true)

    act(() => {
      jest.advanceTimersByTime(1)
    })
    expect(result.current).toBe(false)
  })
})
