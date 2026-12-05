// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsBraveContentPlaylistElement } from './playlist.js'

export function getHtml(this: SettingsBraveContentPlaylistElement) {
  return html`<!--_html_template_start_-->
    <settings-section id="playlist" page-title="$i18n{playlist}">
      <settings-toggle-button
        class="cr-row first"
        pref-key="brave.playlist.enabled"
        label="$i18n{bravePlaylistEnablePlaylistLabel}"
        ?hidden="${this.isPlaylistManaged_(this.playlistEnabledPref_)}"
      >
      </settings-toggle-button>
      ${this.playlistEnabledPref_?.value
        ? html`
            <settings-toggle-button
              class="cr-row"
              pref-key="brave.playlist.cache"
              label="$i18n{bravePlaylistCacheByDefaultLabel}"
              sub-label="$i18n{bravePlaylistCacheByDefaultSubLabel}"
            >
            </settings-toggle-button>
          `
        : nothing}
    </settings-section>
    <!--_html_template_end_-->`
}
