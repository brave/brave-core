// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveSyncConfigureElement} from './brave_sync_configure.js'

export function getHtml(this: SettingsBraveSyncConfigureElement) {
  return html`<!--_html_template_start_-->
<!-- Device list goes here -->
<section class="devices">
  <h1>$i18n{braveSyncDeviceListTitle}</h1>
  <p class="subtitle" id="DeviceListCaption">$i18n{braveSyncDeviceListSubtitle}</p>

  <table class="device-list" aria-describedby="DeviceListCaption">
    <thead>
      <tr>
        <th scope="col">
          <span class="device-name">$i18n{braveSyncDeviceListNameColumn}</span>
        </th>
        <th scope="col">$i18n{braveSyncDeviceListLastActiveColumn}</th>
        <th scope="col">$i18n{braveSyncDeviceListRemoveColumn}</th>
      </tr>
    </thead>
    <tbody>
      ${this.deviceList_.map((item, index) => html`
        <tr>
          <th scope="row">
            ${item.isCurrentDevice ? html`
              <span class="device-name">${this.i18n('braveSyncDeviceListNameThisDevice', item.name)}</span>
            ` : html`
              <span class="device-name">${item.name}</span>
            `}
          </th>
          <td>${this.getDeviceDisplayDate(item)}</td>
          <td>
            ${item.supportsSelfDelete ? html`
              <cr-icon-button
                class="delete-button"
                iron-icon="close-circle"
                data-index="${index}"
                @click="${this.onDeleteDeviceClick_}"
                aria-label="Delete selected device"></cr-icon-button>
            ` : nothing}
          </td>
        </tr>
      `)}
    </tbody>
  </table>

  <div class="device-actions">
    <cr-button @click="${this.onViewSyncCodeClick_}">
      $i18n{braveSyncViewCodeButton}
    </cr-button>
    <cr-button class="action-button"
              @click="${this.onAddDeviceClick_}">
      $i18n{braveSyncAddDevice}
    </cr-button>
  </div>
</section>

<!-- Sync Settings -->
<section class="settings">
  <h1>$i18n{braveSyncSettingsTitle}</h1>
  <p>$i18n{braveSyncSettingsSubtitle}</p>
  <settings-sync-controls .syncStatus="${this.syncStatus ?? null}">
  </settings-sync-controls>
</section>

<div class="chain-actions" >
  <section class="cancel">
    <cr-button class="action-button"
      @click="${this.onResetSyncChainClick_}">
      $i18n{braveSyncResetButton}
    </cr-button>
  </section>

  <section class="cancel">
    <cr-button
      @click="${this.onPermanentlyDeleteSyncAccountClick_}">
      $i18n{braveSyncDeleteAccountButtonAndDialogTitle}
    </cr-button>
  </section>
</div>

${this.syncCodeDialogType_ ? html`
  <settings-brave-sync-code-dialog
    .syncCode="${this.syncCode}"
    .codeType="${this.syncCodeDialogType_}"
    @code-type-changed="${this.onCodeTypeChanged_}"
    @done="${this.onSyncCodeDialogDone_}">
  </settings-brave-sync-code-dialog>
` : nothing}

${this.syncDoingDeleteAccount_ ? html`
  <settings-brave-sync-delete-account-dialog
    .doingDeleteAccount="${this.syncDoingDeleteAccount_}"
    @doing-delete-account-changed="${this.onDoingDeleteAccountChanged_}"
  >
  </settings-brave-sync-delete-account-dialog>
` : nothing}
<!--_html_template_end_-->`
}
