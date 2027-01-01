// Copyright (c) 2027 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { act, render, screen } from '@testing-library/react'

// Components
import { AddMemo } from './add_memo'

// The Zcash memo limit is 512 bytes of UTF-8, not 512 characters.
describe('AddMemo', () => {
  const renderOpenMemo = (memoText: string) => {
    const { container } = render(
      <AddMemo
        memoText={memoText}
        onUpdateMemoText={() => {}}
      />,
    )
    // A leo-button only responds to clicks on the button in its shadow root.
    act(() => {
      container
        .querySelector('leo-button')!
        .shadowRoot!.querySelector('button')!
        .click()
    })
    return container.querySelector('leo-input') as HTMLElement & {
      showErrors: boolean
    }
  }

  it.each([
    // [name, memo, UTF-8 bytes, is over the limit]
    ['512 ASCII characters', 'a'.repeat(512), 512, false],
    ['513 ASCII characters', 'a'.repeat(513), 513, true],
    [
      'multi-byte text of exactly 512 bytes',
      '界'.repeat(170) + 'ab',
      512,
      false,
    ],
    ['multi-byte text of 513 bytes', '界'.repeat(171), 513, true],
  ])('counts bytes for %s', (_, memoText, byteLength, isTooLong) => {
    const input = renderOpenMemo(memoText)

    expect(screen.getByText(`${byteLength}/512`)).toBeInTheDocument()
    expect(input.showErrors).toBe(isTooLong)
  })
})
