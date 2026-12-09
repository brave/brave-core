// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { act, render, screen } from '@testing-library/react'
import DictationRecorder from './dictation_recorder'

describe('DictationRecorder', () => {
  it('counts the seconds since it showed', () => {
    jest.useFakeTimers()
    render(
      <DictationRecorder
        isFinishing={false}
        onCancel={jest.fn()}
        onDone={jest.fn()}
      />,
    )
    expect(screen.getByRole('timer')).toHaveTextContent('00:00')

    act(() => jest.advanceTimersByTime(65000))

    expect(screen.getByRole('timer')).toHaveTextContent('01:05')
    jest.useRealTimers()
  })
})
