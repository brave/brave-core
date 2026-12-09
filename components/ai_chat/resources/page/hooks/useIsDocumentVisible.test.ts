// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { act, renderHook } from '@testing-library/react'
import useIsDocumentVisible from './useIsDocumentVisible'

let visibilityState: DocumentVisibilityState = 'visible'

function setVisibility(state: DocumentVisibilityState) {
  visibilityState = state
  act(() => {
    document.dispatchEvent(new Event('visibilitychange'))
  })
}

beforeAll(() => {
  Object.defineProperty(document, 'visibilityState', {
    configurable: true,
    get: () => visibilityState,
  })
})

afterAll(() => {
  delete (document as { visibilityState?: unknown }).visibilityState
})

beforeEach(() => {
  visibilityState = 'visible'
})

describe('useIsDocumentVisible', () => {
  it('starts visible when the page is visible', () => {
    const { result } = renderHook(() => useIsDocumentVisible())
    expect(result.current).toBe(true)
  })

  it('starts hidden when the page is hidden', () => {
    visibilityState = 'hidden'
    const { result } = renderHook(() => useIsDocumentVisible())
    expect(result.current).toBe(false)
  })

  it('follows every page visibility change', () => {
    const { result } = renderHook(() => useIsDocumentVisible())
    setVisibility('hidden')
    expect(result.current).toBe(false)
    setVisibility('visible')
    expect(result.current).toBe(true)
  })

  it('stops listening once unmounted', () => {
    const removeEventListener = jest.spyOn(document, 'removeEventListener')
    const { unmount } = renderHook(() => useIsDocumentVisible())
    unmount()
    expect(removeEventListener).toHaveBeenCalledWith(
      'visibilitychange',
      expect.any(Function),
    )
    removeEventListener.mockRestore()
  })
})
