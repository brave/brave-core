// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveSyncCodeDialogElement} from './brave_sync_code_dialog.js'

export function getHtml(this: SettingsBraveSyncCodeDialogElement) {
  return html`<!--_html_template_start_-->
<!-- device chooser -->
${this.isCodeType('choose') ? html`
  <cr-dialog
    @close="${this.onClose_}"
    show-close-button
    show-on-attach
  >
    <div slot="title">
      <span class="dialog-title">$i18n{braveSyncChooseDeviceTitle}</span>
      <span class="dialog-subtitle">$i18n{braveSyncChooseDeviceDesc}</span>
    </div>
    <div slot="body" class="devices">
      <button class="device mobile" @click="${this.onChooseMobileClick_}">
        <img alt="" class="device-image" src="chrome://settings/brave_sync_page/device_mobile.svg" />
        <h2 class="device-title">$i18n{braveSyncChooseDeviceMobileTitle}</h2>
      </button>
      <button class="device computer" @click="${this.onChooseComputerClick_}">
        <img alt="" class="device-image" src="chrome://settings/brave_sync_page/device_computer.svg" />
        <h2 class="device-title">$i18n{braveSyncChooseDeviceComputerTitle}</h2>
      </button>
    </div>
  </cr-dialog>
` : nothing}

<!-- qr code -->
${this.isCodeType('qr') ? html`
  <cr-dialog
    @close="${this.onClose_}"
    show-close-button
    show-on-attach
  >
    <div slot="title">
      <span class="dialog-title">$i18n{braveSyncScanCodeTitle}</span>
      <span class="dialog-subtitle">$i18n{braveSyncScanCodeDesc1}
        $i18n{braveSyncScanCodeDesc2}
        $i18n{braveSyncScanCodeDesc3}
        <b>
          $i18n{braveSyncCodeWarning}
        </b>
      </span>
    </div>
    <div slot="body">
      <div class="qr-viewer">
        ${this.qrCodeImageUrl_ ? html`
          <img
            class="qr-image"
            src="${this.qrCodeImageUrl_}"
            alt="$i18n{braveSyncQRCodeAlt}"
          >
        ` : html`
          <p>
            $i18n{braveSyncQRError}
          </p>
        `}
      </div>
    </div>
    <div slot="button-container" class="button-group">
      <button class="tertiary-button"
        @click="${this.onChooseComputerClick_}"
      >
        $i18n{braveSyncViewCodeButton}
      </button>
      <cr-button class="action-button" @click="${this.onDoneClick_}">
        $i18n{ok}
      </cr-button>
    </div>
  </cr-dialog>
` : nothing}

<!-- words -->
${this.isCodeType('words') ? html`
  <cr-dialog
    @close="${this.onClose_}"
    show-close-button
    show-on-attach
  >
    <div slot="title">
      <span class="dialog-title">$i18n{braveSyncViewCodeTitle}</span>
      <span class="dialog-subtitle">$i18n{braveSyncViewCodeDesc1}
        $i18n{braveSyncViewCodeDesc2}
        $i18n{braveSyncViewCodeDesc3}
        <b>
          $i18n{braveSyncCodeWarning}
        </b>
      </span>
    </div>
    <div slot="body" class="sync-code-widget">
      <textarea class="sync-code-text" readonly
          .value="${this.syncCode ?? ''}"></textarea>
      <div class="sync-code-footer">
        ${this.i18n('braveSyncWordCount', this.syncCodeWordCount_)}
        <div class="sync-code-clipboard">
          <span class="clipboard-success is-success-${this.hasCopiedSyncCode_}">
            $i18n{braveSyncCopied}
          </span>
          <cr-icon-button
            class="clipboard-button"
            iron-icon="copy"
            @click="${this.onSyncCodeCopyClick_}"
            aria-label="Copy sync words to clipboard"></cr-icon-button>
        </div>
      </div>
    </div>
    <div slot="button-container" class="button-group">
      <button class="tertiary-button"
        @click="${this.onChooseMobileClick_}"
      >
        $i18n{braveSyncViewCodeQRCodeButton}
      </button>
      <cr-button class="action-button"
        @click="${this.onDoneClick_}"
      >
        $i18n{ok}
      </cr-button>
    </div>
  </cr-dialog>
` : nothing}

<!-- input words-->
${this.isCodeType('input') ? html`
  <cr-dialog
    @close="${this.onClose_}"
    show-close-button
    show-on-attach
  >
    <div slot="title">
      <span class="dialog-title">$i18n{braveSyncEnterCodeTitle}</span>
      <span class="dialog-subtitle">$i18n{braveSyncEnterCodeDesc}</span>
    </div>

    <div slot="body" class="sync-code-widget">
      <textarea autofocus class="sync-code-text"
          .value="${this.syncCode ?? ''}"
          @input="${this.onSyncCodeInput_}"></textarea>
      <div class="sync-code-footer">
        ${this.i18n('braveSyncWordCount', this.syncCodeWordCount_)}
      </div>
      ${this.syncCodeValidationError ? html`
        <div class="invalid-sync-code">
          ${this.syncCodeValidationError}
        </div>
      ` : nothing}
    </div>

    <div slot="button-container">
      <cr-button class="action-button"
        @click="${this.onDoneClick_}"
      >
        $i18n{confirm}
      </cr-button>
    </div>
  </cr-dialog>
` : nothing}
<!--_html_template_end_-->`
}
