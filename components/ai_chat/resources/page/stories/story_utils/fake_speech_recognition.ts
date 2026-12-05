// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// What a dictation session in Storybook does after the mic starts: speech,
// or one of the errors of the Web Speech API.
export const FAKE_DICTATION_OUTCOMES = [
  'speech',
  'not-allowed',
  'no-speech',
  'network',
  'language-not-supported',
] as const

export type FakeDictationOutcome = (typeof FAKE_DICTATION_OUTCOMES)[number]

const SPEECH = 'Write a Star Trek poem about Data'.split(' ')

// Replaces the Web Speech API, so that Storybook can show each dictation state
// without a speech model. Returns a function that puts back the real API.
export function installFakeSpeechRecognition(
  getOutcome: () => FakeDictationOutcome,
) {
  class FakeSpeechRecognition {
    lang = ''
    processLocally = false
    quality = ''
    continuous = false
    interimResults = false
    onaudiostart: (() => void) | null = null
    onresult:
      | ((event: {
          results: ArrayLike<ArrayLike<{ transcript: string }>>
        }) => void)
      | null = null
    onerror: ((event: { error: string }) => void) | null = null
    onend: (() => void) | null = null
    private timers: number[] = []
    private words = 0

    start() {
      this.later(500, () => {
        this.onaudiostart?.()
        const outcome = getOutcome()
        if (outcome !== 'speech') {
          this.later(1500, () => {
            this.onerror?.({ error: outcome })
            this.onend?.()
          })
          return
        }
        this.timers.push(window.setInterval(() => this.say(), 400))
      })
    }

    stop() {
      this.clear()
      this.later(800, () => {
        this.say()
        this.onend?.()
      })
    }

    abort() {
      this.clear()
    }

    private say() {
      this.words = Math.min(this.words + 1, SPEECH.length)
      const transcript = SPEECH.slice(0, this.words).join(' ')
      this.onresult?.({ results: [[{ transcript }]] })
    }

    private later(ms: number, callback: () => void) {
      this.timers.push(window.setTimeout(callback, ms))
    }

    private clear() {
      for (const timer of this.timers) {
        clearTimeout(timer)
        clearInterval(timer)
      }
      this.timers = []
    }
  }

  const realSpeechRecognition = window.SpeechRecognition
  window.SpeechRecognition = FakeSpeechRecognition
  return () => {
    window.SpeechRecognition = realSpeechRecognition
  }
}
