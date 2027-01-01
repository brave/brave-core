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
import * as Mojom from '../../../common/mojom'
import FullScreen from './index'

const conversations: Mojom.Conversation[] = [
  {
    uuid: 'conversation-1',
    title: 'First conversation',
    updatedTime: { internalValue: BigInt(0) },
    hasContent: true,
    modelKey: undefined,
    totalTokens: BigInt(0),
    trimmedTokens: BigInt(0),
    temporary: false,
    pinnedTime: undefined,
    associatedContent: [],
  },
]

async function renderFullPage(
  aiChatOverrides?: Partial<
    React.ComponentProps<typeof MockContext>['aiChatOverrides']
  >,
): Promise<ReturnType<typeof render>> {
  let result: ReturnType<typeof render>
  await act(async () => {
    result = render(
      <MockContext
        initialState={{
          isStandalone: true,
          conversationState: { conversationUuid: 'conversation-1' },
        }}
        aiChatOverrides={{ conversations, ...aiChatOverrides }}
      >
        <FullScreen />
      </MockContext>,
    )
  })
  return result!
}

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

function collapseSidebar(container: HTMLElement) {
  fireEvent.click(
    container.querySelector('[data-testid="toggle-sidebar-button"]')!,
  )
}

describe('FullScreen', () => {
  beforeEach(() => {
    clearAllDataForTesting()
    jest.clearAllMocks()
  })

  afterEach(() => {
    jest.restoreAllMocks()
  })

  it('only shows the collapsed rail when the sidebar is collapsed', async () => {
    const { container } = await renderFullPage()

    expect(
      container.querySelector('[data-testid="collapsed-sidebar"]'),
    ).not.toBeInTheDocument()

    await act(async () => collapseSidebar(container))

    const rail = container.querySelector('[data-testid="collapsed-sidebar"]')
    expect(rail).toBeInTheDocument()
    expect(
      rail?.querySelector('[data-testid="collapsed-sidebar-search-button"]'),
    ).toBeInTheDocument()
  })

  it('hides the rail search button when there is no conversation history', async () => {
    const { container } = await renderFullPage({
      conversations: [
        {
          ...conversations[0],
          uuid: 'empty-conversation',
          hasContent: false,
        },
        {
          ...conversations[0],
          uuid: 'temporary-conversation',
          temporary: true,
        },
      ],
    })

    await act(async () => collapseSidebar(container))

    expect(
      container.querySelector('[data-testid="collapsed-sidebar"]'),
    ).toBeInTheDocument()
    expect(
      container.querySelector(
        '[data-testid="collapsed-sidebar-search-button"]',
      ),
    ).not.toBeInTheDocument()
  })

  it('opens the sidebar and focuses the filter from the rail search button', async () => {
    const { container } = await renderFullPage()
    await act(async () => collapseSidebar(container))

    const filterInput = container.querySelector(
      'aside leo-input',
    ) as HTMLElement
    expect(filterInput).toBeInTheDocument()
    const focusSpy = jest.spyOn(filterInput, 'focus')

    await act(async () => {
      fireEvent.click(
        container.querySelector(
          '[data-testid="collapsed-sidebar-search-button"]',
        )!,
      )
    })

    expect(
      container.querySelector('[data-testid="collapsed-sidebar"]'),
    ).not.toBeInTheDocument()
    await waitFor(() => expect(focusSpy).toHaveBeenCalled())
  })

  it('closes the overlay sidebar on Escape when the viewport is small', async () => {
    mockIsSmall(true)
    const { container } = await renderFullPage()

    // On small viewports the sidebar starts closed; open it via the header toggle.
    expect(
      container.querySelector('[data-testid="collapsed-sidebar"]'),
    ).toBeInTheDocument()
    await act(async () => collapseSidebar(container))
    expect(
      container.querySelector('[data-testid="collapsed-sidebar"]'),
    ).not.toBeInTheDocument()

    await act(async () => {
      fireEvent.keyDown(document, { key: 'Escape' })
    })

    expect(
      container.querySelector('[data-testid="collapsed-sidebar"]'),
    ).toBeInTheDocument()
  })

  it('does not close the docked sidebar on Escape when the viewport is wide', async () => {
    mockIsSmall(false)
    const { container } = await renderFullPage()

    expect(
      container.querySelector('[data-testid="collapsed-sidebar"]'),
    ).not.toBeInTheDocument()

    await act(async () => {
      fireEvent.keyDown(document, { key: 'Escape' })
    })

    expect(
      container.querySelector('[data-testid="collapsed-sidebar"]'),
    ).not.toBeInTheDocument()
  })

  it.each([
    ['renaming', { editingConversationId: 'conversation-1' }],
    ['deleting', { deletingConversationId: 'conversation-1' }],
  ])(
    'does not close the overlay sidebar on Escape while %s a conversation',
    async (_, override) => {
      mockIsSmall(true)
      const toggleSidebar = jest.fn()

      await renderFullPage({
        showSidebar: true,
        toggleSidebar,
        ...override,
      })
      // Ignore the initial isSmall effect that attempts to collapse on mount.
      toggleSidebar.mockClear()

      await act(async () => {
        fireEvent.keyDown(document, { key: 'Escape' })
      })
      expect(toggleSidebar).not.toHaveBeenCalled()
    },
  )
})
