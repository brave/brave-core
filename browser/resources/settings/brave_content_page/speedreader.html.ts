// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsBraveContentSpeedreaderElement } from './speedreader.js'

export function getHtml(this: SettingsBraveContentSpeedreaderElement) {
  return html`<!--_html_template_start_-->
    <settings-section
      id="speedreader"
      page-title="$i18n{speedreaderSettingLabel}"
    >
      <settings-toggle-button
        class="cr-row first"
        id="speedreaderFeature"
        pref-key="brave.speedreader.feature_enabled"
        label="$i18n{speedreaderFeatureLabel}"
        sub-label="$i18n{speedreaderFeatureSubLabel}"
        learn-more-url="$i18n{speedreaderLearnMoreURL}"
        ?hidden="${this.isSpeedreaderFeatureManaged_(this.featureEnabledPref_)}"
      >
      </settings-toggle-button>

      ${this.featureEnabledPref_?.value
        ? html`
            <settings-toggle-button
              class="cr-row continuation"
              id="speedreaderEnabledForAllReadableSites"
              pref-key="brave.speedreader.enabled_for_all_sites"
              label="$i18n{speedreaderEnabledForAllReadableSitesLabel}"
              sub-label="$i18n{speedreaderEnabledForAllReadableSitesSubLabel}"
            >
            </settings-toggle-button>
          `
        : nothing}
    </settings-section>
    <!--_html_template_end_-->`
}
