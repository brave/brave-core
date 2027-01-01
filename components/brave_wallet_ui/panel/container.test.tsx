// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { render, screen } from '@testing-library/react'
import { Provider } from 'react-redux'
import { MemoryRouter } from 'react-router-dom'

// Types
import { PanelState, UIState, WalletState } from '../constants/types'

// Utils
import { createMockStore, WalletTestThemeProvider } from '../utils/test-utils'

// Components
import Container from './container'

// This is about what wraps the screens, not the screens, and this one is large.
jest.mock('../page/container', () => ({
  __esModule: true,
  default: () => <div>page container</div>,
}))

function renderContainer(
  panelState: Partial<PanelState>,
  // Stops at the loading screen, so that only what wraps it matters.
  walletState: Partial<WalletState> = { hasInitialized: false },
  uiState: Partial<UIState> = {},
) {
  const store = createMockStore({
    panelStateOverride: panelState,
    walletStateOverride: walletState,
    uiStateOverride: uiState,
  })
  const { container } = render(
    <Provider store={store}>
      <MemoryRouter>
        <WalletTestThemeProvider>
          <Container />
        </WalletTestThemeProvider>
      </MemoryRouter>
    </Provider>,
  )
  return container
}

describe('Container', () => {
  it('shows its screen as it is when the panel was not covered', () => {
    const container = renderContainer({
      occluded: false,
      occlusionDetected: false,
    })

    expect(container.querySelector('leo-progressring')).not.toBeNull()
    expect(container.querySelector('[inert]')).toBeNull()
    expect(
      screen.queryByText(S.BRAVE_WALLET_PANEL_COVERED_TITLE),
    ).not.toBeInTheDocument()
  })

  it('puts its screen behind the covered screen when it was covered', () => {
    const container = renderContainer({
      occluded: true,
      occlusionDetected: true,
    })

    expect(
      screen.getByText(S.BRAVE_WALLET_PANEL_COVERED_TITLE),
    ).toBeInTheDocument()
    // It is still there, but out of reach.
    expect(container.querySelector('[inert] leo-progressring')).not.toBeNull()
  })

  it('covers a screen that asks for nothing too', async () => {
    // Not just the screens that approve something: this is the wallet itself.
    // In the side panel it is the only screen, and the container does not wait
    // for pending requests there, which the mock API would leave pending.
    renderContainer(
      { occluded: true, occlusionDetected: true },
      { hasInitialized: true, isWalletCreated: true, isWalletLocked: false },
      { isSidePanel: true },
    )

    const page = await screen.findByText('page container')

    expect(page.closest('[inert]')).not.toBeNull()
    expect(
      screen.getByText(S.BRAVE_WALLET_PANEL_COVERED_TITLE),
    ).toBeInTheDocument()
  })

  it('shows nothing of its screen until the browser has answered', () => {
    const container = renderContainer({})

    expect(container.querySelector('[inert]')).toBeNull()
    expect(
      screen.queryByText(S.BRAVE_WALLET_PANEL_COVERED_TITLE),
    ).not.toBeInTheDocument()
  })
})
