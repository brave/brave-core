// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { BraveLeoCustomizationSubpageElement } from
  './customization_subpage.js'

export function getHtml(this: BraveLeoCustomizationSubpageElement) {
  return html`<!--_html_template_start_-->
<settings-subpage
      page-title="$i18n{braveLeoAssistantCustomizationPageTitle}"
      class="multi-card">
  <settings-section section="customization">
  <div class="settings-box header">
    <div class="flex">
      <div class="main-header">$i18n{braveLeoAssistantCustomizationTitle}</div>
      <div class="label secondary">
        <span>$i18nRaw{braveLeoAssistantCustomizationDescription}</span>
      </div>
    </div>
  </div>

  <settings-toggle-button
      icon="tune"
      pref-key="brave.ai_chat.user_customization_enabled"
      label="$i18n{braveLeoAssistantCustomizationEnabledLabel}">
  </settings-toggle-button>

  ${this.userCustomizationEnabledPref_?.value ? html`
    <div class="leo-customization-form">
      <leo-input
        placeholder="$i18n{braveLeoAssistantCustomizationNamePlaceholder}"
        value="${this.nameInput_}" @input="${this.onNameInput_}"
        ?showErrors="${this.isTooLong(this.nameInput_)}">
        <span class="label-text">$i18n{braveLeoAssistantCustomizationNameLabel}</span>
        <div slot="errors" class="error-message" ?hidden="${!this.isTooLong(this.nameInput_)}">
          <leo-icon name="warning-triangle-filled"></leo-icon>
          <span>$i18n{braveLeoAssistantInputLengthError}</span>
        </div>
      </leo-input>
      <leo-input
        placeholder="$i18n{braveLeoAssistantCustomizationJobPlaceholder}"
        value="${this.jobInput_}" @input="${this.onJobInput_}"
        ?showErrors="${this.isTooLong(this.jobInput_)}">
        <span class="label-text">$i18n{braveLeoAssistantCustomizationJobLabel}</span>
        <div slot="errors" class="error-message" ?hidden="${!this.isTooLong(this.jobInput_)}">
          <leo-icon name="warning-triangle-filled"></leo-icon>
          <span>$i18n{braveLeoAssistantInputLengthError}</span>
        </div>
      </leo-input>
      <leo-input
        placeholder="$i18n{braveLeoAssistantCustomizationTonePlaceholder}"
        value="${this.toneInput_}" @input="${this.onToneInput_}"
        ?showErrors="${this.isTooLong(this.toneInput_)}">
        <span class="label-text">$i18n{braveLeoAssistantCustomizationToneLabel}</span>
        <div slot="errors" class="error-message" ?hidden="${!this.isTooLong(this.toneInput_)}">
          <leo-icon name="warning-triangle-filled"></leo-icon>
          <span>$i18n{braveLeoAssistantInputLengthError}</span>
        </div>
      </leo-input>
      <leo-input
        placeholder="$i18n{braveLeoAssistantCustomizationOtherPlaceholder}"
        value="${this.otherInput_}" @input="${this.onOtherInput_}"
        ?showErrors="${this.isTooLong(this.otherInput_)}">
        <span class="label-text">$i18n{braveLeoAssistantCustomizationOtherLabel}</span>
        <div slot="errors" class="error-message" ?hidden="${!this.isTooLong(this.otherInput_)}">
          <leo-icon name="warning-triangle-filled"></leo-icon>
          <span>$i18n{braveLeoAssistantInputLengthError}</span>
        </div>
      </leo-input>
      <div class="actions">
        <leo-button
          kind="outline"
          @click="${this.onSaveClick_}"
          ?isDisabled="${this.isSaveDisabled_}"
        >
          ${this.getSaveButtonText_()}
          ${this.changesSaved_ ? html`
            <leo-icon name="check-circle-outline" slot="icon-after"></leo-icon>
          ` : nothing}
        </leo-button>
      </div>
    </div>
  ` : nothing}
  </settings-section>

  <settings-section section="memories">
    <memory-section></memory-section>
  </settings-section>
</settings-subpage>
<!--_html_template_end_-->`
}
