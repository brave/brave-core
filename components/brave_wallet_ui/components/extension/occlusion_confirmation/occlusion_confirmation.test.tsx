// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { act, fireEvent, render, screen } from '@testing-library/react'
import { Provider } from 'react-redux'

// Types
import { PanelState } from '../../../constants/types'

// Utils
import {
  createMockStore,
  WalletTestThemeProvider,
} from '../../../utils/test-utils'
import { OCCLUSION_GRACE_PERIOD_MS } from '../../../common/constants/magics'

// Actions
import { PanelActions } from '../../../panel/actions'

// Components
import { OcclusionGate } from './occlusion_confirmation'

const requestText = 'The request the user has to answer'
const memoLabel = 'Memo'

// Keeps what the user typed in its own state, like the send screen does.
const MemoInput = () => {
  const [memo, setMemo] = React.useState('')
  return (
    <input
      aria-label={memoLabel}
      value={memo}
      onChange={(event) => setMemo(event.target.value)}
    />
  )
}

function renderGate(
  panelState: Partial<PanelState>,
  children: React.ReactNode = <button>{requestText}</button>,
) {
  const store = createMockStore({ panelStateOverride: panelState })

  render(
    <Provider store={store}>
      <WalletTestThemeProvider>
        <OcclusionGate>{children}</OcclusionGate>
      </WalletTestThemeProvider>
    </Provider>,
  )
  return store
}

// The button is a leo-button, which handles clicks on the <button> in its
// shadow root. A click dispatched on the leo-button itself never reaches it.
const clickShowWallet = () => {
  const button = screen
    .getByText(S.BRAVE_WALLET_PANEL_COVERED_SHOW_WALLET_BUTTON)
    .shadowRoot?.querySelector('button')
  expect(button).toBeTruthy()

  act(() => {
    button?.click()
  })
}

// Whether the page has told the button it is disabled. A leo-button keeps that
// as a property.
const isShowWalletDisabled = () =>
  (
    screen.getByText(
      S.BRAVE_WALLET_PANEL_COVERED_SHOW_WALLET_BUTTON,
    ) as HTMLElement & { isDisabled?: boolean }
  ).isDisabled === true

const isRequestOutOfReach = () =>
  screen.getByText(requestText).closest('[inert]') !== null

describe('OcclusionGate', () => {
  afterEach(() => {
    jest.useRealTimers()
  })

  it('shows the screen when the panel was not covered', () => {
    renderGate({ occluded: false, occlusionDetected: false })

    expect(screen.getByText(requestText)).toBeInTheDocument()
    expect(isRequestOutOfReach()).toBe(false)
    expect(
      screen.queryByText(S.BRAVE_WALLET_PANEL_COVERED_TITLE),
    ).not.toBeInTheDocument()
  })

  it('asks the user to show the wallet once the panel was covered', () => {
    renderGate({ occluded: true, occlusionDetected: true })

    expect(screen.getByText(S.BRAVE_WALLET_WARNING)).toBeInTheDocument()
    expect(
      screen.getByText(S.BRAVE_WALLET_PANEL_COVERED_TITLE),
    ).toBeInTheDocument()
    expect(
      screen.getByText(S.BRAVE_WALLET_PANEL_COVERED_DESCRIPTION),
    ).toBeInTheDocument()
    expect(
      screen.getByText(S.BRAVE_WALLET_PANEL_COVERED_WHY_BUTTON),
    ).toBeInTheDocument()
    expect(
      screen.getByText(S.BRAVE_WALLET_PANEL_COVERED_WHY_EXPLANATION),
    ).toBeInTheDocument()
    expect(
      screen.getByText(S.BRAVE_WALLET_PANEL_COVERED_SHOW_WALLET_BUTTON),
    ).toBeInTheDocument()
  })

  it('keeps the covered screen behind, out of reach', () => {
    renderGate({ occluded: true, occlusionDetected: true })

    // Still rendered, so it can be blurred behind the message, but inert so
    // neither the mouse nor the keyboard can reach it.
    expect(isRequestOutOfReach()).toBe(true)
    expect(
      screen.getByText(requestText).closest('[aria-hidden="true"]'),
    ).not.toBeNull()
  })

  it('keeps what the user entered when the panel gets covered', () => {
    const store = renderGate(
      { occluded: false, occlusionDetected: false },
      <MemoInput />,
    )
    const input = screen.getByLabelText(memoLabel)
    fireEvent.change(input, { target: { value: 'rent' } })

    act(() => {
      store.dispatch(PanelActions.occlusionChanged(true))
    })

    // The same element, not a new one that only looks the same.
    expect(screen.getByLabelText(memoLabel)).toBe(input)
    expect(input).toHaveValue('rent')
    expect(input.closest('[inert]')).not.toBeNull()
  })

  it('keeps what the user entered when the user continues', () => {
    renderGate(
      {
        occluded: false,
        occlusionDetected: true,
        occlusionUncoveredAt:
          performance.now() - OCCLUSION_GRACE_PERIOD_MS * 10,
      },
      <MemoInput />,
    )
    const input = screen.getByLabelText(memoLabel)
    fireEvent.change(input, { target: { value: 'rent' } })

    clickShowWallet()

    expect(screen.getByLabelText(memoLabel)).toBe(input)
    expect(input).toHaveValue('rent')
    expect(input.closest('[inert]')).toBeNull()
  })

  it('does not show the screen until the browser has answered', () => {
    renderGate({})

    expect(screen.queryByText(requestText)).not.toBeInTheDocument()
    expect(
      screen.queryByText(S.BRAVE_WALLET_PANEL_COVERED_TITLE),
    ).not.toBeInTheDocument()
  })

  it('shows the screen when the user continues after a while', () => {
    const store = renderGate({
      occluded: false,
      occlusionDetected: true,
      occlusionUncoveredAt: performance.now() - OCCLUSION_GRACE_PERIOD_MS * 10,
    })

    clickShowWallet()

    expect(store.getState().panel.occlusionDetected).toBe(false)
    expect(screen.getByText(requestText)).toBeInTheDocument()
    expect(isRequestOutOfReach()).toBe(false)
    expect(
      screen.queryByText(S.BRAVE_WALLET_PANEL_COVERED_TITLE),
    ).not.toBeInTheDocument()
  })

  it('ignores the user continuing while the panel is covered', () => {
    const store = renderGate({ occluded: true, occlusionDetected: true })

    clickShowWallet()

    expect(store.getState().panel.occlusionDetected).toBe(true)
    expect(isRequestOutOfReach()).toBe(true)
  })

  it('ignores the user continuing right after the panel is uncovered', () => {
    jest.useFakeTimers()
    const store = renderGate({
      occluded: false,
      occlusionDetected: true,
      occlusionUncoveredAt: performance.now(),
    })

    clickShowWallet()
    expect(store.getState().panel.occlusionDetected).toBe(true)

    act(() => {
      jest.advanceTimersByTime(OCCLUSION_GRACE_PERIOD_MS - 1)
    })
    clickShowWallet()
    expect(store.getState().panel.occlusionDetected).toBe(true)
    expect(isRequestOutOfReach()).toBe(true)
  })

  it('does not let the user continue when covered again while the grace period runs', () => {
    jest.useFakeTimers()
    const store = renderGate({
      occluded: false,
      occlusionDetected: true,
      occlusionUncoveredAt: performance.now(),
    })
    expect(isShowWalletDisabled()).toBe(true)

    // Covered again halfway through, while the timer for the first uncovering
    // is running.
    act(() => {
      jest.advanceTimersByTime(OCCLUSION_GRACE_PERIOD_MS / 2)
    })
    act(() => {
      store.dispatch(PanelActions.occlusionChanged(true))
    })
    expect(isShowWalletDisabled()).toBe(true)

    // The first grace period would have ended by now. That must not matter
    // while the panel is covered.
    act(() => {
      jest.advanceTimersByTime(OCCLUSION_GRACE_PERIOD_MS)
    })
    expect(isShowWalletDisabled()).toBe(true)
    clickShowWallet()
    expect(store.getState().panel.occlusionDetected).toBe(true)

    // Uncovered again: a full grace period starts over from here.
    act(() => {
      store.dispatch(PanelActions.occlusionChanged(false))
    })
    expect(isShowWalletDisabled()).toBe(true)

    act(() => {
      jest.advanceTimersByTime(OCCLUSION_GRACE_PERIOD_MS - 1)
    })
    expect(isShowWalletDisabled()).toBe(true)
    clickShowWallet()
    expect(store.getState().panel.occlusionDetected).toBe(true)

    act(() => {
      jest.advanceTimersByTime(1)
    })
    expect(isShowWalletDisabled()).toBe(false)
    // Leo updates the button in a microtask, which fake timers hold back.
    jest.runAllTicks()
    clickShowWallet()
    expect(store.getState().panel.occlusionDetected).toBe(false)
    expect(isRequestOutOfReach()).toBe(false)
  })

  it('lets the user continue once the grace period has passed', () => {
    jest.useFakeTimers()
    const store = renderGate({
      occluded: false,
      occlusionDetected: true,
      occlusionUncoveredAt: performance.now(),
    })

    act(() => {
      jest.advanceTimersByTime(OCCLUSION_GRACE_PERIOD_MS)
    })
    // Leo updates the button in a microtask, which fake timers hold back.
    jest.runAllTicks()
    clickShowWallet()

    expect(store.getState().panel.occlusionDetected).toBe(false)
    expect(isRequestOutOfReach()).toBe(false)
  })
})
