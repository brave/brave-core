// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { SettingsBraveAppearanceTabsElement } from './tabs.js'

export function getHtml(this: SettingsBraveAppearanceTabsElement) {
  return html`<!--_html_template_start_-->
    <settings-section
      id="tabs"
      page-title="$i18n{appearanceSettingsTabsSection}"
    >
      <!-- Vertical Tab strip -->
      <settings-toggle-button
        class="cr-row first"
        pref-key="${this.verticalTabsEnabledPrefKey_}"
        label="$i18n{appearanceSettingsTabsUseVerticalTabs}"
        no-set-pref
        @settings-boolean-control-change="${this.onVerticalTabsToggleSettingsBooleanControlChange_}"
      >
      </settings-toggle-button>
      ${this.verticalTabsEnabledPref_?.value
        ? html`
            <div class="cr-row continuation list-frame">
              <settings-checkbox
                class="list-item"
                pref-key="brave.tabs.vertical_tabs_show_title_on_window"
                label="$i18n{appearanceSettingsTabsShowWindowTitle}"
              >
              </settings-checkbox>
              ${this.isHideVerticalTabCompletelyFlagEnabled()
                ? html`
                    <settings-checkbox
                      class="list-item"
                      pref-key="brave.tabs.vertical_tabs_hide_completely_when_collapsed"
                      label="$i18n{SETTINGS_APPEARANCE_SETTINGS_TABS_HIDE_COMPLETELY_WHEN_COLLPASED}"
                    >
                    </settings-checkbox>
                  `
                : nothing}
              ${this.shouldForceFloatOnMouseOver_(
                this.verticalTabsHideCompletelyWhenCollapsedPref_?.value,
                this.verticalTabsShowToggleButtonPref_?.value
              )
                ? html`
                    <!-- Show always checked and disabled checkbox. "Float on mouse over" is
           forced on when vertical_tabs_hide_completely_when_collapsed is true,
           or when the vertical tabs toggle button is hidden (there would be no
           other way to expand collapsed tabs). -->
                    <settings-checkbox
                      class="list-item"
                      disabled
                      checked
                      label="$i18n{appearanceSettingsTabsFloatOnMouseOver}"
                    >
                    </settings-checkbox>
                  `
                : html`
                    <settings-checkbox
                      class="list-item"
                      pref-key="${this.floatingModePrefKey_}"
                      label="$i18n{appearanceSettingsTabsFloatOnMouseOver}"
                    >
                    </settings-checkbox>
                  `}
              ${this.showEverythingMenuToggle_()
                ? html`
                    <settings-checkbox
                      class="list-item"
                      pref-key="everything_menu.pinned_to_tabstrip"
                      label="$i18n{showEverythingMenuButton}"
                    >
                    </settings-checkbox>
                  `
                : nothing}
              <settings-checkbox
                class="list-item"
                pref-key="brave.tabs.vertical_tabs_expanded_state_per_window"
                label="$i18n{appearanceSettingsTabsVerticalTabExpandedStatePerWindow}"
              >
              </settings-checkbox>
              <settings-checkbox
                class="list-item"
                pref-key="brave.tabs.vertical_tabs_show_scrollbar"
                label="$i18n{appearanceSettingsTabsVerticalTabShowScrollbar}"
              >
              </settings-checkbox>
              ${this.isTreeTabsFlagEnabled()
                ? html`
                    <settings-checkbox
                      class="list-item"
                      pref-key="brave.tabs.tree_tabs_enabled"
                      label="$i18n{SETTINGS_APPEARANCE_SETTINGS_TABS_USE_TREE_TABS}"
                    >
                    </settings-checkbox>
                  `
                : nothing}
              <settings-radio-group
                class="list-item"
                pref-key="brave.tabs.vertical_tabs_on_right"
                group-aria-label="$i18n{appearanceSettingsTabsVerticalTabPosition}"
              >
                <controlled-radio-button
                  class="hr list-item"
                  pref-key="brave.tabs.vertical_tabs_on_right"
                  label="$i18n{appearanceSettingsTabsVerticalTabOnLeft}"
                  name="false"
                  no-extension-indicator
                >
                </controlled-radio-button>
                <controlled-radio-button
                  class="list-item"
                  pref-key="brave.tabs.vertical_tabs_on_right"
                  label="$i18n{appearanceSettingsTabsVerticalTabOnRight}"
                  name="true"
                  no-extension-indicator
                >
                </controlled-radio-button>
              </settings-radio-group>
            </div>
          `
        : nothing}
      <!-- vertical_tabs_enabled.value -->

      <!-- Shared Pinned Tabs -->
      ${this.isSharedPinnedTabsEnabled_()
        ? html`
            <settings-toggle-button
              pref-key="brave.tabs.shared_pinned_tab"
              class="cr-row"
              label="$i18n{appearanceSettingsSharedPinnedTab}"
              sub-label="$i18n{appearanceSettingsSharedPinnedTabSubLabel}"
            >
            </settings-toggle-button>
          `
        : nothing}

      <!-- Tab speaker icons function  -->
      <settings-toggle-button
        pref-key="brave.tabs.mute_indicator_not_clickable"
        class="cr-row"
        label="$i18n{braveDisableClickableMuteIndicators}"
      >
      </settings-toggle-button>

      <!-- Tab close button visibility -->
      <settings-toggle-button
        pref-key="brave.tabs.always_hide_tab_close_button"
        class="cr-row"
        label="$i18n{SETTINGS_APPEARANCE_SETTINGS_TABS_ALWAYS_HIDE_TAB_CLOSE_BUTTON}"
      >
      </settings-toggle-button>

      <!-- Middle click close tab -->
      <settings-toggle-button
        pref-key="brave.tabs.middle_click_close_tab_enabled"
        class="cr-row"
        label="$i18n{SETTINGS_APPEARANCE_SETTINGS_TABS_MIDDLE_CLICK_CLOSE_TAB}"
      >
      </settings-toggle-button>

      ${this.isScrollableHorizontalTabStripFlagEnabled()
        ? html`
            <settings-toggle-button
              pref-key="brave.tabs.scrollable_horizontal_tab_strip"
              class="cr-row"
              label="$i18n{appearanceSettingsScrollableHorizontalTabStrip}"
            >
            </settings-toggle-button>
            ${this.scrollableHorizontalTabStripPref_?.value
              ? html`
                  <div class="cr-row settings-box">
                    <div class="flex">
                      <div class="label">
                        $i18n{appearanceSettingsTabMinWidthMode}
                      </div>
                    </div>
                    <settings-dropdown-menu
                      pref-key="brave.tabs.min_width_mode"
                      .menuOptions="${this.tabMinWidthModes_}"
                    >
                    </settings-dropdown-menu>
                  </div>
                  <settings-toggle-button
                    pref-key="brave.tabs.show_horizontal_tab_scroll_buttons"
                    class="cr-row"
                    label="$i18n{appearanceSettingsTabsHorizontalScrollButtons}"
                  >
                  </settings-toggle-button>
                `
              : nothing}
          `
        : nothing}

      <!-- Tab hover mode -->
      <div class="cr-row settings-box">
        <div class="flex">
          <div class="label">$i18n{appearanceSettingsTabHoverMode}</div>
        </div>
        <settings-dropdown-menu
          pref-key="brave.tabs.hover_mode"
          .menuOptions="${this.tabTooltipModes_}"
        >
        </settings-dropdown-menu>
      </div>

      <!-- Tab memory usage -->
      <settings-toggle-button
        id="hoverCardMemoryUsageToggle"
        pref-key="browser.hovercard.memory_usage_enabled"
        class="cr-row"
        label="$i18n{showHoverCardMemoryUsageStandalone}"
      >
      </settings-toggle-button>

      <!-- Inactive tabs appearance  -->
      <settings-toggle-button
        pref-key="performance_tuning.discard_ring_treatment.enabled"
        class="cr-row"
        label="$i18n{discardRingTreatmentEnabledLabel}"
        sub-label-with-link="$i18n{discardRingTreatmentEnabledDescriptionWithLearnLink}"
        @sub-label-link-clicked="${this.onDiscardRingTreatmentLearnMoreSubLabelLinkClicked_}"
      >
      </settings-toggle-button>
    </settings-section>
    <!--_html_template_end_-->`
}
