// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {SettingsGettingStartedPageIndexElement} from './getting_started_page_index.js';

export function getHtml(this: SettingsGettingStartedPageIndexElement) {
  return html`<!--_html_template_start_-->
<cr-view-manager id="viewManager" class="cr-centered-card-container"
    ?show-all="${this.shouldShowAll}">
  ${this.isBraveAccountEnabled_ ? html`
    <settings-brave-account-section slot="view" id="braveAccountSection">
    </settings-brave-account-section>
  ` : nothing}

  <brave-settings-getting-started slot="view" id="parent">
  </brave-settings-getting-started>

  <settings-brave-new-tab-page slot="view" id="newTab">
  </settings-brave-new-tab-page>

  <settings-manage-profile slot="view" id="manageProfile"
      data-parent-view-id="parent">
  </settings-manage-profile>

  ${this.isBraveAccountEnabled_ ? html`
    <settings-brave-account-page slot="view" id="braveAccount"
        data-parent-view-id="braveAccountSection">
    </settings-brave-account-page>
  ` : nothing}
</cr-view-manager>
<!--_html_template_end_-->`;
}
