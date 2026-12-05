// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsWalletPageIndexElement } from './wallet_page_index.js'

export function getHtml(this: SettingsWalletPageIndexElement) {
  return html`<!--_html_template_start_-->
<cr-view-manager id="viewManager" class="cr-centered-card-container"
    ?show-all="${this.shouldShowAll}">
  <settings-brave-wallet-page slot="view" id="parent">
  </settings-brave-wallet-page>

  <settings-brave-web3-domains-page id="web3Domains" slot="view">
  </settings-brave-web3-domains-page>

  <settings-wallet-networks-subpage slot="view" id="networks"
      data-parent-view-id="parent">
  </settings-wallet-networks-subpage>
</cr-view-manager>
<!--_html_template_end_-->`
}
