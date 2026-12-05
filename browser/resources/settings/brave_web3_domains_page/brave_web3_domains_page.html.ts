// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsBraveWeb3DomainsPageElement } from './brave_web3_domains_page.js'

export function getHtml(this: SettingsBraveWeb3DomainsPageElement) {
  return html`<!--_html_template_start_-->
    <settings-section id="web3Domains" page-title="$i18n{braveWeb3Domains}">
      <div class="settings-box">
        <div class="flex cr-padded-text">
          <div class="start">$i18n{resolveUnstoppableDomainsDesc}</div>
          <div class="secondary">$i18nRaw{resolveUnstoppableDomainsSubDesc}</div>
        </div>
        <settings-dropdown-menu
          id="unstoppableDomainsResolveMethodType"
          pref-key="brave.unstoppable_domains.resolve_method"
          .menuOptions="${this.resolveMethod_}"
        >
        </settings-dropdown-menu>
      </div>
      <div class="settings-box">
        <div class="start">$i18n{resolveENSDesc}</div>
        <settings-dropdown-menu
          id="ensResolveMethodType"
          pref-key="brave.ens.resolve_method"
          .menuOptions="${this.resolveMethod_}"
        >
        </settings-dropdown-menu>
      </div>
      ${this.showEnsOffchainLookupRow_
        ? html`
            <div class="settings-box">
              <div class="flex cr-padded-text">
                <div class="start">$i18n{ensOffchainLookupTitle}</div>
                <div class="secondary">$i18nRaw{ensOffchainLookupDesc}</div>
              </div>
              <settings-dropdown-menu
                id="ensOffchainLookupMethod"
                pref-key="brave.ens.offchain_resolve_method"
                .menuOptions="${this.ensOffchainResolveMethod_}"
              >
              </settings-dropdown-menu>
            </div>
          `
        : nothing}
      <div class="settings-box">
        <div class="start">$i18n{resolveSnsDesc}</div>
        <settings-dropdown-menu
          id="snsResolveMethodType"
          pref-key="brave.sns.resolve_method"
          .menuOptions="${this.resolveMethod_}"
        >
        </settings-dropdown-menu>
      </div>
    </settings-section>
    <!--_html_template_end_-->`
}
