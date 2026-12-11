/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/icons.html.js'

import { PrefServiceObserverMixinLit } from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import { I18nMixinLit } from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type { PropertyValues } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { getCss } from './brave_adblock_scriptlet_list.css.js'
import { getHtml } from './brave_adblock_scriptlet_list.html.js'

import { loadTimeData } from '../../i18n_setup.js'

import {
  Scriptlet,
  BraveAdblockBrowserProxyImpl
} from '../brave_adblock_browser_proxy.js'

import './brave_adblock_scriptlet_editor.js'

const AdblockScriptletListElementBase = PrefServiceObserverMixinLit(
  I18nMixinLit(CrLitElement)
)

export class AdblockScriptletListElement
    extends AdblockScriptletListElementBase {
  static get is() {
    return 'adblock-scriptlet-list'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      customScriptletsList_: { type: Array },
      editingScriptlet_: { type: Object },
      developerModePref_: { type: Object }
    }
  }

  protected accessor customScriptletsList_: Scriptlet[] = []
  protected accessor editingScriptlet_: Scriptlet | null = null
  protected accessor developerModePref_:
    chrome.settingsPrivate.PrefObject<boolean> | undefined

  browserProxy_ = BraveAdblockBrowserProxyImpl.getInstance()

  override connectedCallback() {
    super.connectedCallback()

    this.mirrorPref('brave.ad_block.developer_mode', 'developerModePref_')

    if (loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      window.testing = window.testing || {};
      window.testing[`adblockScriptletList`] = this.shadowRoot;
    }
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)

    this.browserProxy_.getCustomScriptlets().then((scriptlets) => {
      this.customScriptletsList_ = scriptlets
    })

    this.browserProxy_.addWebUiListener(
      'brave_adblock.onCustomResourcesChanged',
      () => {
        this.browserProxy_.getCustomScriptlets().then((value: Scriptlet[]) => {
          this.customScriptletsList_ = value
        })
      },
    )
  }

  protected onAddClick_() {
    this.editingScriptlet_ = new Scriptlet()
  }

  protected onEditClick_(e: Event) {
    const index = Number((e.currentTarget as HTMLElement).dataset['index'])
    this.editingScriptlet_ = this.customScriptletsList_[index]!
  }

  protected onDeleteClick_(e: Event) {
    if (!loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      const messageText = this.i18n('adblockCustomScriptletDeleteConfirmation')
      if (!confirm(messageText)) {
        return
      }
    }

    const index = Number((e.currentTarget as HTMLElement).dataset['index'])
    this.browserProxy_.removeCustomScriptlet(
      this.customScriptletsList_[index]!.name,
    )
  }

  protected onScriptletEditorClose_() {
    this.editingScriptlet_ = null
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'adblock-scriptlet-list': AdblockScriptletListElement
  }
}

customElements.define(
  AdblockScriptletListElement.is, AdblockScriptletListElement)
