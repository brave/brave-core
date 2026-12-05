// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {BraveSettingsGettingStartedElement} from './getting_started.js'

export function getHtml(this: BraveSettingsGettingStartedElement) {
  return html`<!--_html_template_start_-->
${this.accountState_ ? html`
  <settings-section page-title="${this.getBraveAccountSectionTitle_()}">
    ${this.isLoggedOutWithoutVerification_() ? html`
      <brave-account-logged-out-row
          .browserProxy="${this.accountBrowserProxy_!}"
          .state="${this.accountState_.loggedOut!}">
      </brave-account-logged-out-row>
    ` : html`
      <brave-account-compact-row></brave-account-compact-row>
    `}
  </settings-section>
` : nothing}

<settings-section
  id="getStarted"
  page-title="$i18n{braveCustomizeBraveTitle}">
  <settings-people-page></settings-people-page>
  <div route-path="default">
    <settings-default-browser-page></settings-default-browser-page>
    <if expr="enable_pin_shortcut">
      <settings-pin-shortcut-page></settings-pin-shortcut-page>
    </if>
    <div class="settings-box">$i18n{onStartup}</div>
    <div class="settings-box continuation">
      <settings-on-startup-page class="flex no-min-width">
      </settings-on-startup-page>
    </div>
  </div>
</settings-section>
<!--_html_template_end_-->`
}
