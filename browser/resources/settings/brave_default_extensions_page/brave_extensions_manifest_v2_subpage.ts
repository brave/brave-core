/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/icons.html.js'

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {loadTimeData} from '../i18n_setup.js'

import {BraveDefaultExtensionsBrowserProxyImpl, ExtensionV2} from './brave_default_extensions_browser_proxy.js'
import {getCss} from './brave_extensions_manifest_v2_subpage.css.js'
import {getHtml} from './brave_extensions_manifest_v2_subpage.html.js'

const BraveExtensionsManifestV2SubpageElementBase =
  WebUiListenerMixinLit(I18nMixinLit(CrLitElement))

export class BraveExtensionsManifestV2SubpageElement extends BraveExtensionsManifestV2SubpageElementBase {
  static get is() {
    return 'brave-extensions-manifest-v2-subpage'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      braveV2Extensions_: {type: Array},
      showErrorToast_: {type: Boolean},
      toastMessage_: {type: String},
      installInProgress_: {type: Boolean},
    }
  }

  browserProxy_ = BraveDefaultExtensionsBrowserProxyImpl.getInstance()
  protected accessor braveV2Extensions_: ExtensionV2[] = []
  protected accessor showErrorToast_: boolean = false
  protected accessor toastMessage_: string = ''
  protected accessor installInProgress_: boolean = false

  override connectedCallback() {
    super.connectedCallback()

    if (!loadTimeData.getBoolean('extensionsManifestV2Feature')) {
      return;
    }

    if (loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      window.testing = window.testing || {};
      window.testing[`extensionsV2Subpage`] = this.shadowRoot;
    }

    this.addWebUiListener('brave-extension-manifest-v2-changed',
      () => { this.onExtensionV2Changed_() })
    this.getExtensions_()
  }

  getExtensions_() {
    return this.browserProxy_.getExtensionsManifestV2().then((extensions) => {
      this.braveV2Extensions_ = extensions
      return extensions
    })
  }

  onExtensionV2Changed_() {
    this.getExtensions_()
  }

  protected onExtensionV2EnabledSettingsBooleanControlChange_(e: Event) {
    e.stopPropagation()

    const target = e.target as HTMLInputElement
    this.closeToast_()
    this.installInProgress_ = target.checked;
    this.browserProxy_
      .enableExtensionManifestV2(target.id, target.checked)
      .catch((reason: string) => {
        console.log(reason)
        this.toastMessage_ = reason
        this.showErrorToast_ = true
      })
      .finally(() => {
        this.installInProgress_ = false
        // A failed or cancelled install leaves the list's state unchanged,
        // which Lit sees as no change to `.checked`, so sync the toggle by
        // hand.
        this.getExtensions_().then((extensions) => {
          target.checked =
              !!extensions.find((ext) => ext.id === target.id)?.enabled
        })
      })
  }

  protected onRemoveExtensionClick_(e: Event) {
    e.stopPropagation()
    this.browserProxy_.removeExtensionManifestV2((e.target as HTMLElement).id)
  }

  protected showRemoveButton_(ext: ExtensionV2): boolean {
    return ext.installed && !ext.enabled
  }

  protected onCloseToastClick_() {
    this.closeToast_()
  }

  private closeToast_() {
    this.showErrorToast_ = false
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'brave-extensions-manifest-v2-subpage': BraveExtensionsManifestV2SubpageElement
  }
}

customElements.define(
  BraveExtensionsManifestV2SubpageElement.is,
  BraveExtensionsManifestV2SubpageElement)
