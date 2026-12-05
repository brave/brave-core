// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveSyncSubpageElement} from './brave_sync_subpage.js'

export function getHtml(this: SettingsBraveSyncSubpageElement) {
  return html`<!--_html_template_start_-->
<settings-subpage
  page-title="${this.syncLabel}">
  <!-- Disabled content -->
  <div class="cr-row first" ?hidden="${!this.syncDisabledByAdmin_()}">
    <cr-icon id="disabled-by-admin-icon" icon="cr20:domain"></cr-icon>
    <div class="flex cr-padded-text">
      $i18n{syncDisabledByAdministrator}
    </div>
  </div>

  <!-- Sync words decryption error, safe storage locked-->
  <div class="cr-row first" ?hidden="${!this.hasLockedSafeStorage_()}">
    <div class="flex cr-padded-text">
      $i18nRaw{braveSyncPassphraseDecryptionErrorMessage}
    </div>
  </div>

  <!-- Sync words decryption error, safe storage unlocked-->
  <div class="cr-row first"
      ?hidden="${!this.hasUnlockedSafeStorageCannotDecryptSeed_()}">
    <div class="flex cr-padded-text">
      <p>$i18nRaw{braveSyncPassphraseDecryptionErrorUnlockedSsMessage}</p>
      <div class="actions">
        <cr-button class="action-button"
          @click="${this.onRejoinClick_}">
          $i18n{braveSyncLeaveAndRejoinTheChainButton}
        </cr-button>
      </div>
    </div>
  </div>

  <!-- Page ends here if sync is disabled -->
  <div id="sync-separator" ?hidden="${!this.syncSectionDisabled_()}"></div>

  <!-- Non-disabled content (setup or configure) -->
  ${!this.syncSectionDisabled_() ? html`
    <div id="sync-section">
      <div id="sync-page-loading"
        ?hidden="${!this.isStatus_('spinner')}">
        $i18n{syncLoading}
      </div>

      ${this.isStatus_('configure') ? html`
        <settings-brave-sync-configure .syncStatus="${this.syncStatus}">
        </settings-brave-sync-configure>
      ` : nothing}

      ${this.isStatus_('setup') ? html`
        <settings-brave-sync-setup @setup-success="${this.onSetupSuccess_}"
          .syncCodeDialogType="${this.syncCodeDialogType}"
          @sync-code-dialog-type-changed="${this.onSyncCodeDialogTypeChanged_}">
        </settings-brave-sync-setup>
      ` : nothing}
    </div>
  ` : nothing}
</settings-subpage>
<!--_html_template_end_-->`
}
