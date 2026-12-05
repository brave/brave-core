// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { BraveTorBridgesDialogElement } from './brave_tor_bridges_dialog.js'

export function getHtml(this: BraveTorBridgesDialogElement) {
  return html`<!--_html_template_start_-->
    <cr-dialog id="dialog" show-close-button show-on-attach>
      <div slot="title">$i18n{torRequestBridgeDialogTitle}</div>
      <div slot="body">
        <div id="status">${this.status_}</div>
        <div id="captcha">
          <img id="captchaImage" alt="" src="${this.captcha_}" />
        </div>
        <div id="captchaInputBox">
          <cr-input
            id="captchaResolve"
            .value="${this.captchaResolve_}"
            @value-changed="${this.onCaptchaResolveValueChanged_}"
            autofocus
          ></cr-input>
          <cr-icon-button
            id="renew"
            @click="${this.onRenewClick_}"
            ?disabled="${this.renewDisabled_}"
          ></cr-icon-button>
        </div>
      </div>
      <div slot="button-container">
        <cr-button
          class="cancel-button"
          id="cancel"
          @click="${this.onCancelClick_}"
        >
          $i18n{torCancelDialogButton}
        </cr-button>
        <cr-button
          class="action-button"
          id="submit"
          @click="${this.onSubmitClick_}"
          ?disabled="${this.submitDisabled_()}"
        >
          $i18n{torSubmitDialogButton}
        </cr-button>
      </div>
    </cr-dialog>
    <!--_html_template_end_-->`
}
