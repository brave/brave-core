// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {
  elementPickerCardMarkup,
  elementPickerCardShadowLayoutStyle,
  elementPickerCardStyle,
} from './element_picker_card_template'
import {
  elementPickerOverlayMarkup,
  elementPickerOverlayStyle,
} from './element_picker_overlay_template'

// Overlay and card in a single shadow root, for platforms that render both in
// the page. Chromium renders the card in its own subframe and uses the two
// halves separately. Kept as a module so both the webpack and rollup builds
// can consume it without a raw-text loader.
export const elementPickerTemplate: string = /* HTML */ `
  <style>
    ${elementPickerCardStyle}
    ${elementPickerOverlayStyle}
    ${elementPickerCardShadowLayoutStyle}
  </style>
  ${elementPickerOverlayMarkup} ${elementPickerCardMarkup}
`
