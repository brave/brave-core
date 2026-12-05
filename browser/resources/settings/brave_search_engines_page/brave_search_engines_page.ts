/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * you can obtain one at https://mozilla.org/MPL/2.0/. */

import '../search_page/search_engine_icon.js';

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {RouteObserverMixinLit, Router} from '../router.js'
import {routes} from '../route.js'
import {loadTimeData} from '../i18n_setup.js'
import {BraveSearchEnginesPageBrowserProxyImpl} from './brave_search_engines_page_browser_proxy.js'
import {getCss} from './brave_search_engines_page.css.js'
import {getHtml} from './brave_search_engines_page.html.js'
import type {CrToastElement} from 'chrome://resources/cr_elements/cr_toast/cr_toast.js'
import type {SearchEngine} from '../search_page/search_engines_browser_proxy.js'

const SettingsBraveSearchEnginesPageElementBase =
  WebUiListenerMixinLit(PrefServiceObserverMixinLit(
    I18nMixinLit(RouteObserverMixinLit(CrLitElement))))

export class SettingsBraveSearchEnginesPageElement extends
    SettingsBraveSearchEnginesPageElementBase {
  static get is() {
    return 'settings-brave-search-engines-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      // The list of private search engines.
      privateSearchEngines_: {type: Array},

      // The selected default private search engine.
      defaultPrivateSearchEngine_: {type: Object},

      // Boolean to check whether we need to show the dialog or not.
      showPrivateSearchEngineListDialog_: {type: Boolean},

      // The label of the confirmation toast that is displayed when the user
      // chooses a default private search engine.
      confirmationToastLabel_: {type: String},

      // The default search provider pref, used to detect enforcement.
      defaultSearchProviderPref_: {type: Object},

      // <if expr="enable_web_discovery">
      webDiscoveryEnabledPref_: {type: Object},
      // </if>
    }
  }

  accessor privateSearchEngines_: SearchEngine[] = []
  protected accessor showPrivateSearchEngineListDialog_: boolean = false
  protected accessor defaultPrivateSearchEngine_: SearchEngine|undefined
  protected accessor confirmationToastLabel_: string = ''
  protected accessor defaultSearchProviderPref_:
    chrome.settingsPrivate.PrefObject|undefined
  // <if expr="enable_web_discovery">
  protected accessor webDiscoveryEnabledPref_:
    chrome.settingsPrivate.PrefObject<boolean>|undefined
  // </if>

  browserProxy_ = BraveSearchEnginesPageBrowserProxyImpl.getInstance()

  override connectedCallback() {
    super.connectedCallback()

    this.mirrorPrefs({
      'default_search_provider_data.template_url_data':
        'defaultSearchProviderPref_',
      // <if expr="enable_web_discovery">
      'brave.web_discovery_enabled': 'webDiscoveryEnabledPref_',
      // </if>
    })

    const updatePrivateSearchEngines = (list: SearchEngine[]) => {
      this.privateSearchEngines_ = list
    }

    this.browserProxy_.getPrivateSearchEnginesList().then(updatePrivateSearchEngines)
    this.addWebUiListener(
      'private-search-engines-changed', updatePrivateSearchEngines)
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    if (changedProperties.has('privateSearchEngines_')) {
      this.defaultPrivateSearchEngine_ =
        this.computeDefaultPrivateSearchEngine_()
    }
  }

  override currentRouteChanged() {
    this.showPrivateSearchEngineListDialog_ =
      Router.getInstance().getCurrentRoute() === routes.PRIVATE_SEARCH
  }

  protected onOpenPrivateDialogButtonClick_() {
    Router.getInstance().navigateTo(routes.PRIVATE_SEARCH)
  }

  protected onPrivateSearchEngineListDialogClose_() {
    Router.getInstance().navigateTo(routes.SEARCH)
  }

  protected onPrivateSearchEngineChanged_(
      e: CustomEvent<{searchEngine: SearchEngine}>) {
    this.confirmationToastLabel_ = this.i18n(
      'privateSearchEnginesConfirmationToastLabel', e.detail.searchEngine.name)
    this.shadowRoot.querySelector<CrToastElement>(
      '#confirmationToast')!.show()
  }

  protected shouldShowSearchSuggestToggle_() {
    return !loadTimeData.getBoolean('isGuest')
  }

  protected shouldShowPrivateSearchProvider_(
    pref: chrome.settingsPrivate.PrefObject|undefined)
  {
    // When default search engine is enforced, configured provider is not used.
    // If we install search provider extension, that extension will be used on normal and
    // private(tor) window. So, just hide this option.
    return !loadTimeData.getBoolean('isGuest') && !this.isPrefManaged_(pref)
  }

  // eslint-disable-next-line @webui-eslint/lit-member-visibility
  protected isPrefManaged_(pref: chrome.settingsPrivate.PrefObject|undefined) {
    return !!pref &&
        pref.enforcement === chrome.settingsPrivate.Enforcement.ENFORCED
  }

  private isWebDiscoveryNativeEnabled_() {
    return loadTimeData.getBoolean('isWebDiscoveryNativeEnabled');
  }

  private computeDefaultPrivateSearchEngine_() {
    return this.privateSearchEngines_.find(engine => engine.default)
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-search-engines-page': SettingsBraveSearchEnginesPageElement
  }
}

customElements.define(
    SettingsBraveSearchEnginesPageElement.is,
    SettingsBraveSearchEnginesPageElement)
