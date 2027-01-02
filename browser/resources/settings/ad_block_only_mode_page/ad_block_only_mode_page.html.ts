// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { BraveSettingsAdBlockOnlyModePageElement } from './ad_block_only_mode_page.js'

export function getHtml(this: BraveSettingsAdBlockOnlyModePageElement) {
  return html`<!--_html_template_start_-->
    <settings-section page-title="$i18n{adBlockOnlyMode}">
      <div class="settings-box first">
        <div class="flex-center">
          <div class="label secondary shields-lite-description">
            <p>$i18nRaw{adBlockOnlyModeDesc}</p>
          </div>
        </div>
      </div>
      <settings-toggle-button
        class="cr-row"
        pref-key="brave.shields.adblock_only_mode_enabled"
        label="$i18n{adBlockOnlyModeLabel}"
      >
      </settings-toggle-button>
    </settings-section>
    <!--_html_template_end_-->`
}
