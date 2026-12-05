/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_icon_button/cr_icon_button.js'
import 'chrome://resources/cr_elements/icons.html.js'

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {getCss} from './brave_adblock_subscribe_dropdown.css.js'
import {getHtml} from './brave_adblock_subscribe_dropdown.html.js'

import type {
  CrActionMenuElement
} from 'chrome://resources/cr_elements/cr_action_menu/cr_action_menu.js'

export interface AdblockSubscribeDropdownElement {
  $: {
    menu: CrActionMenuElement
  }
}

export class AdblockSubscribeDropdownElement extends CrLitElement {
  static get is() {
    return 'adblock-subscribe-dropdown'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  protected onDropdownClick_(e: Event) {
    this.$.menu.showAt(e.target as HTMLElement)
  }

  protected onUpdateSubscriptionClick_() {
    this.fire('update-subscription')
    this.$.menu.close()
  }

  protected onViewSubscriptionClick_() {
    this.fire('view-subscription')
    this.$.menu.close()
  }

  protected onDeleteSubscriptionClick_() {
    this.fire('delete-subscription')
    this.$.menu.close()
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'adblock-subscribe-dropdown': AdblockSubscribeDropdownElement
  }
}

customElements.define(
  AdblockSubscribeDropdownElement.is, AdblockSubscribeDropdownElement)
