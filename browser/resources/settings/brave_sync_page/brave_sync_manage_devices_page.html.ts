// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsBraveSyncManageDevicesPageElement } from './brave_sync_manage_devices_page.js'

export function getHtml(this: SettingsBraveSyncManageDevicesPageElement) {
  return html`<!--_html_template_start_-->
<settings-section
  page-title="$i18n{braveSync}">
  <cr-link-row
    id="brave-sync-setup"
    label="${this.label}"
    @click="${this.onSyncClick_}"
    role-description="$i18n{subpageArrowRoleDescription}">
  </cr-link-row>
</settings-section>
<!--_html_template_end_-->`
}
