// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { getLocaleNames } from './dictation_locale_menu'

describe('getLocaleNames', () => {
  it('names each locale in the UI language and in its own, English first', () => {
    const items = getLocaleNames(['de-DE', 'es-ES', 'es-US', 'en-US'], 'en')

    // A region only for variants. es-US serves all Latin American Spanish.
    expect(
      items.map(({ locale, name, nativeName }) => [locale, name, nativeName]),
    ).toEqual([
      ['en-US', 'English', undefined],
      ['de-DE', 'German', 'Deutsch'],
      ['es-US', 'Spanish (Latin America)', 'Español (Latinoamérica)'],
      ['es-ES', 'Spanish (Spain)', 'Español (España)'],
    ])
  })
})
