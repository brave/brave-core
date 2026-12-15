// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Button from '@brave/nala/react/button'
import Icon from '@brave/nala/react/icon'
import * as React from 'react'
import { getLocale } from '$web-common/locale'
import styles from './dictation_recorder.module.scss'

// Bar heights in px, from the design. The bars keep these heights when the
// user prefers reduced motion.
const WAVEFORM_BAR_HEIGHTS = [
  20, 22, 15, 15, 16, 22, 14, 14, 13, 22, 16, 19, 13, 10, 21, 11, 16, 15, 19,
  20,
]

// As in Ask Brave, each bar takes one of these heights at random every
// 200 ms. The Web Speech API gives no audio level.
const WAVEFORM_HEIGHTS = [8, 12, 14, 16, 20, 22]
const WAVEFORM_INTERVAL_MS = 200

// Whole seconds since mount, as mm:ss.
function useElapsedTime() {
  const [startedAt] = React.useState(Date.now)
  const [seconds, setSeconds] = React.useState(0)
  React.useEffect(() => {
    const timer = setInterval(() => {
      setSeconds(Math.floor((Date.now() - startedAt) / 1000))
    }, 250)
    return () => clearInterval(timer)
  }, [startedAt])
  const pad = (n: number) => String(n).padStart(2, '0')
  return `${pad(Math.floor(seconds / 60))}:${pad(seconds % 60)}`
}

function Waveform() {
  const [heights, setHeights] = React.useState(WAVEFORM_BAR_HEIGHTS)
  React.useEffect(() => {
    if (window.matchMedia('(prefers-reduced-motion: reduce)').matches) {
      return
    }
    const timer = setInterval(() => {
      setHeights((current) =>
        current.map(
          () =>
            WAVEFORM_HEIGHTS[
              Math.floor(Math.random() * WAVEFORM_HEIGHTS.length)
            ],
        ),
      )
    }, WAVEFORM_INTERVAL_MS)
    return () => clearInterval(timer)
  }, [])
  return (
    <div
      className={styles.waveform}
      aria-hidden
    >
      {heights.map((height, i) => (
        <span
          key={i}
          style={{ height }}
        />
      ))}
    </div>
  )
}

// Takes the place of the composer while the microphone records.
export default function DictationRecorder(props: {
  // After done, until the last words came.
  isFinishing: boolean
  onCancel: () => void
  onDone: () => void
}) {
  const elapsedTime = useElapsedTime()
  const cancelLabel = getLocale(S.CHAT_UI_CANCEL_BUTTON_LABEL)
  const doneLabel = getLocale(S.AI_CHAT_DICTATION_DONE_BUTTON_LABEL)
  return (
    <div data-testid='dictation-recorder'>
      <div className={styles.status}>
        <span className={styles.recordingDot} />
        <span
          className={styles.timer}
          role='timer'
        >
          {elapsedTime}
        </span>
        <Waveform />
      </div>
      <div className={styles.actions}>
        {/* The title of a nala Button is only a tooltip. The title of the
            Icon gives the button its accessible name. */}
        <Button
          fab
          kind='plain-faint'
          className={styles.cancelButton}
          onClick={props.onCancel}
          title={cancelLabel}
          data-testid='dictation-cancel-button'
        >
          <Icon
            name='stop-filled'
            title={cancelLabel}
          />
        </Button>
        <Button
          fab
          kind='filled'
          className={styles.doneButton}
          onClick={props.onDone}
          isLoading={props.isFinishing}
          title={doneLabel}
          data-testid='dictation-done-button'
        >
          <Icon
            name='check-normal'
            title={doneLabel}
          />
        </Button>
      </div>
    </div>
  )
}
