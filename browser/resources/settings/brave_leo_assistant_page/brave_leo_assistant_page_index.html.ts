// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { BraveLeoAssistantPageIndexElement } from
  './brave_leo_assistant_page_index.js'

export function getHtml(this: BraveLeoAssistantPageIndexElement) {
  return html`<!--_html_template_start_-->
<cr-view-manager id="viewManager" class="cr-centered-card-container"
  ?show-all="${this.shouldShowAll}">
  <settings-brave-leo-assistant-page slot="view" id="assistant">
  </settings-brave-leo-assistant-page>

  <brave-leo-personalization
    id="personalization"
    slot="view">
  </brave-leo-personalization>

  <model-list-section
    id="model-list"
    slot="view">
  </model-list-section>

  <leo-customization-subpage slot="view" id="customization"
    data-parent-view-id="personalization">
  </leo-customization-subpage>

  <model-config-subpage slot="view" id="add-model"
    data-parent-view-id="model-list">
  </model-config-subpage>
</cr-view-manager>
<!--_html_template_end_-->`
}
