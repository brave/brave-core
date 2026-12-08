// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The SentencePiece (unigram) tokenizer of PocketTTS, from its tokenizer.json.
// The same algorithm as the C++ PocketTtsTokenizer of the LiteRT engine: a
// U+2581 before the text and for each space, a Viterbi search over the
// pieces, and byte pieces for the rest.

const SPACE_MARKER = '\u2581'

interface Piece {
  id: number
  score: number
}

interface TokenizerJson {
  model?: {
    type?: string
    vocab?: Array<[string, number]>
  }
}

// The UTF-8 bytes of `text` as a string of char codes 0-255, so that a Map
// can look up byte ranges.
function toByteString(text: string): string {
  let out = ''
  for (const b of new TextEncoder().encode(text)) {
    out += String.fromCharCode(b)
  }
  return out
}

export class PocketTtsTokenizer {
  private readonly pieces = new Map<string, Piece>()
  private readonly byteIds = new Int32Array(256).fill(-1)
  private maxPieceBytes = 0
  private byteScore = 0

  static fromJson(json: string): PocketTtsTokenizer {
    const parsed = JSON.parse(json) as TokenizerJson
    const vocab = parsed.model?.vocab
    if (parsed.model?.type !== 'Unigram' || !vocab) {
      throw new Error('tokenizer.json: not a unigram model')
    }
    const tokenizer = new PocketTtsTokenizer()
    let minScore = Number.POSITIVE_INFINITY
    vocab.forEach(([piece, score], id) => {
      const byte = /^<0x([0-9A-Fa-f]{2})>$/.exec(piece)
      if (byte) {
        tokenizer.byteIds[parseInt(byte[1], 16)] = id
        return
      }
      // <unk>, <s>, </s> and <pad> never match text.
      if (/^<(unk|s|\/s|pad)>$/.test(piece)) {
        return
      }
      const key = toByteString(piece)
      tokenizer.maxPieceBytes = Math.max(tokenizer.maxPieceBytes, key.length)
      minScore = Math.min(minScore, score)
      tokenizer.pieces.set(key, { id, score })
    })
    if (tokenizer.pieces.size === 0) {
      throw new Error('tokenizer.json: no pieces')
    }
    tokenizer.byteScore = minScore - 10
    return tokenizer
  }

  encode(text: string): number[] {
    const norm = toByteString(SPACE_MARKER + text.replaceAll(' ', SPACE_MARKER))
    const n = norm.length
    const best = new Float64Array(n + 1).fill(Number.NEGATIVE_INFINITY)
    const backPos = new Int32Array(n + 1)
    const backId = new Int32Array(n + 1)
    best[0] = 0
    for (let i = 0; i < n; i++) {
      if (best[i] === Number.NEGATIVE_INFINITY) {
        continue
      }
      const limit = Math.min(this.maxPieceBytes, n - i)
      for (let len = 1; len <= limit; len++) {
        const piece = this.pieces.get(norm.substring(i, i + len))
        if (!piece) {
          continue
        }
        const score = best[i] + piece.score
        if (score > best[i + len]) {
          best[i + len] = score
          backPos[i + len] = i
          backId[i + len] = piece.id
        }
      }
      // Byte fallback.
      const score = best[i] + this.byteScore
      if (score > best[i + 1]) {
        best[i + 1] = score
        backPos[i + 1] = i
        backId[i + 1] = this.byteIds[norm.charCodeAt(i)]
      }
    }
    const ids: number[] = []
    for (let j = n; j > 0; j = backPos[j]) {
      ids.push(backId[j])
    }
    return ids.reverse()
  }
}
