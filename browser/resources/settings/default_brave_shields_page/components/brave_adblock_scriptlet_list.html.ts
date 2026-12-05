// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { AdblockScriptletListElement } from './brave_adblock_scriptlet_list.js'

export function getHtml(this: AdblockScriptletListElement) {
  return html`<!--_html_template_start_-->
    <div>
      <div class="list">
        ${this.customScriptletsList_.map(
          (item, index) => html`
            <div class="scriptlet" id="${item.name}">
              <div>
                <div class="label">${item.name}</div>
              </div>
              <div>
                <cr-icon-button
                  id="edit"
                  @click="${this.onEditClick_}"
                  data-index="${index}"
                  class="size-20"
                  iron-icon="edit-pencil"
                  ?disabled="${!this.developerModePref_?.value}"
                >
                </cr-icon-button>
                <cr-icon-button
                  id="delete"
                  @click="${this.onDeleteClick_}"
                  data-index="${index}"
                  class="size-20"
                  iron-icon="trash"
                  ?disabled="${!this.developerModePref_?.value}"
                >
                </cr-icon-button>
              </div>
            </div>
          `,
        )}
      </div>

      <cr-button
        id="add-custom-scriptlet"
        @click="${this.onAddClick_}"
        ?disabled="${!this.developerModePref_?.value}"
      >
        $i18n{adblockAddCustomScriptletButton}
      </cr-button>
    </div>

    ${this.editingScriptlet_
      ? html`
          <adblock-scriptlet-editor
            id="adblockScriptletEditor"
            @close="${this.onScriptletEditorClose_}"
            .scriptlet="${this.editingScriptlet_}"
          >
          </adblock-scriptlet-editor>
        `
      : nothing}
    <!--_html_template_end_-->`
}
