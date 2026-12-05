// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { BraveSettingsAdBlockOnlyModeAlertElement } from './ad_block_only_mode_alert.js'

export function getHtml(this: BraveSettingsAdBlockOnlyModeAlertElement) {
  return html`<!--_html_template_start_-->
    ${this.isAdBlockOnlyModeEnabled_
      ? html`
          <div class="alert-container">
            <leo-alert type="info" hideIcon="true">
              <div class="alert-title">$i18n{adBlockOnlyModeAlertTitle}</div>
              <div class="alert-content">$i18n{adBlockOnlyModeAlertDesc}</div>
              <div slot="actions">
                <leo-button
                  @click="${this.onTurnOffAdBlockOnlyModeClick_}"
                  class="alert-button"
                >
                  $i18n{adBlockOnlyModeAlertTurnOffButton}
                </leo-button>
              </div>
            </leo-alert>
          </div>
        `
      : nothing}
    <!--_html_template_end_-->`
}
