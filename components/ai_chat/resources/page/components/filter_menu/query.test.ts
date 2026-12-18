// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { act, renderHook } from '@testing-library/react'
import { FuzzyFinder } from './fuzzy_finder'
import { extractQuery, matches, useIsTriggerTyped } from './query'

// Creates an editor with `children`, where strings become text nodes and other
// nodes are taken as they are (e.g. mention chips).
function createEditor(...children: (string | Node)[]) {
  const editor = document.createElement('div')
  editor.setAttribute('data-editor', 'true')
  editor.append(...children)
  document.body.appendChild(editor)
  return editor
}

function createChip(text: string) {
  const chip = document.createElement('span')
  chip.contentEditable = 'false'
  chip.dataset.type = 'attachment'
  chip.textContent = text
  return chip
}

// Dispatches an input event at `target`, after putting the cursor at `cursor`.
function dispatchInput(
  target: Element,
  init: InputEventInit,
  cursor?: { node: Node; offset: number },
) {
  if (cursor) {
    const range = document.createRange()
    range.setStart(cursor.node, cursor.offset)
    window.getSelection()!.removeAllRanges()
    window.getSelection()!.addRange(range)
  }
  act(() => {
    target.dispatchEvent(new InputEvent('input', { bubbles: true, ...init }))
  })
}

// Simulates the user having just typed `data` at the end of the text `node`.
const typeText = (node: Node, data: string) =>
  dispatchInput(
    node.parentElement!,
    { inputType: 'insertText', data },
    { node, offset: node.textContent!.length },
  )

describe('query', () => {
  afterEach(() => {
    document.body.replaceChildren()
  })

  describe('matches', () => {
    it('should return true if the query is a substring of the text', () => {
      expect(matches(new FuzzyFinder('hello'), 'hello world')).toEqual({
        ranges: [{ end: 5, start: 0 }],
        score: 0.99,
      })
    })

    it('should return false if the query is not a substring of the text', () => {
      expect(matches(new FuzzyFinder('bye'), 'hello world')).toBe(undefined)
    })

    it('should match if the query substring of the text case insensitive', () => {
      expect(matches(new FuzzyFinder('HELLO'), 'HeLlO world')).toEqual({
        ranges: [{ end: 5, start: 0 }],
        score: 0.99,
      })
    })

    it('should match ignoring whitespace', () => {
      expect(matches(new FuzzyFinder('HELLO'), 'He LlO   world')).toEqual({
        ranges: [
          { end: 2, start: 0 },
          { end: 6, start: 3 },
        ],
        score: 0.86650390625,
      })
    })

    it('empty string should match anything', () => {
      expect(matches(new FuzzyFinder(''), 'He LlO   world')).toEqual({
        ranges: [],
        score: 0,
      })
    })

    it('empty strings should match', () => {
      expect(matches(new FuzzyFinder(''), '')).toEqual({ ranges: [], score: 0 })
    })
  })

  describe('extractQuery', () => {
    it('should return the query if it is at the start of the text', () => {
      expect(
        extractQuery('/hello world', {
          onlyAtStart: true,
          triggerCharacter: '/',
        }),
      ).toBe('hello world')
    })

    it('should not return the query if it is not at the start of the text', () => {
      expect(
        extractQuery('hi /hello world', {
          onlyAtStart: true,
          triggerCharacter: '/',
        }),
      ).toBeNull()
    })

    it('should return the empty string if the trigger character is in the string but no query', () => {
      expect(
        extractQuery('/', { onlyAtStart: true, triggerCharacter: '/' }),
      ).toBe('')
    })

    it('empty string should return null', () => {
      expect(
        extractQuery('', { onlyAtStart: true, triggerCharacter: '/' }),
      ).toBeNull()
    })

    it('should support @ as trigger character', () => {
      expect(
        extractQuery('@hello world', {
          onlyAtStart: true,
          triggerCharacter: '@',
        }),
      ).toBe('hello world')
    })

    it('should support matches not just at the start', () => {
      expect(
        extractQuery('hi @hello world', {
          onlyAtStart: false,
          triggerCharacter: '@',
        }),
      ).toBe('hello world')
    })

    it('should start the query at the last trigger when not just at the start', () => {
      expect(
        extractQuery('mail jay@brave.com\nand @hello world', {
          onlyAtStart: false,
          triggerCharacter: '@',
        }),
      ).toBe('hello world')
    })

    it('should end the query at a new line', () => {
      expect(
        extractQuery('@hello\nworld', {
          onlyAtStart: false,
          triggerCharacter: '@',
        }),
      ).toBe('hello')
    })
  })

  describe('useIsTriggerTyped', () => {
    const renderTriggerHook = (
      options: { onlyAtStart: boolean; triggerCharacter: string },
      input = '',
    ) =>
      renderHook((props) => useIsTriggerTyped(props.input, options), {
        initialProps: { input },
      })
    const at = { onlyAtStart: false, triggerCharacter: '@' }
    const slash = { onlyAtStart: true, triggerCharacter: '/' }

    it.each([
      ['at the start of the input', ['@']],
      ['after a space', ['Hi @']],
      ['after a line break', ['Hi', document.createElement('br'), '@']],
      ['after a mention', [createChip('Tab'), '@']],
    ])('is typed for an @ %s', (_, children) => {
      const editor = createEditor(...children)
      const { result } = renderTriggerHook(at)

      typeText(editor.lastChild!, '@')

      expect(result.current[0]).toBe(true)
    })

    it('is not typed for an @ in the middle of a word', () => {
      const editor = createEditor('Email jay@')
      const { result } = renderTriggerHook(at)

      typeText(editor.lastChild!, '@')

      expect(result.current[0]).toBe(false)
    })

    it('is not typed when the @ was not just typed', () => {
      const editor = createEditor('Hi @john and')
      const { result } = renderTriggerHook(at)

      typeText(editor.lastChild!, 'd')

      expect(result.current[0]).toBe(false)
    })

    it('is not typed for an @ typed outside the editor', () => {
      const input = document.createElement('div')
      input.textContent = '@'
      document.body.appendChild(input)
      const { result } = renderTriggerHook(at)

      typeText(input.firstChild!, '@')

      expect(result.current[0]).toBe(false)
    })

    it.each([
      ['at the start of the input', ['/']],
      ['after leading whitespace', ['  /']],
    ])('is typed for a / %s', (_, children) => {
      const editor = createEditor(...children)
      const { result } = renderTriggerHook(slash)

      typeText(editor.lastChild!, '/')

      expect(result.current[0]).toBe(true)
    })

    it.each([
      ['after text', ['Hi/']],
      ['after a space', ['Hi /']],
      ['after a mention', [createChip('/summarize'), ' /']],
      ['when an earlier one starts the input', ['/https:/']],
    ])('is not typed for a / %s', (_, children) => {
      const editor = createEditor(...children)
      const { result } = renderTriggerHook(slash)

      typeText(editor.lastChild!, '/')

      expect(result.current[0]).toBe(false)
    })

    it('stops being typed when text is pasted', () => {
      const editor = createEditor('@')
      const { result } = renderTriggerHook(at)
      typeText(editor.lastChild!, '@')

      dispatchInput(editor, { inputType: 'insertFromPaste' })

      expect(result.current[0]).toBe(false)
    })

    it('stops being typed when a trigger character is removed', () => {
      const editor = createEditor('a@b.com @')
      const { result, rerender } = renderTriggerHook(at, 'a@b.com @')
      typeText(editor.lastChild!, '@')
      expect(result.current[0]).toBe(true)

      rerender({ input: 'a@b.com @tab' })
      expect(result.current[0]).toBe(true)

      rerender({ input: 'a@b.com ' })
      expect(result.current[0]).toBe(false)
    })
  })
})
