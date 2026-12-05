// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {getCss} from './speedreader.css.js'
import {getHtml} from './speedreader.html.js'

const SpeedreaderBase = WebUiListenerMixinLit(
  I18nMixinLit(PrefServiceObserverMixinLit(CrLitElement))
)

/**
 * 'settings-content-speedreader' is the settings page containing settings for Speedreader
 */
export class SettingsBraveContentSpeedreaderElement extends SpeedreaderBase {
  static get is () {
    return 'settings-brave-content-speedreader'
  }

  static override get styles () {
    return getCss()
  }

  override render () {
    return getHtml.bind(this)()
  }

  static override get properties () {
    return {
      featureEnabledPref_: {type: Object},
    }
  }

  protected accessor featureEnabledPref_:
      chrome.settingsPrivate.PrefObject<boolean> | undefined

  override connectedCallback () {
    super.connectedCallback()
    this.mirrorPref('brave.speedreader.feature_enabled', 'featureEnabledPref_')
  }

  protected isSpeedreaderFeatureManaged_(
      pref: chrome.settingsPrivate.PrefObject | undefined): boolean {
    return !!pref &&
        pref.enforcement === chrome.settingsPrivate.Enforcement.ENFORCED;
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-content-speedreader': SettingsBraveContentSpeedreaderElement
  }
}

customElements.define(SettingsBraveContentSpeedreaderElement.is, SettingsBraveContentSpeedreaderElement)
