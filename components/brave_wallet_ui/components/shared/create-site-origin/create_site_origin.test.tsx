// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { render } from '@testing-library/react'

import { CreateSiteOrigin } from '.'

const renderOrigin = (originSpec: string, eTldPlusOne: string) => {
  const { container } = render(
    <CreateSiteOrigin originInfo={{ originSpec, eTldPlusOne }} />,
  )
  const root = container.firstElementChild as HTMLElement
  return { text: root.textContent, bold: root.querySelector('span') }
}

describe('CreateSiteOrigin', () => {
  it.each([
    ['https://app.example.com', 'example.com', 'https://app.'],
    [
      'https://app.uniswap.org.niswap.org',
      'niswap.org',
      'https://app.uniswap.org.',
    ],
    ['https://niswap.org.niswap.org:8443', 'niswap.org', 'https://niswap.org.'],
  ])('shows the full origin of %s', (originSpec, eTldPlusOne, prefix) => {
    const { text, bold } = renderOrigin(originSpec, eTldPlusOne)
    expect(text).toBe(originSpec)
    expect(bold).toHaveTextContent(eTldPlusOne)
    expect(bold?.previousSibling?.textContent).toBe(prefix)
  })

  it.each([
    ['https://127.0.0.1:8080', ''],
    ['https://app.example.com', 'other.com'],
  ])('shows %s unformatted', (originSpec, eTldPlusOne) => {
    const { text, bold } = renderOrigin(originSpec, eTldPlusOne)
    expect(text).toBe(originSpec)
    expect(bold).toBeNull()
  })
})
