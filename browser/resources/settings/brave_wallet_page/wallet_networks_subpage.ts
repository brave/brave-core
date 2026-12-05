/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import './add_wallet_network_dialog.js'
import './wallet_networks_list.js'

import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {getCss} from './wallet_networks_subpage.css.js'
import {getHtml} from './wallet_networks_subpage.html.js'

import {
  BraveWalletBrowserProxy,
  BraveWalletBrowserProxyImpl
} from './brave_wallet_browser_proxy.js'

const SettingsWalletNetworksSubpageElementBase =
  SettingsViewMixinLit(
    I18nMixinLit(CrLitElement))

export class SettingsWalletNetworksSubpageElement extends
    SettingsWalletNetworksSubpageElementBase {
  static get is() {
    return 'settings-wallet-networks-subpage'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      isZCashEnabled: {type: Boolean},
      isBitcoinEnabled: {type: Boolean},
      isCardanoEnabled: {type: Boolean},
      isPolkadotEnabled: {type: Boolean},
    }
  }

  protected accessor isZCashEnabled: boolean = false
  protected accessor isBitcoinEnabled: boolean = false
  protected accessor isCardanoEnabled: boolean = false
  protected accessor isPolkadotEnabled: boolean = false
  protected readonly ethCoin: number = 60
  protected readonly filCoin: number = 461
  protected readonly solCoin: number = 501
  protected readonly btcCoin: number = 0
  protected readonly zecCoin: number = 133
  protected readonly adaCoin: number = 1815
  protected readonly dotCoin: number = 354

  private browserProxy_: BraveWalletBrowserProxy =
    BraveWalletBrowserProxyImpl.getInstance()

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)

    this.browserProxy_.isZCashEnabled().then((enabled: boolean) => {
      this.isZCashEnabled = enabled
    })

    this.browserProxy_.isBitcoinEnabled().then((enabled: boolean) => {
      this.isBitcoinEnabled = enabled
    })

    this.browserProxy_.isCardanoEnabled().then((enabled: boolean) => {
      this.isCardanoEnabled = enabled
    })

    this.browserProxy_.isPolkadotEnabled().then((enabled: boolean) => {
      this.isPolkadotEnabled = enabled
    })
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-wallet-networks-subpage': SettingsWalletNetworksSubpageElement;
  }
}

customElements.define(
  SettingsWalletNetworksSubpageElement.is, SettingsWalletNetworksSubpageElement)
