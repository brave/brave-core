// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {
  findTemplates,
  mangle,
  mangleAll,
  type HTMLTemplateTags,
} from 'lit_mangler'

// <settings-live-caption> only renders behind a
// `${this.enableLiveCaption_ ? html`...` : ''}` ternary that only exists in
// the Mac/Windows build of this file -- the surrounding
// if-expr block is stripped entirely on other platforms by if-expr
// preprocessing, which runs before this mangler. We only mangle when a match
// exists, since mangleAll throws on platforms where the ternary doesn't exist.

const hasLiveCaption = (t: HTMLTemplateTags) =>
  t.text.includes('settings-live-caption')

if ([...findTemplates(hasLiveCaption)].length > 0) {
  mangleAll((element) => { element.textContent = '' }, hasLiveCaption)
}

mangle((root) => {
  // #captions opens the system captions dialog (Mac/Win) or routes to the
  // Captions subpage (Linux); present on every desktop platform Brave ships.
  const captions = root.getElementById('captions')
  if (!captions) {
    throw new Error(`[Settings] Accessibility page: couldn't find #captions`)
  }
  captions.remove()

  // We don't support this service.
  const imageLabelsToggle = root.querySelector(
    'settings-toggle-button[pref-key="settings.a11y.enable_accessibility_image_labels"]')
  if (!imageLabelsToggle) {
    throw new Error(
      `[Settings] Accessibility page: couldn't find image labels toggle`)
  }
  imageLabelsToggle.remove()

  // Brave's own settings go after caret browsing, with other input options.
  const caretBrowsingToggle = root.querySelector(
    'settings-toggle-button[pref-key="settings.a11y.caretbrowsing.enabled"]')
  if (!caretBrowsingToggle) {
    throw new Error(
      `[Settings] Accessibility page: couldn't find caret browsing toggle`)
  }
  caretBrowsingToggle.insertAdjacentHTML(
    'afterend',
    `<settings-toggle-button class="hr"
        pref-key="brave.tabs.double_click_close_tab_enabled"
        label="$i18n{SETTINGS_ACCESSIBILITY_DOUBLE_CLICK_CLOSE_TAB}">
     </settings-toggle-button>`)
})
