// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { mangle, takeTemplateBlock } from 'lit_mangler'

// Adds Brave's views, and moves the Safety Hub ones last. The bound methods
// come from browser/resources/settings/br/privacy_page_index.ts.

mangle(
  (root) => {
    const viewManager = root.getElementById('viewManager')
    if (!viewManager) {
      throw new Error(
        `[Settings] settings-privacy-page-index: couldn't find #viewManager`,
      )
    }

    // Takes the Safety Hub views, to move them to the end of the page.
    const safetyHubViews = takeTemplateBlock(root, (template) =>
      template.children.some((child) =>
        child.text.includes('<settings-safety-hub-entry-point'),
      ),
    )

    // The template is shipped with the browser: nothing to sanitize.
    // eslint-disable-next-line no-unsanitized/method
    viewManager.insertAdjacentHTML(
      'beforeend',
      `\${this.showBraveTorView_() ? html\`
        <settings-brave-tor-subpage id="tor" slot="view">
        </settings-brave-tor-subpage>
      \` : ''}

      <settings-brave-data-collection-page id="dataCollection" slot="view">
      </settings-brave-data-collection-page>

      \${this.showBraveGoogleSignInView_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_GOOGLE_SIGN_IN) ? html\`
        <site-settings-google slot="view" id="googleSignIn"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_GOOGLE_SIGN_IN.path}">
        </site-settings-google>
      \` : ''}

      \${this.shouldRenderView_(this.routes_.SITE_SETTINGS_SHIELDS_STATUS) ? html\`
        <site-settings-shields slot="view" id="braveShields"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_SHIELDS_STATUS.path}">
        </site-settings-shields>
      \` : ''}

      \${this.shouldRenderView_(this.routes_.SITE_SETTINGS_AUTOPLAY) ? html\`
        <site-settings-autoplay slot="view" id="autoplay"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_AUTOPLAY.path}">
        </site-settings-autoplay>
      \` : ''}

      \${this.showBraveAIChatView_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_BRAVE_OPEN_AI_CHAT) ? html\`
        <site-settings-brave-ai slot="view" id="braveOpenAIChat"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_BRAVE_OPEN_AI_CHAT.path}">
        </site-settings-brave-ai>
      \` : ''}

      \${this.showBraveWalletViews_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_ETHEREUM) ? html\`
        <site-settings-ethereum slot="view" id="ethereum"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_ETHEREUM.path}">
        </site-settings-ethereum>
      \` : ''}

      \${this.showBraveWalletViews_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_SOLANA) ? html\`
        <site-settings-solana slot="view" id="solana"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_SOLANA.path}">
        </site-settings-solana>
      \` : ''}

      \${this.showBraveCardanoView_() &&
          this.shouldRenderView_(this.routes_.SITE_SETTINGS_CARDANO) ? html\`
        <site-settings-cardano slot="view" id="cardano"
            data-parent-view-id="privacy"
            route-path="\${this.routes_.SITE_SETTINGS_CARDANO.path}">
        </site-settings-cardano>
      \` : ''}

      `,
    )
    viewManager.append(safetyHubViews)
  },
  (template) => template.text.includes('id="viewManager"'),
)
