// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { mangle } from 'lit_mangler'

// Adds the Shields section after the all sites link. The bound method comes
// from browser/resources/settings/br/site_settings_page.ts.
mangle(
  (root) => {
    const allSites = root.querySelector('#allSites')
    if (!allSites) {
      throw new Error(
        `[Settings] settings-site-settings-page: couldn't find #allSites`,
      )
    }
    // The template is shipped with the browser: nothing to sanitize.
    // eslint-disable-next-line no-unsanitized/method
    allSites.insertAdjacentHTML(
      'afterend',
      `<div class="cr-row first line-only">
        <h2 id="braveShields">$i18n{siteSettingsShields}</h2>
      </div>
      <settings-site-settings-list id="basicShieldsList"
          .categoryList="\${this.getBraveShieldsList_()}">
      </settings-site-settings-list>`,
    )
  },
  (template) => template.text.includes('id="allSites"'),
)
