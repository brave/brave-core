// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveExtensionsPageIndexElement} from './brave_extensions_page_index.js'

export function getHtml(this: SettingsBraveExtensionsPageIndexElement) {
  return html`<!--_html_template_start_-->
<cr-view-manager id="viewManager" class="cr-centered-card-container"
  ?show-all="${this.shouldShowAll}">

  <settings-brave-default-extensions-page
    id="extensions"
    slot="view">
  </settings-brave-default-extensions-page>

  <brave-extensions-manifest-v2-subpage
    id="manageV2Extensions"
    slot="view"
    data-parent-view-id="extensions">
  </brave-extensions-manifest-v2-subpage>
</cr-view-manager>
<!--_html_template_end_-->`
}
