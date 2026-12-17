// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveNightModeExclusionsPageElement} from './night_mode_exclusions_page.js'

export function getHtml(this: SettingsBraveNightModeExclusionsPageElement) {
  return html`<!--_html_template_start_-->
<settings-subpage page-title="$i18n{SETTINGS_BRAVE_NIGHT_MODE_EXCLUSIONS_PAGE_TITLE}"
    route-path="${this.routePath}">
  <div id="header" class="cr-row first">
    <div class="cr-padded-text flex secondary">
      $i18n{SETTINGS_BRAVE_NIGHT_MODE_EXCLUSIONS_DESCRIPTION}
    </div>
    <cr-button id="addButton" @click="${this.onAddClick_}"
        aria-label="$i18n{SETTINGS_BRAVE_NIGHT_MODE_EXCLUSIONS_ADD_ARIA_LABEL}">
      $i18n{add}
    </cr-button>
  </div>
  ${this.sites_.length ? html`
    <div id="sites" class="list" role="list">
      ${this.sites_.map(item => html`
        <div class="list-item site" role="listitem">
          <site-favicon .url="${item}"></site-favicon>
          <div class="site-host text-elide">${item}</div>
          <cr-icon-button class="remove-button" iron-icon="trash"
              data-site="${item}" @click="${this.onRemoveClick_}"
              title="${this.getRemoveLabel_(item)}"
              aria-label="${this.getRemoveLabel_(item)}">
          </cr-icon-button>
        </div>
      `)}
    </div>
  ` : html`
    <div id="noSitesAdded" class="list">
      <div class="list-item secondary">$i18n{noSitesAdded}</div>
    </div>
  `}
</settings-subpage>
${this.showAddDialog_ ? html`
  <cr-dialog id="addDialog" show-on-attach close-text="$i18n{close}"
      @close="${this.onAddDialogClose_}">
    <div slot="title">$i18n{addSiteTitle}</div>
    <div slot="body">
      <cr-input id="input" label="$i18n{addSite}" placeholder="example.com"
          .value="${this.input_}" @value-changed="${this.onInputValueChanged_}"
          ?invalid="${this.inputInvalid_}"
          error-message="$i18n{SETTINGS_BRAVE_NIGHT_MODE_EXCLUSIONS_DIALOG_INVALID}"
          spellcheck="false" autofocus>
      </cr-input>
      ${this.inputHost_ ? html`
        <div id="preview" class="secondary">${this.getInputPreview_()}</div>
      ` : nothing}
    </div>
    <div slot="button-container">
      <cr-button class="cancel-button" @click="${this.onAddDialogCancelClick_}">
        $i18n{cancel}
      </cr-button>
      <cr-button id="submitButton" class="action-button"
          ?disabled="${!this.inputHost_}"
          @click="${this.onAddDialogSubmitClick_}">
        $i18n{add}
      </cr-button>
    </div>
  </cr-dialog>
` : nothing}
<!--_html_template_end_-->`
}
