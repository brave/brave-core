// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { BraveLeoPersonalizationElement } from './personalization.js'

export function getHtml(this: BraveLeoPersonalizationElement) {
  return html`<!--_html_template_start_-->
    <settings-section
      id="leoPersonalization"
      page-title="$i18n{braveLeoAssistantPersonalizationLabel}">

    <div class="settings-box">
      <div class="flex cr-padded-text">
        <div>$i18n{braveLeoAssistantModelSelectionLabel}</div>
      </div>
      <leo-model-selector
        class="cr-padded-text"
        .selectedKey="${this.defaultModelKeyPrefValue_}"
        .models="${this.models_}"
        .isPremiumUser="${this.isPremiumUser_()}"
        @model-changed="${this.onDefaultModelChanged_}">
      </leo-model-selector>
    </div>
    ${this.isTabOrganizationDropdownVisible_() ? html`
      <div class="settings-box">
        <div class="flex cr-padded-text">
          <div>$i18n{braveLeoAssistantTabOrganizationModelLabel}</div>
          <div class="secondary">$i18nRaw{braveLeoAssistantTabOrganizationModelDesc}</div>
        </div>
        <leo-model-selector
          class="cr-padded-text"
          .selectedKey="${this.tabOrganizationModelKeyPref_?.value ?? ''}"
          .models="${this.models_}"
          .isPremiumUser="${this.isPremiumUser_()}"
          @model-changed="${this.onTabOrganizationModelChanged_}">
        </leo-model-selector>
      </div>
    ` : nothing}
    ${this.isHistoryFeatureEnabled_ ? html`
      <settings-toggle-button class="cr-row hr"
        pref-key="brave.ai_chat.storage_enabled"
        label="$i18n{braveLeoAssistantHistoryPreferenceLabel}"
        @settings-boolean-control-change="${this.onStorageSettingsBooleanControlChange_}">
      </settings-toggle-button>
    ` : nothing}
    <cr-link-row id="manageCustomization" class="cr-row hr"
      label="$i18n{braveLeoAssistantCustomizationLinkLabel}"
      @click="${this.onManageCustomizationClick_}">
    </cr-link-row>

    </settings-section>
  <!--_html_template_end_-->`
}
