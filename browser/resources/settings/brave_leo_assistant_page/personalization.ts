/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/icons.html.js'

import { assert } from 'chrome://resources/js/assert.js';
import { I18nMixinLit } from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type { PropertyValues } from
  'chrome://resources/lit/v3_0/lit.rollup.js'

import { PrefService } from '/shared/settings/prefs2/pref_service.js'
import { PrefServiceObserverMixinLit } from
  '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'

import { SettingsToggleButtonElement } from
  '../controls/settings_toggle_button.js'
import { Router } from '../router.js'
import { loadTimeData } from '../i18n_setup.js'
import {
  BraveLeoAssistantBrowserProxy,
  BraveLeoAssistantBrowserProxyImpl,
  PremiumStatus,
  ModelWithSubtitle,
  PremiumInfo,
} from './brave_leo_assistant_browser_proxy.js'
import './customization_subpage.js'
import './model_selector.js'
import { getCss } from './personalization.css.js'
import { getHtml } from './personalization.html.js'
import {SettingsViewMixinLit} from
  '../settings_page/settings_view_mixin_lit.js'

const BraveLeoPersonalizationElementBase =
  PrefServiceObserverMixinLit(I18nMixinLit(SettingsViewMixinLit(CrLitElement)))

export class BraveLeoPersonalizationElement extends BraveLeoPersonalizationElementBase {
  static get is() {
    return 'brave-leo-personalization'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      premiumStatus_: {type: Number},
      defaultModelKeyPrefValue_: {type: String},
      tabOrganizationEnabledPref_: {type: Object},
      tabOrganizationModelKeyPref_: {type: Object},
      models_: {type: Array},
    }
  }

  private accessor premiumStatus_: PremiumStatus = PremiumStatus.Unknown
  protected accessor defaultModelKeyPrefValue_: string = ''
  private accessor tabOrganizationEnabledPref_:
    chrome.settingsPrivate.PrefObject<boolean> | undefined
  protected accessor tabOrganizationModelKeyPref_:
    chrome.settingsPrivate.PrefObject<string> | undefined
  protected accessor models_: ModelWithSubtitle[] = []
  protected readonly isHistoryFeatureEnabled_: boolean =
    loadTimeData.getBoolean('isLeoAssistantHistoryAllowed')
  private readonly isTabOrganizationFeatureEnabled_: boolean =
    loadTimeData.getBoolean('isTabOrganizationFeatureEnabled')
  browserProxy_: BraveLeoAssistantBrowserProxy =
    BraveLeoAssistantBrowserProxyImpl.getInstance()

  override connectedCallback() {
    super.connectedCallback()
    this.mirrorPrefs({
      'brave.ai_chat.tab_organization_enabled': 'tabOrganizationEnabledPref_',
      'brave.ai_chat.tab_organization_model_key':
        'tabOrganizationModelKeyPref_',
    })
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)

    this.updateCurrentPremiumStatus()
    this.fetchModelsWithSubtitles_()

    this.browserProxy_.getSettingsHelper().getDefaultModelKey()
      .then((value: { key: string }) => {
        this.defaultModelKeyPrefValue_ = value.key
      })

    this.browserProxy_
      .getCallbackRouter()
      .onDefaultModelChanged.addListener((newKey: string) => {
        this.defaultModelKeyPrefValue_ = newKey
      })

    // To avoid having a seperate event for modelWithSubtitles changing,
    // we can listen to the modelListChanged event.
    this.browserProxy_
      .getCallbackRouter()
      .onModelListChanged.addListener(() => {
        this.fetchModelsWithSubtitles_()
      })

    // Since there is no server-side event for premium status changing,
    // we should check often. And since purchase or login is performed
    // in a separate WebContents, we can check when focus is returned
    // here.
    window.addEventListener('focus', () => {
      this.updateCurrentPremiumStatus()
    })
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'customization':
        return this.shadowRoot.querySelector('#manageCustomization')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }

  private fetchModelsWithSubtitles_() {
    this.browserProxy_.getSettingsHelper().getModelsWithSubtitles()
      .then((value: { models: ModelWithSubtitle[]; }) => {
        this.models_ = value.models
      })
  }

  protected onDefaultModelChanged_(e: CustomEvent<{value: string}>) {
    this.browserProxy_.getSettingsHelper().setDefaultModelKey(e.detail.value)
  }

  private updateCurrentPremiumStatus() {
    this.browserProxy_.getSettingsHelper().getPremiumStatus()
      .then((value: { status: PremiumStatus; info: PremiumInfo | null; }) => {
        this.premiumStatus_ = value.status
      })
  }

  protected isPremiumUser_(): boolean {
    return this.premiumStatus_ === PremiumStatus.Active ||
        this.premiumStatus_ === PremiumStatus.ActiveDisconnected
  }

  protected onStorageSettingsBooleanControlChange_(event: Event) {
    const target = event.target
    assert(target instanceof SettingsToggleButtonElement);
    // Confirm that the user knows conversation history will be permanently
    // deleted.
    if (!target?.checked) {
      if (!confirm(this.i18n('braveLeoAssistantHistoryPreferenceConfirm'))) {
        target.checked = !target.checked
      }
    }
  }

  protected onManageCustomizationClick_() {
    const router = Router.getInstance();
    router.navigateTo(router.getRoutes().BRAVE_LEO_CUSTOMIZATION);
  }

  protected onTabOrganizationModelChanged_(e: CustomEvent<{value: string}>) {
    PrefService.getInstance().setPrefValue(
      'brave.ai_chat.tab_organization_model_key',
      e.detail.value)
  }

  protected isTabOrganizationDropdownVisible_() {
    return this.isTabOrganizationFeatureEnabled_ &&
        !!this.tabOrganizationEnabledPref_?.value
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'brave-leo-personalization': BraveLeoPersonalizationElement
  }
}

customElements.define(BraveLeoPersonalizationElement.is,
                      BraveLeoPersonalizationElement)
