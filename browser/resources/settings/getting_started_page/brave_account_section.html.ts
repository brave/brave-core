// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js'
import {loadTimeData} from '//resources/js/load_time_data.js'

import '../brave_account_logged_out_row.js'
import '../settings_page/settings_section.js'
import {BraveAccountSettingsStrings} from '../brave_components_webui_strings.js'
import {isLoggedOutWithoutVerification} from '../brave_account_compact_row.js'
import {SettingsBraveAccountSectionElement} from './brave_account_section.js'

export function getHtml(this: SettingsBraveAccountSectionElement) {
  return html`${this.accountState_
    ? html`<settings-section
        page-title=${loadTimeData.getString(
          BraveAccountSettingsStrings
            .SETTINGS_BRAVE_ACCOUNT_GET_STARTED_SECTION_TITLE,
        )}
      >
        ${isLoggedOutWithoutVerification(this.accountState_)
          ? html`<brave-account-logged-out-row
              .browserProxy=${this.accountBrowserProxy_}
              .state=${this.accountState_.loggedOut}
            >
            </brave-account-logged-out-row>`
          : html`<brave-account-compact-row></brave-account-compact-row>`}
      </settings-section>`
    : nothing}`
}
