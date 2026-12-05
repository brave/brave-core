// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {ModelListSectionElement} from './model_list_section.js'

export function getHtml(this: ModelListSectionElement) {
  return html`<!--_html_template_start_-->
<settings-section
  id="leoModels"
  page-title="$i18n{braveLeoAssistantByomLabel}">

<div class="settings-box header">
  <div class="flex">
    <div class="main-header">$i18n{braveLeoAssistantYourModelsTitle}</div>
    <div class="label secondary">
      <p>$i18n{braveLeoAssistantYourModelsDesc1}</p>
      <p>$i18nRaw{braveLeoAssistantYourModelsDesc2}</p>
    </div>
  </div>
</div>

<!-- Provider Sync Section -->
${this.isOllamaConnected_ ? html`
  <settings-toggle-button
    class="cr-row ollama-toggle"
    label="$i18n{braveLeoAssistantOllamaSyncLabel}"
    icon="ollama"
    pref-key="brave.ai_chat.ollama_fetch_enabled">
  </settings-toggle-button>
` : nothing}

<div class="list-container">
  ${this.customModelsList_ && !this.hasCustomModels_(this.customModelsList_)
      ? html`
    <div class="alert-container">
      <leo-alert
        type="info"
        has-actions="false"
      >
        $i18n{braveLeoAssistantModelListEmptyLabel}
      </leo-alert>
    </div>
  ` : nothing}

  ${this.customModelsList_ && this.hasCustomModels_(this.customModelsList_)
      ? html`
    <div class="list">
      ${this.customModelsList_.map((item, index) => html`
        <div class="model">
          <div class="model-info">
            ${this.isOllamaManagedModel_(
                item, !!this.ollamaFetchEnabledPref_?.value,
                this.isOllamaConnected_) ? html`
              <cr-icon class="model-icon" icon="ollama"></cr-icon>
            ` : nothing}
            <div class="model-text">
              <div class="label">${item.displayName}</div>
              <div class="label-secondary">
                ${item.options.customModelOptions?.modelRequestName}
              </div>
            </div>
          </div>
          <div class="model-actions">
            <cr-icon-button
              data-index="${index}"
              @click="${this.onEditClick_}"
              class="size-20"
              iron-icon="edit-pencil"
            ></cr-icon-button>
            ${!this.isOllamaManagedModel_(
                item, !!this.ollamaFetchEnabledPref_?.value,
                this.isOllamaConnected_) ? html`
              <cr-icon-button
                data-index="${index}"
                @click="${this.onDeleteClick_}"
                class="size-20"
                iron-icon="trash"
              ></cr-icon-button>
            ` : nothing}
          </div>
        </div>
      `)}
    </div>
  ` : nothing}
</div>

<div class="action-box">
  <leo-button
    id="addNewModel"
    @click="${this.onAddNewModelClick_}"
    class="action-button"
    >$i18n{braveLeoAssistantAddNewModelButtonLabel}</leo-button
  >
</div>

</settings-section>
<!--_html_template_end_-->`
}
