// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import type { BraveWallet } from '../constants/types'
import { createMockStore } from '../utils/test-utils'
import { makePanelHandlerObserver } from './wallet_api_proxy_observers'

jest.mock('../constants/types', () => {
  const actual = jest.requireActual('../constants/types')
  class FakePanelHandlerObserverReceiver {
    constructor(public impl: unknown) {}
  }
  return {
    ...actual,
    BraveWallet: {
      ...actual.BraveWallet,
      PanelHandlerObserverReceiver: FakePanelHandlerObserverReceiver,
    },
  }
})

function makeObserver(store: ReturnType<typeof createMockStore>) {
  const receiver = makePanelHandlerObserver(store) as unknown as {
    impl: BraveWallet.PanelHandlerObserverInterface
  }
  return receiver.impl
}

describe('makePanelHandlerObserver', () => {
  let nowMs = 0

  beforeEach(() => {
    nowMs = 0
    jest.spyOn(performance, 'now').mockImplementation(() => nowMs)
  })

  afterEach(() => {
    jest.restoreAllMocks()
  })

  it('remembers that the panel was covered', () => {
    const store = createMockStore({})
    const observer = makeObserver(store)

    observer.onOccludedChanged(true)

    expect(store.getState().panel).toMatchObject({
      occluded: true,
      occlusionDetected: true,
    })
  })

  it('remembers when the panel was uncovered', () => {
    const store = createMockStore({})
    const observer = makeObserver(store)

    nowMs = 100
    observer.onOccludedChanged(true)
    nowMs = 1234
    observer.onOccludedChanged(false)

    expect(store.getState().panel).toMatchObject({
      occluded: false,
      occlusionDetected: true,
      occlusionUncoveredAt: 1234,
    })
  })

  it('does not forget that the panel was covered once it is uncovered', () => {
    const store = createMockStore({})
    const observer = makeObserver(store)

    observer.onOccludedChanged(true)
    observer.onOccludedChanged(false)

    expect(store.getState().panel.occlusionDetected).toBe(true)
  })

  it('covers the panel again when it is covered again', () => {
    const store = createMockStore({
      panelStateOverride: {
        occluded: false,
        occlusionDetected: false,
      },
    })
    const observer = makeObserver(store)

    observer.onOccludedChanged(true)

    expect(store.getState().panel).toMatchObject({
      occluded: true,
      occlusionDetected: true,
    })
    expect(store.getState().panel.occlusionUncoveredAt).toBeUndefined()
  })
})
