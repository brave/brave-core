// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { AdblockSubscribeDropdownElement } from './brave_adblock_subscribe_dropdown.js'

export function getHtml(this: AdblockSubscribeDropdownElement) {
  return html`<!--_html_template_start_-->
    <div class="box">
      <cr-icon-button
        class="icon-more-vert"
        @click="${this.onDropdownClick_}"
        focus-type="menu"
      >
      </cr-icon-button>
      <cr-action-menu id="menu" role-description="simple">
        <button class="dropdown-item" @click="${this.onUpdateSubscriptionClick_}">
          <leo-icon name="refresh"></leo-icon>
          <span>$i18n{adblockUpdateNowButtonLabel}</span>
        </button>
        <button class="dropdown-item" @click="${this.onViewSubscriptionClick_}">
          <leo-icon name="code"></leo-icon>
          <span>$i18n{adblockViewSourceButtonLabel}</span>
        </button>
        <button class="dropdown-item" @click="${this.onDeleteSubscriptionClick_}">
          <leo-icon name="trash"></leo-icon>
          <span>$i18n{adblockUnsubscribeButtonLabel}</span>
        </button>
      </cr-action-menu>
    </div>
    <!--_html_template_end_-->`
}
