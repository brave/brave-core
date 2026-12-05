// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {SettingsNormalSearchEngineListDialogElement} from './normal_search_engine_list_dialog.js';

export function getHtml(this: SettingsNormalSearchEngineListDialogElement) {
  return html`<!--_html_template_start_-->
<cr-dialog id="dialog" @cancel="${this.onCancel_}" show-on-attach>
  <div slot="title">
    <div class="title">$i18n{searchPageTitle}</div>
    <div class="subtitle">
      $i18n{searchEnginesSettingsDialogSubtitle}
    </div>
  </div>
  ${this.promotedEngine_ ? html`
    <div slot="header" class="dialog-header">
      <cr-radio-group .selected="${this.selectedEngineId_}"
          @selected-changed="${this.onRadioGroupSelectedChanged_}">
        <cr-radio-button class="label-first" name="${this.promotedEngine_.id}">
          <div class="search-engine">
            <settings-search-engine-icon .engine="${this.promotedEngine_}">
            </settings-search-engine-icon>
            <div id="name-description">
              ${this.promotedEngine_.name}
              <div id="description">
                $i18n{searchEngineListBraveSearchDescription}
              </div>
            </div>
            <leo-label mode="default" color="primary">
              $i18n{searchEngineListBraveSearchRecommended}
            </leo-label>
          </div>
        </cr-radio-button>
      </cr-radio-group>
    </div>` : nothing}
  <div slot="body" class="dialog-body">
    <cr-radio-group .selected="${this.selectedEngineId_}"
        @selected-changed="${this.onRadioGroupSelectedChanged_}">
      ${this.searchEngines.map(item => html`
        <cr-radio-button class="label-first" name="${item.id}"
            ?hidden="${this.isPromotedEngine_(item)}">
          <div class="search-engine">
            <settings-search-engine-icon .engine="${item}">
            </settings-search-engine-icon>
            ${item.name}
          </div>
        </cr-radio-button>
      `)}
    </cr-radio-group>
  </div>
  <div slot="button-container">
    ${this.saveGuestChoice_ !== null ? html`
      <cr-checkbox id="saveGuestChoiceCheckbox"
          ?checked="${this.saveGuestChoice_}"
          @checked-changed="${this.onSaveGuestChoiceCheckedChanged_}">
        $i18n{saveGuestChoiceText}
      </cr-checkbox>
    ` : nothing}
    <cr-button id="cancelButton" @click="${this.onCancelClick_}">
      $i18n{searchEnginesCancelButton}
    </cr-button>
    <cr-button id="setAsDefaultButton" class="action-button"
        @click="${this.onSetAsDefaultClick_}"
        ?disabled="${!this.searchEngines.length}">
      $i18n{searchEnginesSetAsDefaultButton}
    </cr-button>
  </div>
</cr-dialog>
<!--_html_template_end_-->`;
}
