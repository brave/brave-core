// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsWalletNetworksListElement } from './wallet_networks_list.js'

export function getHtml(this: SettingsWalletNetworksListElement) {
  return html`<!--_html_template_start_-->
<div class="networks-section">
  <div class="settings-row">
    <div class="flex cr-padded-text">
      ${this.listTitle}
    </div>
    ${this.addNewAllowed ? html`
      <cr-button @click="${this.onAddNetworkClick_}">
        $i18n{add}
      </cr-button>
    ` : nothing}
  </div>
  <div class="flex" id="listContainer">
    <div class="flex" id="networksList">
      ${this.networks.map((item, index) => html`
        <div data-index="${index}" @dblclick="${this.onItemDblclick_}">
          <div class="settings-box"
               data-test-chain-id="${this.getDataTestId(item)}">
            <div class="${this.getNetworkItemClass(item)}">
              <div class="chainName">
                ${item.chainName}
              </div>
              <div class="secondary">${this.getItemDescritionText(item)}</div>
            </div>
            <div title="${this.eyeButtonTitle_(item)}">
              <cr-icon-button class="${this.getHideButtonClass(this.hiddenNetworks, item)}"
                              data-index="${index}"
                              ?disabled="${!this.canHideNetwork_(item)}"
                              @click="${this.onHideButtonClick_}"
                              @dblclick="${this.onEmptyDblclick_}"
                              focus-row-control focus-type="remove">
              </cr-icon-button>
            </div>
            <div class="separator"></div>
            <cr-icon-button class="icon-more-vert"
                            data-index="${index}"
                            @click="${this.onNetworkMenuClick_}"
                            @dblclick="${this.onEmptyDblclick_}"
                            focus-type="menu">
            </cr-icon-button>
          </div>
        </div>
      `)}
    </div>
  </div>
  <cr-lazy-render-lit id="network-menu"
      .template="${() => html`
        <cr-action-menu role-description="$i18n{menu}">
          <button class="dropdown-item" @click="${this.onEditClick_}">
            $i18n{walletNetworkEdit}
          </button>
          <button class="dropdown-item" id="remove"
              ?hidden="${!this.canRemoveNetwork}"
              @click="${this.onDeleteActionClick_}">
            $i18n{walletNetworkRemove}
          </button>
          <button class="dropdown-item" id="reset"
              ?hidden="${!this.canResetNetwork}"
              @click="${this.onResetActionClick_}">
            $i18n{walletNetworkReset}
          </button>
          <button class="dropdown-item" id="set-default"
              ?hidden="${this.isDefaultNetwork}"
              @click="${this.onSetAsDefaultActionClick_}">
            $i18n{walletNetworkSetAsDefault}
          </button>
        </cr-action-menu>
      `}">
  </cr-lazy-render-lit>
</div>
${this.showAddWalletNetworkDialog_ ? html`
  <add-wallet-network-dialog .addNewAllowed="${this.addNewAllowed}"
                             .coin="${this.coin}"
                             .networks="${this.networks}"
                             .selected="${this.selectedNetwork}"
                             @close="${this.onAddNetworkDialogClose_}">
  </add-wallet-network-dialog>
` : nothing}
<!--_html_template_end_-->`
}
