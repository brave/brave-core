// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { AdblockEditorElement } from './brave_adblock_editor.js'

export function getHtml(this: AdblockEditorElement) {
  return html`<!--_html_template_start_-->
    <div>
      <div class="editor-box">
        <textarea
          ?disabled="${!this.developerModePref_?.value}"
          type="text"
          spellcheck="false"
          class="textbox"
          @input="${this.onInput_}"
          .value="${this.value}"
        ></textarea>
      </div>
      <cr-button
        @click="${this.onSaveClick_}"
        ?disabled="${!this.developerModePref_?.value}"
      >
        $i18n{adblockSaveChangesButtonLabel}
      </cr-button>
    </div>
    <!--_html_template_end_-->`
}
