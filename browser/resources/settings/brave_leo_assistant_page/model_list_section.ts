/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/cr_icon/cr_icon.js'
import 'chrome://resources/cr_elements/icons.html.js'
import 'chrome://resources/brave/leo.bundle.js'

import { PrefServiceObserverMixinLit } from
  '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import { I18nMixinLit } from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type { PropertyValues } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { routes } from '../route.js'
import { Router } from '../router.js'
import { SettingsViewMixinLit } from '../settings_page/settings_view_mixin_lit.js'

import { getCss } from './model_list_section.css.js'
import { getHtml } from './model_list_section.html.js'
import { OLLAMA_ENDPOINT } from '../ollama.mojom-webui.js'
import { BraveLeoAssistantBrowserProxyImpl } from './brave_leo_assistant_browser_proxy.js'
import type {
  BraveLeoAssistantBrowserProxy,
  Model
} from './brave_leo_assistant_browser_proxy.js'

const ModelListSectionBase =
  PrefServiceObserverMixinLit(
    I18nMixinLit(SettingsViewMixinLit(CrLitElement)))

export class ModelListSectionElement extends ModelListSectionBase {
  static get is() {
    return 'model-list-section'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      customModelsList_: {type: Array},
      isOllamaConnected_: {type: Boolean},
      ollamaFetchEnabledPref_: {type: Object},
    }
  }

  browserProxy_: BraveLeoAssistantBrowserProxy =
    BraveLeoAssistantBrowserProxyImpl.getInstance()
  // Undefined until the list has been fetched.
  protected accessor customModelsList_: Model[] | undefined
  protected accessor isOllamaConnected_: boolean = false
  protected accessor ollamaFetchEnabledPref_:
    chrome.settingsPrivate.PrefObject<boolean> | undefined

  override connectedCallback() {
    super.connectedCallback()
    this.mirrorPref('brave.ai_chat.ollama_fetch_enabled',
                    'ollamaFetchEnabledPref_')
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)

    const settingsHelper = this.browserProxy_.getSettingsHelper()

    settingsHelper.getCustomModels().then((value: { models: Model[] }) => {
      this.customModelsList_ = value.models
    })

    this.browserProxy_
      .getCallbackRouter()
      .onModelListChanged.addListener((models: Model[]) => {
        this.customModelsList_ = models
      })

    // Check Ollama connection on page load
    this.checkOllamaConnection_()
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'add-model':
        return this.shadowRoot.querySelector('#addNewModel')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }

  // Returns the index of the model row that owns the button which dispatched
  // `e`.
  private getModelIndexForEvent_(e: Event): number {
    return Number((e.currentTarget as HTMLElement).dataset['index'])
  }

  protected onDeleteClick_(e: Event) {
    const messageText = this.i18n('braveLeoAssistantDeleteModelConfirmation')
    const shouldDeleteModel = confirm(messageText)

    if (!shouldDeleteModel) {
      return
    }

    this.browserProxy_.getSettingsHelper().deleteCustomModel(
      this.getModelIndexForEvent_(e))
  }

  protected onEditClick_(e: Event) {
    Router.getInstance().navigateTo(
      routes.BRAVE_LEO_ADD_MODEL,
      new URLSearchParams({index: String(this.getModelIndexForEvent_(e))})
    )
  }

  protected onAddNewModelClick_() {
    Router.getInstance().navigateTo(routes.BRAVE_LEO_ADD_MODEL)
  }

  protected hasCustomModels_(customModelsList: Model[]) {
    return customModelsList.length > 0
  }

  private async checkOllamaConnection_() {
    try {
      const result = await this.browserProxy_.checkOllamaConnection()
      this.isOllamaConnected_ = result.connected
    } catch (error) {
      console.error('Failed to check Ollama connection:', error)
      this.isOllamaConnected_ = false
    }
  }

  protected isOllamaManagedModel_(
      model: Model, ollamaSyncEnabled: boolean,
      isOllamaConnected: boolean): boolean {
    // Only consider it managed if all three:
    // 1. It points to Ollama endpoint
    // 2. Ollama sync preference is enabled
    // 3. Ollama is actually connected
    const isOllamaEndpoint =
        model.options.customModelOptions?.endpoint === OLLAMA_ENDPOINT
    return isOllamaEndpoint && ollamaSyncEnabled && isOllamaConnected
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'model-list-section': ModelListSectionElement
  }
}

customElements.define(
    ModelListSectionElement.is, ModelListSectionElement)
