// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {ModelConfigSubpageElement} from './model_config_subpage.js'

export function getHtml(this: ModelConfigSubpageElement) {
  return html`<!--_html_template_start_-->
<settings-subpage page-title="${this.pageTitle_}" class="multi-card">
  <settings-section>
    ${this.showForm_ ? html`
      <model-config-ui
        id="model-config-ui"
        .modelItem="${this.editingModel_}"
        @save="${this.onModelConfigSave_}"
        @close="${this.onModelConfigClose_}">
      </model-config-ui>
    ` : nothing}
  </settings-section>
</settings-subpage>
<!--_html_template_end_-->`
}
