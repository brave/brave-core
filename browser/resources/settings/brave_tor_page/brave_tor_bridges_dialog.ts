// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js'
import 'chrome://resources/cr_elements/cr_input/cr_input.js'

import type {CrDialogElement} from 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {getCss} from './brave_tor_bridges_dialog.css.js'
import {getHtml} from './brave_tor_bridges_dialog.html.js'

import {
  BraveTorBrowserProxy,
  BraveTorBrowserProxyImpl
} from './brave_tor_browser_proxy.js'

export interface BraveTorBridgesDialogElement {
  $: {
    dialog: CrDialogElement,
  }
}

const BraveTorBridgesDialogElementBase = I18nMixinLit(CrLitElement)

export class BraveTorBridgesDialogElement extends
    BraveTorBridgesDialogElementBase {
  static get is() {
    return 'brave-tor-bridges-dialog'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      status_: {type: String},
      captcha_: {type: String},
      captchaResolve_: {type: String},
      renewDisabled_: {type: Boolean},
    }
  }

  protected accessor status_: string =
    this.i18n('torRequestBridgeDialogWaiting')
  protected accessor captcha_: string = ''
  protected accessor captchaResolve_: string = ''
  protected accessor renewDisabled_: boolean = true
  public bridges_: Object[] = []

  private browserProxy_: BraveTorBrowserProxy =
    BraveTorBrowserProxyImpl.getInstance()

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)

    this.requestCaptcha_()
  }

  protected submitDisabled_(): boolean {
    return this.captchaResolve_.length === 0
  }

  protected onCaptchaResolveValueChanged_(e: CustomEvent<{value: string}>) {
    this.captchaResolve_ = e.detail.value
  }

  protected onSubmitClick_() {
    this.browserProxy_.resolveBridgesCaptcha(this.captchaResolve_).then(
      (response: { bridges: Object[] }) => {
        this.bridges_ = response.bridges
        this.$.dialog.close()
      },
      () => {
        this.requestCaptcha_()
      })

    this.renewDisabled_ = true
    this.captchaResolve_ = ''
  }

  protected onCancelClick_() {
    this.$.dialog.cancel()
  }

  protected onRenewClick_() {
    this.requestCaptcha_()
  }

  private requestCaptcha_() {
    this.captchaResolve_ = ''
    this.renewDisabled_ = true
    this.status_ = this.i18n('torRequestBridgeDialogWaiting')
    this.captcha_ = ''

    this.browserProxy_.requestBridgesCaptcha().then((result) => {
      this.captcha_ = result.captcha
      this.status_ = this.i18n('torRequestBridgeDialogSolve')
      this.renewDisabled_ = false
    }, () => {
      this.status_ = this.i18n('torRequestBridgeDialogError')
      this.renewDisabled_ = false
    })
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'brave-tor-bridges-dialog': BraveTorBridgesDialogElement
  }
}

customElements.define(
  BraveTorBridgesDialogElement.is, BraveTorBridgesDialogElement)
