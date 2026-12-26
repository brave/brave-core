// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '$test-utils/disable_custom_elements'

import * as React from 'react'
import { act, fireEvent, render, waitFor } from '@testing-library/react'
import { clearAllDataForTesting } from '$web-common/api'
import { MockContext } from '../../state/mock_context'
import * as Mojom from '../../../common/mojom'
import { defaultServiceState } from '../../api/mock_interfaces'
import Main from './index'

// The real header opens the conversations list from a menu; a plain button is
// enough here.
jest.mock('../header', () => ({
  ConversationHeader: (props: {
    setIsConversationsListOpen: (open: boolean) => void
  }) => (
    <button onClick={() => props.setIsConversationsListOpen(true)}>
      open list
    </button>
  ),
}))

jest.mock('../conversations_list', () => ({
  __esModule: true,
  default: (props: {
    coversConversation?: boolean
    setIsConversationsListOpen: (open: boolean) => void
  }) => (
    <button
      data-covers-conversation={props.coversConversation}
      onClick={() => props.setIsConversationsListOpen(false)}
    >
      close list
    </button>
  ),
}))

async function renderMain(isStandalone: boolean, storageEnabled = false) {
  const reportConversationIsVisible = jest.fn()
  const conversationUIObserverRef: {
    current?: Mojom.ConversationUIInterface
  } = {}
  const serviceObserverRef: { current?: Mojom.ServiceObserverInterface } = {}
  let result: ReturnType<typeof render>
  await act(async () => {
    result = render(
      <MockContext
        initialState={{
          isStandalone,
          serviceState: {
            hasAcceptedAgreement: true,
            isStoragePrefEnabled: storageEnabled,
          },
        }}
        serviceObserverRef={serviceObserverRef}
        conversationHandler={{ reportConversationIsVisible }}
        conversationUIObserverRef={conversationUIObserverRef}
      >
        <Main />
      </MockContext>,
    )
  })
  const click = (text: string) =>
    act(async () => {
      fireEvent.click(result.getByText(text))
    })
  return {
    result: result!,
    reportConversationIsVisible,
    click,
    // Sends every change before React can render any of them.
    changeStoragePref: (...changes: boolean[]) =>
      act(() => {
        for (const isStoragePrefEnabled of changes) {
          serviceObserverRef.current!.onStateChanged({
            ...defaultServiceState,
            isStoragePrefEnabled,
          })
        }
      }),
    conversationUIObserverRef,
  }
}

describe('Main', () => {
  beforeEach(() => {
    clearAllDataForTesting()
  })

  it('closes the conversation list when the open conversation is deleted', async () => {
    const { result, click, conversationUIObserverRef } = await renderMain(false)
    await click('open list')
    expect(result.getByTestId('conversations-list')).toBeInTheDocument()

    act(() => {
      conversationUIObserverRef.current!.onConversationDeleted()
    })

    await waitFor(() => {
      expect(result.queryByTestId('conversations-list')).not.toBeInTheDocument()
    })
  })

  it.each([
    ['disabled', true, [false]],
    ['disabled and re-enabled before rendering', true, [false, true]],
    ['disabled before rendering as enabled', false, [true, false]],
  ])('closes the list when storage is %s', async (_, initial, changes) => {
    const { result, click, changeStoragePref } = await renderMain(
      false,
      initial,
    )
    await click('open list')
    expect(result.getByTestId('conversations-list')).toBeInTheDocument()

    changeStoragePref(...changes)

    await waitFor(() => {
      expect(result.queryByTestId('conversations-list')).not.toBeInTheDocument()
    })
  })

  it('reports not visible while the side panel list covers it', async () => {
    const { reportConversationIsVisible, click } = await renderMain(false)
    await click('open list')
    await click('close list')
    expect(reportConversationIsVisible.mock.calls).toEqual([
      [true],
      [false],
      [true],
    ])
  })

  it('reports not visible while the page is hidden', async () => {
    let visibilityState: DocumentVisibilityState = 'visible'
    const visibility = jest
      .spyOn(document, 'visibilityState', 'get')
      .mockImplementation(() => visibilityState)
    const setVisibility = (state: DocumentVisibilityState) => {
      visibilityState = state
      act(() => {
        document.dispatchEvent(new Event('visibilitychange'))
      })
    }

    const { reportConversationIsVisible } = await renderMain(true)
    setVisibility('hidden')
    setVisibility('visible')
    expect(reportConversationIsVisible.mock.calls).toEqual([
      [true],
      [false],
      [true],
    ])

    visibility.mockRestore()
  })

  it('tells the side panel list that it covers the conversation', async () => {
    const { result, click } = await renderMain(false)
    await click('open list')
    expect(result.getByText('close list')).toHaveAttribute(
      'data-covers-conversation',
      'true',
    )
  })

  it('stays visible in the full page, where the list is beside it', async () => {
    const { result, reportConversationIsVisible, click } =
      await renderMain(true)
    await click('open list')
    expect(result.queryByText('close list')).toBeNull()
    expect(reportConversationIsVisible.mock.calls).toEqual([[true]])
  })

  describe('tools menu', () => {
    // Puts `text` in the input with the cursor at its end, as if `inputType`
    // (e.g. typing or pasting) just put `data` there.
    const enterText = async (
      result: ReturnType<typeof render>,
      text: string,
      init: InputEventInit,
    ) => {
      const editor = result.getByTestId('leo-input')
      await act(async () => {
        editor.textContent = text
        const range = document.createRange()
        range.setStart(editor.firstChild!, text.length)
        window.getSelection()!.removeAllRanges()
        window.getSelection()!.addRange(range)
        editor.dispatchEvent(
          new InputEvent('input', { bubbles: true, ...init }),
        )
      })
    }

    const getToolsMenu = (result: ReturnType<typeof render>) =>
      result.container
        .querySelector('.toolsMenuFooter')!
        .closest('leo-buttonmenu')

    it('opens when a / is typed at the start of the input', async () => {
      const { result } = await renderMain(false)

      await enterText(result, '/', { inputType: 'insertText', data: '/' })

      await waitFor(() =>
        expect(getToolsMenu(result)).toHaveProperty('isOpen', true),
      )
    })

    it('stays closed when text starting with a / is pasted', async () => {
      const { result } = await renderMain(false)

      await enterText(result, '/usr/bin', { inputType: 'insertFromPaste' })

      expect(getToolsMenu(result)).toHaveProperty('isOpen', false)
    })
  })
})
