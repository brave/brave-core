/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { I18nMixinLit } from
  'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { routes } from '../route.js'
import { Router } from '../router.js'
import type { Route } from '../router.js'
import { SettingsViewMixinLit } from
  '../settings_page/settings_view_mixin_lit.js'
import {
  BraveLeoAssistantBrowserProxy,
  BraveLeoAssistantBrowserProxyImpl,
  OperationResult
} from './brave_leo_assistant_browser_proxy.js'
import type { Model } from './brave_leo_assistant_browser_proxy.js'
import { getCss } from './model_config_subpage.css.js'
import { getHtml } from './model_config_subpage.html.js'
import './model_config_ui.js'
import type { ModelConfigUiElement } from './model_config_ui.js'

const ModelConfigSubpageBase =
    SettingsViewMixinLit(I18nMixinLit(CrLitElement))

export class ModelConfigSubpageElement extends ModelConfigSubpageBase {
  static get is() {
    return 'model-config-subpage'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      pageTitle_: {type: String},
      editingModel_: {type: Object},
      editingModelIndex_: {type: Number},
      showForm_: {type: Boolean},
    }
  }

  browserProxy_: BraveLeoAssistantBrowserProxy =
    BraveLeoAssistantBrowserProxyImpl.getInstance()

  protected accessor pageTitle_: string = ''
  protected accessor editingModel_: Model | null = null
  private accessor editingModelIndex_: number | null = null
  protected accessor showForm_: boolean = false

  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute)

    if (newRoute !== routes.BRAVE_LEO_ADD_MODEL) {
      // Tear down the form when leaving so Cancel discards in-progress edits.
      this.resetFormState_()
      return
    }

    // Hide first so the form is recreated afresh on each visit, then show it
    // again after the next render once the previous form has been destroyed.
    this.showForm_ = false

    const indexParam =
      Router.getInstance().getQueryParameters().get('index')
    if (indexParam !== null) {
      const index = Number(indexParam)
      this.editingModelIndex_ = index
      this.pageTitle_ = this.i18n('braveLeoAssistantEditModelLabel')
      this.browserProxy_.getSettingsHelper().getCustomModels()
        .then((value: { models: Model[] }) => {
          this.editingModel_ = value.models[index] ?? null
          this.showFormAfterReset_()
        })
    } else {
      this.editingModelIndex_ = null
      this.editingModel_ = null
      this.pageTitle_ = this.i18n('braveLeoAssistantAddModelLabel')
      this.showFormAfterReset_()
    }
  }

  private resetFormState_() {
    this.showForm_ = false
    this.editingModel_ = null
    this.editingModelIndex_ = null
  }

  private async showFormAfterReset_() {
    await this.updateComplete
    // Only show if we are still on the add/edit route.
    if (Router.getInstance().getCurrentRoute() ===
        routes.BRAVE_LEO_ADD_MODEL) {
      this.showForm_ = true
    }
  }

  protected async onModelConfigSave_(e: { detail: { modelConfig: Model } }) {
    const isEditing = this.editingModelIndex_ !== null

    const modelConfigElement =
      this.shadowRoot.querySelector<ModelConfigUiElement>('#model-config-ui')!

    if (!e.detail.modelConfig.options.customModelOptions) {
      console.error('Custom model options are missing')
      return
    }

    let response = null
    if (isEditing) {
      response = await this.browserProxy_
        .getSettingsHelper()
        .saveCustomModel(
          this.editingModelIndex_ as number,
          e.detail.modelConfig
        )
    } else {
      response = await this.browserProxy_
        .getSettingsHelper()
        .addCustomModel(e.detail.modelConfig)
    }

    if (response.result === OperationResult.InvalidUrl) {
      modelConfigElement.isUrlInvalid = true
      modelConfigElement.invalidUrlErrorMessage = this.i18n(
        'braveLeoAssistantEndpointError'
      )
      return
    }

    this.resetFormState_()
    Router.getInstance().navigateTo(routes.BRAVE_LEO_ASSISTANT)
  }

  protected onModelConfigClose_() {
    this.resetFormState_()
    Router.getInstance().navigateTo(routes.BRAVE_LEO_ASSISTANT)
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'model-config-subpage': ModelConfigSubpageElement
  }
}

customElements.define(
    ModelConfigSubpageElement.is, ModelConfigSubpageElement)
