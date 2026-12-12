// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_icon_button/cr_icon_button.js';

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {getCss} from './brave_vpn_page.css.js'
import {getHtml} from './brave_vpn_page.html.js'
// <if expr="is_win">
import {BraveVPNBrowserProxy, BraveVPNBrowserProxyImpl} from './brave_vpn_browser_proxy.js';
import {SettingsToggleButtonElement} from '../controls/settings_toggle_button.js'
// </if>

export interface SettingsBraveVpnPageElement {
  $: {
    // <if expr="is_win">
    toggleShowInSystemTray: SettingsToggleButtonElement
    // </if>
  }
}

const SettingsBraveVpnPageElementBase =
  I18nMixinLit(WebUiListenerMixinLit(CrLitElement))

/**
 * 'settings-brave-vpn-page' is the settings page containing
 * brave's vpn features.
 */
export class SettingsBraveVpnPageElement
    extends SettingsBraveVpnPageElementBase {

  static get is() {
    return 'settings-brave-vpn-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      toggleWireguardSubLabel_: {type: String},
      braveVpnConnected_: {type: Boolean},
      // <if expr="is_win">
      showInSystemTray_: {type: Boolean},
      // </if>
    }
  }

  protected accessor toggleWireguardSubLabel_: string = '';
  protected accessor braveVpnConnected_: boolean = false;
  // <if expr="is_win">
  protected accessor showInSystemTray_: boolean = false;
  private vpnBrowserProxy_: BraveVPNBrowserProxy =
    BraveVPNBrowserProxyImpl.getInstance();
  // </if>

  override connectedCallback() {
    super.connectedCallback();
    this.addWebUiListener('brave-vpn-state-change',
      this.onVpnStateChange.bind(this))
    // <if expr="is_win">
    this.vpnBrowserProxy_.isBraveVpnConnected()
      .then(this.onVpnStateChange.bind(this))
    this.vpnBrowserProxy_.showInSystemTray().then((enabled: boolean) => {
      this.showInSystemTray_ = enabled
    })
    // </if>
  }

  private onVpnStateChange(connected: boolean) {
    this.braveVpnConnected_ = connected
    this.updateState()
  }

  // <if expr="is_win">
  protected onShowInSystemTraySettingsBooleanControlChange_ () {
    this.vpnBrowserProxy_.
      setShowInSystemTray(this.$.toggleShowInSystemTray.checked)
  }
  // </if>

  private updateState() {
    this.toggleWireguardSubLabel_ = this.braveVpnConnected_ ?
      this.i18n('sublabelVpnConnected') : ''
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-vpn-page': SettingsBraveVpnPageElement
  }
}

customElements.define(
  SettingsBraveVpnPageElement.is, SettingsBraveVpnPageElement)
