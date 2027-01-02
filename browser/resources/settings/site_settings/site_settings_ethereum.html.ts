// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SiteSettingsEthereumElement } from './site_settings_ethereum.js'

export function getHtml(this: SiteSettingsEthereumElement) {
  return html`<!--_html_template_start_-->
    <settings-subpage page-title="$i18n{siteSettingsEthereum}">
      <settings-category-default-radio-group
        id="ethereumDefault"
        .category="${this.contentSettingsTypesEnum_.ETHEREUM}"
        ask-option-label="$i18n{siteSettingsEthereumAsk}"
        ask-option-icon="ethereum-on"
        block-option-label="$i18n{siteSettingsEthereumBlock}"
        block-option-icon="ethereum-off"
      >
      </settings-category-default-radio-group>
      <category-setting-exceptions
        id="ethereumExceptions"
        .category="${this.contentSettingsTypesEnum_.ETHEREUM}"
        allow-header="$i18n{siteSettingsAllow}"
        block-header="$i18n{siteSettingsBlock}"
        read-only-list
      >
      </category-setting-exceptions>
    </settings-subpage>
    <!--_html_template_end_-->`
}
