// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import '../people_page/people_page.js'
import '../settings_page/settings_section.js'
import '../default_browser_page/default_browser_page.js'
import '../on_startup_page/on_startup_page.js'
import {getCss} from './getting_started.css.js'
import {getHtml} from './getting_started.html.js'

import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js'

// <if expr="enable_pin_shortcut">
import '../pin_shortcut_page/pin_shortcut_page.js'
// </if>


export class BraveSettingsGettingStartedElement extends SettingsViewMixinLit(CrLitElement) {
  static get is() {
    return 'brave-settings-getting-started'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'manageProfile':
        return this.shadowRoot.querySelector('settings-people-page')!.shadowRoot.querySelector('#edit-profile')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }
}

customElements.define(BraveSettingsGettingStartedElement.is, BraveSettingsGettingStartedElement);

declare global {
  interface HTMLElementTagNameMap {
    'brave-settings-getting-started': BraveSettingsGettingStartedElement
  }
}
