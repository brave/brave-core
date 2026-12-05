// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SiteSettingsSolanaElement } from './site_settings_solana.js'

export function getHtml(this: SiteSettingsSolanaElement) {
  return html`<!--_html_template_start_-->
    <settings-subpage page-title="$i18n{siteSettingsSolana}">
      <settings-category-default-radio-group
        id="solanaDefault"
        .category="${this.contentSettingsTypesEnum_.SOLANA}"
        ask-option-label="$i18n{siteSettingsSolanaAsk}"
        ask-option-icon="solana-on"
        block-option-label="$i18n{siteSettingsSolanaBlock}"
        block-option-icon="solana-off"
      >
      </settings-category-default-radio-group>
      <category-setting-exceptions
        id="solanaExceptions"
        .category="${this.contentSettingsTypesEnum_.SOLANA}"
        allow-header="$i18n{siteSettingsAllow}"
        block-header="$i18n{siteSettingsBlock}"
        read-only-list
      >
      </category-setting-exceptions>
    </settings-subpage>
    <!--_html_template_end_-->`
}
