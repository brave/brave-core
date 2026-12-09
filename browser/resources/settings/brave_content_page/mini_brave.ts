// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '../controls/settings_toggle_button.js'

import { PolymerElement } from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js'
import { PrefServiceObserverMixin } from '../pref_service_observer_mixin.js'
import { getTemplate } from './mini_brave.html.js'

const SettingsBraveContentMiniBraveElementBase =
  PrefServiceObserverMixin(PolymerElement)

/**
 * 'settings-brave-content-mini-brave' is the settings section for Mini
 * Brave, a small single-tab window for links from other apps.
 */
class SettingsBraveContentMiniBraveElement extends
  SettingsBraveContentMiniBraveElementBase {
  static get is() {
    return 'settings-brave-content-mini-brave'
  }

  static get template() {
    return getTemplate()
  }

  static get properties() {
    return {
      miniBraveEnabledPref_: Object,
    }
  }

  private declare miniBraveEnabledPref_:
    chrome.settingsPrivate.PrefObject<boolean> | undefined

  override connectedCallback() {
    super.connectedCallback()
    this.mirrorPref('brave.mini_brave.enabled', 'miniBraveEnabledPref_')
  }
}

customElements.define(
  SettingsBraveContentMiniBraveElement.is,
  SettingsBraveContentMiniBraveElement,
)
