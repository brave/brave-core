// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import remarkGfm from 'remark-gfm'
import remarkParse from 'remark-parse'
import { unified } from 'unified'
import { visit } from 'unist-util-visit'

import * as Mojom from '../../../common/mojom'

const NON_TASK_TOOL_NAMES = [
  Mojom.USER_CHOICE_TOOL_NAME,
  Mojom.MEMORY_STORAGE_TOOL_NAME,
]

// How many task tools need to occur within a group for the group
// to be considered a task.
const TASK_TOOL_COUNT = 1

/**
 * Groups consecutive assistant entries for the purposes of combining tool use
 * loops. Each tool use and response results in a separate ConversationTurn, but
 * we want to combine them in the UI as the same turn. Other entries will form a
 * group each with only a single entry.
 * @param allEntries All ungrouped conversation entries for a conversation
 */
export function groupConversationEntries(
  allEntries: Mojom.ConversationTurn[],
): Mojom.ConversationTurn[][] {
  const groupedEntries: Mojom.ConversationTurn[][] = []
  for (const entry of allEntries) {
    const latestGroup = groupedEntries[groupedEntries.length - 1]
    if (
      !latestGroup?.length
      || entry.characterType !== Mojom.CharacterType.ASSISTANT
      || latestGroup[0]?.characterType !== Mojom.CharacterType.ASSISTANT
    ) {
      groupedEntries.push([entry])
      continue
    }
    if (
      entry.characterType === Mojom.CharacterType.ASSISTANT
      && latestGroup[0]?.characterType === Mojom.CharacterType.ASSISTANT
    ) {
      latestGroup.push(entry)
      continue
    }
  }
  return groupedEntries
}

/**
 * Pairs a human turn with the following (potentially grouped) assistant turn.
 * Free-hanging human or assistant turns form their own pair.
 */
export function getPairedConversationGroups(
  allEntries: Mojom.ConversationTurn[],
): Mojom.ConversationTurn[][][] {
  const groupedEntries = groupConversationEntries(allEntries)
  const result: Mojom.ConversationTurn[][][] = []

  for (let i = 0; i < groupedEntries.length; i++) {
    const entry = groupedEntries[i][0]

    if (entry.characterType !== Mojom.CharacterType.HUMAN) {
      result.push([groupedEntries[i]])
      continue
    }

    const nextEntry = groupedEntries[i + 1]?.[0]
    if (
      !nextEntry
      || nextEntry.characterType !== Mojom.CharacterType.ASSISTANT
    ) {
      result.push([groupedEntries[i]])
      continue
    }

    result.push([groupedEntries[i], groupedEntries[i + 1]])
    i++
  }

  return result
}

/**
 * A task is an assistant response group with at least {@link TASK_TOOL_COUNT}
 * task tool use events.
 * @param group Group of assistant conversation entries from
 *   groupConversationEntries
 * @returns true if the group is a task
 */
export function isAssistantGroupTask(group: Mojom.ConversationTurn[]) {
  // Must have at least TASK_TOOL_COUNT task tool uses within the group of
  // responses.
  let taskToolCount = 0
  for (const entry of group) {
    // Sanity check: only assistant entries should be in the group.
    if (entry.characterType !== Mojom.CharacterType.ASSISTANT) {
      console.error(
        'isAssistantGroupTask: non-assistant entry found in group',
        entry,
      )
      return false
    }
    if (entry.events) {
      for (const event of entry.events) {
        if (
          !!event.toolUseEvent
          && !NON_TASK_TOOL_NAMES.includes(event.toolUseEvent.toolName)
        ) {
          if (++taskToolCount >= TASK_TOOL_COUNT) {
            return true
          }
        }
      }
    }
  }

  return false
}

export function getReasoningText(text: string) {
  const startTag = '<think>'
  const endTag = '</think>'
  let result = ''
  let startIndex = -1
  let tagDepth = 0
  let i = 0

  while (i < text.length) {
    // Check for startTag
    if (text.substring(i, i + startTag.length) === startTag) {
      if (tagDepth === 0) {
        startIndex = i + startTag.length // Mark beginning of content
      }
      tagDepth++
      i += startTag.length
    }
    // Check for endTag
    else if (text.substring(i, i + endTag.length) === endTag) {
      if (tagDepth > 0) {
        tagDepth--
        if (tagDepth === 0 && startIndex !== -1) {
          // Complete section found
          result = text.substring(startIndex, i)
          break
        }
      }
      i += endTag.length
    } else {
      i++
    }
  }

  // If we have an open section (streaming case) and no complete closure
  if (tagDepth > 0 && startIndex !== -1) {
    result = text.substring(startIndex)
  }

  // Clean up any remaining tags
  while (result.includes(startTag) || result.includes(endTag)) {
    result = result.replace(startTag, '').replace(endTag, '')
  }

  return result.trim()
}

export const removeReasoning = (text: string) => {
  const openingTagIndex = text.indexOf('<think>')
  const closingTagIndex = text.indexOf('</think>')

  // If there is an opening tag but no closing tag,
  // return the text before the opening tag.
  if (openingTagIndex !== -1 && closingTagIndex === -1) {
    return text.substring(0, openingTagIndex)
  }

  // If there is a closing tag but no opening tag,
  // return the text after the closing tag.
  if (closingTagIndex !== -1 && openingTagIndex === -1) {
    return text.substring(closingTagIndex + '</think>'.length)
  }

  // If there is an opening tag and a closing tag,
  // return the text before the opening tag and the text after the closing tag.
  if (openingTagIndex !== -1 && closingTagIndex !== -1) {
    const textBeforeOpeningTag = text.substring(0, openingTagIndex)
    const textAfterClosingTag = text.substring(
      closingTagIndex + '</think>'.length,
    )
    return textBeforeOpeningTag + textAfterClosingTag
  }

  // If there is no opening or closing tag, return the original text.
  return text
}

// Applies `transform` to every part of `text` that lies outside a markdown
// fenced code block or inline code span. Code regions pass through unchanged,
// so bracket-number syntax inside `arr[1]` etc. is preserved.
const applyOutsideCodeBlocks = (
  text: string,
  transform: (segment: string) => string,
): string => {
  const tree = unified().use(remarkParse).use(remarkGfm).parse(text)
  const ranges: Array<[number, number]> = []
  visit(tree, (node) => {
    if (node.type !== 'code' && node.type !== 'inlineCode') return
    const start = node.position?.start.offset
    const end = node.position?.end.offset
    if (start !== undefined && end !== undefined) {
      ranges.push([start, end])
    }
  })
  if (ranges.length === 0) return transform(text)

  let result = ''
  let cursor = 0
  for (const [start, end] of ranges) {
    result += transform(text.slice(cursor, start))
    result += text.slice(start, end)
    cursor = end
  }
  result += transform(text.slice(cursor))
  return result
}

export const removeCitationsWithMissingLinks = (
  text: string,
  citationLinks: string[],
) =>
  applyOutsideCodeBlocks(text, (segment) =>
    segment.replace(/\[(\d+)\]/g, (match, citationNumber) => {
      // Convert to 0-based index
      const index = parseInt(citationNumber) - 1
      return index >= 0 && index < citationLinks.length ? match : ''
    }),
  )

/**
 * Normalizes citation spacing so markdown parses each citation as its own link.
 * - Separates consecutive citations: [2][3] → [2] [3] (so [2][3] isn't parsed
 *   as one link with text "2" and ref [3]).
 * - Adds space before a citation when it runs onto the previous word:
 *   "Japan[2]" → "Japan [2]".
 * Code blocks and inline code are left untouched so that array indexing like
 * `arr[1]` is not mangled into `arr [1]`.
 */
export const normalizeCitationSpacing = (text: string): string =>
  applyOutsideCodeBlocks(text, (segment) => {
    const withSeparatedCitations = segment.replace(/\]\s*\[/g, '] [')
    return withSeparatedCitations.replace(/(\w|\S)\[(\d+)\]/g, '$1 [$2]')
  })

// Whether `tex` has a markdown `**` or `__` that is not inside a `{…}` group.
// A backslash escapes the next character, so `\{` and `\}` don't count as
// braces.
const hasEmphasisMarkerOutsideBraces = (tex: string): boolean => {
  let depth = 0
  for (let i = 0; i < tex.length; i++) {
    const char = tex[i]
    if (char === '\\') {
      i++
    } else if (char === '{') {
      depth++
    } else if (char === '}') {
      depth = Math.max(0, depth - 1)
    } else if (
      depth === 0
      && (char === '*' || char === '_')
      && tex[i + 1] === char
    ) {
      return true
    }
  }
  return false
}

/**
 * Decides whether the text between a pair of single `$` delimiters is a math
 * expression rather than prose that happens to sit between two dollar amounts.
 *
 * Single-dollar text math is left off in remark-math (see MATH_REMARK_OPTIONS)
 * because it has no way to tell the two apart: in "costs $5 and $10 total" it
 * reads "5 and " as an expression. These rules, together with the closing `$`
 * rule in convertSingleDollarMath, do the separating instead, so that the `$a$`
 * and `$180^\circ$` models routinely emit still render:
 * - A padded, empty or multi-line span is prose. Money is nearly always
 *   followed by a space, which puts one at the end of the span.
 * - A bare amount is money, not an expression.
 * - A span left dangling on a dash is the first half of a range, so it is money
 *   too, even mid-stream before the second amount arrives. An expression never
 *   ends on an operator with nothing to apply it to.
 * - A span with `**` or `__` outside a brace group is prose between bold
 *   amounts, as in "**$4.99** or **$.99**". The markers sit against the `$`,
 *   so the span is not padded, and `*` would pass as an operator. LaTeX has no
 *   bare `**` or `__`, but `V^{**}` is real math.
 * - Whatever is left has to carry a math construct or no whitespace at all;
 *   prose caught between two amounts always contains a space.
 */
const isLikelyMath = (tex: string): boolean => {
  if (!tex || /^\s|\s$/.test(tex) || /[\n$]/.test(tex)) return false
  // Bare amounts: "5", "1,000.00".
  if (/^[\d.,\s+-]*$/.test(tex)) return false
  // The opening half of a range, joined by a hyphen, en dash or em dash: the
  // "100k-" in "$100k-$150k", the "100–" in "$100–$150". The digit after the
  // second `$` rejects a whole range already; this covers the moment before
  // that digit has streamed in.
  if (/[-\u2013\u2014]$/.test(tex)) return false
  if (hasEmphasisMarkerOutsideBraces(tex)) return false
  return /[\\^_{}=<>|~+*/-]/.test(tex) || !/\s/.test(tex)
}

/**
 * Rewrites the inline `$…$` spans that `isLikelyMath` accepts into `$$…$$`.
 *
 * As in Pandoc, a `$` followed by a digit can't close a span: it opens the
 * next amount, like the second `$` in "$5/$10" or "**$5** and **$10**". This
 * catches the prose between two amounts even when nothing pads it.
 *
 * This is a hand-rolled scan rather than a `String.replace` because rejecting a
 * span has to be cheap to undo. `replace` resumes after whatever the pattern
 * matched, so in "costs $5 and $10. For side $a$" declining "5 and " would
 * still have consumed the `$` before "10" and `$a$` would never be considered.
 * Here a rejected span's closing `$` is retried as the next opening one.
 */
const convertSingleDollarMath = (segment: string): string => {
  // A `$` that belongs to a `$$` pair, or is escaped as `\$`, is not one of
  // these delimiters.
  const isDelimiter = (i: number) =>
    segment[i] === '$'
    && segment[i - 1] !== '$'
    && segment[i + 1] !== '$'
    && segment[i - 1] !== '\\'
  const findDelimiter = (from: number) => {
    for (let i = from; i < segment.length; i++) {
      if (isDelimiter(i)) return i
    }
    return -1
  }

  let result = ''
  let cursor = 0
  let searchFrom = 0
  for (;;) {
    const open = findDelimiter(searchFrom)
    if (open === -1) break
    const close = findDelimiter(open + 1)
    if (close === -1) break
    const tex = segment.slice(open + 1, close)
    const opensAmount = /\d/.test(segment.charAt(close + 1))
    if (opensAmount || !isLikelyMath(tex)) {
      searchFrom = close
      continue
    }
    result += `${segment.slice(cursor, open)}$$${tex}$$`
    cursor = close + 1
    searchFrom = cursor
  }
  return result + segment.slice(cursor)
}

/**
 * Rewrites the math delimiters models emit into the `$$` form that remark-math
 * is configured to recognize:
 * - `\[ … \]` on a line of its own becomes a `$$` fence (display math).
 * - `\( … \)`, and `\[ … \]` that sits inline within a line, become `$$…$$`.
 * - `$ … $` becomes `$$…$$` when it looks like an expression rather than
 *   prose between dollar amounts (see convertSingleDollarMath and
 *   isLikelyMath).
 *
 * Everything is normalized onto `$$` so that remark-math only ever has to
 * handle one delimiter, and the price-versus-math judgement lives here in one
 * readable place rather than in the parser.
 *
 * This has to run on the raw string rather than as a remark plugin: CommonMark
 * treats `\(` and `\[` as character escapes and drops the backslash, so by the
 * time a plugin sees the tree the delimiters are indistinguishable from
 * ordinary parens and brackets. Code blocks and inline code are skipped so
 * LaTeX or regex samples are preserved verbatim.
 *
 * Every pattern requires its closing delimiter, so a half-streamed expression
 * is left alone until it completes rather than flickering as broken math.
 */
export const normalizeMathDelimiters = (text: string): string =>
  applyOutsideCodeBlocks(text, (segment) => {
    const toInline = (tex: string) => `$$${tex.replace(/\s+/g, ' ').trim()}$$`

    // A display fence needs surrounding blank lines to be parsed as flow math,
    // but injecting those inside a paragraph, list item or table cell would
    // break that block apart. So only use the fence when the expression
    // already occupies its own line.
    const replaceDisplay = (
      match: string,
      tex: string,
      offset: number,
    ): string => {
      const isAtLineStart = /(?:^|\n)[ \t]*$/.test(segment.slice(0, offset))
      const isAtLineEnd = /^[ \t]*(?:\n|$)/.test(
        segment.slice(offset + match.length),
      )
      return isAtLineStart && isAtLineEnd
        ? `\n\n$$\n${tex.trim()}\n$$\n\n`
        : toInline(tex)
    }

    // The backslash forms run first because `replaceDisplay` resolves offsets
    // against `segment`. Converting single dollars last is safe: the `$$` these
    // produce are pairs, which are never treated as single-dollar delimiters.
    const withBackslashFormsConverted = segment
      .replace(/\\\[([\s\S]+?)\\\]/g, replaceDisplay)
      .replace(/\\\(([\s\S]+?)\\\)/g, (_match, tex: string) => toInline(tex))

    return convertSingleDollarMath(withBackslashFormsConverted)
  })

/**
 * Returns the source offset of the `[` character for every GFM task-list
 * checkbox in `text`, in document order. Task list items inside `<think>`
 * reasoning blocks are excluded so the order matches what the markdown
 * renderer produces (it operates on text with reasoning stripped).
 */
export const findTaskCheckboxBracketOffsets = (text: string): number[] => {
  const reasoningRanges: Array<[number, number]> = []
  let cursor = 0
  while (cursor < text.length) {
    const open = text.indexOf('<think>', cursor)
    if (open === -1) break
    const close = text.indexOf('</think>', open + '<think>'.length)
    if (close === -1) {
      reasoningRanges.push([open, text.length])
      break
    }
    const endExclusive = close + '</think>'.length
    reasoningRanges.push([open, endExclusive])
    cursor = endExclusive
  }
  const isInReasoning = (offset: number) =>
    reasoningRanges.some(([a, b]) => offset >= a && offset < b)

  const tree = unified().use(remarkParse).use(remarkGfm).parse(text)
  const offsets: number[] = []
  visit(tree, 'listItem', (node: any) => {
    if (node.checked === null || node.checked === undefined) return
    const start = node.position?.start?.offset
    if (start === undefined) return
    if (isInReasoning(start)) return
    const bracket = text.indexOf('[', start)
    if (bracket >= 0) offsets.push(bracket)
  })
  return offsets
}

/**
 * Replaces citation numbers `[1]`, `[2]`, etc. with URLs from `allowedLinks`,
 * skipping matches that fall inside fenced code blocks or inline code spans —
 * where `[N]` is typically array indexing rather than a citation.
 */
export const replaceCitationsWithUrlsExcludingCode = (
  text: string,
  allowedLinks: string[],
): string => {
  if (allowedLinks.length === 0) {
    return text
  }
  return applyOutsideCodeBlocks(text, (segment) =>
    segment.replace(/\[(\d+)\]/g, (match, citationNumber, offset) => {
      const index = parseInt(citationNumber) - 1
      if (index >= 0 && index < allowedLinks.length) {
        const url = allowedLinks[index]
        const charBefore = offset > 0 ? segment[offset - 1] : ''
        const needsSpace = charBefore && !/\s/.test(charBefore)
        return needsSpace ? ` ${url}` : url
      }
      return match
    }),
  )
}

/**
 * Collects all tool artifacts from the events of a group of conversation turns.
 * Deduplicates artifacts by id, keeping only the latest artifact for each id.
 * Artifacts without an id are always included.
 */
export function getToolArtifacts(
  group: Mojom.ConversationTurn[],
): Mojom.ToolArtifact[] {
  const artifactsWithoutId: Mojom.ToolArtifact[] = []
  const artifactsById = new Map<string, Mojom.ToolArtifact>()

  for (const entry of group) {
    if (!entry.events) {
      continue
    }

    for (const event of entry.events) {
      if (!event.toolUseEvent?.artifacts) {
        continue
      }
      for (const artifact of event.toolUseEvent.artifacts) {
        if (artifact.id) {
          artifactsById.set(artifact.id, artifact)
        } else {
          artifactsWithoutId.push(artifact)
        }
      }
    }
  }

  return [...artifactsWithoutId, ...artifactsById.values()]
}

/**
 * Collects every URL that should be permitted as an anchor in the assistant
 * replies for this group, deduped. Combines:
 *  - Web search citations from `sourcesEvent` (the "Sources" panel URLs).
 *  - HTTPS URLs from `visited_links` artifacts on tool_use events --
 *    client-side tools (e.g. semantic history search) emit these as a
 *    sidechannel trust-list so the assistant's reply can render the tool's
 *    URLs as anchors. Bad JSON or non-string array entries are skipped.
 * Flattening across the whole group is required because a client-side tool
 * call lives in a separate assistant entry from the follow-up response that
 * references the tool's URLs.
 */
function parseVisitedLinksArtifact(artifact: Mojom.ToolArtifact): string[] {
  if (artifact.type !== Mojom.VISITED_LINKS_ARTIFACT_TYPE) {
    return []
  }
  try {
    const parsed: unknown = JSON.parse(artifact.contentJson)
    return Array.isArray(parsed)
      ? parsed.filter((u): u is string => typeof u === 'string')
      : []
  } catch {
    return []
  }
}

function collectLinksFromEvent(
  event: Mojom.ConversationEntryEvent,
  links: Set<string>,
) {
  if (event.sourcesEvent) {
    for (const source of event.sourcesEvent.sources) {
      links.add(source.url.url)
    }
  }
  for (const a of event.toolUseEvent?.artifacts ?? []) {
    for (const url of parseVisitedLinksArtifact(a)) {
      links.add(url)
    }
  }
}

export function getGroupAllowedLinks(
  group: Mojom.ConversationTurn[],
): string[] {
  const links = new Set<string>()
  for (const entry of group) {
    const events = (entry.edits?.at(-1) ?? entry).events ?? []
    for (const event of events) {
      collectLinksFromEvent(event, links)
    }
  }
  return Array.from(links)
}
