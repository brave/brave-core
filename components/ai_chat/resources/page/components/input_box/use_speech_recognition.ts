/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as React from 'react'

// The TypeScript DOM typings do not declare the Web Speech API yet.
type AvailabilityStatus =
  | 'unavailable'
  | 'downloadable'
  | 'downloading'
  | 'available'

interface SpeechRecognitionOptions {
  langs: string[]
  processLocally: boolean
  quality: string
}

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
    SpeechRecognition?: {
      new (): SpeechRecognitionInstance
      available?: (
        options: SpeechRecognitionOptions,
      ) => Promise<AvailabilityStatus>
    }
  }
}

// Whether the model on the device serves `locale`. The browser does not mask
// this for chrome:// pages, so it is true without `install()`. It is false
// until the user turns on On-device speech recognition in Settings and the
// model downloads.
async function isLocaleAvailable(locale: string): Promise<boolean> {
  try {
    const status = await window.SpeechRecognition?.available?.({
      langs: [locale],
      processLocally: true,
      quality: 'dictation',
    })
    return status === 'available'
  } catch {
    return false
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
    case 'service-not-allowed':
    case 'audio-capture':
      return 'mic-unavailable'
    case 'no-speech':
      return 'no-speech'
    // A processLocally session gets this when the model is no longer there.
    case 'language-not-supported':
      return 'unavailable'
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
  // The full transcript so far. It can still come after `stop()`.
  onTranscript: (transcript: string) => void
}

// Dictation on Brave's on-device speech recognition, in one of `locales`.
// With `isEnabled` false, it does nothing and `availableLocales` stays empty.
export function useSpeechRecognition(
  isEnabled: boolean,
  locales: string[],
  callbacks: SpeechRecognitionCallbacks,
) {
  const [availableLocales, setAvailableLocales] = React.useState<string[]>([])
  const [phase, setPhaseState] = React.useState<DictationPhase>('idle')
  const [error, setError] = React.useState<DictationError | null>(null)
  // For the event handlers, which run between renders.
  const phaseRef = React.useRef<DictationPhase>('idle')
  const recognitionRef = React.useRef<SpeechRecognitionInstance | null>(null)
  const callbacksRef = React.useRef(callbacks)
  callbacksRef.current = callbacks
  // Only the last check sets `availableLocales`.
  const lastCheckRef = React.useRef(0)

  const setPhase = React.useCallback((next: DictationPhase) => {
    phaseRef.current = next
    setPhaseState(next)
  }, [])

  // A string, so that a new array with the same locales does not check again.
  const localesKey = locales.join(',')
  const refreshAvailability = React.useCallback(async () => {
    const check = ++lastCheckRef.current
    const tags = localesKey ? localesKey.split(',') : []
    const isAvailable = await Promise.all(tags.map(isLocaleAvailable))
    if (check === lastCheckRef.current) {
      setAvailableLocales(tags.filter((_, i) => isAvailable[i]))
    }
  }, [localesKey])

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

  // Starts a session in `locale`, one of `availableLocales`.
  const start = React.useCallback(
    (locale: string) => {
      if (phaseRef.current !== 'idle') {
        return
      }
      setError(null)
      const recognition = new window.SpeechRecognition!()
      recognition.lang = locale
      recognition.processLocally = true
      recognition.quality = 'dictation'
      recognition.continuous = true
      recognition.interimResults = true
      // Brave's engine holds the audio until its worker is ready, so the
      // microphone records from 'audiostart' on.
      recognition.onaudiostart = () => {
        callbacksRef.current.onStart()
        setPhase('listening')
      }
      recognition.onresult = (event) => {
        callbacksRef.current.onTranscript(
          Array.from(event.results, (result) => result[0].transcript).join(''),
        )
      }
      recognition.onerror = (event) => {
        const dictationError = toDictationError(event.error)
        setError(dictationError)
        if (dictationError === 'unavailable') {
          refreshAvailability()
        }
      }
      recognition.onend = () => {
        recognitionRef.current = null
        setPhase('idle')
      }
      recognitionRef.current = recognition
      setPhase('starting')
      recognition.start()
    },
    [refreshAvailability, setPhase],
  )

  // Stops listening. The last results still go to `onTranscript`, then the
  // session ends.
  const stop = React.useCallback(() => {
    if (phaseRef.current === 'listening') {
      recognitionRef.current?.stop()
      setPhase('finishing')
    }
  }, [setPhase])

  React.useEffect(() => {
    if (!isEnabled) {
      return
    }
    refreshAvailability()
    // The user can turn on the model in Settings while Leo is open.
    window.addEventListener('focus', refreshAvailability)
    return () => window.removeEventListener('focus', refreshAvailability)
  }, [isEnabled, refreshAvailability])

  // Turns off the microphone when the composer goes away.
  React.useEffect(() => abort, [abort])

  return {
    // The `locales` that the model on the device serves, in their order.
    availableLocales,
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
