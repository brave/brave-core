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
    associatedContent: [],
  },
]

async function renderFullPage(): Promise<ReturnType<typeof render>> {
  let result: ReturnType<typeof render>
  await act(async () => {
    result = render(
      <MockContext
        initialState={{
          isStandalone: true,
          conversationState: { conversationUuid: 'conversation-1' },
        }}
        aiChatOverrides={{ conversations }}
      >
        <FullScreen />
      </MockContext>,
    )
  })
  return result!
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
})
