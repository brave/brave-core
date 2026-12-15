// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '$test-utils/disable_custom_elements'

import * as React from 'react'
import { render, act, fireEvent, waitFor } from '@testing-library/react'
import '@testing-library/jest-dom'
import { MockContext } from '../../state/mock_context'
import { clearAllDataForTesting } from '$web-common/api'
import { ConversationHeader, NavigationHeader } from './index'

const sidebarState = {
  isStandalone: false,
  conversationState: { conversationUuid: 'test-conversation' },
}

async function renderHeader(
  children: React.ReactNode,
): Promise<ReturnType<typeof render>> {
  let result: ReturnType<typeof render>
  await act(async () => {
    result = render(children)
  })
  return result!
}

function TestConversationHeader() {
  return (
    <ConversationHeader
      startSharingConversation={() => {}}
      manageSharedConversations={() => {}}
    />
  )
}

describe('ConversationHeader', () => {
  beforeEach(() => {
    clearAllDataForTesting()
    jest.clearAllMocks()
  })

  it('shows close and open full page buttons during sidebar onboarding without a conversation', async () => {
    const { container } = await renderHeader(
      <MockContext
        initialState={{
          isStandalone: false,
          conversationState: { conversationUuid: '' },
          serviceState: { hasAcceptedAgreement: false },
        }}
      >
        <TestConversationHeader />
      </MockContext>,
    )

    await waitFor(() => {
      expect(
        container.querySelector('[data-testid="close-button"]'),
      ).toBeInTheDocument()
      expect(
        container.querySelector('[data-testid="open-full-page-button"]'),
      ).toBeInTheDocument()
    })
  })

  it('shows close and open full page buttons during sidebar onboarding', async () => {
    const { container } = await renderHeader(
      <MockContext
        initialState={{
          ...sidebarState,
          serviceState: { hasAcceptedAgreement: false },
        }}
      >
        <TestConversationHeader />
      </MockContext>,
    )

    await waitFor(() => {
      expect(
        container.querySelector('[data-testid="close-button"]'),
      ).toBeInTheDocument()
      expect(
        container.querySelector('[data-testid="open-full-page-button"]'),
      ).toBeInTheDocument()
    })
  })

  it('keeps close and open full page buttons after the agreement is accepted', async () => {
    const { container } = await renderHeader(
      <MockContext
        initialState={{
          ...sidebarState,
          serviceState: { hasAcceptedAgreement: true },
        }}
      >
        <TestConversationHeader />
      </MockContext>,
    )

    await waitFor(() => {
      expect(
        container.querySelector('[data-testid="close-button"]'),
      ).toBeInTheDocument()
      expect(
        container.querySelector('[data-testid="open-full-page-button"]'),
      ).toBeInTheDocument()
    })
  })

  it('hides close and open full page buttons in standalone mode', async () => {
    const { container } = await renderHeader(
      <MockContext
        initialState={{
          isStandalone: true,
          conversationState: { conversationUuid: 'test-conversation' },
          serviceState: { hasAcceptedAgreement: false },
        }}
      >
        <TestConversationHeader />
      </MockContext>,
    )

    expect(
      container.querySelector('[data-testid="open-full-page-button"]'),
    ).not.toBeInTheDocument()
    expect(
      container.querySelector('[data-testid="close-button"]'),
    ).not.toBeInTheDocument()
  })

  it('calls UI handlers when close and open full page are clicked', async () => {
    const closeUI = jest.fn()
    const openConversationFullPage = jest.fn()

    const { container } = await renderHeader(
      <MockContext
        uiHandler={{ closeUI, openConversationFullPage }}
        initialState={{
          ...sidebarState,
          serviceState: { hasAcceptedAgreement: false },
        }}
      >
        <TestConversationHeader />
      </MockContext>,
    )

    await waitFor(() => {
      expect(
        container.querySelector('[data-testid="open-full-page-button"]'),
      ).toBeInTheDocument()
    })

    fireEvent.click(
      container.querySelector('[data-testid="open-full-page-button"]')!,
    )
    fireEvent.click(container.querySelector('[data-testid="close-button"]')!)

    expect(openConversationFullPage).toHaveBeenCalledWith('test-conversation')
    expect(closeUI).toHaveBeenCalled()
  })

  it('does not show the sidebar toggle in the side panel', async () => {
    const { container } = await renderHeader(
      <MockContext initialState={sidebarState}>
        <TestConversationHeader />
      </MockContext>,
    )

    expect(
      container.querySelector('[data-testid="toggle-sidebar-button"]'),
    ).not.toBeInTheDocument()
  })

  it.each([
    [true, 'browser-sidebar', 'CHAT_UI_HIDE_SIDEBAR_BUTTON_LABEL'],
    [false, 'browser-sidebar-off', 'CHAT_UI_SHOW_SIDEBAR_BUTTON_LABEL'],
  ])(
    'shows the sidebar toggle in the full page when showSidebar is %s',
    async (showSidebar, iconName, label) => {
      const toggleSidebar = jest.fn()
      const { container } = await renderHeader(
        <MockContext
          initialState={{
            isStandalone: true,
            conversationState: { conversationUuid: 'test-conversation' },
          }}
          aiChatOverrides={{ showSidebar, toggleSidebar }}
        >
          <TestConversationHeader />
        </MockContext>,
      )

      const button = container.querySelector<HTMLElement>(
        '[data-testid="toggle-sidebar-button"]',
      )
      expect(button).toBeInTheDocument()
      expect(button?.title).toBe(label)
      expect(button?.querySelector<any>('leo-icon')?.name).toBe(iconName)

      fireEvent.click(button!)
      expect(toggleSidebar).toHaveBeenCalledTimes(1)
    },
  )
})

describe('NavigationHeader', () => {
  beforeEach(() => {
    clearAllDataForTesting()
    jest.clearAllMocks()
  })

  afterEach(() => {
    jest.restoreAllMocks()
  })

  function mockIsSmall(matches: boolean) {
    jest.spyOn(window, 'matchMedia').mockImplementation(
      (query) =>
        ({
          matches: query === '(max-width: 1024px)' ? matches : false,
          media: query,
          onchange: null,
          addListener: () => {},
          removeListener: () => {},
          addEventListener: () => {},
          removeEventListener: () => {},
          dispatchEvent: () => false,
        }) as MediaQueryList,
    )
  }

  it('does not show the close button when the viewport is wide', async () => {
    mockIsSmall(false)

    const { container } = await renderHeader(
      <MockContext
        initialState={{
          isStandalone: true,
          conversationState: { conversationUuid: 'test-conversation' },
        }}
      >
        <NavigationHeader />
      </MockContext>,
    )

    expect(
      container.querySelector('[data-testid="close-sidebar-button"]'),
    ).not.toBeInTheDocument()
  })

  it.each([false, true])(
    'shows the close button on small viewports when isMobile is %s',
    async (isMobile) => {
      mockIsSmall(true)
      const toggleSidebar = jest.fn()

      const { container } = await renderHeader(
        <MockContext
          initialState={{
            isStandalone: true,
            conversationState: { conversationUuid: 'test-conversation' },
          }}
          aiChatOverrides={{ isMobile, toggleSidebar }}
        >
          <NavigationHeader />
        </MockContext>,
      )

      const button = container.querySelector<HTMLElement>(
        '[data-testid="close-sidebar-button"]',
      )
      expect(button).toBeInTheDocument()
      expect(button?.title).toBe('CHAT_UI_HIDE_SIDEBAR_BUTTON_LABEL')
      expect(button?.querySelector<any>('leo-icon')?.name).toBe('close')

      fireEvent.click(button!)
      expect(toggleSidebar).toHaveBeenCalledTimes(1)
    },
  )
})
