// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {DropdownMenuOptionList} from '../controls/settings_dropdown_menu.js';

import {BraveWeb3DomainsBrowserProxyImpl} from './brave_web3_domains_browser_proxy.js'
import {getCss} from './brave_web3_domains_page.css.js'
import {getHtml} from './brave_web3_domains_page.html.js'

const SettingsBraveWeb3DomainsPageElementBase =
  PrefServiceObserverMixinLit(CrLitElement)

export class SettingsBraveWeb3DomainsPageElement
  extends SettingsBraveWeb3DomainsPageElementBase {
  static get is() {
    return 'settings-brave-web3-domains-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      resolveMethod_: {type: Array},
      ensOffchainResolveMethod_: {type: Array},
      showEnsOffchainLookupRow_: {type: Boolean},
    }
  }

  private browserProxy_ = BraveWeb3DomainsBrowserProxyImpl.getInstance()
  protected accessor resolveMethod_: DropdownMenuOptionList = []
  protected accessor ensOffchainResolveMethod_: DropdownMenuOptionList = []
  protected accessor showEnsOffchainLookupRow_: boolean = false

  override connectedCallback() {
    super.connectedCallback()

    this.addPrefObserver<number>('brave.ens.resolve_method', pref => {
      this.showEnsOffchainLookupRow_ = pref.value === 3
    })
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)

    this.browserProxy_.getDecentralizedDnsResolveMethodList().then(list => {
      this.resolveMethod_ = list
    })
    this.browserProxy_.getEnsOffchainResolveMethodList().then(list => {
      this.ensOffchainResolveMethod_ = list
    })
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-web3-domains-page': SettingsBraveWeb3DomainsPageElement
  }
}

customElements.define(
  SettingsBraveWeb3DomainsPageElement.is, SettingsBraveWeb3DomainsPageElement)
