// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import {NewTabOption, BraveNewTabBrowserProxy, BraveNewTabBrowserProxyImpl} from './brave_new_tab_browser_proxy.js'
import {getCss} from './brave_new_tab_page.css.js'
import {getHtml} from './brave_new_tab_page.html.js'

/**
 * 'settings-brave-new-tab-page' is the settings page containing
 * brave's new tab features.
 */

const SettingsBraveNewTabPageElementBase = WebUiListenerMixinLit(CrLitElement)

export class SettingsBraveNewTabPageElement extends SettingsBraveNewTabPageElementBase {
  static get is() {
    return 'settings-brave-new-tab-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      newTabShowOptions_: {type: Array},
      showNewTabDashboardSettings_: {type: Boolean},
    };
  }

  protected accessor newTabShowOptions_: NewTabOption[] = []
  protected accessor showNewTabDashboardSettings_: boolean = false

  browserProxy_: BraveNewTabBrowserProxy = BraveNewTabBrowserProxyImpl.getInstance();

  override connectedCallback() {
    super.connectedCallback()

    this.browserProxy_.getNewTabShowsOptionsList().then((list: NewTabOption[]) => {
      this.newTabShowOptions_ = list
    })
    this.browserProxy_.shouldShowNewTabDashboardSettings().then((show: boolean) => {
      this.showNewTabDashboardSettings_ = show
    })
    this.addWebUiListener(
      'show-new-tab-dashboard-settings-changed', (show: boolean) => {
        this.showNewTabDashboardSettings_ = show
    })
  }

  protected onCustomizeWidgetsClick_() {
    window.open("chrome://newTab?openSettings=1", "_self")
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-new-tab-page': SettingsBraveNewTabPageElement
  }
}

customElements.define(
  SettingsBraveNewTabPageElement.is, SettingsBraveNewTabPageElement)
