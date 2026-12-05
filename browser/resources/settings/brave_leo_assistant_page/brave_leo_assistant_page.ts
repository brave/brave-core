// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/brave/leo.bundle.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {Router} from '../router.js'
import {loadTimeData} from '../i18n_setup.js'
import {routes} from '../route.js';
import {getCss} from './brave_leo_assistant_page.css.js'
import {getHtml} from './brave_leo_assistant_page.html.js'
import {BraveLeoAssistantBrowserProxy,
  BraveLeoAssistantBrowserProxyImpl, PremiumStatus,
  PremiumInfo}
  from './brave_leo_assistant_browser_proxy.js'

const BraveLeoAssistantPageBase =
  WebUiListenerMixinLit(
    I18nMixinLit(PrefServiceObserverMixinLit(CrLitElement)))

/**
 * 'settings-brave-leo-assistant-page' is the settings page containing
 * brave's Leo Assistant features.
 */
export class BraveLeoAssistantPageElement extends BraveLeoAssistantPageBase {
    static get is() {
        return 'settings-brave-leo-assistant-page'
    }

    static override get styles() {
        return getCss()
    }

    override render() {
        return getHtml.bind(this)()
    }

    static override get properties() {
      return {
        leoAssistantShowOnToolbar_: {type: Boolean},
        tabOrganizationEnabledPref_: {type: Object},
        historyEmbeddingsEnabledPref_: {type: Object},
        premiumStatus_: {type: Number},
      }
    }

    protected accessor leoAssistantShowOnToolbar_: boolean = false
    protected accessor tabOrganizationEnabledPref_:
      chrome.settingsPrivate.PrefObject<boolean> | undefined
    protected accessor historyEmbeddingsEnabledPref_:
      chrome.settingsPrivate.PrefObject<boolean> | undefined
    private accessor premiumStatus_: PremiumStatus = PremiumStatus.Unknown
    protected readonly isHistoryFeatureEnabled_: boolean =
      loadTimeData.getBoolean('isLeoAssistantHistoryAllowed')
    protected readonly isTabOrganizationFeatureEnabled_: boolean =
      loadTimeData.getBoolean('isTabOrganizationFeatureEnabled')
    protected readonly isHistoryEmbeddingsFeatureEnabled_: boolean =
      loadTimeData.getBoolean('isHistoryEmbeddingsFeatureEnabled')
    protected readonly isWorkspaceToolsFeatureEnabled_: boolean =
      loadTimeData.getBoolean('isWorkspaceToolsFeatureEnabled')
    // <if expr="enable_local_ai">
    protected readonly isOnDeviceSpeechModelAvailable_: boolean =
      loadTimeData.getBoolean('isOnDeviceSpeechModelAvailable')
    // </if>
    browserProxy_: BraveLeoAssistantBrowserProxy =
      BraveLeoAssistantBrowserProxyImpl.getInstance()
    manageUrl_: string | undefined = undefined

    protected onResetAssistantDataClick_() {
      const message =
        this.i18n('braveLeoAssistantResetAndClearDataConfirmationText')
      if(window.confirm(message)) {
        this.browserProxy_.resetLeoData()
      }
    }

    override connectedCallback() {
      super.connectedCallback()
      this.mirrorPrefs({
        'brave.ai_chat.tab_organization_enabled': 'tabOrganizationEnabledPref_',
        'brave.history_embeddings_enabled': 'historyEmbeddingsEnabledPref_',
      })

      this.updateShowLeoAssistantIcon_()
      this.updateCurrentPremiumStatus()

      this.addWebUiListener('settings-brave-leo-assistant-changed',
      (isLeoVisible: boolean) => {
        this.leoAssistantShowOnToolbar_ = isLeoVisible
      })

      this.browserProxy_.getSettingsHelper().getManageUrl()
        .then((value: { url: string}) => {
          this.manageUrl_ = value.url
        })
    }

    override firstUpdated(changedProperties: PropertyValues<this>) {
      super.firstUpdated(changedProperties)

      // Since there is no server-side event for premium status changing,
      // we should check often. And since purchase or login is performed in
      // a separate WebContents, we can check when focus is returned here.
      window.addEventListener('focus', () => {
        this.updateCurrentPremiumStatus()
      })
    }

    private updateShowLeoAssistantIcon_() {
      this.browserProxy_.getLeoIconVisibility().then((result) => {
        this.leoAssistantShowOnToolbar_ = result
      })
    }

    private updateCurrentPremiumStatus() {
      this.browserProxy_.getSettingsHelper().getPremiumStatus().then((value: { status: PremiumStatus; info: PremiumInfo | null; }) => {
        this.premiumStatus_ = value.status
      })
    }

    protected onShowOnToolbarSettingsBooleanControlChange_(e: Event) {
      e.stopPropagation()
      this.browserProxy_.toggleLeoIcon()
    }

    protected onAutocompleteSettingClick_() {
      Router.getInstance().navigateTo(routes.APPEARANCE, new URLSearchParams("highlight=#autocomplete-suggestion-sources"))
    }

    protected isPremiumUser_(): boolean {
      return this.premiumStatus_ === PremiumStatus.Active ||
          this.premiumStatus_ === PremiumStatus.ActiveDisconnected
    }

    protected onManageAccountPageClick_() {
      window.open(this.manageUrl_, "_self", "noopener noreferrer")
    }

    // Semantic history search and on-device speech recognition are there.
    private openPrivacySettings_() {
      Router.getInstance().navigateTo(routes.PRIVACY)
    }

    protected onSendPageContentSubLabelLinkClicked_() {
      this.openPrivacySettings_()
    }

    // <if expr="enable_local_ai">
    protected onDictationClick_() {
      this.openPrivacySettings_()
    }
    // </if>

    protected onTabOrganizationSubLabelLinkClicked_() {
      window.open(loadTimeData.getString('braveLeoAssistantTabOrganizationLearnMoreURL'), "_blank", "noopener noreferrer")
    }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-leo-assistant-page': BraveLeoAssistantPageElement
  }
}

customElements.define(
  BraveLeoAssistantPageElement.is, BraveLeoAssistantPageElement)
