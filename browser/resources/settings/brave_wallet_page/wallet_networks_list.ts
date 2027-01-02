/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/cr_lazy_render/cr_lazy_render_lit.js'
import './add_wallet_network_dialog.js'

import {BraveWalletBrowserProxyImpl} from './brave_wallet_browser_proxy.js'
import type {NetworkInfo} from './brave_wallet_browser_proxy.js'

import type {CrActionMenuElement} from 'chrome://resources/cr_elements/cr_action_menu/cr_action_menu.js'
import type {CrLazyRenderLitElement} from 'chrome://resources/cr_elements/cr_lazy_render/cr_lazy_render_lit.js'

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {RouteObserverMixinLit} from '../router.js'
import type {Route} from '../router.js'
import {getCss} from './wallet_networks_list.css.js'
import {getHtml} from './wallet_networks_list.html.js'
import {loadTimeData} from '../i18n_setup.js'

const SettingsWalletNetworksListElementBase =
  I18nMixinLit(RouteObserverMixinLit(CrLitElement))

export class SettingsWalletNetworksListElement extends
    SettingsWalletNetworksListElementBase {
  static get is() {
    return 'wallet-networks-list'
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
      listTitle: {type: String},
      networks: {type: Array},
      knownNetworks: {type: Array},
      customNetworks: {type: Array},
      hiddenNetworks: {type: Array},
      showAddWalletNetworkDialog_: {type: Boolean},
      selectedNetwork: {type: Object},
      defaultNetwork: {type: String},
      isDefaultNetwork: {type: Boolean},
      canRemoveNetwork: {type: Boolean},
      canResetNetwork: {type: Boolean},
    }
  }

  accessor addNewAllowed: boolean = false
  accessor coin: number = 0
  accessor listTitle: string = ''
  protected accessor networks: NetworkInfo[] = []
  private accessor knownNetworks: string[] = []
  private accessor customNetworks: string[] = []
  protected accessor hiddenNetworks: string[] = []
  protected accessor showAddWalletNetworkDialog_: boolean = false
  protected accessor selectedNetwork: NetworkInfo | Record<string, never> = {}
  private accessor defaultNetwork: string = ''
  protected accessor isDefaultNetwork: boolean = true
  protected accessor canRemoveNetwork: boolean = true
  protected accessor canResetNetwork: boolean = true

  browserProxy_ = BraveWalletBrowserProxyImpl.getInstance()

  override connectedCallback() {
    super.connectedCallback()
    if (loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      window.testing = window.testing || {}
      window.testing[`walletNetworks${this.coin}`] = this.shadowRoot
    }
  }

  override disconnectedCallback() {
    super.disconnectedCallback()
    if (loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      delete window.testing[`walletNetworks${this.coin}`]
    }
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)
    this.updateNetworks()
  }

  override currentRouteChanged(_newRoute: Route, _oldRoute?: Route) {
    this.updateNetworks()
  }

  protected getNetworkItemClass(item: NetworkInfo) {
    if (this.checkIsDefaultNetwork(item.chainId)) {
      return "flex cr-padded-text default-network"
    }
    return "flex cr-padded-text"
  }

  protected getHideButtonClass(hiddenNetworks: string[], item: NetworkInfo) {
    if (!this.checkIsDefaultNetwork(item.chainId) &&
        hiddenNetworks.includes(item.chainId)) {
      return "hide-network-button icon-visibility-off"
    }
    return "hide-network-button icon-visibility"
  }

  protected getDataTestId(item: NetworkInfo) {
    return 'chain-' + item.chainId
  }

  private checkIsDefaultNetwork(chainId: string) {
    return chainId === this.defaultNetwork
  }

  private canRemoveNetwork_(item: NetworkInfo) {
    if (this.checkIsDefaultNetwork(item.chainId)) {
      return false
    }

    return !this.knownNetworks.includes(item.chainId)
  }

  protected canHideNetwork_(item: NetworkInfo) {
    return !this.checkIsDefaultNetwork(item.chainId)
  }

  protected eyeButtonTitle_(item: NetworkInfo) {
    if (this.checkIsDefaultNetwork(item.chainId)) {
      return this.i18n('walletDefaultNetworkIsAlwaysVisible')
    }

    return this.i18n('walletShowHideNetwork')
  }

  private canResetNetwork_(item: NetworkInfo) {
    return (
      this.knownNetworks.includes(item.chainId) &&
      this.customNetworks.includes(item.chainId)
    )
  }

  protected getItemDescritionText(item: NetworkInfo) {
    const url = (item.rpcUrls && item.rpcUrls[item.activeRpcEndpointIndex])
      ? item.rpcUrls[item.activeRpcEndpointIndex]
      : ''
    return item.chainId + ' ' + url
  }

  private getNetworkFromEvent(event: Event): NetworkInfo {
    const index = Number((event.currentTarget as HTMLElement).dataset['index'])
    return this.networks[index]!
  }

  protected onSetAsDefaultActionClick_(_event: Event) {
    if (!this.selectedNetwork) {
      return
    }
    const chainId = this.selectedNetwork.chainId
    this.selectedNetwork = {}
    this.browserProxy_.setDefaultNetwork(chainId, this.coin).
      then((_success) => {
        this.updateNetworks()
      })
    this.shadowRoot.querySelector<CrActionMenuElement>('cr-action-menu')!.close()
  }

  protected onDeleteActionClick_(_event: Event) {
    if (!this.selectedNetwork) {
      return
    }
    const chainId = this.selectedNetwork.chainId
    const chainName = this.selectedNetwork.chainName
    this.selectedNetwork = {}
    this.shadowRoot.querySelector<CrActionMenuElement>('cr-action-menu')!.close()
    if (this.checkIsDefaultNetwork(chainId)) {
      this.updateNetworks()
      return
    }
    const message = this.i18n('walletDeleteNetworkConfirmation', chainName)
    if (!window.confirm(message)) {
      return
    }

    this.browserProxy_.removeChain(chainId, this.coin).
      then((_success) => {
        this.updateNetworks()
      })
  }

  protected onResetActionClick_(_event: Event) {
    if (!this.selectedNetwork) {
      return
    }
    const chainId = this.selectedNetwork.chainId
    const chainName = this.selectedNetwork.chainName
    this.selectedNetwork = {}
    this.shadowRoot.querySelector<CrActionMenuElement>("cr-action-menu")!.close()
    const message = this.i18n("walletResetNetworkConfirmation", chainName)
    if (!window.confirm(message)) {
      return
    }

    this.browserProxy_.resetChain(chainId, this.coin).then((_success) => {
      this.updateNetworks()
    })
  }

  protected onAddNetworkClick_() {
    this.showAddWalletNetworkDialog_ = true
  }

  protected onItemDblclick_(event: Event) {
    this.selectedNetwork = this.getNetworkFromEvent(event)
    this.showAddWalletNetworkDialog_ = true
  }

  protected onEmptyDblclick_(event: Event) {
    event.stopPropagation()
  }

  private updateNetworks() {
    this.browserProxy_.getNetworksList(this.coin).then(payload => {
      if (!payload) {
        return
      }
      this.defaultNetwork = payload.defaultNetwork
      this.networks = payload.networks
      this.knownNetworks = payload.knownNetworks
      this.customNetworks = payload.customNetworks
      this.hiddenNetworks = payload.hiddenNetworks
    })
  }

  protected onAddNetworkDialogClose_() {
    this.showAddWalletNetworkDialog_ = false
    this.selectedNetwork = {}
    this.updateNetworks()
  }

  protected onHideButtonClick_(event: Event) {
    const chainId = this.getNetworkFromEvent(event).chainId
    if (this.hiddenNetworks.includes(chainId)) {
      this.browserProxy_.
        removeHiddenNetwork(chainId, this.coin).then((_success) => {
          this.updateNetworks()
        })
    } else {
      this.browserProxy_.
        addHiddenNetwork(chainId, this.coin).then((_success) => {
          this.updateNetworks()
      })
    }
  }

  protected async onNetworkMenuClick_(event: Event) {
    const anchor = event.currentTarget as HTMLElement
    const network = this.getNetworkFromEvent(event)
    this.selectedNetwork = network
    this.isDefaultNetwork = this.checkIsDefaultNetwork(network.chainId)
    this.canRemoveNetwork = this.canRemoveNetwork_(network)
    this.canResetNetwork = this.canResetNetwork_(network)
    // Let the menu items reflect the state above before showing the menu.
    await this.updateComplete
    this.shadowRoot.querySelector<CrLazyRenderLitElement<CrActionMenuElement>>(
        '#network-menu')!.get().showAt(anchor)
  }

  protected onEditClick_() {
    this.shadowRoot.querySelector<CrActionMenuElement>('cr-action-menu')!.close()
    this.showAddWalletNetworkDialog_ = true
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'wallet-networks-list': SettingsWalletNetworksListElement;
  }
}

customElements.define(
  SettingsWalletNetworksListElement.is, SettingsWalletNetworksListElement)
