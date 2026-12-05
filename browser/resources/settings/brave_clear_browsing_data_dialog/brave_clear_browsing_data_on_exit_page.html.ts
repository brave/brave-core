/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsBraveClearBrowsingDataOnExitPageElement } from './brave_clear_browsing_data_on_exit_page.js'

export function getHtml(this: SettingsBraveClearBrowsingDataOnExitPageElement) {
  return html`<!--_html_template_start_-->
    <div id="checkboxContainer">
      ${this.browsingDataTypeOptionsList_.map(
        (item) => html`
          <settings-checkbox pref-key="${item.prefKey}" no-set-pref>
            <div class="checkbox-title">${item.label}</div>
          </settings-checkbox>
        `
      )}
    </div>
    <!--_html_template_end_-->`
}
