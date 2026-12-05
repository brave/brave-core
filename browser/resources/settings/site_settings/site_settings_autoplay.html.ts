// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SiteSettingsAutoplayElement } from './site_settings_autoplay.js'

export function getHtml(this: SiteSettingsAutoplayElement) {
  return html`<!--_html_template_start_-->
    <settings-subpage page-title="$i18n{siteSettingsAutoplay}">
      <settings-category-default-radio-group
        id="autoplayDefault"
        .category="${this.contentSettingsTypesEnum_.AUTOPLAY}"
        allow-option-label="$i18n{siteSettingsAutoplayAllow}"
        allow-option-icon="autoplay-on"
        block-option-label="$i18n{siteSettingsAutoplayBlock}"
        block-option-icon="autoplay-off"
      >
      </settings-category-default-radio-group>
      <category-setting-exceptions
        id="autoplayExceptions"
        .category="${this.contentSettingsTypesEnum_.AUTOPLAY}"
        allow-header="$i18n{siteSettingsAllow}"
        block-header="$i18n{siteSettingsBlock}"
      >
      </category-setting-exceptions>
    </settings-subpage>
    <!--_html_template_end_-->`
}
