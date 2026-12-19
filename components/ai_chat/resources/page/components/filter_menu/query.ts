// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { findTriggerBeforeCursor } from '../input_box/editable_content'
import { FuzzyFinder } from './fuzzy_finder'

export function matches(finder: FuzzyFinder, text: string) {
  // Note: Empty string should match anything.
  if (finder.needle === '') {
    return { score: 0, ranges: [] }
  }

  const result = finder.find(text)
  if (result.ranges.length === 0) {
    return undefined
  }
  return result
}

export function extractQuery(
  input: string,
  options: {
    onlyAtStart: boolean
    triggerCharacter: string
  },
) {
  // When the trigger can be anywhere, the query starts at the last one, as
  // earlier ones are likely part of other text (e.g. a pasted email address).
  const regex = options.onlyAtStart
    ? new RegExp(`^${options.triggerCharacter}(.*)`)
    : new RegExp(`^[\\s\\S]*${options.triggerCharacter}(.*)`)

  const match = input.match(regex)
  return match ? match[1] : null
}

export function useExtractedQuery(
  input: string,
  options: {
    onlyAtStart: boolean
    triggerCharacter: string
  },
) {
  return React.useMemo(
    () => extractQuery(input, options),
    [input, options.onlyAtStart, options.triggerCharacter],
  )
}

// Input types for text the user typed, rather than pasted, dropped, etc.
const TYPED_INPUT_TYPES = new Set(['insertText', 'insertCompositionText'])

/**
 * Whether `data`, which was just typed before the cursor, includes a trigger
 * character which starts a word, or with `onlyAtStart`, the input.
 */
function isTriggerInTypedText(
  editable: HTMLElement,
  data: string,
  options: { onlyAtStart: boolean; triggerCharacter: string },
) {
  if (!data.includes(options.triggerCharacter)) return false

  const trigger = findTriggerBeforeCursor(
    editable,
    options.triggerCharacter,
    options,
  )
  const selection = window.getSelection()
  return (
    !!trigger
    && !!selection
    && trigger.node === selection.anchorNode
    && trigger.offset >= selection.anchorOffset - data.length
  )
}

/**
 * Tracks whether the user typed the trigger character into the editor, so
 * text which was pasted, dropped or set programmatically (e.g. a URL) doesn't
 * pop up a menu over the input. Like with `extractQuery`, the trigger must
 * start the input with `onlyAtStart`. Otherwise it must start a word, so
 * typing an email address doesn't count either.
 *
 * The trigger stays typed until a paste or drop, or until a trigger character
 * is removed from `input` (i.e. it was deleted, or replaced by a selection).
 * @param input The text of the editor
 * @param options The same options as for `extractQuery`
 * @returns Whether the trigger was typed, and a setter to reset it
 */
export function useIsTriggerTyped(
  input: string,
  options: { onlyAtStart: boolean; triggerCharacter: string },
) {
  const { onlyAtStart, triggerCharacter } = options
  const [isTyped, setIsTyped] = React.useState(false)

  React.useEffect(() => {
    const handler = (e: Event) => {
      if (!(e instanceof InputEvent) || !(e.target instanceof Element)) return
      const editable = e.target.closest<HTMLElement>('[data-editor]')
      if (!editable) return

      if (TYPED_INPUT_TYPES.has(e.inputType)) {
        if (
          isTriggerInTypedText(editable, e.data ?? '', {
            onlyAtStart,
            triggerCharacter,
          })
        ) {
          setIsTyped(true)
        }
      } else if (e.inputType.startsWith('insertFrom')) {
        setIsTyped(false)
      }
    }
    document.addEventListener('input', handler, { capture: true })
    return () => {
      document.removeEventListener('input', handler, { capture: true })
    }
  }, [onlyAtStart, triggerCharacter])

  const triggerCount = input.split(triggerCharacter).length - 1
  const lastTriggerCount = React.useRef(triggerCount)
  React.useEffect(() => {
    if (triggerCount < lastTriggerCount.current) setIsTyped(false)
    lastTriggerCount.current = triggerCount
  }, [triggerCount])

  return [isTyped, setIsTyped] as const
}
