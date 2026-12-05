// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {AdBlockOnlyModeMixinLit} from './ad_block_only_mode_mixin_lit.js'

import {getCss} from './ad_block_only_mode_alert.css.js'
import {getHtml} from './ad_block_only_mode_alert.html.js'

export class BraveSettingsAdBlockOnlyModeAlertElement extends AdBlockOnlyModeMixinLit(CrLitElement) {
  static get is() {
    return 'settings-ad-block-only-mode-alert'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  protected onTurnOffAdBlockOnlyModeClick_() {
    this.setAdBlockOnlyModeEnabled(false)
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-ad-block-only-mode-alert':
        BraveSettingsAdBlockOnlyModeAlertElement
  }
}

customElements.define(BraveSettingsAdBlockOnlyModeAlertElement.is,
                      BraveSettingsAdBlockOnlyModeAlertElement);
