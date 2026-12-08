// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { mangle, mangleAll } from 'lit_mangler'

// <settings-live-caption> only renders behind a
// `${this.enableLiveCaption_ ? html`...` : ''}` ternary that only exists in
// the Mac/Windows `if expr` block of this file. mangleAll (rather than
// mangle) is used so this keeps working should that block go away.

mangleAll(
  (element) => {
    element.textContent = ''
  },
  (t) => t.text.includes('settings-live-caption'),
)

mangle((root) => {
  // #captions opens the system captions dialog (Mac/Win) or routes to the
  // Captions subpage (Linux); present on every desktop platform Brave ships.
  // Each platform has its own copy in an `if expr` block, all of which are
  // still in the template when it is mangled, so every copy is removed.
  const captions = root.querySelectorAll('#captions')
  if (!captions.length) {
    throw new Error(`[Settings] Accessibility page: couldn't find #captions`)
  }
  captions.forEach((element) => element.remove())

  // We don't support this service.
  const imageLabelsToggle = root.querySelector(
    'settings-toggle-button[pref-key="settings.a11y.enable_accessibility_image_labels"]',
  )
  if (!imageLabelsToggle) {
    throw new Error(
      `[Settings] Accessibility page: couldn't find image labels toggle`,
    )
  }
  imageLabelsToggle.remove()
})
