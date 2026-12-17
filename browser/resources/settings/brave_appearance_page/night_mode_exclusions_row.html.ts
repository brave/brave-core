// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html} from '//resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveNightModeExclusionsRowElement} from './night_mode_exclusions_row.js'

export function getHtml(this: SettingsBraveNightModeExclusionsRowElement) {
  return html`<!--_html_template_start_-->
<cr-link-row id="linkRow" label="$i18n{SETTINGS_BRAVE_NIGHT_MODE_EXCLUSIONS_LABEL}"
    role-description="$i18n{subpageArrowRoleDescription}"
    @click="${this.onClick_}">
</cr-link-row>
<!--_html_template_end_-->`
}
