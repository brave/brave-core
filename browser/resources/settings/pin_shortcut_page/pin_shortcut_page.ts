/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {SettingsPinShortcutPageBrowserProxyImpl} from './pin_shortcut_page_browser_proxy.js'
import {getCss} from './pin_shortcut_page.css.js'
import {getHtml} from './pin_shortcut_page.html.js'

const SettingsPinShortcutPageBase = WebUiListenerMixinLit(CrLitElement)

export class SettingsPinShortcutPageElement
  extends SettingsPinShortcutPageBase {
  static get is() {
    return 'settings-pin-shortcut-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      pinned_: {type: Boolean},
    }
  }

  protected accessor pinned_: boolean = false

  private browserProxy_: SettingsPinShortcutPageBrowserProxyImpl =
    SettingsPinShortcutPageBrowserProxyImpl.getInstance()

  override connectedCallback() {
    super.connectedCallback()

    this.browserProxy_.checkShortcutPinState()
    this.addWebUiListener('shortcut-pin-state-changed',
      (pinned: boolean) => { this.pinned_ = pinned })
  }

  protected onPinShortcutClick_() {
    this.browserProxy_.pinShortcut()
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-pin-shortcut-page': SettingsPinShortcutPageElement
  }
}

customElements.define(
  SettingsPinShortcutPageElement.is, SettingsPinShortcutPageElement)
