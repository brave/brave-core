// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '../controls/settings_toggle_button.js'

import { PolymerElement } from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js'
import { PrefServiceObserverMixin } from '/shared/settings/prefs2/pref_service_observer_mixin.js'
import { getTemplate } from './little_brave.html.js'

const SettingsBraveContentLittleBraveElementBase =
  PrefServiceObserverMixin(PolymerElement)

/**
 * 'settings-brave-content-little-brave' is the settings section for Little
 * Brave, a small single-tab window for links from other apps.
 */
class SettingsBraveContentLittleBraveElement extends
  SettingsBraveContentLittleBraveElementBase {
  static get is() {
    return 'settings-brave-content-little-brave'
  }

  static get template() {
    return getTemplate()
  }

  static get properties() {
    return {
      littleBraveEnabledPref_: Object,
    }
  }

  private declare littleBraveEnabledPref_:
    chrome.settingsPrivate.PrefObject<boolean> | undefined

  override connectedCallback() {
    super.connectedCallback()
    this.mirrorPref('brave.little_brave.enabled', 'littleBraveEnabledPref_')
  }
}

customElements.define(
  SettingsBraveContentLittleBraveElement.is,
  SettingsBraveContentLittleBraveElement,
)
