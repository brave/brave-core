// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { mangle } from 'lit_mangler'

// Finds a permission row by its `.category` binding. Its name and value are
// both kept as written in the template.
const getPermission = (root: ParentNode, category: string) => {
  const permission = Array.from(
    root.querySelectorAll('site-details-permission'),
  ).find(
    (item) =>
      item.getAttribute('.category') === `\${ContentSettingsTypes.${category}}`,
  )
  if (!permission) {
    throw new Error(`[Settings] site-details: couldn't find ${category}`)
  }
  return permission
}

mangle(
  (root) => {
    // Brave has no Ads content setting.
    getPermission(root, 'ADS').setAttribute('hidden', '')

    // '?' isn't valid in an attribute name for setAttribute(), so the Lit
    // binding is added by re-parsing the element through outerHTML.
    const idleDetection = getPermission(root, 'IDLE_DETECTION')
    const tagNameEnd = idleDetection.tagName.length + 1
    const outerHtml = idleDetection.outerHTML
    // Mangling happens at build time, over the template shipped with the
    // browser, so there is no untrusted input to sanitize here.
    // eslint-disable-next-line no-unsanitized/property
    idleDetection.outerHTML = outerHtml.slice(0, tagNameEnd)
      + ` ?hidden="\${!this.getBraveSiteSettings_().idleDetection}"`
      + outerHtml.slice(tagNameEnd)

    // Brave's categories go first. The bound method comes from
    // browser/resources/settings/br/site_details.ts, and gates them at runtime
    // since "if expr" preprocessing has already happened.
    getPermission(root, 'GEOLOCATION').insertAdjacentHTML(
      'beforebegin',
      `<site-details-permission .category="\${ContentSettingsTypes.AUTOPLAY}"
          icon="autoplay-on" label="$i18n{siteSettingsAutoplay}">
      </site-details-permission>
      \${this.getBraveSiteSettings_().googleSignIn ? html\`
        <site-details-permission
            .category="\${ContentSettingsTypes.GOOGLE_SIGN_IN}"
            icon="user" label="$i18n{siteSettingsGoogleSignIn}">
        </site-details-permission>
      \` : ''}
      \${this.getBraveSiteSettings_().aiChat ? html\`
        <site-details-permission
            .category="\${ContentSettingsTypes.BRAVE_OPEN_AI_CHAT}"
            icon="user" label="$i18n{siteSettingsBraveOpenAIChat}">
        </site-details-permission>
      \` : ''}
      \${this.getBraveSiteSettings_().wallet ? html\`
        <site-details-permission .category="\${ContentSettingsTypes.ETHEREUM}"
            icon="ethereum-on" label="$i18n{siteSettingsEthereum}">
        </site-details-permission>
        <site-details-permission .category="\${ContentSettingsTypes.SOLANA}"
            icon="solana-on" label="$i18n{siteSettingsSolana}">
        </site-details-permission>
      \` : ''}
      \${this.getBraveSiteSettings_().cardano ? html\`
        <site-details-permission .category="\${ContentSettingsTypes.CARDANO}"
            icon="cardano-on" label="$i18n{siteSettingsCardano}">
        </site-details-permission>
      \` : ''}`,
    )

    // AR and VR share an icon upstream, but we want separate ones.
    getPermission(root, 'AR').setAttribute('icon', 'smartphone-hand')

    // Brave doesn't personalize ads.
    const adPersonalization = root.querySelector('#adPersonalization')
    if (!adPersonalization) {
      throw new Error(`[Settings] site-details: couldn't find #adPersonalization`)
    }
    adPersonalization.remove()
  },
  (template) => template.text.includes('id="adPersonalization"'),
)
