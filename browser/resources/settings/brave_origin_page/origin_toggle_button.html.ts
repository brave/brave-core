// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {OriginToggleButtonElement} from './origin_toggle_button.js';

export function getHtml(this: OriginToggleButtonElement) {
  return html`<!--_html_template_start_-->
<div id="outerRow" ?noSubLabel="${!this.subLabel}" @click="${this.onRowClick_}">
  ${this.icon ? html`
    <span id="icon" aria-hidden="true">
      <cr-icon icon="${this.icon}"></cr-icon>
    </span>` : nothing}
  <div id="labelWrapper">
    <div class="label">${this.label}</div>
    <div class="cr-secondary-text label" ?hidden="${!this.subLabel}">
      ${this.subLabel}
    </div>
  </div>
  <cr-toggle .checked="${this.checked_}" @change="${this.onToggleChange_}">
  </cr-toggle>
</div>
<!--_html_template_end_-->`;
}
