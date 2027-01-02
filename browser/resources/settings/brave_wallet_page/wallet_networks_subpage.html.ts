// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsWalletNetworksSubpageElement } from './wallet_networks_subpage.js'

export function getHtml(this: SettingsWalletNetworksSubpageElement) {
  return html`<!--_html_template_start_-->
<settings-subpage page-title="$i18n{walletNetworksLinkTitle}">
  <wallet-networks-list id="eth-networks-section"
                        .coin="${this.ethCoin}"
                        add-new-allowed
                        list-title="$i18n{walletEthNetworksListTitle}">
  </wallet-networks-list>
  <wallet-networks-list id="fil-networks-section"
                        .coin="${this.filCoin}"
                        list-title="$i18n{walletFilNetworksListTitle}">
  </wallet-networks-list>
  <wallet-networks-list id="sol-networks-section"
                        .coin="${this.solCoin}"
                        list-title="$i18n{walletSolNetworksListTitle}">
  </wallet-networks-list>
  ${this.isBitcoinEnabled ? html`
    <wallet-networks-list id="btc-networks-section"
                          .coin="${this.btcCoin}"
                          list-title="$i18n{walletBtcNetworksListTitle}">
    </wallet-networks-list>
  ` : nothing}
  ${this.isZCashEnabled ? html`
    <wallet-networks-list id="zec-networks-section"
                          .coin="${this.zecCoin}"
                          list-title="$i18n{walletZecNetworksListTitle}">
    </wallet-networks-list>
  ` : nothing}
  ${this.isCardanoEnabled ? html`
    <wallet-networks-list id="ada-networks-section"
                          .coin="${this.adaCoin}"
                          list-title="$i18n{walletCardanoNetworksListTitle}">
    </wallet-networks-list>
  ` : nothing}
  ${this.isPolkadotEnabled ? html`
    <wallet-networks-list id="dot-networks-section"
                          .coin="${this.dotCoin}"
                          list-title="$i18n{walletCardanoNetworksListTitle}">
    </wallet-networks-list>
  ` : nothing}
</settings-subpage>
<!--_html_template_end_-->`
}
