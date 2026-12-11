// Copyright (c) 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';
import 'chrome://resources/cr_elements/cr_icon_button/cr_icon_button.js';
import 'chrome://resources/cr_elements/cr_radio_button/cr_radio_button.js';
import 'chrome://resources/cr_elements/cr_radio_group/cr_radio_group.js';
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {loadTimeData} from '../i18n_setup.js'
import {NetworkInfo, BraveWalletBrowserProxy, BraveWalletBrowserProxyImpl} from './brave_wallet_browser_proxy.js';
import {CrInputElement} from 'chrome://resources/cr_elements/cr_input/cr_input.js'
import {getCss} from './add_wallet_network_dialog.css.js'
import {getHtml} from './add_wallet_network_dialog.html.js'
import '../ui/searchable_drop_down_cros.js';
import type {SearchableDropDownCrosElement} from '../ui/searchable_drop_down_cros.js';

const SettingsBraveAddWalletNetworkDialogElementBase =
  I18nMixinLit(CrLitElement)

export interface Url {
  value: string;
}

export interface ExtendedNetworkInfo extends NetworkInfo {
  searchString: string;
}

export type UrlType = 'rpc' | 'icon' | 'block';

export class SettingsBraveAddWalletNetworkDialogElement extends SettingsBraveAddWalletNetworkDialogElementBase {
  static get is() {
    return 'add-wallet-network-dialog'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      addNewAllowed: {type: Boolean},
      coin: {type: Number},
      networks: {type: Array},
      selected: {type: Object},
      selectedRpcUrl: {type: String},
      rpcUrls: {type: Array},
      iconUrls: {type: Array},
      blockUrls: {type: Array},
      isRpcPlusButtonDisabled_: {type: Boolean},
      isIconPlusButtonDisabled_: {type: Boolean},
      isBlockPlusButtonDisabled_: {type: Boolean},
      isSubmitButtonEnabled_: {type: Boolean},
      chainIdValue_: {type: String},
      invalidChainIdMessage_: {type: String},
      chainIdInvalid_: {type: Boolean},
      chainNameValue_: {type: String},
      chainNameInvalid_: {type: Boolean},
      isCurrencyErrorHidden_: {type: Boolean},
      isSubmissionErrorHidden_: {type: Boolean},
      submissionErrorMessage_: {type: String},
      currencyNameValue_: {type: String},
      currencySymbolValue_: {type: String},
      currencyDecimalsValue_: {type: String},
      searchItems_: {type: Array},
    };
  }

  accessor addNewAllowed: boolean = false;
  accessor coin: number = 0;
  accessor networks: NetworkInfo[] = [];
  accessor selected: NetworkInfo | Record<string, never> = {};
  protected accessor selectedRpcUrl: string = '';
  protected accessor rpcUrls: Url[] = [{ value: '' }];
  protected accessor iconUrls: Url[] = [{ value: '' }];
  protected accessor blockUrls: Url[] = [{ value: '' }];
  protected accessor isRpcPlusButtonDisabled_: boolean = true;
  protected accessor isIconPlusButtonDisabled_: boolean = true;
  protected accessor isBlockPlusButtonDisabled_: boolean = true;
  protected accessor isSubmitButtonEnabled_: boolean = false;
  protected accessor chainIdValue_: string = '';
  protected accessor invalidChainIdMessage_: string = '';
  protected accessor chainIdInvalid_: boolean = false;
  protected accessor chainNameValue_: string = '';
  protected accessor chainNameInvalid_: boolean = false;
  protected accessor isCurrencyErrorHidden_: boolean = true;
  protected accessor isSubmissionErrorHidden_: boolean = true;
  protected accessor submissionErrorMessage_: string = '';
  protected accessor currencyNameValue_: string = '';
  protected accessor currencySymbolValue_: string = '';
  protected accessor currencyDecimalsValue_: string = '';
  protected accessor searchItems_: string[] = [];
  private prepopulatedNetworks_: ExtendedNetworkInfo[] = [];

  browserProxy_: BraveWalletBrowserProxy = BraveWalletBrowserProxyImpl.getInstance();

  override connectedCallback() {
    super.connectedCallback()
    if (loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      window.testing = window.testing || {}
      window.testing['addWalletNetworkDialog'] = this.shadowRoot
    }
  }

  override disconnectedCallback() {
    super.disconnectedCallback()
    if (loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      delete window.testing['addWalletNetworkDialog']
    }
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    if (this.hasUpdated) {
      return
    }

    this.updatePrepopulatedNetworks()

    if (Object.keys(this.selected).length === 0)
      return
    const selected = this.selected as NetworkInfo
    this.chainIdValue_ = selected.chainId
    this.chainNameValue_ = selected.chainName
    this.currencyNameValue_ = selected.nativeCurrency.name
    this.currencySymbolValue_ = selected.nativeCurrency.symbol
    const decimals = selected.nativeCurrency.decimals
    if (decimals) {
      this.currencyDecimalsValue_ = String(decimals)
    }
    this.rpcUrls = selected.rpcUrls.map(value => { return { value } })
    this.selectedRpcUrl = selected.rpcUrls[selected.activeRpcEndpointIndex] || selected.rpcUrls[0] || ''
    if (selected.iconUrls.length)
      this.iconUrls = selected.iconUrls.map(value => { return { value } })
    if (selected.blockExplorerUrls.length)
      this.blockUrls = selected.blockExplorerUrls.map(value => { return { value } })
    this.isSubmitButtonEnabled_ = true
    this.updatePlusButtonState('rpc')
    this.updatePlusButtonState('icon')
    this.updatePlusButtonState('block')
  }

  updatePrepopulatedNetworks() {
    if (!this.addNewAllowed)
      return
    this.browserProxy_.getPrepopulatedNetworksList().then(payload => {
      if (!payload)
        return

      this.prepopulatedNetworks_ = []
      payload.forEach(item => {
        this.prepopulatedNetworks_.push(
          {...item, searchString: `${item.chainId}(${BigInt(item.chainId)}) ${item.chainName}`}
        )
      })
      this.searchItems_ = this.prepopulatedNetworks_.map(item => item.searchString)
    })
  }

  validateURL(value: string) {
    const url_ = value
    if (url_.trim() == '') {
      return false;
    }
    let url;
    try {
      url = new URL(url_.trim());
    } catch (e) {
      return false;
    }

    return url.protocol === "http:" || url.protocol === "https:"
  }

  protected onChainIdInput_(e: Event) {
    this.chainIdValue_ = (e.currentTarget as CrInputElement).value
    this.chainIdChanged_()
  }

  protected onChainNameInput_(e: Event) {
    this.chainNameValue_ = (e.currentTarget as CrInputElement).value
    this.chainNameChanged_()
  }

  protected onCurrencyNameInput_(e: Event) {
    this.currencyNameValue_ = (e.currentTarget as CrInputElement).value
    this.nativeCurrencyChanged_()
  }

  protected onCurrencySymbolInput_(e: Event) {
    this.currencySymbolValue_ = (e.currentTarget as CrInputElement).value
    this.nativeCurrencyChanged_()
  }

  protected onCurrencyDecimalsInput_(e: Event) {
    this.currencyDecimalsValue_ = (e.currentTarget as CrInputElement).value
    this.nativeCurrencyChanged_()
  }

  // The `value-changed` handlers keep the state in step with values set
  // without typing, leaving validation to the `input` handlers.
  protected onChainIdValueChanged_(e: CustomEvent<{value: string}>) {
    this.chainIdValue_ = e.detail.value
  }

  protected onChainNameValueChanged_(e: CustomEvent<{value: string}>) {
    this.chainNameValue_ = e.detail.value
  }

  protected onCurrencyNameValueChanged_(e: CustomEvent<{value: string}>) {
    this.currencyNameValue_ = e.detail.value
  }

  protected onCurrencySymbolValueChanged_(e: CustomEvent<{value: string}>) {
    this.currencySymbolValue_ = e.detail.value
  }

  protected onCurrencyDecimalsValueChanged_(e: CustomEvent<{value: string}>) {
    this.currencyDecimalsValue_ = e.detail.value
  }

  protected onRpcUrlValueChanged_(e: CustomEvent<{value: string}>) {
    this.syncUrl_(e, this.rpcUrls)
  }

  protected onIconUrlValueChanged_(e: CustomEvent<{value: string}>) {
    this.syncUrl_(e, this.iconUrls)
  }

  protected onBlockUrlValueChanged_(e: CustomEvent<{value: string}>) {
    this.syncUrl_(e, this.blockUrls)
  }

  private syncUrl_(e: CustomEvent<{value: string}>, urls: Url[]) {
    const index = Number((e.currentTarget as HTMLElement).dataset['index'])
    urls[index]!.value = e.detail.value
  }

  protected onRpcUrlSelectedChanged_(e: CustomEvent<{value: string}>) {
    this.selectedRpcUrl = e.detail.value
  }

  chainIdChanged_() {
    const value = this.chainIdValue_
    this.chainIdInvalid_ = value.length === 0
    if (this.chainIdInvalid_) {
      this.invalidChainIdMessage_ = this.i18n('walletAddNetworkInvalidChainId')
    }
    this.updateSubmitButtonState_()
  }

  chainNameChanged_() {
    this.chainNameInvalid_ = this.chainNameValue_.trim() === ''
    this.updateSubmitButtonState_()
  }

  isInvalidInputForList_(value: string, list: string) {
    if (value.trim() === '') {
      return (list === 'icon' || list === 'block') ? false : true
    }
    return !this.validateURL(value)
  }

  getTailOfUrlsArray(list: UrlType) {
    if (list === 'rpc') {
      return this.rpcUrls.at(0)!.value
    } else if (list === 'icon') {
      return this.iconUrls.at(0)!.value
    } else /* (list === 'block') */ {
      return this.blockUrls.at(0)!.value
    }
  }

  updatePlusButtonState(list: UrlType) {
    const inputElementValue = this.getTailOfUrlsArray(list)
    const disabled = (!inputElementValue || inputElementValue.trim() === '')
    if (list === 'rpc') {
      this.isRpcPlusButtonDisabled_ = disabled
    } else if (list === 'icon') {
      this.isIconPlusButtonDisabled_ = disabled
    } else if (list === 'block') {
      this.isBlockPlusButtonDisabled_ = disabled
    }
  }

  updateSubmitButtonState_() {
    // The mandatory inputs are checked through their backing state, since
    // their `invalid` properties are only updated on the next render.
    if (this.chainIdInvalid_ || !this.chainIdValue_ ||
        this.chainIdValue_.trim() === '' ||
        this.chainNameInvalid_ || !this.chainNameValue_ ||
        this.chainNameValue_.trim() === '') {
      this.isSubmitButtonEnabled_ = false
      return;
    }
    for (const inputElement of this.shadowRoot.querySelectorAll('.wallet-input')) {
      const input = inputElement as CrInputElement
      if (input && input.invalid) {
        this.isSubmitButtonEnabled_ = false
        return;
      }
    }
    if (!this.hasValidRPCUrls()) {
      this.isSubmitButtonEnabled_ = false
      return;
    }

    this.isSubmitButtonEnabled_ = true
  }

  nativeCurrencyChanged_() {
    this.isCurrencyErrorHidden_ = true
  }

  // Called for any change in the urls inputs
  // validates value of focused one and shows error if the value is invalid
  // calls update for Plus button state
  urlChangedImpl_(element: CrInputElement, list: UrlType) {
    const urls = list === 'rpc' ? this.rpcUrls
      : list === 'icon' ? this.iconUrls : this.blockUrls
    urls[Number(element.dataset['index'])]!.value = element.value
    element.invalid = this.isInvalidInputForList_(element.value, list)
    this.updateSubmitButtonState_()
    const empty = element.value.trim() === ''
    if (list == 'rpc' && element.invalid) {
      const text = empty && !this.hasValidRPCUrls() ? this.i18n('walletAddNetworkMandarotyFieldError')
        : this.i18n('walletAddNetworkInvalidURLInput')
      element.setAttribute('error-message', text)
    }
    if (!element.invalid || empty) {
      this.updatePlusButtonState(list)
    }
  }

  hasValidRPCUrls() {
    return this.rpcUrls.find(element => this.validateURL(element.value))
  }

  protected onIconUrlInput_(event: Event) {
    return this.urlChangedImpl_((event.currentTarget as CrInputElement), 'icon')
  }

  protected onRpcUrlInput_(event: Event) {
    return this.urlChangedImpl_((event.currentTarget as CrInputElement), 'rpc')
  }

  protected onBlockUrlInput_(event: Event) {
    return this.urlChangedImpl_((event.currentTarget as CrInputElement), 'block')
  }

  protected onAddRpcUrlClick_() {
    this.rpcUrls = [{ value: '' }, ...this.rpcUrls]
    this.isRpcPlusButtonDisabled_ = true
  }

  protected onAddIconUrlClick_() {
    this.iconUrls = [{ value: '' }, ...this.iconUrls]
    this.isIconPlusButtonDisabled_ = true
  }

  protected onAddBlockUrlClick_() {
    this.blockUrls = [{ value: '' }, ...this.blockUrls]
    this.isBlockPlusButtonDisabled_ = true
  }

  transformListForSerializaion_(list: Url[]) {
    return list.reduce((filtered: string[] | null, item: Url) => {
      if (item && item.value.trim() !== '') {
        if (!filtered) {
          filtered = []
        }
        filtered.push(item.value)
      }
      return filtered
    }, null)
  }

  showCurrencyError() {
    this.isSubmissionErrorHidden_ = true
    this.isCurrencyErrorHidden_ = false
  }

  setSubmissionResult(success: boolean, errorMessage: string) {
    this.isCurrencyErrorHidden_ = this.isSubmissionErrorHidden_ = true
    if (!success) {
      this.isSubmissionErrorHidden_ = false
      this.submissionErrorMessage_ = errorMessage
    }
  }

  addNewNetwork(payload: NetworkInfo) {
    this.browserProxy_.addChain(payload)
      .then(([success, errorMessage]) => {
        this.setSubmissionResult(success, errorMessage)
        if (success) {
          this.dispatchEvent(new CustomEvent('close'));
          return
        }
      })
  }

  getHexNumber(value: string) {
    if (!isNaN(Number(value)))
      return '0x' + Number(value).toString(16)
    return value
  }

  protected onAddNetworkClick_() {
    let payload = Object({
      chainId: this.getHexNumber(this.chainIdValue_),
      chainName: this.chainNameValue_,
    })
    const nativeCurrency = Object({
      name: this.currencyNameValue_.trim(),
      symbol: this.currencySymbolValue_.trim(),
      // The input holds a string; the handler reads the decimals as a number.
      decimals: Number(this.currencyDecimalsValue_)
    })
    if ((nativeCurrency.name || nativeCurrency.symbol || nativeCurrency.decimals)) {
      if (!nativeCurrency.name || !nativeCurrency.symbol || !nativeCurrency.decimals) {
        this.showCurrencyError()
        return;
      }
      payload.nativeCurrency = nativeCurrency;
    }
    payload.coin = this.coin
    payload.rpcUrls = this.transformListForSerializaion_(this.rpcUrls)
    payload.activeRpcEndpointIndex = payload.rpcUrls.findIndex((it: string) => it === this.selectedRpcUrl)
    if (payload.activeRpcEndpointIndex < 0)
      payload.activeRpcEndpointIndex = 0
    payload.blockExplorerUrls = this.transformListForSerializaion_(this.blockUrls)
    payload.iconUrls = this.transformListForSerializaion_(this.iconUrls)
    if (this.networks.find(element => { return element.chainId === payload.chainId })) {
      if (!window.confirm(this.i18n('walletAddNetworkDialogReplaceNetwork'))) {
        return
      }
      this.browserProxy_.removeChain(payload.chainId, this.coin).then((success) => {
        if (!success)
          return;
        this.addNewNetwork(payload)
      })
      return
    }
    this.addNewNetwork(payload)
  }

  protected onSearchValueChanged_(e: CustomEvent<{value: string}>) {
    const newValue = e.detail.value
    if (!newValue)
      return
    const found = this.prepopulatedNetworks_.find(item => item.searchString === newValue)
    if (found) {
      this.chainIdValue_ = found.chainId
      this.invalidChainIdMessage_ = ''
      this.chainIdInvalid_ = false
      this.chainNameValue_ = found.chainName
      this.chainNameInvalid_ = false
      this.currencyNameValue_ = found.nativeCurrency.name
      this.currencySymbolValue_ = found.nativeCurrency.symbol
      const decimals = found.nativeCurrency.decimals
      if (decimals) {
        this.currencyDecimalsValue_ = String(decimals)
      }
      this.rpcUrls = found.rpcUrls.map(value => { return { value } })
      this.selectedRpcUrl = found.rpcUrls[found.activeRpcEndpointIndex] || found.rpcUrls[0] || ''
      if (found.iconUrls.length)
        this.iconUrls = found.iconUrls.map(value => { return { value } })
      if (found.blockExplorerUrls.length)
        this.blockUrls = found.blockExplorerUrls.map(value => { return { value } })
      this.isSubmitButtonEnabled_ = true
      this.updatePlusButtonState('rpc')
      this.updatePlusButtonState('icon')
      this.updatePlusButtonState('block')

      // Clear the search box so the same network can be picked again.
      const searchDropDown = e.target as SearchableDropDownCrosElement
      searchDropDown.value = ''
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'add-wallet-network-dialog': SettingsBraveAddWalletNetworkDialogElement;
  }
}

customElements.define(
  SettingsBraveAddWalletNetworkDialogElement.is, SettingsBraveAddWalletNetworkDialogElement)
