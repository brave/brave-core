/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsBraveDataCollectionPageElement } from './brave_data_collection_page.js'

export function getHtml(this: SettingsBraveDataCollectionPageElement) {
  return html`<!--_html_template_start_-->
    <settings-section page-title="$i18n{braveDataCollection}">
      ${!this.isP3AEnabledManaged_
        ? html`
            <settings-toggle-button
              id="p3aEnabled"
              class="cr-row"
              .checked="${this.p3aEnabled_}"
              label="$i18n{p3aEnableTitle}"
              sub-label="$i18n{p3aEnabledDesc}"
              @settings-boolean-control-change="${this.onP3ASettingsBooleanControlChange_}"
            >
            </settings-toggle-button>
          `
        : nothing}
      ${!this.isStatsReportingEnabledManaged_
        ? html`
            <settings-toggle-button
              id="statsUsagePingEnabled"
              class="cr-row"
              .checked="${this.statsUsagePingEnabled_}"
              label="$i18n{statsUsagePingEnabledTitle}"
              sub-label="$i18n{statsUsagePingEnabledDesc}"
              @settings-boolean-control-change="${this.onStatsUsagePingSettingsBooleanControlChange_}"
            >
            </settings-toggle-button>
          `
        : nothing}
      <settings-toggle-button
        id="metricsReportingControl"
        class="hr"
        .checked="${this.metricsReportingEnabled_}"
        ?disabled="${this.isMetricsReportingManaged_}"
        label="$i18n{enablePersonalizationLogging}"
        sub-label="$i18n{enablePersonalizationLoggingDesc}"
        @settings-boolean-control-change="${this.onMetricsReportingSettingsBooleanControlChange_}"
      >
        ${this.showRestartForMetricsReporting_
          ? html`
              <cr-button
                @click="${this.onRestartClick_}"
                id="restart"
                slot="more-actions"
              >
                $i18n{restart}
              </cr-button>
            `
          : nothing}
      </settings-toggle-button>
      <if expr="enable_brave_ads">
        ${this.showSponsoredAdsEnabledToggle_
          ? html`
              <settings-toggle-button
                id="sponsoredAdsEnabled"
                class="hr"
                pref-key="brave.brave_ads.sponsored.enabled"
                label="$i18n{sponsoredAdsEnabledTitle}"
                sub-label="$i18n{sponsoredAdsEnabledDesc}"
                learn-more-url="$i18n{sponsoredAdsLearnMoreURL}"
              >
              </settings-toggle-button>
            `
          : nothing}
      </if>
    </settings-section>
    <!--_html_template_end_-->`
}
