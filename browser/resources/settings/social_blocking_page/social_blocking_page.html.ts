// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsSocialBlockingPageElement } from './social_blocking_page.js'

export function getHtml(this: SettingsSocialBlockingPageElement) {
  return html`<!--_html_template_start_-->
    <settings-section id="socialBlocking" page-title="$i18n{socialBlocking}">
      ${!this.isGoogleSignInFeatureEnabled_
        ? html`
            <settings-toggle-button
              id="googleLoginControlType"
              class="cr-row first"
              pref-key="brave.google_login_default"
              label="$i18n{googleLoginControlLabel}"
              learn-more-url="$i18n{googleLoginLearnMoreURL}"
            >
            </settings-toggle-button>
          `
        : nothing}
      <settings-toggle-button
        id="fbEmbedControlType"
        class="cr-row"
        pref-key="brave.shields.fb_embed_default"
        label="$i18n{fbEmbedControlLabel}"
      >
      </settings-toggle-button>
      <settings-toggle-button
        id="twitterEmbedControlType"
        class="cr-row"
        pref-key="brave.shields.twitter_embed_default"
        label="$i18n{twitterEmbedControlLabel}"
      >
      </settings-toggle-button>
      <settings-toggle-button
        id="linkedInEmbedControlType"
        class="cr-row"
        pref-key="brave.shields.linkedin_embed_default"
        label="$i18n{linkedInEmbedControlLabel}"
      >
      </settings-toggle-button>
    </settings-section>
    <!--_html_template_end_-->`
}
