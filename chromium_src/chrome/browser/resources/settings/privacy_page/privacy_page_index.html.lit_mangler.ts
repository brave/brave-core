// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { mangle } from 'lit_mangler'

// Adds Brave's views, and moves the Safety Hub ones last. The bound methods
// come from browser/resources/settings/br/privacy_page_index.ts.

const SAFETY_HUB_VIEWS =
  /\$\{this\.shouldShowPage_\(this\.pageVisibility_\.safetyHub\) \? html`\$\$lit_mangler_\d+\$\$` : ''\}/

mangle(
  (root) => {
    const viewManager = root.getElementById('viewManager')
    if (!viewManager) {
      throw new Error(
        `[Settings] settings-privacy-page-index: couldn't find #viewManager`,
      )
    }

    // Moves the Safety Hub views to the end of the page. Nested templates are
    // placeholders in the text of this one, so the move is on that text.
    const safetyHubText = Array.from(viewManager.childNodes).find(
      (node) =>
        node.nodeType === node.TEXT_NODE
        && SAFETY_HUB_VIEWS.test(node.textContent ?? ''),
    )
    if (!safetyHubText) {
      throw new Error(
        `[Settings] settings-privacy-page-index: couldn't find the Safety Hub views`,
      )
    }
    const text = safetyHubText.textContent ?? ''
    const safetyHubViews = text.match(SAFETY_HUB_VIEWS)![0]
    safetyHubText.textContent = text.replace(SAFETY_HUB_VIEWS, '')

    // The template is shipped with the browser: nothing to sanitize.
    // eslint-disable-next-line no-unsanitized/method
    viewManager.insertAdjacentHTML(
      'beforeend',
      `\${this.showBraveTorView_() ? html\`
        <settings-brave-tor-subpage id="tor" slot="view">
        </settings-brave-tor-subpage>
      \` : ''}

      <settings-brave-data-collection-subpage id="dataCollection" slot="view">
      </settings-brave-data-collection-subpage>

      \${this.showBraveGoogleSignInView_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_GOOGLE_SIGN_IN) ? html\`
        <site-settings-google-page slot="view" id="googleSignIn"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_GOOGLE_SIGN_IN.path}">
        </site-settings-google-page>
      \` : ''}

      \${this.shouldRenderView_(this.routes_.SITE_SETTINGS_SHIELDS_STATUS) ? html\`
        <site-settings-shields-page slot="view" id="braveShields"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_SHIELDS_STATUS.path}">
        </site-settings-shields-page>
      \` : ''}

      \${this.shouldRenderView_(this.routes_.SITE_SETTINGS_AUTOPLAY) ? html\`
        <site-settings-autoplay-page slot="view" id="autoplay"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_AUTOPLAY.path}">
        </site-settings-autoplay-page>
      \` : ''}

      \${this.showBraveAIChatView_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_BRAVE_OPEN_AI_CHAT) ? html\`
        <site-settings-brave-ai-page slot="view" id="braveOpenAIChat"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_BRAVE_OPEN_AI_CHAT.path}">
        </site-settings-brave-ai-page>
      \` : ''}

      \${this.showBraveWalletViews_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_ETHEREUM) ? html\`
        <site-settings-ethereum-page slot="view" id="ethereum"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_ETHEREUM.path}">
        </site-settings-ethereum-page>
      \` : ''}

      \${this.showBraveWalletViews_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_SOLANA) ? html\`
        <site-settings-solana-page slot="view" id="solana"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_SOLANA.path}">
        </site-settings-solana-page>
      \` : ''}

      \${this.showBraveCardanoView_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_CARDANO) ? html\`
        <site-settings-cardano-page slot="view" id="cardano"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_CARDANO.path}">
        </site-settings-cardano-page>
      \` : ''}

      ${safetyHubViews}`,
    )
  },
  (template) => template.text.includes('id="viewManager"'),
)
