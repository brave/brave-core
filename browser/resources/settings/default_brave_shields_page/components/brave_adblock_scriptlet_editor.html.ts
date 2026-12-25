// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { AdblockScriptletEditorElement } from './brave_adblock_scriptlet_editor.js'

export function getHtml(this: AdblockScriptletEditorElement) {
  return html`<!--_html_template_start_-->
    <cr-dialog id="dialog" show-close-button show-on-attach>
      <div slot="title">${this.dialogTitle_}</div>
      <div slot="body">
        <div class="flex">
          <div>$i18n{adblockCustomSciptletDialogNameLabel}</div>
          <cr-input
            id="scriptlet-name"
            .value="${this.scriptletName_}"
            ?invalid="${!this.isScriptletValid_}"
            autofocus
            required
            spellcheck="false"
            @input="${this.onNameInput_}"
            error-message="${this.scriptletErrorMessage_}"
          >
            <span slot="inline-prefix" class="input-affix">user-</span>
            <span slot="inline-suffix" class="input-affix">.js</span>
          </cr-input>
        </div>
        <div>
          <div class="flex content">
            $i18n{adblockCustomScriptletDialogContentLabel}
          </div>
          <textarea
            id="scriptlet-content"
            multiline="true"
            .value="${this.scriptlet.content ?? ''}"
            @input="${this.onContentInput_}"
            spellcheck="false"
            placeholder="$i18n{adblockCustomScriptletWarning}"
          >
          </textarea>
        </div>
      </div>
      <div slot="button-container">
        <cr-button
          class="cancel-button"
          id="cancel"
          @click="${this.onCancelClick_}"
          >$i18n{adblockCustomScriptletDialogCancelButton}
        </cr-button>
        <cr-button
          class="action-button"
          id="save"
          @click="${this.onSaveClick_}"
        >
          $i18n{adblockCustomScriptletDialogSaveButton}
        </cr-button>
      </div>
    </cr-dialog>
    <!--_html_template_end_-->`
}
