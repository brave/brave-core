// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '//resources/cr_elements/cr_link_row/cr_link_row.js'

import { focusWithoutInk } from '//resources/js/focus_without_ink.js'
import { CrLitElement } from '//resources/lit/v3_0/lit.rollup.js'
import type { PropertyValues } from '//resources/lit/v3_0/lit.rollup.js'
import { PrefServiceObserverMixinLit } from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'

import { routes } from '../route.js'
import { Router } from '../router.js'

import { getCss } from './night_mode_exclusions_row.css.js'
import { getHtml } from './night_mode_exclusions_row.html.js'

/**
 * 'settings-brave-night-mode-exclusions-row' opens the list of sites excluded
 * from Night Mode. It's only shown while Night Mode is on.
 */
export class SettingsBraveNightModeExclusionsRowElement extends PrefServiceObserverMixinLit(
  CrLitElement,
) {
  static get is() {
    return 'settings-brave-night-mode-exclusions-row'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      forceDarkModePref_: { type: Object },
    }
  }

  accessor forceDarkModePref_:
    | chrome.settingsPrivate.PrefObject<boolean>
    | undefined

  override connectedCallback() {
    super.connectedCallback()
    // Stays hidden until the pref is known to be on.
    this.hidden = true
    this.mirrorPref(
      'webkit.webprefs.force_dark_mode_enabled',
      'forceDarkModePref_',
    )
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)
    this.hidden = !this.forceDarkModePref_?.value
  }

  focusLinkRow() {
    const linkRow = this.shadowRoot.querySelector<HTMLElement>('#linkRow')
    if (linkRow) {
      focusWithoutInk(linkRow)
    }
  }

  protected onClick_() {
    Router.getInstance().navigateTo(routes.NIGHT_MODE_EXCLUSIONS)
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-night-mode-exclusions-row': SettingsBraveNightModeExclusionsRowElement
  }
}

customElements.define(
  SettingsBraveNightModeExclusionsRowElement.is,
  SettingsBraveNightModeExclusionsRowElement,
)
