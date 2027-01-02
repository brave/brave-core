/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { I18nMixinLit } from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { assertNotReachedCase } from 'chrome://resources/js/assert.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { PrefServiceObserverMixinLit } from
  '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import type { Route } from '../router.js'
import { SettingsViewMixinLit } from
  '../settings_page/settings_view_mixin_lit.js'
import {
  Customizations,
  CustomizationOperationError
} from '../customization_settings.mojom-webui.js'
import {
  MAX_MEMORY_RECORD_LENGTH
} from '../ai_chat.mojom-webui.js'
import {
  BraveLeoAssistantBrowserProxy,
  BraveLeoAssistantBrowserProxyImpl
} from './brave_leo_assistant_browser_proxy.js'
import { getCss } from './customization_subpage.css.js'
import { getHtml } from './customization_subpage.html.js'
import './memory_section.js'

const BraveLeoCustomizationSubpageElementBase =
    SettingsViewMixinLit(
        PrefServiceObserverMixinLit(I18nMixinLit(CrLitElement)))

export class BraveLeoCustomizationSubpageElement extends
    BraveLeoCustomizationSubpageElementBase {
  static get is() {
    return 'leo-customization-subpage'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      // Local properties for user input
      nameInput_: {type: String},
      jobInput_: {type: String},
      toneInput_: {type: String},
      otherInput_: {type: String},
      changesSaved_: {type: Boolean},
      isSaveDisabled_: {type: Boolean},
      userCustomizationEnabledPref_: {type: Object},
    }
  }

  browserProxy_: BraveLeoAssistantBrowserProxy =
    BraveLeoAssistantBrowserProxyImpl.getInstance()

  // Local input properties
  protected accessor nameInput_: string = ''
  protected accessor jobInput_: string = ''
  protected accessor toneInput_: string = ''
  protected accessor otherInput_: string = ''
  protected accessor changesSaved_: boolean = false
  protected accessor isSaveDisabled_: boolean = true
  protected accessor userCustomizationEnabledPref_:
    chrome.settingsPrivate.PrefObject<boolean> | undefined

  override connectedCallback() {
    super.connectedCallback()
    this.mirrorPref('brave.ai_chat.user_customization_enabled',
                    'userCustomizationEnabledPref_')
  }

  // SettingsViewMixinLit calls this on connection as well as on every route
  // change.
  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute)
    this.changesSaved_ = false
    this.setupCallbacks_()
    this.loadCustomizations_()
  }

  setupCallbacks_() {
    const callbackRouter =
      this.browserProxy_.getCustomizationSettingsCallbackRouter()
    callbackRouter.onCustomizationsChanged.addListener(
      (customizations: Customizations) => {
        this.updateInputValues_(customizations)
      })
  }

  loadCustomizations_() {
    const handler = this.browserProxy_.getCustomizationSettingsHandler()

    handler.getCustomizations().then(
      (result: { customizations: Customizations }) => {
        this.updateInputValues_(result.customizations)
      })
  }

  updateInputValues_(customizations: Customizations) {
    this.nameInput_ = customizations.name
    this.jobInput_ = customizations.job
    this.toneInput_ = customizations.tone
    this.otherInput_ = customizations.other
  }

  protected onSaveClick_() {
    const handler = this.browserProxy_.getCustomizationSettingsHandler()

    // Reset the value to null if the input is empty string.
    const customizations = {
      name: this.nameInput_,
      job: this.jobInput_,
      tone: this.toneInput_,
      other: this.otherInput_,
    }

    handler.setCustomizations(customizations).then(
      (result: { error: CustomizationOperationError | null }) => {
        if (result.error) {
          this.handleCustomizationError_(result.error)
        } else {
          this.changesSaved_ = true
          this.isSaveDisabled_ = true
        }
      })
  }

  handleCustomizationError_(error: CustomizationOperationError) {
    // Handle different error types
    switch (error) {
      // This is unlikely to happen since we have a length limit in frontend
      // for immediate feedback.
      case CustomizationOperationError.kInvalidLength:
        console.error('Customization input exceeds length limit')
        break
      case CustomizationOperationError.kNotFound:
        console.error('Unknown customization error:', error)
        break
      default:
        assertNotReachedCase(error)
    }
  }

  protected isTooLong(text: string): boolean {
    return text.trim().length > MAX_MEMORY_RECORD_LENGTH
  }

  handleSaveButtonState_() {
    if (this.changesSaved_) {
      this.changesSaved_ = false
    }

    this.isSaveDisabled_ = this.computeIsSaveDisabled_(
      this.nameInput_,
      this.jobInput_,
      this.toneInput_,
      this.otherInput_
    )
  }

  protected onNameInput_(event: { value: string }) {
    this.nameInput_ = event.value
    this.handleSaveButtonState_()
  }
  protected onJobInput_(event: { value: string }) {
    this.jobInput_ = event.value
    this.handleSaveButtonState_()
  }
  protected onToneInput_(event: { value: string }) {
    this.toneInput_ = event.value
    this.handleSaveButtonState_()
  }

  protected onOtherInput_(event: { value: string }) {
    this.otherInput_ = event.value
    this.handleSaveButtonState_()
  }

  private computeIsSaveDisabled_(
    nameInput: string,
    jobInput: string,
    toneInput: string,
    otherInput: string
  ): boolean {
    return this.isTooLong(nameInput) ||
           this.isTooLong(jobInput) ||
           this.isTooLong(toneInput) ||
           this.isTooLong(otherInput)
  }

  protected getSaveButtonText_(): string {
    return this.changesSaved_
      ? this.i18n('braveLeoAssistantCustomizationChangesSaved')
      : this.i18n('braveLeoAssistantCustomizationSaveButton')
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'leo-customization-subpage': BraveLeoCustomizationSubpageElement
  }
}

customElements.define(BraveLeoCustomizationSubpageElement.is,
  BraveLeoCustomizationSubpageElement)
