// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveContentContentElement} from './content.js'

export function getHtml(this: SettingsBraveContentContentElement) {
  return html`<!--_html_template_start_-->
<settings-section
  id="content"
  page-title="$i18n{contentSettingsContentSection}">

<div class="cr-row">
    <div class="flex cr-padded-text" aria-hidden="true">
        $i18n{fontSize}
    </div>
    <settings-dropdown-menu id="defaultFontSize" label="$i18n{fontSize}"
        pref-key="webkit.webprefs.default_font_size"
        .menuOptions="${this.fontSizeOptions_}">
    </settings-dropdown-menu>
</div>
<cr-link-row class="hr" id="customize-fonts-subpage-trigger"
    label="$i18n{customizeFonts}" @click="${this.onCustomizeFontsClick_}"
    role-description="$i18n{subpageArrowRoleDescription}">
</cr-link-row>
<div class="cr-row">
    <div id="pageZoom" class="flex cr-padded-text" aria-hidden="true">
        $i18n{pageZoom}
    </div>
    <select id="zoomLevel" class="md-select" aria-labelledby="pageZoom"
        @change="${this.onZoomLevelChange_}">
        ${this.pageZoomLevels_.map(item => html`
            <option value="${item}"
                ?selected="${this.zoomValuesEqual_(item, this.defaultZoom_)}">
                ${this.formatZoom_(item)}%
            </option>
        `)}
    </select>
</div>
<settings-toggle-button
    class="hr"
    id="mru-cycling"
    pref-key="browser.ctrl_tab_mru"
    label="$i18n{mruCyclingSettingLabel}">
</settings-toggle-button>
<if expr="is_macosx">
    <settings-toggle-button class="hr"
        pref-key="webkit.webprefs.tabs_to_links"
        label="$i18n{tabsToLinks}">
    </settings-toggle-button>
</if>
<settings-toggle-button class="hr" id="splitViewDragAndDrop"
    pref-key="browser.split_view_drag_and_drop_enabled"
    label="$i18n{allowSplitViewDragAndDrop}">
</settings-toggle-button>
<if expr="enable_brave_wayback_machine">
  <settings-toggle-button
    class="cr-row"
    pref-key="brave.wayback_machine_enabled"
    label="$i18n{braveWaybackMachineLabel}"
    ?hidden="${this.isWaybackMachineManaged_(this.waybackMachineEnabledPref_)}">
  </settings-toggle-button>
  <settings-toggle-button
    class="cr-row"
    pref-key="brave.wayback_machine_auto_check_enabled"
    label="$i18n{braveWaybackMachineAutoCheckLabel}"
    sub-label="$i18n{braveWaybackMachineAutoCheckSubLabel}"
    ?hidden="${!this.shouldShowWaybackMachineAutoCheck_(
        this.isWaybackMachineAutoCheckFeatureEnabled_,
        this.waybackMachineEnabledPref_?.value)}">
  </settings-toggle-button>
</if>

</settings-section>
<!--_html_template_end_-->`
}
