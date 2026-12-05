// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsBraveVpnPageElement } from './brave_vpn_page.js'

export function getHtml(this: SettingsBraveVpnPageElement) {
  return html`<!--_html_template_start_-->
    <if expr="enable_brave_vpn_wireguard">
      <settings-section page-title="$i18n{vpnPageTitle}">
        <settings-vpn-page>
          <settings-toggle-button
            id="toggleWireguardButton"
            pref-key="brave.brave_vpn.wireguard_enabled"
            label="$i18n{useWireguardLabel}"
            sub-label="${this.toggleWireguardSubLabel_}"
            ?disabled="${this.braveVpnConnected_}"
          >
          </settings-toggle-button>

          <if expr="is_win">
            <settings-toggle-button
              id="toggleShowInSystemTray"
              .checked="${this.showInSystemTray_}"
              label="$i18n{showInSystemTrayWindows}"
              @settings-boolean-control-change="${this.onShowInSystemTraySettingsBooleanControlChange_}"
              sub-label="$i18n{showInSystemTrayWindowsSubLabel}"
            >
            </settings-toggle-button>
          </if>
        </settings-vpn-page>
      </settings-section>
    </if>
    <!--_html_template_end_-->`
}
