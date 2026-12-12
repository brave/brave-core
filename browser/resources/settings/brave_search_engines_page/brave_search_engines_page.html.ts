// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {SettingsBraveSearchEnginesPageElement} from './brave_search_engines_page.js';

export function getHtml(this: SettingsBraveSearchEnginesPageElement) {
  return html`<!--_html_template_start_-->
${this.defaultSearchProviderPref_ &&
  this.shouldShowPrivateSearchProvider_(this.defaultSearchProviderPref_) ? html`
  <div class="settings-box">
    <div class="default-search-engine flex">
      $i18n{privateSearchEnginesSiteSearchEngineHeading}
      <div class="secondary">
        $i18n{privateSearchEngineSearchExplanation}
        <a href="$i18n{searchExplanationLearnMoreURL}"
           aria-label="$i18n{searchExplanationLearnMoreA11yLabel}"
           rel="noopener"
           target="_blank">
          $i18n{learnMore}
        </a>
      </div>
      <div class="cr-row first">
        <settings-search-engine-icon
            .engine="${this.defaultPrivateSearchEngine_ ?? null}">
        </settings-search-engine-icon>
        <div class="search-engine-name">
          ${this.defaultPrivateSearchEngine_?.name}
        </div>
        <cr-button
          id="openPrivateDialogButton"
          @click="${this.onOpenPrivateDialogButtonClick_}">
          $i18n{searchEnginesChange}
        </cr-button>
      </div>
    </div>
    ${this.showPrivateSearchEngineListDialog_ ? html`
      <settings-private-search-engine-list-dialog
        .searchEngines="${this.privateSearchEngines_}"
        @close="${this.onPrivateSearchEngineListDialogClose_}"
        @private-search-engine-changed="${
            this.onPrivateSearchEngineChanged_}">
      </settings-private-search-engine-list-dialog>
    ` : nothing}
    <cr-toast id="confirmationToast" duration="10000">
      <div>${this.confirmationToastLabel_}</div>
    </cr-toast>
  </div>
` : nothing}
${this.shouldShowSearchSuggestToggle_() ? html`
  <settings-toggle-button id="searchSuggestToggle"
      class="hr"
      pref-key="search.suggest_enabled"
      label="$i18n{searchSuggestLabel}"
      sub-label="$i18n{searchSuggestDesc}">
  </settings-toggle-button>
` : nothing}
<if expr="enable_web_discovery">
  ${this.webDiscoveryEnabledPref_ &&
    !this.isPrefManaged_(this.webDiscoveryEnabledPref_) ? html`
    <settings-toggle-button id="webDiscoveryEnabledExtension"
        class="cr-row"
        pref-key="brave.web_discovery_enabled"
        label="$i18n{braveWebDiscoveryLabel}"
        sub-label="$i18n{braveWebDiscoverySubLabel}"
        learn-more-url="$i18n{webDiscoveryLearnMoreURL}">
    </settings-toggle-button>
  ` : nothing}
</if>
<!--_html_template_end_-->`;
}
