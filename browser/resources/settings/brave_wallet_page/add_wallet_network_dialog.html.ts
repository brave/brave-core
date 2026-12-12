// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing, repeat } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsBraveAddWalletNetworkDialogElement } from './add_wallet_network_dialog.js'

export function getHtml(this: SettingsBraveAddWalletNetworkDialogElement) {
  return html`<!--_html_template_start_-->
<cr-dialog show-close-button show-on-attach>
  <div slot="title">$i18n{walletAddNetworkDialogTitle}</div>
  <div slot="body">
    ${this.addNewAllowed ? html`
      <div class="search-separator">
        <searchable-drop-down-cros .items="${this.searchItems_}"
                              id="searchDropDown"
                              label="$i18n{walletAddNetworkDialogSearchForNetworkLabel}"
                              @value-changed="${this.onSearchValueChanged_}"
                              update-value-on-input
                              placeholder="$i18n{walletAddNetworkDialogSearchForNetworkPlaceholder}">
        </searchable-drop-down-cros>
      </div>
    ` : nothing}
    <cr-input id="chainId"
              label="$i18n{walletAddNetworkDialogChainIdTitle}"
              type="text"
              placeholder="$i18n{walletAddNetworkDialogChainIdPlaceholder}"
              spellcheck="false"
              error-message="${this.invalidChainIdMessage_}"
              .invalid="${this.chainIdInvalid_}"
              class="mandatory"
              @input="${this.onChainIdInput_}"
              @value-changed="${this.onChainIdValueChanged_}"
              ?readonly="${!this.addNewAllowed}"
              .value="${this.chainIdValue_}">
    </cr-input>
    <cr-input id="chainName"
              label="$i18n{walletAddNetworkDialogChainNameTitle}"
              type="text"
              placeholder="$i18n{walletAddNetworkDialogChainNamePlaceholder}"
              spellcheck="false"
              error-message="$i18n{walletAddNetworkMandarotyFieldError}"
              .invalid="${this.chainNameInvalid_}"
              class="mandatory"
              @input="${this.onChainNameInput_}"
              @value-changed="${this.onChainNameValueChanged_}"
              .value="${this.chainNameValue_}">
    </cr-input>
    <cr-input id="currencyName"
              label="$i18n{walletAddNetworkDialogCurrencyNameTitle}"
              type="text"
              placeholder="$i18n{walletAddNetworkDialogCurrencyNamePlaceholder}"
              error-message="$i18n{walletAddNetworkInvalidURLInput}"
              spellcheck="false"
              class="wallet-input"
              @input="${this.onCurrencyNameInput_}"
              @value-changed="${this.onCurrencyNameValueChanged_}"
              .value="${this.currencyNameValue_}">
    </cr-input>
    <cr-input id="currencySymbol"
              label="$i18n{walletAddNetworkDialogCurrencySymbolTitle}"
              type="text"
              placeholder="$i18n{walletAddNetworkDialogCurrencySymbolPlaceholder}"
              error-message="$i18n{walletAddNetworkInvalidURLInput}"
              spellcheck="false"
              @input="${this.onCurrencySymbolInput_}"
              @value-changed="${this.onCurrencySymbolValueChanged_}"
              class="wallet-input"
              .value="${this.currencySymbolValue_}">
    </cr-input>
    <cr-input id="currencyDecimals"
              label="$i18n{walletAddNetworkDialogCurrencyDecimalsTitle}"
              type="number"
              placeholder="$i18n{walletAddNetworkDialogCurrencyDecimalsPlaceholder}"
              error-message="$i18n{walletAddNetworkInvalidURLInput}"
              spellcheck="false"
              @input="${this.onCurrencyDecimalsInput_}"
              @value-changed="${this.onCurrencyDecimalsValueChanged_}"
              class="wallet-input"
              .value="${this.currencyDecimalsValue_}">
    </cr-input>
    <div>
      <div class="settings-row urls-button-container">
        <span>$i18n{walletAddNetworkDialogRpcTitle}</span>
        <cr-icon-button iron-icon="cr:add"
                        class="icon-picture-button"
                        id="rpc-plus-button"
                        @click="${this.onAddRpcUrlClick_}"
                        ?disabled="${this.isRpcPlusButtonDisabled_}">
        </cr-icon-button>
      </div>
      <cr-radio-group id="rpcRadioGroup"
                      .selected="${this.selectedRpcUrl}"
                      @selected-changed="${this.onRpcUrlSelectedChanged_}">
        ${repeat(this.rpcUrls, (item) => item, (item, index) => html`
          <cr-radio-button name="${item.value}">
            <cr-input type="url"
                      class="rpc-endpoint"
                      data-index="${index}"
                      placeholder="$i18n{walletAddNetworkDialogUrlPlaceholder}"
                      error-message="$i18n{walletAddNetworkInvalidURLInput}"
                      spellcheck="false"
                      @input="${this.onRpcUrlInput_}"
                      @value-changed="${this.onRpcUrlValueChanged_}"
                      .value="${item.value}">
            </cr-input>
          </cr-radio-button>
        `)}
      </cr-radio-group>
    </div>
    <div>
      <div class="settings-row urls-button-container">
        <span>$i18n{walletAddNetworkDialogIconsTitle}</span>
        <cr-icon-button iron-icon="cr:add" class="icon-picture-button wallet-input"
                        id="icon-plus-button" @click="${this.onAddIconUrlClick_}"
                        ?disabled="${this.isIconPlusButtonDisabled_}"
                        type="url">
        </cr-icon-button>
      </div>
      <div class="urls-list" id="icon-urls-list">
        ${repeat(this.iconUrls, (item) => item, (item, index) => html`
          <cr-input type="url"
                    data-index="${index}"
                    placeholder="$i18n{walletAddNetworkDialogUrlPlaceholder}"
                    error-message="$i18n{walletAddNetworkInvalidURLInput}"
                    spellcheck="false"
                    @input="${this.onIconUrlInput_}"
                    @value-changed="${this.onIconUrlValueChanged_}"
                    .value="${item.value}"
                    class="wallet-input">
          </cr-input>
        `)}
      </div>
    </div>
    <div>
      <div class="settings-row urls-button-container">
        <span>$i18n{walletAddNetworkDialogBlocksTitle}</span>
        <cr-icon-button iron-icon="cr:add"
                        class="icon-picture-button"
                        id="block-plus-button"
                        @click="${this.onAddBlockUrlClick_}"
                        ?disabled="${this.isBlockPlusButtonDisabled_}">
        </cr-icon-button>
      </div>
      <div class="urls-list" id="block-urls-list">
        ${repeat(this.blockUrls, (item) => item, (item, index) => html`
          <cr-input type="url"
                    data-index="${index}"
                    placeholder="$i18n{walletAddNetworkDialogUrlPlaceholder}"
                    error-message="$i18n{walletAddNetworkInvalidURLInput}"
                    spellcheck="false"
                    @input="${this.onBlockUrlInput_}"
                    @value-changed="${this.onBlockUrlValueChanged_}"
                    .value="${item.value}"
                    class="wallet-input">
          </cr-input>
        `)}
      </div>
    </div>
  </div>
  <div slot="button-container" class="button-separator">
    <div class="error-text" id="currency-error"
         ?hidden="${this.isCurrencyErrorHidden_}">
      $i18n{walletAddNetworkDialogFillNativeCurrencyInfo}
    </div>
    <div class="error-text" id="submission-error"
         ?hidden="${this.isSubmissionErrorHidden_}">
      ${this.submissionErrorMessage_}
    </div>
    <cr-button class="action-button" @click="${this.onAddNetworkClick_}"
               ?disabled="${!this.isSubmitButtonEnabled_}">
      $i18n{walletNetworkAdd}
    </cr-button>
  </div>
</cr-dialog>
<!--_html_template_end_-->`
}
