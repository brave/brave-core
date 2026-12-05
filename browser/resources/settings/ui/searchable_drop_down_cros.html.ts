// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SearchableDropDownCrosElement} from './searchable_drop_down_cros.js';

export function getHtml(this: SearchableDropDownCrosElement) {
  // |value| is one-way binding on purpose so that it doesn't change
  // immediately as the user types unless the update-value-on-input flag is
  // explicitly used.
  return html`<!--_html_template_start_-->
<cr-input part="input" id="search" .label="${this.label}"
    @focus="${this.onFocus_}" @keydown="${this.onKeydown_}"
    .value="${this.value}" @input="${this.onInput_}"
    ?autofocus="${this.autofocus}" .placeholder="${this.placeholder}"
    ?readonly="${this.readonly}"
    .errorMessage="${this.getErrorMessage_()}"
    ?invalid="${this.shouldShowErrorMessage_()}"
    @blur="${this.onBlur_}">
  <div id="input-overlay" slot="suffix">
    <div id="input-box">
      <iron-icon id="dropdown-icon" icon="cr:arrow-drop-down"></iron-icon>
    </div>
    <div id="dropdown-box">
      <iron-dropdown id="dropdown" horizontal-align="left"
          vertical-align="top" vertical-offset="0"
          no-cancel-on-outside-click no-cancel-on-esc-key>
        <div slot="dropdown-content">
          <div id="loading-box" ?hidden="${!this.showLoading}">
            <paper-spinner-lite active></paper-spinner-lite>
            <div class="cr-secondary-text">${this.loadingMessage}</div>
          </div>
          ${this.getFilteredItems_().map((item, index) => html`
            <button class="list-item" data-index="${index}"
                @click="${this.onClick_}" tabindex="-1">
              ${item}
            </button>
          `)}
        </div>
      </iron-dropdown>
    </div>
  </div>
</cr-input>
<!--_html_template_end_-->`;
}
