// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { TorSnowflakeInstallFailedDialogElement } from './brave_tor_snowflake_install_failed_dialog.js'

export function getHtml(this: TorSnowflakeInstallFailedDialogElement) {
  return html`<!--_html_template_start_-->
    <cr-dialog id="dialog" show-close-button show-on-attach>
      <div slot="title"></div>
      <div slot="body">
        <div>$i18n{torSnowflakeInstallFailed}</div>
      </div>
      <div slot="button-container">
        <cr-button
          class="cancel-button"
          id="cancel"
          @click="${this.onCancelClick_}"
        >
          OK
        </cr-button>
      </div>
    </cr-dialog>
    <!--_html_template_end_-->`
}
