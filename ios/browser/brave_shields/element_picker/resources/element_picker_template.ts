// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {
  elementPickerCardMarkup,
  elementPickerCardShadowLayoutStyle,
  elementPickerCardStyle,
} from '//brave/components/cosmetic_filters/resources/data/element_picker_card_template.js'
import {
  elementPickerOverlayMarkup,
  elementPickerOverlayStyle,
} from '//brave/components/cosmetic_filters/resources/data/element_picker_overlay_template.js'

// Overlay and card in a single shadow root, since iOS renders both in the
// page.
export const elementPickerTemplate: string = /* HTML */ `
  <style>
    ${elementPickerCardStyle}
    ${elementPickerOverlayStyle}
    ${elementPickerCardShadowLayoutStyle}
  </style>
  ${elementPickerOverlayMarkup} ${elementPickerCardMarkup}
`
