// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import './brave_sync_code_dialog.js';
import 'chrome://resources/brave/leo.bundle.js'

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {BraveSyncBrowserProxy} from './brave_sync_browser_proxy.js';
import {getCss} from './brave_sync_setup.css.js'
import {getHtml} from './brave_sync_setup.html.js'

/**
 * @fileoverview
 * 'brave-sync-setup' is the UI for starting or joining a sync chain
 * settings.
 */

const SettingsBraveSyncSetupElementBase = I18nMixinLit(CrLitElement)

type SyncCodeDialogType = 'qr' | 'words' | 'input' | 'choose' | null

export class SettingsBraveSyncSetupElement extends SettingsBraveSyncSetupElementBase {
  static get is() {
    return 'settings-brave-sync-setup'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      syncCode: {
        type: String,
        notify: true,
      },
      /**
      * Sync code dialog type. Can only have 1 at a time, so use a single property.
      * 'qr' | 'words' | 'input' | 'choose' | null
      */
      syncCodeDialogType: {
        type: String,
        notify: true,
      },
      isSubmittingSyncCode_: {type: Boolean},
      isGettingSyncCode_: {type: Boolean},
      syncCodeValidationError_: {type: String},
    };
  }

  accessor syncCode: string | undefined = undefined;
  accessor syncCodeDialogType: SyncCodeDialogType = null;
  private accessor isSubmittingSyncCode_: boolean = false;
  protected accessor isGettingSyncCode_: boolean = false;
  protected accessor syncCodeValidationError_: string = '';

  syncBrowserProxy_: BraveSyncBrowserProxy = BraveSyncBrowserProxy.getInstance();

  protected onCodeTypeChanged_(e: CustomEvent<{value: SyncCodeDialogType}>) {
    this.syncCodeDialogType = e.detail.value
  }

  protected onSyncCodeChanged_(e: CustomEvent<{value: string | undefined}>) {
    this.syncCode = e.detail.value
  }

  protected onSyncCodeValidationErrorChanged_(
      e: CustomEvent<{value: string}>) {
    this.syncCodeValidationError_ = e.detail.value
  }

  protected async onStartSyncChainClick_() {
    this.isGettingSyncCode_ = true
    const syncCode = await this.syncBrowserProxy_.getSyncCode()
    this.isGettingSyncCode_ = false
    this.syncCode = syncCode;
    this.syncCodeDialogType = 'choose'
  }

  protected onJoinSyncChainClick_() {
    this.syncCode = undefined
    this.syncCodeDialogType = 'input'
  }

  protected onSyncCodeDialogDone_() {
    if (this.syncCodeDialogType === 'input') {
      const messageText = this.i18n('braveSyncFinalSecurityWarning')
      const shouldProceed = confirm(messageText)
      if (!shouldProceed) {
        return
      }
    }

    this.submitSyncCode_()
  }

  async submitSyncCode_() {
    this.isSubmittingSyncCode_ = true
    const syncCodeToSubmit = this.syncCode || ''
    let success = false
    try {
      success = await this.syncBrowserProxy_.setSyncCode(syncCodeToSubmit)
    } catch (e: unknown) {
      this.syncCodeValidationError_ = (e as string)
      success = false
    }
    this.isSubmittingSyncCode_ = false
    if (success) {
      this.syncCodeDialogType = null
      this.dispatchEvent(new CustomEvent('setup-success'))
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-sync-setup': SettingsBraveSyncSetupElement;
  }
}

customElements.define(
  SettingsBraveSyncSetupElement.is, SettingsBraveSyncSetupElement)
