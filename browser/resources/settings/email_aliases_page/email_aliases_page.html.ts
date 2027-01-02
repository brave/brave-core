// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {SettingsEmailAliasesPageElement} from './email_aliases_page.js';

export function getHtml(this: SettingsEmailAliasesPageElement) {
  return html`<!--_html_template_start_-->
<settings-subpage page-title="${this.pageTitle_}" class="multi-card">
  <settings-section id="signInSection">
    <div id="signInRoot"></div>
    <settings-toggle-button
        class="cr-row"
        icon="email-shield"
        ?hidden="${!this.showEmailAliasesSettings_}"
        pref-key="brave.email_aliases.new_alias_autofill_suggestion_enabled"
        label="${this.autofillSuggestionToggleLabel_}">
    </settings-toggle-button>
  </settings-section>
  <settings-section id="manageSection">
  </settings-section>
</settings-subpage>
<!--_html_template_end_-->`;
}
