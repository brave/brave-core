// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { BraveShieldsPageElement } from './default_brave_shields_page.js'

export function getHtml(this: BraveShieldsPageElement) {
  return html`<!--_html_template_start_-->
    <settings-section id="shields" page-title="$i18n{braveShieldsTitle}">
      <div class="settings-box first">
        <div class="flex">
          <div class="label shields-primary-title">
            $i18n{braveShieldsDefaultsSectionTitle}
          </div>
          <div class="label secondary shields-secondary-title">
            <p>$i18n{braveShieldsDefaultsSectionDescription1}</p>
            <p>$i18n{braveShieldsDefaultsSectionDescription2}</p>
            <settings-ad-block-only-mode-alert id="adBlockOnlyModeAlert">
            </settings-ad-block-only-mode-alert>
          </div>
        </div>
      </div>
      <settings-toggle-button
        ?hidden="${this.isShowBraveShieldsInPageInfoEnabled_}"
        class="cr-row"
        pref-key="brave.shields.stats_badge_visible"
        label="$i18n{showStatsBlockedBadgeLabel}"
      >
      </settings-toggle-button>
      <div class="settings-box">
        <div class="start">$i18n{adControlLabel}</div>
        <select
          id="adControlType"
          class="md-select"
          @change="${this.onAdControlChange_}"
          ?disabled="${this.isAdBlockOnlyModeEnabled_}"
        >
          ${this.adControlTypes_.map(
            (item) => html`
              <option
                value="${item.value}"
                .selected="${this.controlEqual_(
                  item.value,
                  this.adControlType_,
                )}"
              >
                ${item.name}
              </option>
            `,
          )}
        </select>
      </div>
      <div ?hidden="${!this.isHttpsByDefaultEnabled_}" class="settings-box">
        <div class="start">$i18n{httpsUpgradeControlLabel}</div>
        <select
          id="httpsUpgradeControlType"
          class="md-select"
          @change="${this.onHttpsUpgradeControlChange_}"
          ?disabled="${this.isAdBlockOnlyModeEnabled_}"
        >
          ${this.httpsUpgradeControlTypes_.map(
            (item) => html`
              <option
                value="${item.value}"
                .selected="${this.controlEqual_(
                  item.value,
                  this.httpsUpgradeControlType_,
                )}"
              >
                ${item.name}
              </option>
            `,
          )}
        </select>
      </div>
      <settings-toggle-button
        id="noScriptControlToggle"
        class="cr-row"
        .checked="${this.isNoScriptEnabled_}"
        label="$i18n{noScriptControlLabel}"
        @settings-boolean-control-change="${this.onNoScriptSettingsBooleanControlChange_}"
        ?disabled="${this.isAdBlockOnlyModeEnabled_}"
      >
      </settings-toggle-button>
      <div ?hidden="${!this.showStrictFingerprintingMode_}" class="settings-box">
        <div class="start">$i18n{fingerprintingControlLabel}</div>
        <select
          id="fingerprintingSelectControlType"
          class="md-select"
          @change="${this.onFingerprintingSelectControlChange_}"
          ?disabled="${this.isAdBlockOnlyModeEnabled_}"
        >
          ${this.fingerprintingControlTypes_.map(
            (item) => html`
              <option
                value="${item.value}"
                .selected="${this.controlEqual_(
                  item.value,
                  this.fingerprintingControlType_,
                )}"
              >
                ${item.name}
              </option>
            `,
          )}
        </select>
      </div>
      <settings-toggle-button
        id="fingerprintingToggleControlType"
        ?hidden="${this.showStrictFingerprintingMode_}"
        class="cr-row"
        .checked="${this.isFingerprintingEnabled_}"
        label="$i18n{fingerprintingControlLabel}"
        @settings-boolean-control-change="${this.onFingerprintingToggleSettingsBooleanControlChange_}"
        ?disabled="${this.isAdBlockOnlyModeEnabled_}"
      >
      </settings-toggle-button>
      <div class="settings-box">
        <div class="start">
          <div class="label">$i18n{cookieControlLabel}</div>
          <div
            class="cr-secondary-text label block-all-cookies-warn"
            ?hidden="${!this.controlEqual_('block', this.cookieControlType_)}"
          >
            <span>$i18nRaw{blockAllCookiesDeprecatedLabel}</span>
          </div>
        </div>
        <select
          id="cookieControlType"
          class="md-select"
          @change="${this.onCookieControlChange_}"
          ?disabled="${this.isAdBlockOnlyModeEnabled_}"
        >
          ${this.cookieControlTypes_.map(
            (item) => html`
              <option
                value="${item.value}"
                .selected="${this.controlEqual_(
                  item.value,
                  this.cookieControlType_,
                )}"
              >
                ${item.name}
              </option>
            `,
          )}
        </select>
      </div>
      <settings-toggle-button
        id="forgetFirstPartyStorageControlType"
        ?hidden="${!this.isForgetFirstPartyStorageFeatureEnabled_}"
        class="cr-row"
        label="$i18n{forgetFirstPartyStorageLabel}"
        sub-label="$i18n{forgetFirstPartyStorageSubLabel}"
        @settings-boolean-control-change="${this.onForgetFirstPartyStorageToggleSettingsBooleanControlChange_}"
        .checked="${this.isForgetFirstPartyStorageEnabled_}"
        ?disabled="${this.isAdBlockOnlyModeEnabled_}"
      >
      </settings-toggle-button>
      <settings-toggle-button
        id="setContactInfoSaveFlagToggle"
        class="cr-row"
        .checked="${this.isContactInfoSaveFlagEnabled_}"
        label="$i18n{braveShieldsSaveContactInfo}"
        sub-label="$i18n{braveShieldsSaveContactInfoSublabel}"
        @settings-boolean-control-change="${this.onSaveContactInfoSettingsBooleanControlChange_}"
      >
      </settings-toggle-button>
      <settings-toggle-button
        id="allowElementBlockerInPrivateModeToggle"
        ?hidden="${!this.isBlockElementFeatureEnabled_}"
        class="cr-row"
        .checked="${this.isAllowElementBlockerInPrivateModeEnabled_}"
        label="$i18n{allowElementBlockerInPrivateModeLabel}"
        sub-label="$i18n{allowElementBlockerInPrivateModeSubLabel}"
        @settings-boolean-control-change="${this.onAllowElementBlockerInPrivateModeSettingsBooleanControlChange_}"
      >
      </settings-toggle-button>
      <cr-link-row
        id="contentFiltersRow"
        class="hr"
        label="$i18n{adblockContentFilteringLabel}"
        sub-label="$i18n{adblockContentFilterLabelDesc}"
        @click="${this.onAdblockPageClick_}"
        ?disabled="${this.isAdBlockOnlyModeEnabled_}"
      ></cr-link-row>
    </settings-section>
    <!--_html_template_end_-->`
}
