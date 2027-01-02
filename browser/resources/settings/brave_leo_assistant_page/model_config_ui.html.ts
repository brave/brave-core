// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {ModelConfigUiElement} from './model_config_ui.js'

export function getHtml(this: ModelConfigUiElement) {
  return html`<!--_html_template_start_-->
<!-- warning message against potentially unsafe endpoints -->
${this.shouldShowUnsafeEndpointModal ? html`
  <cr-dialog show-close-button show-on-attach>
    <div slot="title">
      <span class="dialog-title">
        $i18n{braveLeoAssistantEndpointValidAsPrivateIp_Title}
      </span>
    </div>
    <div slot="body">
      <p>$i18n{braveLeoAssistantEndpointValidAsPrivateIp_Body}</p>
      <p>$i18n{braveLeoAssistantEndpointValidAsPrivateIp_Instructions}</p>
    </div>
  </cr-dialog>
` : nothing}

<div class="settings-box">
  <div class="container">
    <div class="input-container">
      <div class="custom-label">
        <div class="label-text">
          <span>$i18n{braveLeoAssistantInputModelLabel}</span>
          <span class="required">$i18n{braveLeoAssistantRequiredLabel}</span>
        </div>
      </div>
      <leo-input
        required
        auto-validate
        type="text"
        value="${this.label}"
        @change="${this.onModelLabelChange_}"
      ></leo-input>
      <div class="helper-text">
        $i18n{braveLeoAssistantInputModelLabelTooltipInfo}
      </div>
    </div>
    <div class="input-container">
      <div class="custom-label">
        <div class="label-text">
          <span>$i18n{braveLeoAssistantInputModelRequestName}</span>
          <span class="required">$i18n{braveLeoAssistantRequiredLabel}</span>
        </div>
      </div>
      <leo-input
        required
        auto-validate
        type="text"
        value="${this.modelRequestName}"
        @change="${this.onModelRequestNameChange_}"
      ></leo-input>
      <div class="helper-text">
        $i18n{braveLeoAssistantInputModelRequestNameTooltipInfo}
      </div>
    </div>
    <div class="input-container">
      <div class="custom-label">
        <div class="label-text">
          <span>$i18n{braveLeoAssistantInputModelServerEndpoint}</span>
          <span class="required">$i18n{braveLeoAssistantRequiredLabel}</span>
        </div>
      </div>
      <leo-input
        id="endpointInput"
        required
        type="url"
        value="${this.endpointUrl}"
        @change="${this.onModelServerEndpointChange_}"
        ?showErrors="${this.isUrlInvalid}"
      >
        <div slot="errors">${this.invalidUrlErrorMessage}</div>
      </leo-input>
      <div class="helper-text">
        $i18n{braveLeoAssistantInputModelServerEndpointTooltipInfo}
        $i18n{braveLeoAssistantProxyNote}
      </div>
      ${this.shouldShowUnsafeEndpointLabel ? html`
        <div class="unsafe-endpoint-label">
          <leo-label mode="loud" color="red">
            <leo-icon name="lock-open" slot="icon-before"></leo-icon>
            $i18n{braveLeoAssistantEndpointPotentiallyUnsafeError}
          </leo-label>
        </div>
      ` : nothing}
    </div>

    <div class="input-container">
      <div class="custom-label">
        <span>$i18n{braveLeoAssistantInputContextSizeLabel}</span>
      </div>
      <leo-input
        auto-validate
        type="number"
        value="${this.contextSize}"
        placeholder="$i18n{braveLeoAssistantInputDefaultContextSize}"
        @change="${this.onContextSizeChange_}"
      ></leo-input>
      <div class="helper-text">
        $i18n{braveLeoAssistantInputContextSizeTooltipInfo}
      </div>
    </div>
    <div class="input-container">
      <div class="custom-label">
        <span>$i18n{braveLeoAssistantInputModelApiKey}</span>
      </div>
      <leo-input
        auto-validate
        type="text"
        value="${this.apiKey}"
        @change="${this.onModelApiKeyChange_}"
      >
      </leo-input>
      <div class="helper-text">
        $i18n{braveLeoAssistantInputModelApiKeyTooltipInfo}
      </div>
    </div>

    <div class="input-container toggle-row">
      <div class="toggle-content">
        <div class="toggle-title">
          $i18n{braveLeoAssistantInputModelVisionSupport}
        </div>
        <div class="helper-text">
          $i18n{braveLeoAssistantInputModelVisionSupportTooltipInfo}
        </div>
      </div>
      <leo-toggle
          ?checked="${this.hasVisionSupport}"
          @change="${this.onVisionSupportChange_}">
      </leo-toggle>
    </div>
    <div class="input-container toggle-row">
      <div class="toggle-content">
        <div class="toggle-title">
          $i18n{braveLeoAssistantInputModelToolSupport}
        </div>
        <div class="helper-text">
          $i18n{braveLeoAssistantInputModelToolSupportTooltipInfo}
        </div>
      </div>
      <leo-toggle
          ?checked="${this.supportsTools}"
          @change="${this.onSupportsToolsChange_}">
      </leo-toggle>
    </div>

    <div class="input-container">
      <div class="custom-label">
        <span>$i18n{braveLeoAssistantModelSystemPromptTitle}</span>
      </div>
      <leo-textarea
        value="${this.modelSystemPrompt}"
        rows="4"
        placeholder="$i18n{braveLeoAssistantModelSystemPromptPlaceholder}"
        @change="${this.onModelSystemPromptChange_}"
        @input="${this.onSystemPromptInput_}"
      ></leo-textarea>
      <div class="helper-text">
        $i18n{braveLeoAssistantModelSystemPromptDesc}
      </div>
      <div class="inline-note">
        ${this.promptTokensEstimateString}
      </div>
    </div>

    <div class="actions-container">
      <leo-button
        ?isDisabled="${!this.saveEnabled_()}"
        @click="${this.onSaveClick_}"
      >
        ${this.buttonLabel_()}
      </leo-button>
      <leo-button
        kind="plain-faint"
        @click="${this.onCancelClick_}"
      >
        $i18n{cancel}
      </leo-button>
    </div>
  </div>
</div>
<!--_html_template_end_-->`
}
