// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsBraveAppearanceToolbarElement } from './toolbar.js'

export function getHtml(this: SettingsBraveAppearanceToolbarElement) {
  return html`<!--_html_template_start_-->
    <settings-toggle-button
      elide-label
      class="cr-row"
      ?hidden="${!this.pageVisibility?.homeButton}"
      pref-key="browser.show_home_button"
      label="$i18n{showHomeButton}"
      sub-label="${this.getShowHomeSubLabel_(
        this.showHomeButtonPref_?.value,
        this.homepageIsNewTabPagePref_?.value,
        this.homepagePref_?.value
      )}"
    >
    </settings-toggle-button>
    ${this.showHomeButtonPref_?.value
      ? html`
          <div
            id="home-button-options"
            class="list-frame"
            ?hidden="${!this.pageVisibility?.homeButton}"
          >
            <settings-radio-group pref-key="homepage_is_newtabpage">
              <controlled-radio-button
                class="list-item"
                name="true"
                pref-key="homepage_is_newtabpage"
                label="$i18n{homePageNtp}"
                no-extension-indicator
              >
              </controlled-radio-button>
              <controlled-radio-button
                id="custom-input"
                class="list-item"
                name="false"
                pref-key="homepage_is_newtabpage"
                no-extension-indicator
              >
                <home-url-input
                  id="customHomePage"
                  .canTab="${!this.homepageIsNewTabPagePref_?.value}"
                >
                </home-url-input>
              </controlled-radio-button>
              ${this.homepagePref_?.extensionId
                ? html`
                    <extension-controlled-indicator
                      extension-id="${this.homepagePref_.extensionId}"
                      ?extension-can-be-disabled="${!!this.homepagePref_
                        .extensionCanBeDisabled}"
                      extension-name="${this.homepagePref_.controlledByName}"
                    >
                    </extension-controlled-indicator>
                  `
                : nothing}
            </settings-radio-group>
          </div>
        `
      : nothing}
    <settings-toggle-button
      class="hr"
      ?hidden="${!this.isShowBraveShieldsInPageInfoEnabled_}"
      pref-key="brave.subtle_app_menu_logo"
      label="$i18n{appearanceSettingsSubtleAppMenuLogo}"
    >
    </settings-toggle-button>
    <settings-toggle-button
      class="hr"
      id="showSavedTabGroups"
      pref-key="bookmark_bar.show_tab_groups"
      label="$i18n{showTabGroupsInBookmarksBar}"
    >
    </settings-toggle-button>
    <settings-toggle-button
      class="hr"
      id="autoPinNewTabGroups"
      pref-key="auto_pin_new_tab_groups"
      label="$i18n{autoPinNewTabGroups}"
    >
    </settings-toggle-button>
    <settings-toggle-button
      id="autocomplete-suggestion-sources"
      class="cr-row"
      pref-key="brave.autocomplete_enabled"
      label="$i18n{appearanceSettingsShowAutocompleteInAddressBar}"
    >
    </settings-toggle-button>
    ${this.autocompleteEnabledPref_?.value
      ? html`
          <div class="list-frame vertical-list">
            <settings-checkbox
              class="cr-row list-item"
              pref-key="brave.top_site_suggestions_enabled"
              label="$i18n{appearanceSettingsUseOnDeviceSuggestions}"
            >
            </settings-checkbox>
            <settings-checkbox
              class="cr-row list-item"
              pref-key="brave.omnibox.history_suggestions_enabled"
              label="$i18n{appearanceSettingsUseHistorySuggestions}"
            >
            </settings-checkbox>
            <settings-checkbox
              class="cr-row list-item"
              pref-key="brave.omnibox.bookmark_suggestions_enabled"
              label="$i18n{appearanceSettingsUseBookmarkSuggestions}"
            >
            </settings-checkbox>
            ${this.showCommandsInOmnibox_()
              ? html`
                  <settings-checkbox
                    class="cr-row list-item"
                    pref-key="brave.omnibox.commander_suggestions_enabled"
                    label="$i18n{appearanceSettingsUseCommanderSuggestions}"
                  >
                  </settings-checkbox>
                `
              : nothing}
            <if expr="enable_ai_chat">
              ${this.showLeoAssistant_()
                ? html`
                    <settings-checkbox
                      class="cr-row list-item"
                      pref-key="brave.ai_chat.autocomplete_provider_enabled"
                      label="$i18n{appearanceSettingsUseLeoSuggestions}"
                    >
                    </settings-checkbox>
                  `
                : nothing}
            </if>
          </div>
        `
      : nothing}
    <settings-toggle-button
      class="cr-row"
      pref-key="brave.location_bar_is_wide"
      label="$i18n{appearanceSettingsLocationBarIsWide}"
    >
    </settings-toggle-button>
    <settings-toggle-button
      pref-key="omnibox.prevent_url_elisions"
      class="cr-row"
      label="$i18n{showFullUrls}"
    >
    </settings-toggle-button>

    <if expr="is_macosx">
      <settings-toggle-button
        pref-key="browser.show_fullscreen_toolbar"
        class="cr-row"
        label="$i18n{showToolbarInFullScreen}"
      >
      </settings-toggle-button>
    </if>

    <settings-toggle-button
      id="compactModeToggle"
      class="cr-row"
      pref-key="brave.tabs.compact_horizontal_tabs"
      label="$i18n{SETTINGS_APPEARANCE_SETTINGS_TABS_USE_COMPACT_HORIZONTAL_TABS}"
      ?disabled="${!this.compactModeToggleEnabled_}"
    >
    </settings-toggle-button>

    <settings-toggle-button
      class="cr-row"
      pref-key="brave.web_view_rounded_corners"
      label="$i18n{appearanceSettingsWebViewRoundedCorners}"
    >
    </settings-toggle-button>
    <!--_html_template_end_-->`
}
