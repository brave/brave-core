// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveSyncDeleteAccountDialogElement} from './brave_sync_delete_account_dialog.js'

export function getHtml(this: SettingsBraveSyncDeleteAccountDialogElement) {
  return html`<!--_html_template_start_-->
<cr-dialog
  show-on-attach
>

  <div slot="title">
    <span class="dialog-title">$i18n{braveSyncDeleteAccountButtonAndDialogTitle}</span>
  </div>

  <div slot="body">
    <span class="dialog-subtitle">
         $i18n{braveSyncDeleteAccountDesc1}
     </span>
    <span class="dialog-subtitle">
         $i18n{braveSyncDeleteAccountDesc2}
     </span>
    <span class="dialog-subtitle">
         $i18n{braveSyncDeleteAccountDesc3}
    </span>

    ${this.deleteAccountError ? html`
      <div class="delete-account-error">
        ${this.deleteAccountError}
      </div>
    ` : nothing}

    ${this.deleteIsInProgress ? html`
      <div class="delete-account-in-progress">
        $i18n{braveSyncPermanentlyDeleteAccountInProgress}
      </div>
    ` : nothing}
  </div>

  ${!this.deleteIsInProgress ? html`
    <div slot="button-container" class="button-group">
      <cr-button
        @click="${this.onCancelClick_}"
      >
        $i18n{cancel}
      </cr-button>

      <cr-button class="action-button"
        @click="${this.onDeleteAccountClick_}"
      >
        $i18n{braveSyncPermanentlyDeleteAccountButton}
      </cr-button>
    </div>
  ` : nothing}

</cr-dialog>
<!--_html_template_end_-->`
}
