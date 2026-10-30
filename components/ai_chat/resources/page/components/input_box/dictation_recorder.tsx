// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import Button from '@brave/nala/react/button'
import Icon from '@brave/nala/react/icon'
import * as React from 'react'
import { getLocale } from '$web-common/locale'
import styles from './dictation_recorder.module.scss'

// Bar heights in px, from the design. The bars only animate: the Web Speech
// API gives no audio level.
const WAVEFORM_BAR_HEIGHTS = [
  20, 12, 16, 10, 14, 20, 10, 14, 12, 18, 10, 20, 12, 14, 10, 18, 12, 16, 10,
  20, 14, 12, 18, 20,
]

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

// Takes the place of the composer while the microphone records.
export default function DictationRecorder(props: {
  // After done, until the last words came.
  isFinishing: boolean
  onCancel: () => void
  onDone: () => void
}) {
  return (
    <div
      className={styles.recorder}
      role='group'
      aria-label={getLocale(S.AI_CHAT_DICTATION_RECORDING_LABEL)}
      data-testid='dictation-recorder'
    >
      <div className={styles.status}>
        <span className={styles.recordingDot} />
        <span
          className={styles.timer}
          role='timer'
          data-testid='dictation-timer'
        >
          {useElapsedTime()}
        </span>
        <div
          className={styles.waveform}
          aria-hidden
        >
          {WAVEFORM_BAR_HEIGHTS.map((height, i) => (
            <span
              key={i}
              style={{ height }}
            />
          ))}
        </div>
      </div>
      <div className={styles.actions}>
        <Button
          fab
          kind='filled'
          className={styles.cancelButton}
          onClick={props.onCancel}
          title={getLocale(S.AI_CHAT_DICTATION_DISCARD_BUTTON_LABEL)}
          data-testid='dictation-cancel-button'
        >
          <Icon
            className={styles.cancelIcon}
            name='stop-filled'
          />
        </Button>
        <Button
          fab
          kind='filled'
          className={styles.doneButton}
          onClick={props.onDone}
          isLoading={props.isFinishing}
          title={getLocale(S.AI_CHAT_DICTATION_DONE_BUTTON_LABEL)}
          data-testid='dictation-done-button'
        >
          <Icon name='check-normal' />
        </Button>
      </div>
    </div>
  )
}
