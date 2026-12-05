// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './brave_extensions_manifest_v2_subpage.js';

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {SettingsCheckboxElement} from '../controls/settings_checkbox.js';
import {loadTimeData} from '../i18n_setup.js';
import {Router} from '../router.js';

import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js';

import {BraveDefaultExtensionsBrowserProxyImpl} from './brave_default_extensions_browser_proxy.js'
import {getCss} from './brave_default_extensions_page.css.js'
import {getHtml} from './brave_default_extensions_page.html.js'

const SettingsBraveDefaultExtensionsPageElementBase =
  SettingsViewMixinLit(WebUiListenerMixinLit(PrefServiceObserverMixinLit(CrLitElement)))

export interface SettingsBraveDefaultExtensionsPageElement {
  $: {
    widevineEnabled: SettingsCheckboxElement,
  }
}

/**
 * 'settings-brave-default-extensions-page' is the settings page containing
 * brave's default extensions.
 */
export class SettingsBraveDefaultExtensionsPageElement extends SettingsBraveDefaultExtensionsPageElementBase {
  static get is() {
    return 'settings-brave-default-extensions-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      showRestartToast_: {type: Boolean},
      googleLoginPref_: {type: Object},
      mediaRouterPref_: {type: Object},
      widevineEnabled_: {type: Boolean},
    }
  }

  private browserProxy_ = BraveDefaultExtensionsBrowserProxyImpl.getInstance()
  protected accessor showRestartToast_: boolean = false
  protected accessor googleLoginPref_:
      chrome.settingsPrivate.PrefObject<boolean> | undefined
  protected accessor mediaRouterPref_:
      chrome.settingsPrivate.PrefObject<boolean> | undefined
  protected accessor widevineEnabled_: boolean = false
  protected readonly isExtensionsManifestV2FeatureEnabled_: boolean =
      loadTimeData.getBoolean('extensionsManifestV2Feature')

  override connectedCallback() {
    super.connectedCallback()

    this.mirrorPrefs({
      'signin.allowed_on_next_startup': 'googleLoginPref_',
      'brave.enable_media_router_on_restart': 'mediaRouterPref_',
    })

    this.addWebUiListener(
      'brave-needs-restart-changed', (needsRestart: boolean) => {
        this.showRestartToast_ = needsRestart
    })
    this.browserProxy_.getRestartNeeded().then(show => {
      this.showRestartToast_ = show
    })

    const setWidevineEnabled = (enabled: boolean) => {
      this.widevineEnabled_ = enabled
    }
    this.addWebUiListener('widevine-enabled-changed', setWidevineEnabled)
    this.browserProxy_.isWidevineEnabled().then(setWidevineEnabled)
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'manageV2Extensions':
        return this.shadowRoot.querySelector('#manageV2Extensions')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }

  protected onRestartBrowserClick_(e: Event) {
    e.stopPropagation()
    window.open("chrome://restart", "_self")
  }

  protected onWidevineEnabledSettingsBooleanControlChange_() {
    this.browserProxy_.setWidevineEnabled(this.$.widevineEnabled.checked)
  }

  protected onOpenManageV2ExtensionPageClick_() {
    const router = Router.getInstance();
    router.navigateTo(router.getRoutes().EXTENSIONS_V2);
  }

  protected onOpenExtensionsPageClick_() {
    window.open("chrome://extensions", "_self")
  }

  protected onOpenKeyboardShortcutsPageClick_() {
    window.open("chrome://extensions/shortcuts", "_self")
  }

  protected onOpenWebStoreUrlClick_() {
    window.open(loadTimeData.getString('getMoreExtensionsUrl'), undefined, 'noreferrer')
  }

  protected shouldShowRestartForGoogleLogin_(value: boolean | undefined) {
    return value !== undefined &&
        this.browserProxy_.wasSignInEnabledAtStartup() != value
  }

  protected shouldShowRestartForMediaRouter_(value: boolean | undefined) {
    return value !== undefined &&
        this.browserProxy_.isMediaRouterEnabled() != value
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-default-extensions-page': SettingsBraveDefaultExtensionsPageElement
  }
}

customElements.define(
  SettingsBraveDefaultExtensionsPageElement.is, SettingsBraveDefaultExtensionsPageElement)
