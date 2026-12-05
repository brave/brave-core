// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '/shared/settings/md_select.css.js'
import 'chrome://resources/brave/leo.bundle.js'
import {I18nMixin} from 'chrome://resources/cr_elements/i18n_mixin.js'
import {PolymerElement} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js'
import {WebUiListenerMixin} from '/shared/settings/web_ui_listener_mixin.js'
import {PrefServiceObserverMixin} from '/shared/settings/prefs2/pref_service_observer_mixin.js'
import {Router} from '../router.js'
import {loadTimeData} from '../i18n_setup.js'
import {routes} from '../route.js';
import {getTemplate} from './brave_leo_assistant_page.html.js'
import {BraveLeoAssistantBrowserProxy,
  BraveLeoAssistantBrowserProxyImpl, PremiumStatus,
  PremiumInfo}
  from './brave_leo_assistant_browser_proxy.js'

const BraveLeoAssistantPageBase =
  WebUiListenerMixin(I18nMixin(PrefServiceObserverMixin(PolymerElement)))

/**
 * 'settings-brave-leo-assistant-page' is the settings page containing
 * brave's Leo Assistant features.
 */
class BraveLeoAssistantPageElement extends BraveLeoAssistantPageBase {
    static get is() {
        return 'settings-brave-leo-assistant-page'
    }

    static get template() {
        return getTemplate()
    }

    static get properties() {
      return {
        leoAssistantShowOnToolbar_: {
          type: Boolean,
          value: false,
          notify: true,
        },
        tabOrganizationEnabledPref_: Object,
        historyEmbeddingsEnabledPref_: Object,
        isPremiumUser_: {
          type: Boolean,
          value: false,
          computed: 'computeIsPremiumUser_(premiumStatus_)'
        },
        isHistoryFeatureEnabled_: {
          type: Boolean,
          value: () => loadTimeData.getBoolean('isLeoAssistantHistoryAllowed')
        },
        isTabOrganizationFeatureEnabled_: {
          type: Boolean,
          value: () => loadTimeData.getBoolean(
            'isTabOrganizationFeatureEnabled')
        },
        isHistoryEmbeddingsFeatureEnabled_: {
          type: Boolean,
          value: () => loadTimeData.getBoolean(
            'isHistoryEmbeddingsFeatureEnabled')
        },
        isWorkspaceToolsFeatureEnabled_: {
          type: Boolean,
          value: () => loadTimeData.getBoolean(
            'isWorkspaceToolsFeatureEnabled')
        },
        // <if expr="enable_local_ai">
        isOnDeviceSpeechModelAvailable_: {
          type: Boolean,
          value: () => loadTimeData.getBoolean(
            'isOnDeviceSpeechModelAvailable')
        },
        // </if>
      }
    }

    private declare isPremiumUser_: boolean
    private declare tabOrganizationEnabledPref_:
      chrome.settingsPrivate.PrefObject<boolean> | undefined
    private declare historyEmbeddingsEnabledPref_:
      chrome.settingsPrivate.PrefObject<boolean> | undefined

    declare isHistoryFeatureEnabled_: boolean
    declare isTabOrganizationFeatureEnabled_: boolean
    declare isHistoryEmbeddingsFeatureEnabled_: boolean
    declare isWorkspaceToolsFeatureEnabled_: boolean
    // <if expr="enable_local_ai">
    declare isOnDeviceSpeechModelAvailable_: boolean
    // </if>
    declare leoAssistantShowOnToolbar_: boolean
    premiumStatus_: PremiumStatus = PremiumStatus.Unknown
    browserProxy_: BraveLeoAssistantBrowserProxy =
      BraveLeoAssistantBrowserProxyImpl.getInstance()
    manageUrl_: string | undefined = undefined

    onResetAssistantData_() {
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
    }

    override ready () {
      super.ready()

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

    onLeoAssistantShowOnToolbarChange_(e: Event) {
      e.stopPropagation()
      this.browserProxy_.toggleLeoIcon()
    }

    openAutocompleteSetting_() {
      Router.getInstance().navigateTo(routes.APPEARANCE, new URLSearchParams("highlight=#autocomplete-suggestion-sources"))
    }

    computeIsPremiumUser_() {
      if (this.premiumStatus_ === PremiumStatus.Active || this.premiumStatus_ === PremiumStatus.ActiveDisconnected) {
        return true
      }

      return false
    }

    openManageAccountPage_() {
      window.open(this.manageUrl_, "_self", "noopener noreferrer")
    }

    // Semantic history search and on-device speech recognition are there.
    openPrivacySettings_() {
      Router.getInstance().navigateTo(routes.PRIVACY)
    }

    openTabOrganizationLearnMore_() {
      window.open(loadTimeData.getString('braveLeoAssistantTabOrganizationLearnMoreURL'), "_blank", "noopener noreferrer")
    }

    openCustomizationPage_() {
      const router = Router.getInstance();
      router.navigateTo(router.getRoutes().BRAVE_LEO_CUSTOMIZATION);
    }
}

customElements.define(
  BraveLeoAssistantPageElement.is, BraveLeoAssistantPageElement)
