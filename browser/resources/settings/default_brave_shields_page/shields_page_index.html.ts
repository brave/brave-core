// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsShieldsPageIndexElement } from './shields_page_index.js'

export function getHtml(this: SettingsShieldsPageIndexElement) {
  return html`<!--_html_template_start_-->
    <cr-view-manager
      id="viewManager"
      class="cr-centered-card-container"
      ?show-all="${this.shouldShowAll}"
    >
      <settings-default-brave-shields-page slot="view" id="parent">
      </settings-default-brave-shields-page>

      <settings-ad-block-only-mode-page slot="view" id="adBlockOnlyMode">
      </settings-ad-block-only-mode-page>

      <settings-social-blocking-page slot="view" id="socialBlocking">
      </settings-social-blocking-page>

      <adblock-subpage slot="view" id="adblock" data-parent-view-id="parent">
      </adblock-subpage>
    </cr-view-manager>
    <!--_html_template_end_-->`
}
