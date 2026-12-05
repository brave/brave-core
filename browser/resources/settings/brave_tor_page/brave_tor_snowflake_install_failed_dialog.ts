// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js'

import type {CrDialogElement} from 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {getCss} from './brave_tor_snowflake_install_failed_dialog.css.js'
import {getHtml} from './brave_tor_snowflake_install_failed_dialog.html.js'

const DialogBase = I18nMixinLit(CrLitElement)

export interface TorSnowflakeInstallFailedDialogElement {
  $: {
    dialog: CrDialogElement,
  }
}

export class TorSnowflakeInstallFailedDialogElement extends DialogBase {
  static get is() {
    return 'tor-snowflake-install-failed-dialog'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  protected onCancelClick_() {
    this.$.dialog.close()
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'tor-snowflake-install-failed-dialog':
        TorSnowflakeInstallFailedDialogElement
  }
}

customElements.define(
  TorSnowflakeInstallFailedDialogElement.is,
  TorSnowflakeInstallFailedDialogElement)
