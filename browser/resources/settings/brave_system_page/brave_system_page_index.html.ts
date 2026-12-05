// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsBraveSystemPageIndexElement } from './brave_system_page_index.js'

export function getHtml(this: SettingsBraveSystemPageIndexElement) {
  return html`<!--_html_template_start_-->
    <cr-view-manager
      id="viewManager"
      class="cr-centered-card-container"
      ?show-all="${this.shouldShowAll}"
    >
      <settings-system-page id="system" slot="view"></settings-system-page>

      <if expr="enable_brave_vpn_wireguard">
        ${this.showVPNPage_
          ? html`
              <settings-brave-vpn-page id="vpn" slot="view">
              </settings-brave-vpn-page>
            `
          : nothing}
      </if>

      <settings-memory-page slot="view" id="memory"></settings-memory-page>

      ${this.showBatterySettings_
        ? html`
            <settings-battery-page slot="view" id="battery">
            </settings-battery-page>
          `
        : nothing}
      ${this.showShortcutsPage_
        ? html`
            <settings-brave-shortcuts-page
              id="shortcuts"
              slot="view"
              data-parent-view-id="system"
            >
            </settings-brave-shortcuts-page>
          `
        : nothing}
      ${this.showOriginOnboarding_
        ? html`
            <settings-brave-origin-onboarding id="origin-onboarding" slot="view">
            </settings-brave-origin-onboarding>
          `
        : nothing}
    </cr-view-manager>
    <!--_html_template_end_-->`
}
