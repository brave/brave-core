// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SiteSettingsBraveAiElement } from './site_settings_brave_ai.js'

export function getHtml(this: SiteSettingsBraveAiElement) {
  return html`<!--_html_template_start_-->
    <settings-subpage page-title="$i18n{siteSettingsBraveOpenAIChat}">
      <settings-category-default-radio-group
        id="braveAIChatDefault"
        .category="${this.contentSettingsTypesEnum_.BRAVE_OPEN_AI_CHAT}"
        ask-option-label="$i18n{siteSettingsBraveOpenAIChatAsk}"
        ask-option-icon="user"
        block-option-label="$i18n{siteSettingsBraveOpenAIChatBlock}"
        block-option-icon="user-off"
      >
      </settings-category-default-radio-group>
      <category-setting-exceptions
        id="braveAIChatExceptions"
        .category="${this.contentSettingsTypesEnum_.BRAVE_OPEN_AI_CHAT}"
        allow-header="$i18n{siteSettingsAllow}"
        block-header="$i18n{siteSettingsBlock}"
        read-only-list
      >
      </category-setting-exceptions>
    </settings-subpage>
    <!--_html_template_end_-->`
}
