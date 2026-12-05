/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {getCss} from './brave_adblock_editor.css.js'
import {getHtml} from './brave_adblock_editor.html.js'

const AdblockEditorElementBase =
  PrefServiceObserverMixinLit(I18nMixinLit(CrLitElement))

export class AdblockEditorElement extends AdblockEditorElementBase {
  static get is() {
    return 'adblock-editor'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      value: {
        type: String,
        notify: true,
      },
      developerModePref_: {type: Object},
    }
  }

  accessor value: string = ''
  protected accessor developerModePref_:
    chrome.settingsPrivate.PrefObject<boolean> | undefined

  override connectedCallback() {
    super.connectedCallback()

    this.mirrorPref('brave.ad_block.developer_mode', 'developerModePref_')
  }

  protected onInput_(e: Event) {
    this.value = (e.target as HTMLInputElement).value
  }

  protected onSaveClick_() {
    this.fire('save', { value: this.value })
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'adblock-editor': AdblockEditorElement;
  }
}

customElements.define(AdblockEditorElement.is, AdblockEditorElement)
