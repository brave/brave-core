// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import { I18nMixinLit } from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { WebUiListenerMixinLit } from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'
import { PrefServiceObserverMixinLit } from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import { sendWithPromise } from 'chrome://resources/js/cr.js'
import { loadTimeData } from "../i18n_setup.js"
import { getCss } from './toolbar.css.js'
import { getHtml } from './toolbar.html.js'
import {pageVisibility} from '../page_visibility.js';
import {Route, RouteObserverMixinLit, Router} from '../router.js';
import {routes} from '../route.js';

// <if expr="enable_brave_wallet">
import { BraveWalletBrowserProxy, BraveWalletBrowserProxyImpl } from '../brave_wallet_page/brave_wallet_browser_proxy.js';
// </if>

const SettingsBraveAppearanceToolbarElementBase = WebUiListenerMixinLit(RouteObserverMixinLit(
  I18nMixinLit(PrefServiceObserverMixinLit(CrLitElement))
))

type PrefObject<T> = chrome.settingsPrivate.PrefObject<T>

// Same rule as upstream's appearance page, which this toggle moved out of.
function isHomeButtonVisible(): boolean {
  const appearance = pageVisibility?.appearance
  return typeof appearance === 'object' ? appearance.homeButton
                                        : appearance !== false
}

/**
 * 'settings-brave-appearance-toolbar' is the settings page area containing
 * brave's appearance settings related to the toolbar.
 */
export class SettingsBraveAppearanceToolbarElement extends SettingsBraveAppearanceToolbarElementBase {
  static get is() {
    return 'settings-brave-appearance-toolbar'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      compactModeToggleEnabled_: {type: Boolean},
      showHomeButtonPref_: {type: Object},
      homepageIsNewTabPagePref_: {type: Object},
      homepagePref_: {type: Object},
      autocompleteEnabledPref_: {type: Object},
    }
  }

  protected readonly isShowBraveShieldsInPageInfoEnabled_: boolean =
      loadTimeData.getBoolean('isShowBraveShieldsInPageInfoEnabled')
  protected accessor compactModeToggleEnabled_: boolean = true
  protected readonly homeButtonVisible_: boolean = isHomeButtonVisible()
  // Mirrored from the global PrefService, purely so this element's own
  // template can read the current values for sub-labels and conditions.
  // The controls themselves read/write via `pref-key` directly.
  protected accessor showHomeButtonPref_: PrefObject<boolean>|undefined
  protected accessor homepageIsNewTabPagePref_: PrefObject<boolean>|undefined
  protected accessor homepagePref_: PrefObject<string>|undefined
  protected accessor autocompleteEnabledPref_: PrefObject<boolean>|undefined

  override connectedCallback() {
    super.connectedCallback()
    sendWithPromise<boolean>('getIsCompactModeToggleEnabled').then(
        (enabled: boolean) => { this.compactModeToggleEnabled_ = enabled })
    this.addWebUiListener(
        'compact-mode-toggle-enabled-changed',
        (enabled: boolean) => { this.compactModeToggleEnabled_ = enabled })

    this.mirrorPrefs({
      'browser.show_home_button': 'showHomeButtonPref_',
      'homepage_is_newtabpage': 'homepageIsNewTabPagePref_',
      'homepage': 'homepagePref_',
      'brave.autocomplete_enabled': 'autocompleteEnabledPref_',
    })
  }

  /**
   * RouteObserverMixin
   */
  override async currentRouteChanged(route: Route) {
    if (route !== routes.APPEARANCE) {
      return;
    }
    const elemToHighlight = Router.getInstance().getQueryParameters().get('highlight');
    if (!elemToHighlight) {
      return;
    }

    // The first call happens before the initial render.
    await this.updateComplete

    const elem = this.shadowRoot.querySelector(elemToHighlight)
    if (!elem) {
      return
    }

    requestAnimationFrame(() => elem.scrollIntoView())
  }

  /**
 * @param showHomepage Whether to show home page.
 * @param isNtp Whether to use the NTP as the home page.
 * @param homepageValue If not using NTP, use this URL.
 */
  protected getShowHomeSubLabel_(
    showHomepage: boolean|undefined, isNtp: boolean|undefined,
    homepageValue: string|undefined): string {
    if (!showHomepage) {
      return this.i18n('homeButtonDisabled');
    }
    if (isNtp) {
      return this.i18n('homePageNtp');
    }
    return homepageValue || this.i18n('customWebAddress');
  }

  private isBraveRewardsSupported_() {
    return loadTimeData.getBoolean('isBraveRewardsSupported')
  }

  private showBraveVPNOption_() {
    return loadTimeData.getBoolean('isBraveVPNEnabled')
  }

  // <if expr="enable_ai_chat">
  protected showLeoAssistant_() {
    return loadTimeData.getBoolean('isLeoAssistantAllowed')
  }
  // </if>

  protected showCommandsInOmnibox_() {
    return loadTimeData.getBoolean('showCommandsInOmnibox')
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-appearance-toolbar': SettingsBraveAppearanceToolbarElement
  }
}

customElements.define(SettingsBraveAppearanceToolbarElement.is, SettingsBraveAppearanceToolbarElement)
