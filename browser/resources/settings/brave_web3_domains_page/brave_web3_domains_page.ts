// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { DropdownMenuOptionList } from '../controls/settings_dropdown_menu.js'
import {
  PrefServiceObserverMixin,
  PrefServiceObserverMixinInterface,
} from '../pref_service_observer_mixin.js'
import { PolymerElement } from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js'

import { BraveWeb3DomainsBrowserProxyImpl } from './brave_web3_domains_browser_proxy.js'
import { getTemplate } from './brave_web3_domains_page.html.js'

const SettingBraveWeb3DomainsPageElementBase = PrefServiceObserverMixin(
  PolymerElement,
) as {
  new (): PolymerElement & PrefServiceObserverMixinInterface
}

export class SettingBraveWeb3DomainsPageElement extends SettingBraveWeb3DomainsPageElementBase {
  static get is() {
    return 'settings-brave-web3-domains-page'
  }

  static get template() {
    return getTemplate()
  }

  static get properties() {
    return {
      resolveMethod_: Array,
      ensOffchainResolveMethod_: Array,
      showEnsOffchainLookupRow_: Boolean,
    }
  }

  private browserProxy_ = BraveWeb3DomainsBrowserProxyImpl.getInstance()
  declare resolveMethod_: DropdownMenuOptionList
  declare ensOffchainResolveMethod_: DropdownMenuOptionList
  declare showEnsOffchainLookupRow_: boolean

  override connectedCallback() {
    super.connectedCallback()

    this.addPrefObserver<number>('brave.ens.resolve_method', (pref) => {
      this.showEnsOffchainLookupRow_ = pref.value === 3
    })
  }

  override ready() {
    super.ready()

    this.browserProxy_.getDecentralizedDnsResolveMethodList().then((list) => {
      this.resolveMethod_ = list
    })
    this.browserProxy_.getEnsOffchainResolveMethodList().then((list) => {
      this.ensOffchainResolveMethod_ = list
    })
  }
}

customElements.define(
  SettingBraveWeb3DomainsPageElement.is,
  SettingBraveWeb3DomainsPageElement,
)
