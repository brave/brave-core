// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The text rules and the text chunks of PocketTTS. The same logic as the C++
// pocket_tts_text.cc of the LiteRT engine (pocket-tts 4.0.1
// prepare_text_prompt and its chunks of at most 50 tokens), so that both
// runtimes get the same prompts. The rules are the English ones.

import type { PocketTtsTokenizer } from './tokenizer'

// A range of UTF-16 code units in the request text. `end` is exclusive.
export interface TextRange {
  begin: number
  end: number
}

export interface TextChunk {
  // The prepared prompt for the model.
  prompt: string
  // Frames to keep after the EOS logit first goes over the threshold.
  framesAfterEos: number
  // The words of the chunk, in the request text.
  words: TextRange[]
}

export interface TextRules {
  // A character and its replacement. An empty replacement deletes it.
  replaceCharacters: Map<string, string>
  removeSemicolons: boolean
  capitalizeFirstLetter: boolean
  appendTerminalPunctuation: boolean
}

export const ENGLISH_RULES: TextRules = {
  replaceCharacters: new Map([
    ['\u2019', "'"],
    ['\u2018', "'"],
  ]),
  removeSemicolons: false,
  capitalizeFirstLetter: true,
  appendTerminalPunctuation: true,
}

// A sentence, or a part of one, as a range of word indices.
interface Span {
  firstWord: number
  endWord: number // exclusive
}

const isSpace = (c: string) => /\s/.test(c)
const endsSentence = (c: string) => '.!?\u2026'.includes(c) && c !== ''
// _CLOSERS of pocket-tts.
const isCloser = (c: string) =>
  '"\'\u201D\u2019)]\u00BB'.includes(c) && c !== ''
// _WEAK_PUNCTUATION of pocket-tts.
const isWeakPunctuation = (c: string) =>
  ',;:-\u2013\u2014'.includes(c) && c !== ''
const endsClause = (c: string) => ',;:'.includes(c) && c !== ''

// The last character of the word, after closing quotes and brackets.
function lastMeaningfulChar(text: string, word: TextRange): string {
  for (let i = word.end; i > word.begin; i--) {
    const c = text[i - 1]
    if (!'"\')]\u201D\u2019'.includes(c)) {
      return c
    }
  }
  return ''
}

function textOf(text: string, words: TextRange[], span: Span): string {
  return text.slice(words[span.firstWord].begin, words[span.endWord - 1].end)
}

// pocket-tts prepare_text_prompt, step 1: replace_characters, then one space
// between words.
function normalizeText(text: string, rules: TextRules): string {
  let out = ''
  const append = (c: string) => {
    if (isSpace(c)) {
      c = ' '
    }
    if (c === ' ' && (out === '' || out.endsWith(' '))) {
      return
    }
    out += c
  }
  for (const c of text) {
    const replacement = rules.replaceCharacters.get(c)
    if (replacement === undefined) {
      append(c)
    } else {
      for (const r of replacement) {
        append(r)
      }
    }
  }
  return out.trim()
}

// Step 2: a sentence mark, then , ; or :. Keeps the sentence mark only, as
// the pocket-tts regex ([.!?…])\s*[,;:] -> \1 does.
function dropMarkAfterSentenceEnd(text: string): string {
  let out = ''
  for (let i = 0; i < text.length; i++) {
    out += text[i]
    if (!endsSentence(text[i])) {
      continue
    }
    let j = i + 1
    while (j < text.length && text[j] === ' ') {
      j++
    }
    if (j < text.length && endsClause(text[j])) {
      i = j
    }
  }
  return out
}

// Step 3, _ensure_terminal_punctuation.
function ensureTerminalPunctuation(text: string): string {
  let coreEnd = text.length
  while (
    coreEnd > 0
    && (isCloser(text[coreEnd - 1]) || text[coreEnd - 1] === ' ')
  ) {
    coreEnd--
  }
  if (coreEnd === 0 || endsSentence(text[coreEnd - 1])) {
    return text
  }
  if (!isWeakPunctuation(text[coreEnd - 1])) {
    return text + '.'
  }
  const closers = text.slice(coreEnd).trim()
  while (
    coreEnd > 0
    && (isWeakPunctuation(text[coreEnd - 1]) || text[coreEnd - 1] === ' ')
  ) {
    coreEnd--
  }
  return text.slice(0, coreEnd) + '.' + closers
}

// Returns the prompt and the number of frames to keep after EOS.
export function prepareTextPrompt(
  text: string,
  rules: TextRules = ENGLISH_RULES,
): [string, number] {
  let prompt = normalizeText(text, rules)
  // pocket-tts removes these marks only together with replace_characters.
  if (rules.replaceCharacters.size > 0) {
    prompt = dropMarkAfterSentenceEnd(prompt)
  }
  if (prompt === '') {
    return ['', 0]
  }
  if (rules.removeSemicolons) {
    prompt = prompt.replaceAll(';', ',')
  }
  const wordCount = prompt.split(' ').length
  const eosGuess = wordCount <= 4 ? 3 : 1
  if (rules.capitalizeFirstLetter) {
    const first = prompt[0]
    const upper = first.toUpperCase()
    if (first !== upper && upper.length === 1) {
      prompt = upper + prompt.slice(1)
    }
  }
  if (rules.appendTerminalPunctuation) {
    prompt = ensureTerminalPunctuation(prompt)
  }
  return [prompt, eosGuess + 2]
}

// Words are runs of characters that are not white space.
function findWords(text: string): TextRange[] {
  const words: TextRange[] = []
  let i = 0
  while (i < text.length) {
    if (isSpace(text[i])) {
      i++
      continue
    }
    let end = i
    while (end < text.length && !isSpace(text[end])) {
      end++
    }
    words.push({ begin: i, end })
    i = end
  }
  return words
}

// Splits `text` at sentence ends, then at , ; and : and then at words, so
// that each chunk has at most `maxTokens` tokens. Packs the sentences into as
// few chunks as possible. The first chunk is the first sentence only, so that
// the first audio comes sooner.
export function splitIntoChunks(
  text: string,
  tokenizer: PocketTtsTokenizer,
  maxTokens: number,
  rules: TextRules = ENGLISH_RULES,
): TextChunk[] {
  const words = findWords(text)
  if (words.length === 0) {
    return []
  }
  const countTokens = (span: Span) =>
    tokenizer.encode(prepareTextPrompt(textOf(text, words, span), rules)[0])
      .length
  const splitAfter = (span: Span, isBreak: (c: string) => boolean) => {
    const out: Span[] = []
    let start = span.firstWord
    for (let w = span.firstWord; w < span.endWord; w++) {
      if (
        isBreak(lastMeaningfulChar(text, words[w]))
        || w + 1 === span.endWord
      ) {
        out.push({ firstWord: start, endWord: w + 1 })
        start = w + 1
      }
    }
    return out
  }

  // Sentences, then clauses for a sentence that is too long, then word
  // groups for a clause that is still too long.
  const parts: Span[] = []
  for (const sentence of splitAfter(
    { firstWord: 0, endWord: words.length },
    endsSentence,
  )) {
    if (countTokens(sentence) <= maxTokens) {
      parts.push(sentence)
      continue
    }
    for (const clause of splitAfter(sentence, endsClause)) {
      if (countTokens(clause) <= maxTokens) {
        parts.push(clause)
        continue
      }
      let current: Span = {
        firstWord: clause.firstWord,
        endWord: clause.firstWord,
      }
      for (let w = clause.firstWord; w < clause.endWord; w++) {
        const grown = { firstWord: current.firstWord, endWord: w + 1 }
        if (
          current.endWord > current.firstWord
          && countTokens(grown) > maxTokens
        ) {
          parts.push(current)
          current = { firstWord: w, endWord: w + 1 }
        } else {
          current = grown
        }
      }
      parts.push(current)
    }
  }

  // Packs the parts. The first part stays alone.
  const packed: Span[] = []
  for (const part of parts) {
    if (packed.length >= 2) {
      const merged = {
        firstWord: packed[packed.length - 1].firstWord,
        endWord: part.endWord,
      }
      if (countTokens(merged) <= maxTokens) {
        packed[packed.length - 1] = merged
        continue
      }
    }
    packed.push(part)
  }

  const chunks: TextChunk[] = []
  for (const span of packed) {
    const [prompt, framesAfterEos] = prepareTextPrompt(
      textOf(text, words, span),
      rules,
    )
    if (prompt === '') {
      continue
    }
    chunks.push({
      prompt,
      framesAfterEos,
      words: words.slice(span.firstWord, span.endWord),
    })
  }
  return chunks
}

// The model gives no alignment. Spreads the words of a chunk over its
// duration by their length, with a pause after punctuation. The same as the
// C++ engine. Returns the start of each word, in seconds.
export function estimateWordTimes(
  text: string,
  words: TextRange[],
  offsetSec: number,
  durationSec: number,
): number[] {
  const weights = words.map((word) => {
    const pause = ',.!?;:'.includes(text[word.end - 1])
    return word.end - word.begin + 1 + (pause ? 3 : 0)
  })
  const total = weights.reduce((a, b) => a + b, 0)
  const starts: number[] = []
  let before = 0
  for (const weight of weights) {
    starts.push(offsetSec + (durationSec * before) / total)
    before += weight
  }
  return starts
}
