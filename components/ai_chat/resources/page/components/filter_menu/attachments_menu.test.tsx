// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '$test-utils/disable_custom_elements'

import * as React from 'react'
import { act, render, waitFor } from '@testing-library/react'
import { clearAllDataForTesting } from '$web-common/api'
import { ContentType } from 'gen/brave/components/ai_chat/core/common/mojom/common.mojom.m.js'
import * as Mojom from '../../../common/mojom'
import { MockContext, MockContextProps } from '../../state/mock_context'
import TabsMenu from './attachments_menu'
import { stringifyContent } from '../input_box/editable_content'

// Dispatches the `input` event the editor gets when the user types or pastes.
// Uses the test's editor if it has one, or else a stand-in containing `text`,
// with the cursor after the last @, as if the user just typed it.
function dispatchEditorInput(text: string, init: InputEventInit) {
  const existing = document.querySelector<HTMLElement>('[data-editor]')
  const editor = existing ?? document.createElement('div')
  if (!existing) {
    editor.setAttribute('data-editor', 'true')
    editor.textContent = text
    document.body.appendChild(editor)
  }

  const node = editor.firstChild
  if (node) {
    const range = document.createRange()
    range.setStart(node, (node.textContent ?? '').lastIndexOf('@') + 1)
    window.getSelection()!.removeAllRanges()
    window.getSelection()!.addRange(range)
  }

  act(() => {
    editor.dispatchEvent(new InputEvent('input', { bubbles: true, ...init }))
  })
  if (!existing) editor.remove()
}

const typeAt = (text: string) =>
  dispatchEditorInput(text, { inputType: 'insertText', data: '@' })
const paste = (text: string) =>
  dispatchEditorInput(text, { inputType: 'insertFromPaste' })

// The menu's open state is gated on a transition of `query !== null`, and only
// opens for an @ the user typed. Render once without input so any async data
// (bookmarks, history) can settle, then type the @ and rerender with the
// desired `inputText` so the transition fires and the menu actually opens.
async function renderOpenedMenu(
  props: Omit<MockContextProps, 'children'>,
  enterTrigger: (text: string) => void = typeAt,
) {
  const result = render(
    <MockContext
      {...props}
      conversationOverrides={undefined}
    >
      <TabsMenu />
    </MockContext>,
  )
  // Flush any pending microtasks (async fetches like bookmarks/history) so
  // the data is ready before the menu transitions to open.
  await act(async () => {
    await Promise.resolve()
  })
  enterTrigger(stringifyContent(props.conversationOverrides?.inputText ?? []))
  result.rerender(
    <MockContext {...props}>
      <TabsMenu />
    </MockContext>,
  )
  return result
}

describe('TabsMenu', () => {
  it('should render tabs', async () => {
    const { findByText, container } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@'] },
      initialState: {
        tabs: [
          {
            contentId: 1,
            title: 'Test 1',
            url: { url: 'https://tes1t.com' },
            id: 1,
          },
          {
            contentId: 2,
            title: 'Test 2',
            url: { url: 'https://test2.com' },
            id: 2,
          },
        ],
      },
    })

    expect(await findByText('Test 1')).toBeInTheDocument()
    expect(await findByText('Test 2')).toBeInTheDocument()
    expect(container.querySelector('img[src*="tes1t.com"]')).toBeInTheDocument()
    expect(container.querySelector('img[src*="test2.com"]')).toBeInTheDocument()
  })

  it('should still show already attached tabs so they can be re-mentioned', async () => {
    // Re-mentioning an attached tab re-runs tool detection on the browser side,
    // re-attaching its tools when it exposes any, so attached tabs must remain
    // selectable in the menu.
    const { findByText } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@'] },
      initialState: {
        conversationState: {
          associatedContent: [
            {
              conversationTurnUuid: '1',
              contentId: 1,
              title: 'Test 1',
              url: {
                url: 'https://test1.com',
              },
              contentType: ContentType.PageContent,
              contentUsedPercentage: 0,
              uuid: '1',
              toolsAttached: false,
            },
          ],
        },
        tabs: [
          {
            contentId: 1,
            title: 'Test 1',
            url: { url: 'https://test1.com' },
            id: 1,
          },
          {
            contentId: 2,
            title: 'Test 2',
            url: { url: 'https://test2.com' },
            id: 2,
          },
        ],
      },
    })

    expect(await findByText('Test 1')).toBeInTheDocument()
    expect(await findByText('Test 2')).toBeInTheDocument()
  })

  it('re-mentioning an already attached tab attaches its tools instead of re-associating', async () => {
    const associateTab = jest.fn()
    const setToolsAttached = jest.fn()
    const attachedContent = {
      conversationTurnUuid: undefined,
      contentId: 1,
      title: 'Test 1',
      url: { url: 'https://test1.com' },
      contentType: ContentType.PageContent,
      contentUsedPercentage: 0,
      uuid: 'content-1',
      toolsAttached: false,
    }
    const { findByText } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@'] },
      initialState: {
        conversationState: {
          conversationUuid: '1',
          associatedContent: [attachedContent],
        },
        tabs: [
          {
            contentId: 1,
            title: 'Test 1',
            url: { url: 'https://test1.com' },
            id: 1,
          },
        ],
      },
      uiHandler: { associateTab },
      conversationHandler: { setToolsAttached },
    })

    const item = await findByText('Test 1')
    await act(() => item.click())

    expect(setToolsAttached).toHaveBeenCalledWith(
      expect.objectContaining({ contentId: 1, uuid: 'content-1' }),
      true,
    )
    expect(associateTab).not.toHaveBeenCalled()
  })

  it('should be open when query starts with @', async () => {
    const { container } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@'] },
      initialState: {
        tabs: [
          {
            contentId: 1,
            title: 'Test 1',
            url: { url: 'https://tes1t.com' },
            id: 1,
          },
        ],
      },
    })

    const menu = container.querySelector('leo-buttonmenu')
    expect(menu).toBeInTheDocument()
    expect(menu).toHaveProperty('isOpen', true)
  })

  it('should be close when @ is removed', async () => {
    render(
      <MockContext conversationOverrides={{ inputText: ['@'] }}>
        <TabsMenu />
      </MockContext>,
    )

    const { container } = render(
      <MockContext conversationOverrides={{ inputText: ['hi'] }}>
        <TabsMenu />
      </MockContext>,
    )

    const menu = container.querySelector('leo-buttonmenu')
    expect(menu).toBeInTheDocument()
    expect(menu).toHaveProperty('isOpen', false)
  })

  it('should filter by text after @', async () => {
    const { container } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@2'] },
      initialState: {
        tabs: [
          {
            contentId: 1,
            title: 'Test 1',
            url: { url: 'https://tes1t.com' },
            id: 1,
          },
          {
            contentId: 2,
            title: 'Test 2',
            url: { url: 'https://test2.com' },
            id: 2,
          },
        ],
      },
    })

    await waitFor(() => {
      const matches = Array.from(container.querySelectorAll('.matchedText'))
      expect(matches).toHaveLength(1)
      expect(matches[0]).toHaveTextContent('2')
    })
  })

  it('selecting an element should clear text and attempt to associate with current conversation', async () => {
    const associateTab = jest.fn()
    const tab1 = {
      contentId: 1,
      title: 'Test 1',
      url: {
        url: 'https://tes1t.com',
      },
      id: 1,
    }
    const { queryByText, findByText } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@'] },
      initialState: {
        tabs: [
          tab1,
          {
            contentId: 2,
            title: 'Test 2',
            url: { url: 'https://test2.com' },
            id: 2,
          },
        ],
        conversationState: {
          conversationUuid: '1',
        },
      },
      uiHandler: { associateTab },
    })

    // Wait for tabs to render and async data to load
    const item = await findByText('Test 1')
    await act(() => item.click())

    expect(associateTab).toHaveBeenCalledWith(tab1, '1')
    expect(queryByText('@')).not.toBeInTheDocument()
  })

  it('should render bookmarks in the list', async () => {
    const { findByText } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@'] },
      bookmarksService: {
        getBookmarks: () =>
          Promise.resolve({
            bookmarks: [
              {
                id: BigInt(1),
                title: 'Brave Browser',
                url: { url: 'https://brave.com' },
              },
              {
                id: BigInt(2),
                title: 'MDN Web Docs',
                url: { url: 'https://developer.mozilla.org' },
              },
            ],
          }),
      },
    })

    expect(await findByText('Brave Browser')).toBeInTheDocument()
    expect(await findByText('MDN Web Docs')).toBeInTheDocument()
  })

  it('should filter bookmarks by query', async () => {
    const onFetch = jest.fn()

    const { container } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@brave'] },
      bookmarksService: {
        getBookmarks: () => {
          onFetch()
          return Promise.resolve({
            bookmarks: [
              {
                id: BigInt(1),
                title: 'Brave Browser',
                url: { url: 'https://brave.com' },
              },
              {
                id: BigInt(2),
                title: 'MDN Web Docs',
                url: { url: 'https://developer.mozilla.org' },
              },
            ],
          })
        },
      },
    })

    await waitFor(() => expect(onFetch).toHaveBeenCalled())

    await waitFor(() => {
      const matches = Array.from(container.querySelectorAll('.matchedText'))
      expect(matches).toHaveLength(1)
      expect(matches[0]).toHaveTextContent('Brave')
    })
  })

  it('should render history in the list', async () => {
    const { findByText } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@'] },
      historyService: {
        getHistory: () =>
          Promise.resolve({
            history: [
              {
                id: BigInt(1),
                title: 'Brave Search',
                url: { url: 'https://search.brave.com' },
              },
              {
                id: BigInt(2),
                title: 'GitHub',
                url: { url: 'https://github.com' },
              },
            ],
          }),
      },
    })

    expect(await findByText('Brave Search')).toBeInTheDocument()
    expect(await findByText('GitHub')).toBeInTheDocument()
  })

  it('should filter history by query', async () => {
    const onFetchHistory = jest.fn()
    const historyService = {
      getHistory: () => {
        onFetchHistory()
        return Promise.resolve({
          history: [
            {
              id: BigInt(1),
              title: 'Brave Search',
              url: { url: 'https://search.brave.com' },
            },
            {
              id: BigInt(2),
              title: 'GitHub',
              url: { url: 'https://github.com' },
            },
          ],
        })
      },
    }

    // Open the menu with a bare '@' so the history fetch can settle, then
    // rerender with the actual query so the filter applies against loaded data.
    const { container, rerender } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@'] },
      historyService,
    })
    await act(async () => {
      await Promise.resolve()
    })
    rerender(
      <MockContext
        conversationOverrides={{ inputText: ['@search'] }}
        historyService={historyService}
      >
        <TabsMenu />
      </MockContext>,
    )

    // Wait for history to be queried with the new filter.
    await waitFor(() => expect(onFetchHistory).toHaveBeenCalled())

    await waitFor(() => {
      const matches = Array.from(container.querySelectorAll('.matchedText'))
      expect(matches).toHaveLength(1)
      expect(matches[0]).toHaveTextContent('Search')
    })
  })

  it('should pass query to getHistory when query length >= 2', async () => {
    const getHistory = jest.fn(() =>
      Promise.resolve({
        history: [
          {
            id: BigInt(1),
            title: 'Test History',
            url: { url: 'https://test.com' },
          },
        ] satisfies Mojom.HistoryEntry[],
      }),
    )

    await renderOpenedMenu({
      conversationOverrides: { inputText: ['@ab'] },
      historyService: { getHistory },
    })

    expect(getHistory).toHaveBeenCalledWith('ab', null)
  })

  it('should filter out already attached history items', async () => {
    const { findByText, queryByText } = await renderOpenedMenu({
      conversationOverrides: { inputText: ['@'] },
      initialState: {
        conversationState: {
          associatedContent: [
            {
              conversationTurnUuid: undefined,
              contentId: 1,
              title: 'Brave Search',
              url: {
                url: 'https://search.brave.com',
              },
              contentType: ContentType.PageContent,
              contentUsedPercentage: 0,
              uuid: '1',
              toolsAttached: false,
            },
          ],
        },
      },
      historyService: {
        getHistory: () =>
          Promise.resolve({
            history: [
              {
                id: BigInt(1),
                title: 'Brave Search',
                url: { url: 'https://search.brave.com' },
              },
              {
                id: BigInt(2),
                title: 'GitHub',
                url: { url: 'https://github.com' },
              },
            ],
          }),
      },
    })

    expect(await findByText('GitHub')).toBeInTheDocument()
    expect(queryByText('Brave Search')).not.toBeInTheDocument()
  })

  describe('only opens for a typed @', () => {
    const tabs = [
      {
        contentId: 1,
        title: 'brave.com',
        url: { url: 'https://brave.com' },
        id: 1,
      },
      {
        contentId: 2,
        title: 'Test 2',
        url: { url: 'https://test2.com' },
        id: 2,
      },
    ]

    const flush = () =>
      act(async () => {
        await Promise.resolve()
      })

    const getMenu = (container: HTMLElement) =>
      container.querySelector('leo-buttonmenu')

    it('stays closed when the @ was pasted', async () => {
      const getHistory = jest.fn(() => Promise.resolve({ history: [] }))
      const { container } = await renderOpenedMenu(
        {
          conversationOverrides: { inputText: ['Email jay@brave.com'] },
          initialState: { tabs },
          historyService: { getHistory },
        },
        paste,
      )
      await flush()

      expect(getMenu(container)).toHaveProperty('isOpen', false)
      expect(getHistory).not.toHaveBeenCalledWith('brave.com', null)
    })

    it('stays closed when the @ was not typed', async () => {
      const { container } = await renderOpenedMenu(
        {
          conversationOverrides: { inputText: ['Email jay@brave.com'] },
          initialState: { tabs },
        },
        () => {},
      )
      await flush()

      expect(getMenu(container)).toHaveProperty('isOpen', false)
    })

    it('stays closed when an @ is typed in the middle of a word', async () => {
      const { container } = await renderOpenedMenu({
        conversationOverrides: { inputText: ['Email jay@'] },
        initialState: { tabs },
      })
      await flush()

      expect(getMenu(container)).toHaveProperty('isOpen', false)
    })

    it('filters by the text after a typed @ following a pasted one', async () => {
      const { container } = await renderOpenedMenu({
        conversationOverrides: { inputText: ['Email jay@brave.com @Test'] },
        initialState: { tabs },
      })

      await waitFor(() => {
        expect(getMenu(container)).toHaveProperty('isOpen', true)
        const matches = Array.from(container.querySelectorAll('.matchedText'))
        expect(matches).toHaveLength(1)
        expect(matches[0]).toHaveTextContent('Test')
      })
    })

    it('closes when text is pasted while it is open', async () => {
      const props = {
        conversationOverrides: { inputText: ['@'] },
        initialState: { tabs },
      }
      const { container, rerender } = await renderOpenedMenu(props)
      await waitFor(() =>
        expect(getMenu(container)).toHaveProperty('isOpen', true),
      )

      paste('@Test')
      rerender(
        <MockContext
          {...props}
          conversationOverrides={{ inputText: ['@Test'] }}
        >
          <TabsMenu />
        </MockContext>,
      )
      await flush()

      expect(getMenu(container)).toHaveProperty('isOpen', false)
    })

    it('closes when the typed @ is deleted, even with a pasted one left', async () => {
      const props = {
        conversationOverrides: { inputText: ['Email jay@brave.com @'] },
        initialState: { tabs },
      }
      const { container, rerender } = await renderOpenedMenu(props)
      await waitFor(() =>
        expect(getMenu(container)).toHaveProperty('isOpen', true),
      )

      rerender(
        <MockContext
          {...props}
          conversationOverrides={{ inputText: ['Email jay@brave.com '] }}
        >
          <TabsMenu />
        </MockContext>,
      )
      await flush()

      expect(getMenu(container)).toHaveProperty('isOpen', false)
    })
  })

  describe('attachment insertion', () => {
    it('should insert attachment in place of @ trigger when selecting', async () => {
      const associateTab = jest.fn()

      // Create a simple editor element
      const editor = document.createElement('div')
      editor.setAttribute('data-editor', 'true')
      editor.contentEditable = 'true'
      editor.textContent = '@test'
      document.body.appendChild(editor)

      const tab1 = {
        contentId: 1,
        title: 'Test Tab',
        url: { url: 'https://test.com' },
        id: 1,
      }

      const { container } = await renderOpenedMenu({
        conversationOverrides: { inputText: ['@test'] },
        initialState: {
          conversationState: { conversationUuid: '1' },
          tabs: [tab1],
        },
        uiHandler: { associateTab },
      })

      // Wait for the menu item to render. The title is split across nested
      // spans by MatchedText highlighting, so query directly.
      const menuItem = await waitFor(() => {
        const item = container.querySelector('leo-menu-item')
        expect(item).toBeTruthy()
        return item!
      })

      // Place the selection at the end of '@test' immediately before clicking.
      // selectAttachment requires the active selection to live inside the
      // editor (EditorAPI#canEdit), and rendering the menu can perturb it.
      const range = document.createRange()
      const textNode = editor.firstChild!
      range.setStart(textNode, 5)
      range.setEnd(textNode, 5)
      const selection = window.getSelection()!
      selection.removeAllRanges()
      selection.addRange(range)

      menuItem.click()

      // Check that attachment was associated
      expect(associateTab).toHaveBeenCalledWith(tab1, '1')

      // Check that editor content was replaced with attachment
      const attachmentNode = editor.querySelector('[data-type="attachment"]')
      expect(attachmentNode).toBeTruthy()
      expect(attachmentNode?.textContent).toBe('Test Tab')
      expect(attachmentNode?.getAttribute('data-id')).toBe('1')

      // Check that @ trigger is gone
      expect(editor.textContent?.includes('@test')).toBe(false)

      // Cleanup
      document.body.removeChild(editor)
    })

    it('should insert attachment after existing text', async () => {
      const associateTab = jest.fn()

      // Create editor with text before the trigger
      const editor = document.createElement('div')
      editor.setAttribute('data-editor', 'true')
      editor.contentEditable = 'true'
      editor.textContent = 'Hello @my'
      document.body.appendChild(editor)

      const tab1 = {
        contentId: 1,
        title: 'My Tab',
        url: { url: 'https://example.com' },
        id: 1,
      }

      const { container } = await renderOpenedMenu({
        conversationOverrides: { inputText: ['Hello @my'] },
        initialState: {
          conversationState: { conversationUuid: '1' },
          tabs: [tab1],
        },
        uiHandler: { associateTab },
      })

      // Wait for the menu item to render. The title is split across nested
      // spans by MatchedText highlighting, so query directly.
      const menuItem = await waitFor(() => {
        const item = container.querySelector('leo-menu-item')
        expect(item).toBeTruthy()
        return item!
      })

      // Place the selection at the end of 'Hello @my' immediately before
      // clicking. selectAttachment requires the active selection to live
      // inside the editor (EditorAPI#canEdit), and rendering the menu can
      // perturb it.
      const range = document.createRange()
      const textNode = editor.firstChild!
      range.setStart(textNode, 9)
      range.setEnd(textNode, 9)
      const selection = window.getSelection()!
      selection.removeAllRanges()
      selection.addRange(range)

      menuItem.click()

      // Check that 'Hello ' remains and attachment was inserted
      expect(editor.textContent?.startsWith('Hello ')).toBe(true)

      const attachmentNode = editor.querySelector('[data-type="attachment"]')
      expect(attachmentNode).toBeTruthy()
      expect(attachmentNode?.textContent).toBe('My Tab')

      // Check that @my trigger is gone
      expect(editor.textContent?.includes('@my')).toBe(false)

      // Cleanup
      document.body.removeChild(editor)
    })

    it('should keep pasted text containing @ before the trigger', async () => {
      const editor = document.createElement('div')
      editor.setAttribute('data-editor', 'true')
      editor.contentEditable = 'true'
      editor.textContent = 'Email jay@brave.com @my'
      document.body.appendChild(editor)

      const { container } = await renderOpenedMenu({
        conversationOverrides: { inputText: ['Email jay@brave.com @my'] },
        initialState: {
          conversationState: { conversationUuid: '1' },
          tabs: [
            {
              contentId: 1,
              title: 'My Tab',
              url: { url: 'https://example.com' },
              id: 1,
            },
          ],
        },
      })

      const menuItem = await waitFor(() => {
        const item = container.querySelector<HTMLElement>('leo-menu-item')
        expect(item).toBeTruthy()
        return item!
      })

      const range = document.createRange()
      range.setStart(editor.firstChild!, 23)
      range.collapse(true)
      window.getSelection()!.removeAllRanges()
      window.getSelection()!.addRange(range)

      menuItem.click()

      expect(editor.textContent).toBe('Email jay@brave.com My Tab')
      expect(
        editor.querySelector('[data-type="attachment"]')?.textContent,
      ).toBe('My Tab')

      editor.remove()
    })
  })

  describe('closing', () => {
    const renderWithEditor = async () => {
      const editor = document.createElement('div')
      editor.setAttribute('data-editor', 'true')
      editor.contentEditable = 'true'
      // jsdom only focuses contenteditable elements with a tabindex.
      editor.tabIndex = 0
      editor.textContent = '@test'
      document.body.appendChild(editor)

      const { container } = await renderOpenedMenu({
        conversationOverrides: { inputText: ['@test'] },
        initialState: {
          tabs: [
            {
              contentId: 1,
              title: 'Test Tab',
              url: { url: 'https://test.com' },
              id: 1,
            },
          ],
        },
      })
      const menu = await waitFor(() => {
        expect(container.querySelector('leo-menu-item')).toBeTruthy()
        return container.querySelector('leo-buttonmenu')!
      })
      return { editor, menu }
    }

    const closeMenu = (menu: Element) =>
      act(async () => {
        menu.dispatchEvent(new Event('close'))
        await new Promise((resolve) => setTimeout(resolve))
      })

    it('returns focus to the composer when dismissed in the page', async () => {
      const { editor, menu } = await renderWithEditor()
      const button = document.createElement('button')
      document.body.appendChild(button)
      button.focus()

      await closeMenu(menu)

      expect(document.activeElement).toBe(editor)
      editor.remove()
      button.remove()
    })

    it('leaves focus in the conversation frame when dismissed by focusing it', async () => {
      const { editor, menu } = await renderWithEditor()
      const frame = document.createElement('iframe')
      document.body.appendChild(frame)

      frame.focus()
      await closeMenu(menu)

      expect(document.activeElement).toBe(frame)
      expect(editor).toHaveTextContent('@test')
      editor.remove()
      frame.remove()
    })
  })
})
