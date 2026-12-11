// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import { CrDialogElement } from 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js'
import 'chrome://resources/cr_elements/cr_input/cr_input.js'

import { I18nMixinLit } from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type { PropertyValues } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { getCss } from './brave_adblock_scriptlet_editor.css.js'
import { getHtml } from './brave_adblock_scriptlet_editor.html.js'

import { loadTimeData } from '../../i18n_setup.js'

import {
  Scriptlet,
  BraveAdblockBrowserProxyImpl,
  ErrorCode
} from '../brave_adblock_browser_proxy.js'

export interface AdblockScriptletEditorElement {
  $: {
    dialog: CrDialogElement
  }
}

const AdblockScriptletEditorElementBase = I18nMixinLit(CrLitElement)

export class AdblockScriptletEditorElement
    extends AdblockScriptletEditorElementBase {
  static get is() {
    return 'adblock-scriptlet-editor'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      scriptlet: { type: Object },
      dialogTitle_: { type: String },
      isScriptletValid_: { type: Boolean },
      scriptletErrorMessage_: { type: String },
      scriptletName_: { type: String }
    }
  }

  accessor scriptlet: Scriptlet = new Scriptlet()
  protected accessor dialogTitle_: string = ''
  protected accessor isScriptletValid_: boolean = true
  protected accessor scriptletErrorMessage_: string = ''
  protected accessor scriptletName_: string = ''

  originalScriptlet_: Scriptlet = new Scriptlet()
  browserProxy_ = BraveAdblockBrowserProxyImpl.getInstance()

  override connectedCallback() {
    super.connectedCallback()

    if (loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      window.testing = window.testing || {};
      window.testing[`adblockScriptletEditor`] = this.shadowRoot;
    }
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    // Initialise from the scriptlet passed in before the first render.
    if (!this.hasUpdated) {
      this.originalScriptlet_ = { ...this.scriptlet }

      if (this.originalScriptlet_.name) {
        this.dialogTitle_ = this.i18n('adblockEditCustomScriptletDialogTitle')
        // Strip the 'user-' prefix and '.js' suffix for display
        let name = this.originalScriptlet_.name
        if (name.toLowerCase().startsWith('user-')) {
          name = name.slice(5)
        }
        if (name.endsWith('.js')) {
          name = name.slice(0, -3)
        }
        this.scriptletName_ = name
      } else {
        this.dialogTitle_ = this.i18n('adblockAddCustomScriptletDialogTitle')
        this.scriptletName_ = ''
      }

      this.updateError(ErrorCode.kOK)
    }
  }

  updateError(error_code: ErrorCode) {
    this.isScriptletValid_ = error_code === ErrorCode.kOK
    switch (error_code) {
      case ErrorCode.kOK:
        this.scriptletErrorMessage_ = ''
        break
      case ErrorCode.kAlreadyExists:
        this.scriptletErrorMessage_ = this.i18n(
          'adblockCustomScriptletAlreadyExistsError'
        )
        break
      case ErrorCode.kInvalidName:
        this.scriptletErrorMessage_ = this.i18n(
          'adblockCustomScriptletInvalidNameError'
        )
        break
      case ErrorCode.kNotFound:
        this.scriptletErrorMessage_ = this.i18n(
          'adblockCustomScriptletNotFoundError'
        )
        break
    }
  }

  protected onCancelClick_() {
    Object.assign(this.scriptlet, this.originalScriptlet_)
    this.$.dialog.cancel()
  }

  protected onSaveClick_() {
    this.updateScriptletBeforeSave_()
    if (!this.isScriptletValid_) {
      return
    }

    if (this.originalScriptlet_.name) {
      this.browserProxy_
        .updateCustomScriptlet(this.originalScriptlet_.name, this.scriptlet)
        .then((e) => {
          this.updateError(e)
          if (this.isScriptletValid_) {
            this.$.dialog.close()
          }
        })
    } else {
      this.browserProxy_.addCustomScriptlet(this.scriptlet).then((e) => {
        this.updateError(e)
        if (this.isScriptletValid_) {
          this.$.dialog.close()
        }
      })
    }
  }

  protected onNameInput_(e: Event) {
    // cr-input's value-changed event is asynchronous, so read the value
    // directly to validate the text that was just typed.
    this.scriptletName_ = (e.target as HTMLInputElement).value
    this.validateName_()
  }

  protected onContentInput_(e: Event) {
    this.scriptlet.content = (e.target as HTMLTextAreaElement).value
  }

  validateName_() {
    if (!/^[a-zA-Z0-9-_.]+$/.test(this.scriptletName_)) {
      this.updateError(ErrorCode.kInvalidName)
    } else {
      this.updateError(ErrorCode.kOK)
    }
  }

  updateScriptletBeforeSave_() {
    this.scriptlet.name = 'user-' + this.scriptletName_ + '.js'
    this.validateName_()
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'adblock-scriptlet-editor': AdblockScriptletEditorElement;
  }
}

customElements.define(
  AdblockScriptletEditorElement.is, AdblockScriptletEditorElement)
