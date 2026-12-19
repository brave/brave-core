// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsBraveWalletPageElement } from './brave_wallet_page.js'

export function getHtml(this: SettingsBraveWalletPageElement) {
  return html`<!--_html_template_start_-->
<settings-section
  id="web3"
  page-title="$i18n{braveWallet}">

  <div class="settings-box first">
    <div class="start">$i18n{defaultEthereumWalletDesc}</div>
    <settings-dropdown-menu id="defaultEthereumWalletType"
      pref-key="brave.wallet.default_wallet2"
      .menuOptions="${this.ethereum_provider_options_}">
    </settings-dropdown-menu>
  </div>
  <div class="settings-box">
    <div class="start">$i18n{defaultSolanaWalletDesc}</div>
    <settings-dropdown-menu id="defaultSolanaWalletType"
      pref-key="brave.wallet.default_solana_wallet"
      .menuOptions="${this.solana_provider_options_}">
    </settings-dropdown-menu>
  </div>
  <div ?hidden="${!this.isCardanoDAppSupportEnabled_}">
    <div class="settings-box">
      <div class="start">$i18n{defaultCardanoWalletDesc}</div>
      <settings-dropdown-menu id="defaultCardanoWalletType"
        pref-key="brave.wallet.default_cardano_wallet"
        .menuOptions="${this.cardano_provider_options_}">
      </settings-dropdown-menu>
    </div>
  </div>
  <div class="settings-box">
    <div class="start">$i18n{defaultBaseCurrencyDesc}</div>
    <settings-dropdown-menu id="defaultBaseCurrencyType"
      pref-key="brave.wallet.default_base_currency"
      .menuOptions="${this.currency_list_}">
    </settings-dropdown-menu>
  </div>
  <div class="settings-box"
      ?hidden="${!this.isTransactionSimulationsFeatureEnabled}">
    <div class="start">$i18nRaw{transactionSimulationDesc}</div>
    <settings-dropdown-menu id="transactionSimulationOptInStatus"
      pref-key="brave.wallet.transaction_simulation_opt_in_status"
      .menuOptions="${this.transaction_simulation_opt_in_options_}">
    </settings-dropdown-menu>
  </div>
  <settings-toggle-button id="enableNftDiscovery"
    class="cr-row"
    pref-key="brave.wallet.nft_discovery_enabled"
    label="$i18n{enableNftDiscoveryLabel}"
    sub-label="$i18n{enableNftDiscoveryDesc}"
    learn-more-url="$i18n{enableNftDiscoveryLearnMoreURL}">
  </settings-toggle-button>
  <settings-toggle-button id="enablePrivateWindows"
    class="cr-row"
    .checked="${this.isPrivateWindowsEnabled_}"
    @settings-boolean-control-change="${this.onPrivateWindowsSettingsBooleanControlChange_}"
    label="$i18n{enablePrivateWindowsLabel}"
    sub-label="$i18n{enablePrivateWindowsDesc}">
  </settings-toggle-button>
  <div class="settings-box">
    <div class="flex cr-padded-text">
      <div>$i18n{autoLockMinutes}</div>
      <div class="secondary">$i18n{autoLockMinutesDesc}</div>
    </div>
    <cr-input
      id="walletAutoLockMinutes" type="number"
      class="flex-container"
      value="$i18n{autoLockMinutesValue}"
      @input="${this.onAutoLockMinutesInput_}"
      min="1"
      max="10080">
    </cr-input>
  </div>
  ${this.showRestartToast_ ? html`
    <div id="needsRestart">
      <div class="flex-container">
        <div class="flex restart-notice" jstcache="0">$i18n{restartNotice}</div>
        <div class="flex">
          <button id="restartButton" class="primary" tabindex="9"
              @click="${this.onRestartClick_}">
            $i18n{relaunchButtonLabel}
          </button>
        </div>
      </div>
    </div>
  ` : nothing}
  <cr-link-row id="walletNetworksLinkRow"
    class="hr" label="$i18n{walletNetworksLinkTitle}"
    sub-label="$i18n{walletNetworksItemDesc}"
    @click="${this.onWalletNetworksEditorClick_}"
    role-description="$i18n{subpageArrowRoleDescription}">
  </cr-link-row>

  ${this.isZCashShieldedTxEnabled_ ? html`
    <div class="settings-box " @click="${this.onResetZCashSyncStateClick_}">
      <div class="flex cr-padded-text reset-transaction-info">
        <div>$i18n{resetZCashSyncStateInfo}</div>
        <div class="secondary">$i18n{resetZCashSyncStateDesc}</div>
      </div>
    </div>
  ` : nothing}
  <div class="settings-box " @click="${this.onResetTransactionInfoClick_}">
    <div class="flex cr-padded-text reset-transaction-info">
      <div>$i18n{resetTransactionInfo}</div>
      <div class="secondary">$i18n{resetTransactionInfoDesc}</div>
    </div>
  </div>
  <div class="settings-box " @click="${this.onResetWalletClick_}">
    <div class="flex cr-padded-text reset-wallet">
      <div>$i18n{resetWallet}</div>
    </div>
  </div>

</settings-section>
<!--_html_template_end_-->`
}
