/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as React from 'react'

// The TypeScript DOM typings do not declare the Web Speech API yet.
interface SpeechRecognitionInstance {
  lang: string
  processLocally: boolean
  quality: string
  continuous: boolean
  interimResults: boolean
  onaudiostart: (() => void) | null
  onresult:
    | ((event: {
        results: ArrayLike<ArrayLike<{ transcript: string }>>
      }) => void)
    | null
  onerror: ((event: { error: string }) => void) | null
  onend: (() => void) | null
  start: () => void
  stop: () => void
  abort: () => void
}

declare global {
  interface Window {
    SpeechRecognition?: new () => SpeechRecognitionInstance
  }
}

export type DictationError =
  | 'unavailable'
  | 'mic-unavailable'
  | 'no-speech'
  | 'failed'

function toDictationError(webSpeechError: string): DictationError {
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

// Dictation in `locale` on Brave's on-device speech recognition. The browser
// gives only locales that the speech model on the device serves.
export function useSpeechRecognition(
  locale: string,
  callbacks: SpeechRecognitionCallbacks,
) {
  const [phase, setPhaseState] = React.useState<DictationPhase>('idle')
  const [error, setError] = React.useState<DictationError | null>(null)
  // For the event handlers, which run between renders.
  const phaseRef = React.useRef<DictationPhase>('idle')
  const recognitionRef = React.useRef<SpeechRecognitionInstance | null>(null)
  const callbacksRef = React.useRef(callbacks)
  callbacksRef.current = callbacks
  const localeRef = React.useRef(locale)
  localeRef.current = locale

  const setPhase = React.useCallback((next: DictationPhase) => {
    phaseRef.current = next
    setPhaseState(next)
  }, [])

  // Ends the session at once and drops the results that are still to come.
  const abort = React.useCallback(() => {
    const recognition = recognitionRef.current
    if (!recognition) {
      return
    }
    recognition.onaudiostart = null
    recognition.onresult = null
    recognition.onerror = null
    recognition.onend = null
    recognition.abort()
    recognitionRef.current = null
    setPhase('idle')
  }, [setPhase])

  const start = React.useCallback(() => {
    if (phaseRef.current !== 'idle') {
      return
    }
    setError(null)
    const sessionLocale = localeRef.current
    const recognition = new window.SpeechRecognition!()
    recognition.lang = sessionLocale
    recognition.processLocally = true
    recognition.quality = 'dictation'
    recognition.continuous = true
    recognition.interimResults = true
    // The microphone records from 'audiostart' on. Brave's engine keeps that
    // audio until its worker is ready, so no words are lost while the model
    // loads.
    recognition.onaudiostart = () => {
      callbacksRef.current.onStart()
      setPhase('listening')
    }
    recognition.onresult = (event) => {
      callbacksRef.current.onTranscript(
        Array.from(event.results, (result) => result[0].transcript).join(''),
        sessionLocale,
      )
    }
    recognition.onerror = (event) => {
      const dictationError = toDictationError(event.error)
      setError(dictationError)
      if (dictationError === 'unavailable') {
        callbacksRef.current.onUnavailable()
      }
    }
    recognition.onend = () => {
      recognitionRef.current = null
      setPhase('idle')
    }
    recognitionRef.current = recognition
    setPhase('starting')
    recognition.start()
  }, [setPhase])

  // Stops listening. The last results still go to `onTranscript`, then the
  // session ends.
  const stop = React.useCallback(() => {
    if (phaseRef.current === 'listening') {
      recognitionRef.current?.stop()
      setPhase('finishing')
    }
  }, [setPhase])

  // Turns off the microphone when the composer goes away.
  React.useEffect(() => abort, [abort])

  return {
    phase,
    // From 'audiostart' until the session ends.
    isRecording: phase === 'listening' || phase === 'finishing',
    isFinishing: phase === 'finishing',
    error,
    start,
    stop,
    abort,
  }
}
