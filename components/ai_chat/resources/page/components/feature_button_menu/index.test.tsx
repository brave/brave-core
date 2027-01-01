// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '$test-utils/disable_custom_elements'

import * as React from 'react'
import { act, render, screen } from '@testing-library/react'
import { clearAllDataForTesting } from '$web-common/api'
import * as Mojom from '../../../common/mojom'
import { MockContext } from '../../state/mock_context'
import FeatureMenu from './index'

function makeConversation(pinned: boolean): Mojom.Conversation {
  return {
    uuid: 'c-1',
    title: 'Conversation',
    updatedTime: { internalValue: BigInt(0) },
    hasContent: true,
    modelKey: undefined,
    totalTokens: BigInt(0),
    trimmedTokens: BigInt(0),
    temporary: false,
    pinnedTime: pinned ? { internalValue: BigInt(1) } : undefined,
    associatedContent: [],
  }
}

async function renderMenu(
  conversation: Mojom.Conversation,
  setConversationPinned = jest.fn(),
  temporary = false,
  {
    isHistoryFeatureEnabled = true,
    isStoragePrefEnabled = true,
  }: { isHistoryFeatureEnabled?: boolean; isStoragePrefEnabled?: boolean } = {},
) {
  await act(async () => {
    render(
      <MockContext
        service={{
          getConversations: () =>
            Promise.resolve({ conversations: [conversation] }),
          setConversationPinned,
        }}
        initialState={{
          serviceState: { isStoragePrefEnabled },
          conversationState: { conversationUuid: conversation.uuid, temporary },
        }}
        aiChatOverrides={{ isHistoryFeatureEnabled }}
      >
        <FeatureMenu manageSharedConversations={() => {}} />
      </MockContext>,
    )
  })
}

describe('FeatureMenu', () => {
  beforeEach(() => {
    clearAllDataForTesting()
  })

  it.each([
    ['pins an unpinned', false, 'CHAT_UI_MENU_PIN_CONVERSATION', true],
    ['unpins a pinned', true, 'CHAT_UI_MENU_UNPIN_CONVERSATION', false],
  ])('%s conversation', async (_, isPinned, label, expectedPinned) => {
    const setConversationPinned = jest.fn()
    await renderMenu(makeConversation(isPinned), setConversationPinned)

    const menuItem = (await screen.findByText(label)).closest(
      'leo-menu-item',
    ) as HTMLElement
    act(() => menuItem.click())

    expect(setConversationPinned).toHaveBeenCalledWith('c-1', expectedPinned)
  })

  it('has no pin item when the history feature is disabled', async () => {
    await renderMenu(makeConversation(false), jest.fn(), false, {
      isHistoryFeatureEnabled: false,
    })

    await screen.findByText('CHAT_UI_MENU_COPY_CONVERSATION')
    expect(
      screen.queryByText('CHAT_UI_MENU_PIN_CONVERSATION'),
    ).not.toBeInTheDocument()
  })

  it('has a pin item when only storing history is turned off', async () => {
    await renderMenu(makeConversation(false), jest.fn(), false, {
      isStoragePrefEnabled: false,
    })

    expect(
      await screen.findByText('CHAT_UI_MENU_PIN_CONVERSATION'),
    ).toBeInTheDocument()
  })

  it('has no pin item in a temporary chat', async () => {
    await renderMenu(makeConversation(false), jest.fn(), true)

    await screen.findByText('CHAT_UI_MENU_COPY_CONVERSATION')
    expect(
      screen.queryByText('CHAT_UI_MENU_PIN_CONVERSATION'),
    ).not.toBeInTheDocument()
  })
})
