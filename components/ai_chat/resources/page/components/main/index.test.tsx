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

async function renderMain(isStandalone: boolean, tabs?: Mojom.TabData[]) {
  const reportConversationIsVisible = jest.fn()
  const conversationUIObserverRef: {
    current?: Mojom.ConversationUIInterface
  } = {}
  let result: ReturnType<typeof render>
  await act(async () => {
    result = render(
      <MockContext
        initialState={{
          isStandalone,
          tabs,
          serviceState: { hasAcceptedAgreement: true },
        }}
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

  describe('attachments dialog', () => {
    let rafSpy: jest.SpyInstance

    beforeEach(() => {
      rafSpy = jest
        .spyOn(window, 'requestAnimationFrame')
        .mockImplementation((cb: FrameRequestCallback) => {
          cb(performance.now())
          return 0
        })
    })

    afterEach(() => {
      rafSpy.mockRestore()
    })

    it.each(['tabs', 'bookmarks', 'history'])(
      'focuses the input after closing the %s dialog',
      async (dialog) => {
        const { result } = await renderMain(false, [
          { id: 1, contentId: 1, title: 'Tab', url: { url: 'https://a.com' } },
        ])

        const editor = result.getByTestId('leo-input')
        const focus = editor.focus.bind(editor)
        jest.spyOn(editor, 'focus').mockImplementation(() => {
          if (!result.queryByTestId('close-attachments-dialog')) {
            focus()
          }
        })

        fireEvent.click(result.getByTestId(`open-${dialog}`))
        await waitFor(() =>
          expect(result.getByTestId('close-attachments-dialog')).toBeTruthy(),
        )
        editor.blur()
        expect(document.activeElement).not.toBe(editor)

        await act(async () => {
          fireEvent.click(result.getByTestId('close-attachments-dialog'))
        })

        expect(result.queryByTestId('close-attachments-dialog')).toBeNull()
        expect(document.activeElement).toBe(editor)
      },
    )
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
