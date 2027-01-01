/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import './add_wallet_network_dialog.js'
import './wallet_networks_list.js'

import { SettingsViewMixin } from '../settings_page/settings_view_mixin.js'
import { I18nMixin } from 'chrome://resources/cr_elements/i18n_mixin.js'
import { PolymerElement } from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js'

import { BaseMixin } from '../base_mixin.js'

import { getTemplate } from './wallet_networks_subpage.html.js'

import {
  BraveWalletBrowserProxy,
  BraveWalletBrowserProxyImpl,
} from './brave_wallet_browser_proxy.js'

const SettingsWalletNetworksSubpageBase = SettingsViewMixin(
  I18nMixin(BaseMixin(PolymerElement)),
)

class SettingsWalletNetworksSubpage extends SettingsWalletNetworksSubpageBase {
  static get is() {
    return 'settings-wallet-networks-subpage'
  }

  static get template() {
    return getTemplate()
  }

  static get properties() {
    return {
      isZCashEnabled: {
        type: Boolean,
        value: false,
      },
      isBitcoinEnabled: {
        type: Boolean,
        value: false,
      },
      isCardanoEnabled: {
        type: Boolean,
        value: false,
      },
      isPolkadotEnabled: {
        type: Boolean,
        value: false,
      },
      ethCoin: {
        type: Number,
        value: 60,
      },
      filCoin: {
        type: Number,
        value: 461,
      },
      solCoin: {
        type: Number,
        value: 501,
      },
      btcCoin: {
        type: Number,
        value: 0,
      },
      zecCoin: {
        type: Number,
        value: 133,
      },
      adaCoin: {
        type: Number,
        value: 1815,
      },
      dotCoin: {
        type: Number,
        value: 354,
      },
    }
  }

  declare private isZCashEnabled: boolean
  declare private isBitcoinEnabled: boolean
  declare private isCardanoEnabled: boolean
  declare private isPolkadotEnabled: boolean
  declare private ethCoin: number
  declare private filCoin: number
  declare private solCoin: number
  declare private btcCoin: number
  declare private zecCoin: number
  declare private adaCoin: number
  declare private dotCoin: number

  private browserProxy_: BraveWalletBrowserProxy =
    BraveWalletBrowserProxyImpl.getInstance()

  override ready() {
    super.ready()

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

customElements.define(
  SettingsWalletNetworksSubpage.is,
  SettingsWalletNetworksSubpage,
)
