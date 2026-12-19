// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {getCss} from './playlist.css.js'
import {getHtml} from './playlist.html.js'

const BravePlaylistPageBase = WebUiListenerMixinLit(
  I18nMixinLit(PrefServiceObserverMixinLit(CrLitElement))
)

/**
 * 'setting-brave-content-playlist' is the settings page containing settings for Playlist
 */
export class SettingsBraveContentPlaylistElement extends BravePlaylistPageBase {
  static get is () {
    return 'settings-brave-content-playlist'
  }

  static override get styles () {
    return getCss()
  }

  override render () {
    return getHtml.bind(this)()
  }

  static override get properties () {
    return {
      playlistEnabledPref_: {type: Object},
    }
  }

  protected accessor playlistEnabledPref_:
      chrome.settingsPrivate.PrefObject<boolean> | undefined

  override connectedCallback () {
    super.connectedCallback()
    this.mirrorPref('brave.playlist.enabled', 'playlistEnabledPref_')
  }

  protected isPlaylistManaged_(
      pref: chrome.settingsPrivate.PrefObject | undefined): boolean {
    return !!pref &&
        pref.enforcement === chrome.settingsPrivate.Enforcement.ENFORCED;
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-content-playlist': SettingsBraveContentPlaylistElement
  }
}

customElements.define(SettingsBraveContentPlaylistElement.is, SettingsBraveContentPlaylistElement)
