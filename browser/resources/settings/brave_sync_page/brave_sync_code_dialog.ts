// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';
import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_icon_button/cr_icon_button.js';

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {BraveSyncBrowserProxy} from './brave_sync_browser_proxy.js';
import {getCss} from './brave_sync_code_dialog.css.js'
import {getHtml} from './brave_sync_code_dialog.html.js'

/**
 * @fileoverview
 * 'settings-brave-sync-code-dialog' contains the dialog for displaying or
 * inputting the sync code. It can display in input mode or in read-only
 * words, qr-code, or a 'chooser' which will allow the user to choose words or
 * qr-code.
 */

const SettingsBraveSyncCodeDialogElementBase = I18nMixinLit(CrLitElement)

export class SettingsBraveSyncCodeDialogElement extends SettingsBraveSyncCodeDialogElementBase {
  static get is() {
    return 'settings-brave-sync-code-dialog'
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
       * 'qr' | 'words' | 'choose' | 'input'
       */
      codeType: {
        type: String,
        notify: true,
      },
      syncCodeValidationError: {
        type: String,
        notify: true,
      },
      syncCodeWordCount_: {type: Number},
      hasCopiedSyncCode_: {type: Boolean},
      qrCodeImageUrl_: {type: String},
    };
  }

  accessor syncCode: string | undefined = undefined;
  accessor codeType: 'qr' | 'words' | 'choose' | 'input' | null = 'choose';
  accessor syncCodeValidationError: string = '';
  protected accessor syncCodeWordCount_: number = 0;
  protected accessor hasCopiedSyncCode_: boolean = false;
  protected accessor qrCodeImageUrl_: string | null = null;
  private hasCopiedSyncCodeTimer_?: ReturnType<typeof window.setTimeout>;

  syncBrowserProxy_: BraveSyncBrowserProxy = BraveSyncBrowserProxy.getInstance();

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    if (changedProperties.has('syncCode') ||
        changedProperties.has('codeType')) {
      this.getQRCode_()
      this.computeSyncCodeWordCount_()
    }
  }

  async computeSyncCodeWordCount_() {
    if (this.codeType !== 'words' && this.codeType !== 'input') {
      return
    }

    this.syncCodeWordCount_ =
      await this.syncBrowserProxy_.getWordsCount(this.syncCode ?? '')
  }

  isCodeType(askingType: string) {
    return (this.codeType === askingType)
  }

  protected onSyncCodeInput_(e: Event) {
    this.syncCode = (e.target as HTMLTextAreaElement).value
  }

  protected onClose_() {
    this.codeType = null
    this.syncCodeValidationError = ''
  }

  protected onChooseMobileClick_() {
    this.codeType = null
    window.setTimeout(() => {
      this.codeType = 'qr'
    }, 0)
  }

  protected onChooseComputerClick_() {
    this.codeType = null
    window.setTimeout(() => {
      this.codeType = 'words'
    }, 0)
  }

  protected async onSyncCodeCopyClick_() {
    if (!this.syncCode) {
      console.warn('Skip onSyncCodeCopyClick because code words are empty')
      return
    }
    window.clearTimeout(this.hasCopiedSyncCodeTimer_)
    try {
      await this.syncBrowserProxy_.copySyncCodeToClipboard(this.syncCode)
    } catch (e) {
      console.error('copySyncCodeToClipboard failed', e)
    }
    this.hasCopiedSyncCode_ = true
    this.hasCopiedSyncCodeTimer_ = window.setTimeout(() => {
      this.hasCopiedSyncCode_ = false
    }, 4000)
  }

  protected onDoneClick_() {
    this.dispatchEvent(new CustomEvent('done'))
  }

  async getQRCode_() {
    if (this.codeType !== 'qr') {
      return
    }
    if (!this.syncCode) {
      console.warn('Skip getQRCode because code words are empty')
      return
    }
    try {
      this.qrCodeImageUrl_ = await this.syncBrowserProxy_.getQRCode(this.syncCode)
    } catch (e) {
      console.error('getQRCode failed', e)
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-sync-code-dialog': SettingsBraveSyncCodeDialogElement;
  }
}

customElements.define(
  SettingsBraveSyncCodeDialogElement.is, SettingsBraveSyncCodeDialogElement)
