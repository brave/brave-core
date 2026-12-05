// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SiteSettingsCardanoElement } from './site_settings_cardano.js'

export function getHtml(this: SiteSettingsCardanoElement) {
  return html`<!--_html_template_start_-->
    <settings-subpage page-title="$i18n{siteSettingsCardano}">
      <settings-category-default-radio-group
        id="cardanoDefault"
        .category="${this.contentSettingsTypesEnum_.CARDANO}"
        ask-option-label="$i18n{siteSettingsCardanoAsk}"
        ask-option-icon="cardano-on"
        block-option-label="$i18n{siteSettingsCardanoBlock}"
        block-option-icon="cardano-off"
      >
      </settings-category-default-radio-group>
      <category-setting-exceptions
        id="cardanoExceptions"
        .category="${this.contentSettingsTypesEnum_.CARDANO}"
        allow-header="$i18n{siteSettingsAllow}"
        block-header="$i18n{siteSettingsBlock}"
        read-only-list
      >
      </category-setting-exceptions>
    </settings-subpage>
    <!--_html_template_end_-->`
}
