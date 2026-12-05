// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsPinShortcutPageElement } from './pin_shortcut_page.js'

export function getHtml(this: SettingsPinShortcutPageElement) {
  return html`<!--_html_template_start_-->
    <if expr="enable_pin_shortcut">
      ${this.pinned_
        ? html`
            <div class="cr-row">
              <div class="flex cr-padded-text">$i18n{shortcutPinned}</div>
            </div>
          `
        : html`
            <div class="cr-row">
              <div class="flex cr-padded-text">
                <div>$i18n{canPinShortcut}</div>
                <if expr="is_win">
                  <div class="secondary">$i18n{pinShortcutSublabel}</div>
                </if>
              </div>
              <div class="separator"></div>
              <cr-button @click="${this.onPinShortcutClick_}">
                $i18n{pinShortcut}
              </cr-button>
            </div>
          `}
    </if>
    <!--_html_template_end_-->`
}
