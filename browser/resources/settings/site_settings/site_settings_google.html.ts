// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SiteSettingsGoogleElement } from './site_settings_google.js'

export function getHtml(this: SiteSettingsGoogleElement) {
  return html`<!--_html_template_start_-->
    <settings-subpage page-title="$i18n{siteSettingsGoogleSignIn}">
      <settings-category-default-radio-group
        id="googleSignInDefault"
        .category="${this.contentSettingsTypesEnum_.GOOGLE_SIGN_IN}"
        ask-option-label="$i18n{siteSettingsGoogleSignInAsk}"
        ask-option-icon="user"
        block-option-label="$i18n{siteSettingsGoogleSignInBlock}"
        block-option-icon="user-off"
      >
      </settings-category-default-radio-group>
      <category-setting-exceptions
        id="googleSignInExceptions"
        .category="${this.contentSettingsTypesEnum_.GOOGLE_SIGN_IN}"
        allow-header="$i18n{siteSettingsGoogleSignInAllowExceptions}"
        block-header="$i18n{siteSettingsGoogleSignInBlockExceptions}"
      >
      </category-setting-exceptions>
    </settings-subpage>
    <!--_html_template_end_-->`
}
