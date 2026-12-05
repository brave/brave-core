// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveSyncPageIndexElement} from './brave_sync_page_index.js'

export function getHtml(this: SettingsBraveSyncPageIndexElement) {
  return html`<!--_html_template_start_-->
<cr-view-manager id="viewManager" class="cr-centered-card-container"
  ?show-all="${this.shouldShowAll}">
  <settings-brave-sync-manage-devices-page
    slot="view"
    id="braveSync"
    .label="${this.syncLabel_()}">
  </settings-brave-sync-manage-devices-page>
  <settings-brave-sync-subpage
    .syncStatus="${this.syncStatus_}"
    .syncLabel="${this.syncLabel_()}"
    slot="view" id="setup"
    data-parent-view-id="braveSync">
  </settings-brave-sync-subpage>
</cr-view-manager>
<!--_html_template_end_-->`
}
