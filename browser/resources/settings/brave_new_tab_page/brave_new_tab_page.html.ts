// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsBraveNewTabPageElement } from './brave_new_tab_page.js'

export function getHtml(this: SettingsBraveNewTabPageElement) {
  return html`<!--_html_template_start_-->
    <settings-section id="newTab" page-title="$i18n{braveNewTab}">
      <div class="settings-box first">
        <div class="flex cr-padded-text" aria-hidden="true">
          $i18n{braveNewTabNewTabPageShows}
        </div>
        <settings-dropdown-menu
          label="$i18n{braveNewTabNewTabPageShows}"
          pref-key="brave.new_tab_page.shows_options"
          .menuOptions="${this.newTabShowOptions_}"
        >
        </settings-dropdown-menu>
      </div>
      ${this.showNewTabDashboardSettings_
        ? html`
            <div class="settings-row">
              <cr-link-row
                class="hr"
                label="$i18n{braveNewTabNewTabCustomizeWidgets}"
                @click="${this.onCustomizeWidgetsClick_}"
                external
              >
              </cr-link-row>
            </div>
          `
        : nothing}
    </settings-section>
    <!--_html_template_end_-->`
}
