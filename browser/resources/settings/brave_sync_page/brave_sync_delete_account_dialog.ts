// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';
import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_icon_button/cr_icon_button.js';

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {BraveSyncBrowserProxy} from './brave_sync_browser_proxy.js';
import {getCss} from './brave_sync_delete_account_dialog.css.js'
import {getHtml} from './brave_sync_delete_account_dialog.html.js'

/**
 * @fileoverview
 * 'settings-brave-sync-delete-account-dialog' contains the dialog for
 * displaying a warning message and confirm further action or cancel.
 * It is used for confirmation of permanently delete account.
 */

const SettingsBraveSyncDeleteAccountDialogElementBase =
  I18nMixinLit(CrLitElement)

export class SettingsBraveSyncDeleteAccountDialogElement
             extends SettingsBraveSyncDeleteAccountDialogElementBase {
  static get is() {
    return 'settings-brave-sync-delete-account-dialog'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      /**
       * When true current dialog is displayed
       */
      doingDeleteAccount: {
        type: Boolean,
        notify: true,
      },

      /**
       * String representing error of account deletion if any present
       */
      deleteAccountError: {type: String},

      /**
       * Flag indicating that right now delete account was sent, but response
       * is not yet received. Used to hide controls.
       */
      deleteIsInProgress: {type: Boolean},
    };
  }

  protected accessor deleteAccountError: string = '';
  protected accessor deleteIsInProgress: boolean = false;
  accessor doingDeleteAccount: boolean = false;

  syncBrowserProxy_: BraveSyncBrowserProxy =
                                            BraveSyncBrowserProxy.getInstance();

  protected async onDeleteAccountClick_() {
    let errorText = ''
    this.deleteIsInProgress = true
    this.deleteAccountError = ''
    try {
      await this.syncBrowserProxy_.permanentlyDeleteSyncAccount()
    } catch (e: unknown) {
      errorText = (e as string)
    }

    this.deleteIsInProgress = false
    this.deleteAccountError = errorText

    if (!this.deleteAccountError) {
      this.doingDeleteAccount = false
    }
  }

  protected onCancelClick_() {
    this.doingDeleteAccount = false
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-sync-delete-account-dialog': SettingsBraveSyncDeleteAccountDialogElement;
  }
}

customElements.define(
  SettingsBraveSyncDeleteAccountDialogElement.is,
  SettingsBraveSyncDeleteAccountDialogElement)
