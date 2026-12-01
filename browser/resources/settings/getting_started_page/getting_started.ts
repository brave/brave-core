// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import {PrefServiceObserverMixin} from '../pref_service_observer_mixin.js'
import {PolymerElement} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js'
import {loadTimeData} from 'chrome://resources/js/load_time_data.js'

import '../people_page/people_page.js'
import '../settings_page/settings_section.js'
import '../default_browser_page/default_browser_page.js'
import '../on_startup_page/on_startup_page.js'
import '../controls/settings_toggle_button.js'
import {getTemplate} from './getting_started.html.js'

import {SettingsViewMixin} from '../settings_page/settings_view_mixin.js'

// <if expr="enable_pin_shortcut">
import '../pin_shortcut_page/pin_shortcut_page.js'
// </if>


export class BraveSettingsGettingStarted extends
    PrefServiceObserverMixin(SettingsViewMixin(PolymerElement)) {
  static get is() {
    return 'brave-settings-getting-started'
  }

  static get template() {
    return getTemplate()
  }

  static get properties() {
    return {
      isLittleBraveEnabled_: {
        type: Boolean,
        value: () => loadTimeData.getBoolean('isLittleBraveEnabled'),
      },
      littleBraveEnabledPref_: Object,
    }
  }

  declare private isLittleBraveEnabled_: boolean
  declare private littleBraveEnabledPref_:
      chrome.settingsPrivate.PrefObject<boolean>|undefined

  override connectedCallback() {
    super.connectedCallback()

    if (this.isLittleBraveEnabled_) {
      // Little Brave is turned on or off from Settings > Content.
      this.mirrorPref('brave.little_brave.enabled', 'littleBraveEnabledPref_')
    }
  }

  private shouldShowLittleBraveRows_(
      featureEnabled: boolean, turnedOn: boolean|undefined) {
    return featureEnabled && !!turnedOn
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'manageProfile':
        return this.shadowRoot!.querySelector('settings-people-page')!.shadowRoot.querySelector('#edit-profile')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }
}

customElements.define(BraveSettingsGettingStarted.is, BraveSettingsGettingStarted);
