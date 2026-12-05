// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {SettingsBraveDefaultExtensionsPageElement} from './brave_default_extensions_page.js'

export function getHtml(this: SettingsBraveDefaultExtensionsPageElement) {
  return html`<!--_html_template_start_-->
<settings-section
  id="extensions"
  page-title="$i18n{braveDefaultExtensions}">
  <div>
    <settings-toggle-button id="googleLoginForExtensions" class="cr-row first"
      pref-key="signin.allowed_on_next_startup" learn-more-url="$i18n{googleLoginLearnMoreURL}"
      label="$i18n{googleLoginForExtensionsDesc}">
      ${this.shouldShowRestartForGoogleLogin_(this.googleLoginPref_?.value) ? html`
        <cr-button @click="${this.onRestartBrowserClick_}" slot="more-actions">
          $i18n{restart}
        </cr-button>
      ` : nothing}
    </settings-toggle-button>
    <settings-toggle-button id="mediaRouterEnabled" class="cr-row" pref-key="brave.enable_media_router_on_restart"
      label="Media Router" sub-label="$i18n{mediaRouterEnabledDesc}">
      ${this.shouldShowRestartForMediaRouter_(this.mediaRouterPref_?.value) ? html`
        <cr-button @click="${this.onRestartBrowserClick_}" slot="more-actions">
          $i18n{restart}
        </cr-button>
      ` : nothing}
    </settings-toggle-button>
    <settings-toggle-button id="widevineEnabled" class="cr-row" .checked="${this.widevineEnabled_}" label="Widevine"
      sub-label="$i18n{widevineEnabledDesc}" @settings-boolean-control-change="${this.onWidevineEnabledSettingsBooleanControlChange_}">
    </settings-toggle-button>
    <div class="settings-row" id="manageV2ExtensionsRow" ?hidden="${!this.isExtensionsManifestV2FeatureEnabled_}">
      <cr-link-row icon-class=" icon-external" label="$i18n{manageExtensionsV2Label}"
        sub-label="$i18n{manageExtensionsV2SubLabel}" @click="${this.onOpenManageV2ExtensionPageClick_}"
        id="manageV2Extensions">
      </cr-link-row>
    </div>
    <div class="settings-row" id="manageExtensionsRow">
      <cr-link-row icon-class="icon-external" label="$i18n{manageExtensionsLabel}" @click="${this.onOpenExtensionsPageClick_}">
      </cr-link-row>
    </div>
    <div class="settings-row" id="manageKeyboardShortcutsRow">
      <cr-link-row icon-class="icon-external" label="$i18n{keyboardShortcuts}" @click="${this.onOpenKeyboardShortcutsPageClick_}">
      </cr-link-row>
    </div>
    <div class="settings-row" id="getMoreExtensionsRow">
      <cr-link-row label="$i18n{getMoreExtensionsLabel}" sub-label="$i18n{getMoreExtensionsSubLabel}"
        @click="${this.onOpenWebStoreUrlClick_}" external>
      </cr-link-row>
    </div>
    ${this.showRestartToast_ ? html`
      <div id="needsRestart">
        <div class="flex-container">
          <div class="flex restart-notice" jstcache="0">$i18n{restartNotice}</div>
          <div class="flex">
            <button id="restartButton" class="primary" tabindex="9" @click="${this.onRestartBrowserClick_}">
              $i18n{relaunchButtonLabel}
            </button>
          </div>
        </div>
      </div>
    ` : nothing}
  </div>
</settings-section>
<!--_html_template_end_-->`
}
