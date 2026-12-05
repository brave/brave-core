// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './wallet_networks_subpage.js'

import type {CrInputElement} from 'chrome://resources/cr_elements/cr_input/cr_input.js'

import {PrefService} from '/shared/settings/prefs2/pref_service.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsToggleButtonElement} from '../controls/settings_toggle_button.js'
import {Router} from '../router.js'
import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js'

import {
  BraveWalletBrowserProxy,
  BraveWalletBrowserProxyImpl
} from './brave_wallet_browser_proxy.js'

import type {
  Option,
  SolanaProvider,
  CardanoProvider
} from './brave_wallet_browser_proxy.js'

import {assert} from 'chrome://resources/js/assert.js'

import {getCss} from './brave_wallet_page.css.js'
import {getHtml} from './brave_wallet_page.html.js'

export interface SettingsBraveWalletPageElement {
  $: {
    walletAutoLockMinutes: CrInputElement
  }
}

interface CurrencyType {
  name: string,
  value: string,
}

const SettingsBraveWalletPageElementBase =
  WebUiListenerMixinLit(I18nMixinLit(SettingsViewMixinLit(CrLitElement)))

export class SettingsBraveWalletPageElement extends
    SettingsBraveWalletPageElementBase {
  static get is() {
    return 'settings-brave-wallet-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      ethereum_provider_options_: {type: Array},
      solana_provider_options_: {type: Array},
      cardano_provider_options_: {type: Array},
      transaction_simulation_opt_in_options_: {type: Array},
      currency_list_: {type: Array},
      isCardanoDAppSupportEnabled_: {type: Boolean},
      isTransactionSimulationsFeatureEnabled: {type: Boolean},
      isPrivateWindowsEnabled_: {type: Boolean},
      showRestartToast_: {type: Boolean},
      isZCashShieldedTxEnabled_: {type: Boolean},
    }
  }

  protected accessor ethereum_provider_options_: Option[] = []
  protected accessor solana_provider_options_: SolanaProvider[] = []
  protected accessor cardano_provider_options_: CardanoProvider[] = []
  protected accessor transaction_simulation_opt_in_options_: Option[] = []
  protected accessor currency_list_: CurrencyType[] = []
  protected accessor isTransactionSimulationsFeatureEnabled: boolean = false
  protected accessor isPrivateWindowsEnabled_: boolean = false
  protected accessor showRestartToast_: boolean = false
  protected accessor isZCashShieldedTxEnabled_: boolean = false
  protected accessor isCardanoDAppSupportEnabled_: boolean = false

  private browserProxy_: BraveWalletBrowserProxy =
    BraveWalletBrowserProxyImpl.getInstance()

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)
    this.browserProxy_.getWeb3ProviderList().then(list => {
      // TODO(petemill): provide wallets type
      this.ethereum_provider_options_ = JSON.parse(list)
    })
    this.browserProxy_.getSolanaProviderOptions().then(list => {
      // TODO(petemill): provide wallets type
      this.solana_provider_options_ = list
    })
    this.browserProxy_.getCardanoProviderOptions().then(list => {
      this.cardano_provider_options_ = list
    })
    this.browserProxy_.getAutoLockMinutes().then(val => {
      this.$.walletAutoLockMinutes.value = String(val)
    })
    this.browserProxy_.isTransactionSimulationsFeatureEnabled().then(val => {
      this.isTransactionSimulationsFeatureEnabled = val
    })
    this.browserProxy_.getTransactionSimulationOptInStatusOptions()
      .then(list => {
        this.transaction_simulation_opt_in_options_ = list
      })
    this.browserProxy_.getWalletInPrivateWindowsEnabled().then((val) => {
      this.isPrivateWindowsEnabled_ = val
    })
    this.browserProxy_.isZCashShieldedTxEnabled().then(val => {
      this.isZCashShieldedTxEnabled_ = val
    })
    this.browserProxy_.isCardanoDAppSupportEnabled().then(val => {
      this.isCardanoDAppSupportEnabled_ = val
    })

    this.currency_list_ = [
      { value: 'AED', name: 'AED' },
      { value: 'ARS', name: 'ARS' },
      { value: 'AUD', name: 'AUD' },
      { value: 'BDT', name: 'BDT' },
      { value: 'BHD', name: 'BHD' },
      { value: 'BMD', name: 'BMD' },
      { value: 'BRL', name: 'BRL' },
      { value: 'CAD', name: 'CAD' },
      { value: 'CHF', name: 'CHF' },
      { value: 'CLP', name: 'CLP' },
      { value: 'CZK', name: 'CZK' },
      { value: 'DKK', name: 'DKK' },
      { value: 'EUR', name: 'EUR' },
      { value: 'GBP', name: 'GBP' },
      { value: 'HKD', name: 'HKD' },
      { value: 'HUF', name: 'HUF' },
      { value: 'IDR', name: 'IDR' },
      { value: 'ILS', name: 'ILS' },
      { value: 'INR', name: 'INR' },
      { value: 'JPY', name: 'JPY' },
      { value: 'KRW', name: 'KRW' },
      { value: 'KWD', name: 'KWD' },
      { value: 'LKR', name: 'LKR' },
      { value: 'MMK', name: 'MMK' },
      { value: 'MXN', name: 'MXN' },
      { value: 'MYR', name: 'MYR' },
      { value: 'NGN', name: 'MGN' },
      { value: 'NOK', name: 'NOK' },
      { value: 'NZD', name: 'NZD' },
      { value: 'PHP', name: 'PHP' },
      { value: 'PKR', name: 'PKR' },
      { value: 'PLN', name: 'PLN' },
      { value: 'RUB', name: 'RUB' },
      { value: 'SAR', name: 'SAR' },
      { value: 'SEK', name: 'SEK' },
      { value: 'SGD', name: 'SGD' },
      { value: 'THB', name: 'THB' },
      { value: 'TRY', name: 'TRY' },
      { value: 'TWD', name: 'TWD' },
      { value: 'UAH', name: 'UAH' },
      { value: 'USD', name: 'USD' },
      { value: 'VEF', name: 'VEF' },
      { value: 'VND', name: 'VND' },
      { value: 'ZAR', name: 'ZAR' },
      { value: 'XAG', name: 'XAG' },
      { value: 'XAU', name: 'XAU' },
      { value: 'XDR', name: 'XDR' }
    ]
    this.currency_list_.
      every((item: CurrencyType) => assert(item.name === item.value))
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'networks':
        return this.shadowRoot.querySelector('#walletNetworksLinkRow')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }

  protected onAutoLockMinutesInput_() {
    let value = Number(this.$.walletAutoLockMinutes.value)
    if (Number.isNaN(value) || value < 1 || value > 10080) {
      return
    }
    PrefService.getInstance().setPrefValue('brave.wallet.auto_lock_minutes', value)
  }

  protected onWalletNetworksEditorClick_() {
    const router = Router.getInstance()
    router.navigateTo(router.getRoutes().BRAVE_WALLET_NETWORKS)
  }

  protected onResetWalletClick_() {
    const message = this.i18n('walletResetConfirmation')
    if (window.prompt(message) !== this.i18n('walletResetConfirmationPhrase')) {
      return
    }
    this.browserProxy_.resetWallet()
    window.alert(this.i18n('walletResetConfirmed'))
  }

  protected onResetZCashSyncStateClick_() {
    const message = this.i18n('resetZCashSyncStateConfirmation')
    if (window.prompt(message) !== this.i18n('walletResetConfirmationPhrase')) {
      return
    }
    this.browserProxy_.resetZCashSyncState()
    window.alert(this.i18n('resetZCashSyncStateConfirmed'))
  }

  protected onResetTransactionInfoClick_() {
    const message = this.i18n('walletResetTransactionInfoConfirmation')
    if (window.prompt(message) !== this.i18n('walletResetConfirmationPhrase')) {
      return
    }
    this.browserProxy_.resetTransactionInfo()
    window.alert(this.i18n('walletResetTransactionInfoConfirmed'))
  }

  protected onPrivateWindowsSettingsBooleanControlChange_(e: Event) {
    // Reflect the switch in the UI, but don't update the pref until restart.
    this.isPrivateWindowsEnabled_ =
      (e.target as SettingsToggleButtonElement).checked
    this.updateRestartToast_()
  }

  private updateRestartToast_() {
    // Show restart toast if current private windows pref
    // value does not match UI switch.
    this.browserProxy_.getWalletInPrivateWindowsEnabled().then(enabled => {
      if (enabled !== this.isPrivateWindowsEnabled_) {
        this.showRestartToast_ = true
      } else {
        this.showRestartToast_ = false
      }
    })
  }

  protected onRestartClick_(e: Event) {
    this.browserProxy_.setWalletInPrivateWindowsEnabled(
      this.isPrivateWindowsEnabled_
    ).then(() => {
        e.stopPropagation()
        window.open("chrome://restart", "_self")
      })
      .catch((error) => {
        console.error('Error setting Wallet in Private Windows:', error)
      })
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-wallet-page': SettingsBraveWalletPageElement;
  }
}

customElements.define(
  SettingsBraveWalletPageElement.is, SettingsBraveWalletPageElement)
