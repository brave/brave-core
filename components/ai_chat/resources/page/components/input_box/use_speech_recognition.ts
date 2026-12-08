/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as React from 'react'

// Chromium has `quality`, but @types/dom-speech-recognition does not have it
// yet.
declare global {
  interface SpeechRecognition {
    quality: 'command' | 'dictation' | 'conversation'
  }
}

/**
 * Why a dictation session failed. The composer shows a message for each value.
 * - `'unavailable'`: the on-device speech model no longer serves the locale.
 * - `'mic-unavailable'`: the microphone is not allowed or cannot record.
 * - `'no-speech'`: the microphone heard no speech.
 * - `'failed'`: all other errors, for example when the speech model does not
 *   load.
 */
export type DictationError =
  | 'unavailable'
  | 'mic-unavailable'
  | 'no-speech'
  | 'failed'

function toDictationError(
  webSpeechError: SpeechRecognitionErrorCode,
): DictationError {
  switch (webSpeechError) {
    case 'not-allowed':
    case 'audio-capture':
      return 'mic-unavailable'
    case 'no-speech':
      return 'no-speech'
    // A processLocally session gets this when the model is no longer there.
    case 'language-not-supported':
      return 'unavailable'
    // This includes 'service-not-allowed'. A processLocally session gets it
    // when the recognizer stops, for example when the speech model does not
    // load. It does not come from the microphone.
    default:
      return 'failed'
  }
}

export type DictationPhase =
  | 'idle'
  // The session started. The microphone is not on yet.
  | 'starting'
  | 'listening'
  // After `stop()`, until the last results came and the session ended.
  | 'finishing'

export interface SpeechRecognitionCallbacks {
  // The microphone started to record.
  onStart: () => void
  // The full transcript so far, and the locale of the session. It can still
  // come after `stop()`.
  onTranscript: (transcript: string, locale: string) => void
  // The speech model on the device no longer serves the locale.
  onUnavailable: () => void
}

interface DictationState {
  phase: DictationPhase
  error: DictationError | null
}

// Runs dictation sessions on Brave's on-device speech recognition, one at a
// time. It gives each new state to `onStateChange`.
class Dictation {
  private state: DictationState = { phase: 'idle', error: null }
  private recognition: SpeechRecognition | null = null

  constructor(
    // Gives the callbacks of the last render.
    private readonly getCallbacks: () => SpeechRecognitionCallbacks,
    private readonly onStateChange: (state: DictationState) => void,
  ) {}

  // Starts a session in `locale`, if no session runs.
  start(locale: string) {
    if (this.state.phase !== 'idle') {
      return
    }
    const recognition = new window.SpeechRecognition()
    recognition.lang = locale
    recognition.processLocally = true
    recognition.quality = 'dictation'
    recognition.continuous = true
    recognition.interimResults = true
    // The microphone records from 'audiostart' on. Brave's engine keeps that
    // audio until its worker is ready, so no words are lost while the model
    // loads.
    recognition.onaudiostart = () => {
      this.getCallbacks().onStart()
      this.setState({ phase: 'listening' })
    }
    recognition.onresult = (event) => {
      this.getCallbacks().onTranscript(
        Array.from(event.results, (result) => result[0].transcript).join(''),
        locale,
      )
    }
    recognition.onerror = (event) => {
      const error = toDictationError(event.error)
      this.setState({ error })
      if (error === 'unavailable') {
        this.getCallbacks().onUnavailable()
      }
    }
    recognition.onend = () => {
      this.recognition = null
      this.setState({ phase: 'idle' })
    }
    this.recognition = recognition
    this.setState({ phase: 'starting', error: null })
    try {
      recognition.start()
    } catch {
      // For example, a permissions policy can block on-device speech
      // recognition. No session started, so no 'end' event comes.
      this.recognition = null
      this.setState({ phase: 'idle', error: 'failed' })
    }
  }

  // Stops listening. The last results still go to `onTranscript`, then the
  // session ends.
  stop() {
    if (this.state.phase !== 'listening') {
      return
    }
    this.recognition?.stop()
    this.setState({ phase: 'finishing' })
  }

  // Ends the session at once and drops the results that are still to come.
  abort() {
    const recognition = this.recognition
    if (!recognition) {
      return
    }
    recognition.onaudiostart = null
    recognition.onresult = null
    recognition.onerror = null
    recognition.onend = null
    recognition.abort()
    this.recognition = null
    this.setState({ phase: 'idle' })
  }

  private setState(change: Partial<DictationState>) {
    this.state = { ...this.state, ...change }
    this.onStateChange(this.state)
  }
}

// Dictation in `locale` on Brave's on-device speech recognition. The browser
// gives only locales that the speech model on the device serves.
export function useSpeechRecognition(
  locale: string,
  callbacks: SpeechRecognitionCallbacks,
) {
  const callbacksRef = React.useRef(callbacks)
  callbacksRef.current = callbacks
  const [state, setState] = React.useState<DictationState>({
    phase: 'idle',
    error: null,
  })
  const [dictation] = React.useState(
    () => new Dictation(() => callbacksRef.current, setState),
  )

  // Turns off the microphone when the composer goes away.
  React.useEffect(() => () => dictation.abort(), [dictation])

  return {
    phase: state.phase,
    // From 'audiostart' until the session ends.
    isRecording: state.phase === 'listening' || state.phase === 'finishing',
    isFinishing: state.phase === 'finishing',
    error: state.error,
    start: () => dictation.start(locale),
    stop: () => dictation.stop(),
    abort: () => dictation.abort(),
  }
}
