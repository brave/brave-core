// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { BraveLeoAssistantPageElement } from
  './brave_leo_assistant_page.js'

export function getHtml(this: BraveLeoAssistantPageElement) {
  return html`<!--_html_template_start_-->
<link rel="stylesheet" href="chrome://resources/brave/css/nala.css">

<settings-section
  id="leoAssistant"
  page-title="$i18n{leoAssistant}">
  <div class="settings-box header">
    <div class="flex">
      <div class="main-header">$i18n{braveLeoAssistantAboutLeoLabel}</div>
      <div class="label secondary">
        <p>$i18n{braveLeoAssistantAboutLeoDesc1}</p>
        <p>$i18nRaw{braveLeoAssistantAboutLeoDesc2}</p>
      </div>
    </div>
  </div>

  <settings-toggle-button class="cr-row hr"
    .checked="${this.leoAssistantShowOnToolbar_}"
    label="$i18n{braveLeoAssistantShowIconOnToolbarLabel}"
    @settings-boolean-control-change="${this.onShowOnToolbarSettingsBooleanControlChange_}">
  </settings-toggle-button>
  <settings-toggle-button class="cr-row hr"
    pref-key="brave.ai_chat.context_menu_enabled"
    label="$i18n{braveLeoAssistantShowInContextMenuLabel}"
    sub-label="$i18n{braveLeoAssistantShowInContextMenuDesc}">
  </settings-toggle-button>
  ${this.isWorkspaceToolsFeatureEnabled_ ? html`
    <settings-toggle-button id="workspaceCreationEnabled" class="cr-row hr"
      pref-key="brave.ai_chat.workspace_creation_enabled"
      label="$i18n{braveLeoAssistantWorkspaceCreationLabel}">
    </settings-toggle-button>
  ` : nothing}
  ${this.isTabOrganizationFeatureEnabled_ ? html`
    <settings-toggle-button class="cr-row hr"
      pref-key="brave.ai_chat.tab_organization_enabled"
      label="$i18n{braveLeoAssistantTabOrganizationLabel}"
      sub-label-with-link="$i18n{braveLeoAssistantTabOrganizationDesc}"
      @sub-label-link-clicked="${this.onTabOrganizationSubLabelLinkClicked_}">
    </settings-toggle-button>
    <if expr="enable_local_ai">
      ${this.tabOrganizationEnabledPref_?.value ? html`
        <!-- Requires Semantic history search
             (brave://settings/privacy), which is what builds the passage
             index, so there is nothing to send without it. Hidden outright
             when history embeddings is unavailable, since the Local AI master
             switch is the only thing that can turn it on. -->
        ${this.isHistoryEmbeddingsFeatureEnabled_ ? html`
          <settings-toggle-button class="cr-row continuation list-frame"
            pref-key="brave.ai_chat.tab_organization_send_page_content"
            label="$i18n{braveLeoAssistantTabOrganizationSendPageContentLabel}"
            sub-label-with-link=
                "$i18n{braveLeoAssistantTabOrganizationSendPageContentDesc}"
            @sub-label-link-clicked="${this.onSendPageContentSubLabelLinkClicked_}"
            ?disabled="${!this.historyEmbeddingsEnabledPref_?.value}">
          </settings-toggle-button>
        ` : nothing}
      ` : nothing}
    </if>
  ` : nothing}
  <if expr="enable_local_ai">
    ${this.isOnDeviceSpeechModelAvailable_ ? html`
      <cr-link-row class="hr"
        label="$i18n{braveLeoAssistantDictationLabel}"
        sub-label="$i18n{braveLeoAssistantDictationDesc}"
        @click="${this.onDictationClick_}">
      </cr-link-row>
    ` : nothing}
  </if>
  <cr-link-row class="hr"
    label="$i18n{braveLeoAssistantAutocompleteLink}"
    @click="${this.onAutocompleteSettingClick_}">
  </cr-link-row>
  ${this.isPremiumUser_() ? html`
    <cr-link-row @click="${this.onManageAccountPageClick_}" external class="hr" label="$i18n{braveLeoAssistantManageUrlLabel}"></cr-link-row>
  ` : nothing}
  ${this.isHistoryFeatureEnabled_ ? html`
    <div class="settings-box " @click="${this.onResetAssistantDataClick_}">
      <div class="flex cr-padded-text reset-leo">
        <div>$i18n{braveLeoAssistantResetAndClearDataLabel}</div>
      </div>
    </div>
  ` : nothing}
</settings-section>
<!--_html_template_end_-->`
}
