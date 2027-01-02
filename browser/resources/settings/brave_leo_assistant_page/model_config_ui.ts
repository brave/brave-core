/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/icons.html.js'

import { sendWithPromise } from 'chrome://resources/js/cr.js'
import { I18nMixinLit } from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type { PropertyValues } from 'chrome://resources/lit/v3_0/lit.rollup.js'
import * as mojom from './brave_leo_assistant_browser_proxy.js'
import { getCss } from './model_config_ui.css.js'
import { getHtml } from './model_config_ui.html.js'

// Leo control events forward their detail object as the event payload directly.
type LeoInputEvent = { value: string; valueAsNumber?: number }
type LeoToggleEvent = { checked: boolean }

const ModelConfigUIBase = I18nMixinLit(CrLitElement)

export class ModelConfigUiElement extends ModelConfigUIBase {
  static get is() {
    return 'model-config-ui'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      label: {type: String},
      modelRequestName: {type: String},
      contextSize: {type: Number},
      modelSystemPrompt: {type: String},
      promptTokensEstimate: {type: Number},
      promptTokensEstimateString: {type: String},
      endpointUrl: {type: String},
      apiKey: {type: String},
      isUrlInvalid: {type: Boolean},
      shouldShowUnsafeEndpointModal: {type: Boolean},
      shouldShowUnsafeEndpointLabel: {type: Boolean},
      invalidUrlErrorMessage: {type: String},
      modelItem: {type: Object},
      hasVisionSupport: {type: Boolean},
      supportsTools: {type: Boolean},
    }
  }

  accessor label: string = ''
  accessor modelRequestName: string = ''
  accessor contextSize!: number
  accessor modelSystemPrompt: string | null = ''
  accessor promptTokensEstimate: number = 0
  accessor promptTokensEstimateString: string = ''
  accessor endpointUrl: string = ''
  accessor apiKey: string = ''
  accessor modelItem: mojom.Model | null = null
  accessor isUrlInvalid: boolean = false
  accessor shouldShowUnsafeEndpointLabel: boolean = false
  isValidAsPrivateEndpoint: boolean = false
  accessor shouldShowUnsafeEndpointModal: boolean = false
  accessor invalidUrlErrorMessage: string = ''
  accessor hasVisionSupport: boolean = false
  accessor supportsTools: boolean = false

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    if (changedProperties.has('modelItem')) {
      this.onModelItemChange_(this.modelItem)
    }
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)
    // If a user previously had --brave-ai-chat-allow-private-ips enabled, but
    // now has it disabled, they should be notified of invalid endpoints
    // immediately upon opening the config view of an impacted model. We should
    // not wait for the user to make a change to the endpoint before informing
    // them that the endpoint is no longer valid.
    this.checkEndpointValidity_()
  }

  protected onSaveClick_() {
    // If the user is attempting to use a private endpoint, we should show a
    // modal warning instructing them to enable the optional feature in order
    // to proceed
    this.shouldShowUnsafeEndpointModal =
      this.isUrlInvalid && this.isValidAsPrivateEndpoint

    if (!this.saveEnabled_()) {
      return
    }

    // Send empty string if adding new model
    const modelKey = this.isEditing_ ? this.modelItem?.key : ''

    if (modelKey === undefined) {
      console.error('Model key is undefined')
      return
    }

    const modelConfig: mojom.Model = {
      options: {
        customModelOptions: {
          modelRequestName: this.modelRequestName,
          contextSize: this.contextSize,
          // Determined at runtime based on contextSize
          maxAssociatedContentLength: -1,
          // Determined at runtime based on contextSize
          longConversationWarningCharacterLimit: -1,
          modelSystemPrompt: this.modelSystemPrompt,
          endpoint: this.endpointUrl,
          apiKey: this.apiKey
        }
      },
      key: modelKey,
      displayName: this.label,
      visionSupport: this.hasVisionSupport,
      audioSupport: false,
      videoSupport: false,
      supportsTools: this.supportsTools,
      supportedCapabilities: [],
      isSuggestedModel: false,
      isNearModel: false,
      supportsPrivateInference: false,
    };

    this.fire('save', {modelConfig})
  }

  protected onCancelClick_() {
    this.fire('close')
  }

  protected onModelLabelChange_(e: LeoInputEvent) {
    this.label = e.value
  }

  protected onModelRequestNameChange_(e: LeoInputEvent) {
    this.modelRequestName = e.value
  }

  protected onModelSystemPromptChange_(e: LeoInputEvent) {
    this.modelSystemPrompt = e.value;
  }

  protected onContextSizeChange_(e: LeoInputEvent) {
    this.contextSize = e.valueAsNumber!
  }

  protected onModelServerEndpointChange_(e: LeoInputEvent) {
    this.endpointUrl = e.value
    this.checkEndpointValidity_()
  }

  protected onModelApiKeyChange_(e: LeoInputEvent) {
    this.apiKey = e.value
  }

  protected onSystemPromptInput_(e: LeoInputEvent) {
    this.constructTokenEstimateString_(e)
  }

  private constructTokenEstimateString_(e?: LeoInputEvent) {
    let charsLength = 0
    let tokensLength = 0

    if (e?.value) {
      charsLength = e.value.length
    } else if (this.modelSystemPrompt) {
      charsLength = this.modelSystemPrompt.length
    }

    tokensLength = charsLength > 0 ? Math.ceil(charsLength/4) : 0;

    this.promptTokensEstimate = tokensLength
    this.promptTokensEstimateString = this.i18n(
      'braveLeoAssistantTokensCount',
      this.promptTokensEstimate
    )
  }

  protected onVisionSupportChange_(e: LeoToggleEvent) {
    this.hasVisionSupport = e.checked
  }

  protected onSupportsToolsChange_(e: LeoToggleEvent) {
    this.supportsTools = e.checked
  }

  protected saveEnabled_() {
    // Make sure all required fields are filled
    return !!this.label?.trim()
        && !!this.modelRequestName?.trim()
        && !!this.endpointUrl?.trim()
        && !this.isUrlInvalid
  }

  private checkEndpointValidity_() {
    const url = this.endpointUrl.trim()
    if (url !== '') {
      sendWithPromise<{
        isValid: boolean
        isValidAsPrivateEndpoint: boolean
        isValidDueToPrivateIPsFeature: boolean
      }>('validateModelEndpoint', { url })
        .then((response) => {
          this.isUrlInvalid = !response.isValid
          this.isValidAsPrivateEndpoint = response.isValidAsPrivateEndpoint
          this.shouldShowUnsafeEndpointLabel =
            response.isValidDueToPrivateIPsFeature
          this.invalidUrlErrorMessage =
            this.i18n('braveLeoAssistantEndpointError')
        })
    }
  }

  private onModelItemChange_(newValue: mojom.Model | null) {
    if (newValue?.options.customModelOptions) {
      this.label = newValue.displayName;
      this.modelRequestName =
        newValue.options.customModelOptions.modelRequestName;
      this.contextSize =
        newValue.options.customModelOptions.contextSize;
      this.endpointUrl = newValue.options.customModelOptions.endpoint;
      this.apiKey = newValue.options.customModelOptions.apiKey;
      this.modelSystemPrompt =
        newValue.options.customModelOptions.modelSystemPrompt;
      this.hasVisionSupport = newValue.visionSupport;
      this.supportsTools = newValue.supportsTools
    }
    this.constructTokenEstimateString_()
  }

  private get isEditing_(): boolean {
    return !!this.modelItem
  }

  protected buttonLabel_(): string {
    return this.isEditing_
      ? this.i18n('braveLeoAssistantSaveModelButtonLabel')
      : this.i18n('braveLeoAssistantAddModelButtonLabel')
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'model-config-ui': ModelConfigUiElement
  }
}

customElements.define(ModelConfigUiElement.is, ModelConfigUiElement)
