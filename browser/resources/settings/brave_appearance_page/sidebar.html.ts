// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsBraveAppearanceSidebarElement } from './sidebar.js'

export function getHtml(this: SettingsBraveAppearanceSidebarElement) {
  return html`<!--_html_template_start_-->
    <settings-section id="sidebar" page-title="$i18n{sideBar}">
      <div class="cr-row first two-line">
        <div class="flex" id="labelWrapper">
          <div class="label">$i18n{appearanceSettingsShowOptionTitle}</div>
          <div class="secondary label" id="sub-label">
            <span id="sub-label-text">
              ${this.getSidebarShowEnabledLabel_()}
            </span>
          </div>
        </div>
        <settings-dropdown-menu
          pref-key="brave.sidebar.sidebar_show_option"
          .menuOptions="${this.sidebarShowOptions_}"
        >
        </settings-dropdown-menu>
      </div>
      <settings-radio-group
        class="cr-row continuation list-frame"
        pref-key="side_panel.is_right_aligned"
        group-aria-label="$i18n{sideBar}"
      >
        <controlled-radio-button
          class="list-item"
          pref-key="side_panel.is_right_aligned"
          label="$i18n{uiFeatureAlignRight}"
          name="true"
          no-extension-indicator
        >
        </controlled-radio-button>
        <controlled-radio-button
          class="hr list-item"
          pref-key="side_panel.is_right_aligned"
          label="$i18n{uiFeatureAlignLeft}"
          name="false"
          no-extension-indicator
        >
        </controlled-radio-button>
      </settings-radio-group>
    </settings-section>
    <!--_html_template_end_-->`
}
