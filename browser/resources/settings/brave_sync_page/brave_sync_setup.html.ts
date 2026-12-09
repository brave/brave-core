// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveSyncSetupElement} from './brave_sync_setup.js'

export function getHtml(this: SettingsBraveSyncSetupElement) {
  return html`<!--_html_template_start_-->
<div class="sync-setup">
  <div class="graphic">
    <img alt="" src="chrome://settings/brave_sync_page/start_icon.svg" />
  </div>
  <div class="content">
    <h1>$i18n{braveSyncSetupTitle}</h1>
    <p>$i18n{braveSyncSetupSubtitle}</p>
    <div class="actions">
      <cr-button class="action-button"
        @click="${this.onStartSyncChainClick_}"
        ?disabled="${this.isGettingSyncCode_}"
      >
        ${this.isGettingSyncCode_ ? html`
          <leo-progressring slot="prefix-icon"></leo-progressring>
        ` : nothing}
        <span ?hidden="${this.isGettingSyncCode_}">$i18n{braveSyncStartNewChain}</span>
      </cr-button>
      <cr-button
        @click="${this.onJoinSyncChainClick_}"
        ?disabled="${this.isGettingSyncCode_}"
      >
        $i18n{braveSyncEnterCode}
      </cr-button>
    </div>
  </div>
</div>

${this.syncCodeDialogType ? html`
  <settings-brave-sync-code-dialog
    .codeType="${this.syncCodeDialogType}"
    .syncCode="${this.syncCode}"
    .syncCodeValidationError="${this.syncCodeValidationError_}"
    @code-type-changed="${this.onCodeTypeChanged_}"
    @sync-code-changed="${this.onSyncCodeChanged_}"
    @sync-code-validation-error-changed="${this.onSyncCodeValidationErrorChanged_}"
    @done="${this.onSyncCodeDialogDone_}"
  ></settings-brave-sync-code-dialog>
` : nothing}
<!--_html_template_end_-->`
}
