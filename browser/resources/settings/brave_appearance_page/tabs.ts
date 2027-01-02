// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {OpenWindowProxyImpl} from 'chrome://resources/js/open_window_proxy.js';
import {sendWithPromise} from 'chrome://resources/js/cr.js'
import {assert} from 'chrome://resources/js/assert.js'

import {SettingsToggleButtonElement} from '../controls/settings_toggle_button.js'
import {loadTimeData} from '../i18n_setup.js'

import {getCss} from './tabs.css.js'
import {getHtml} from './tabs.html.js'

const SettingsBraveAppearanceTabsElementBase =
    WebUiListenerMixinLit(PrefServiceObserverMixinLit(I18nMixinLit(CrLitElement)))

type PrefObject<T> = chrome.settingsPrivate.PrefObject<T>

export class SettingsBraveAppearanceTabsElement extends SettingsBraveAppearanceTabsElementBase {
  static get is() {
    return 'settings-brave-appearance-tabs'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      verticalTabsToggleEnabled_: {type: Boolean},

      // Mirrored from the global PrefService, purely to evaluate conditions
      // and computed bindings in this element's own template. The controls
      // themselves read/write via `pref-key` directly.
      verticalTabsEnabledPref_: {type: Object},
      verticalTabsHideCompletelyWhenCollapsedPref_: {type: Object},
      verticalTabsShowToggleButtonPref_: {type: Object},
      scrollableHorizontalTabStripPref_: {type: Object},
    }
  }

  protected readonly tabMinWidthModes_: Array<{
    value: number,
    name: string,
    hidden?: boolean,
  }> = [
    {
      value: 0,
      name: '',
      hidden: true,
    },
    {
      value: 1,
      name: loadTimeData.getString('appearanceSettingsTabMinWidthMinimum'),
    },
    {
      value: 2,
      name: loadTimeData.getString('appearanceSettingsTabMinWidthMedium'),
    },
    {
      value: 3,
      name: loadTimeData.getString('appearanceSettingsTabMinWidthLarge'),
    },
    {
      value: 4,
      name: loadTimeData.getString('appearanceSettingsTabMinWidthFull'),
    },
  ]
  protected readonly tabTooltipModes_: Array<{value: number, name: string}> = [
    {
      value: 1,
      name: loadTimeData.getString('appearanceSettingsTabHoverModeCard')
    },
    {
      value: 2,
      name: loadTimeData.getString(
        'appearanceSettingsTabHoverModeCardWithPreview')
    },
    {
      value: 0,
      name: loadTimeData.getString('appearanceSettingsTabHoverModeTooltip')
    }
  ]
  private accessor verticalTabsToggleEnabled_: boolean = true
  protected accessor verticalTabsEnabledPref_: PrefObject<boolean>|undefined
  protected accessor verticalTabsHideCompletelyWhenCollapsedPref_:
      PrefObject<boolean>|undefined
  protected accessor verticalTabsShowToggleButtonPref_:
      PrefObject<boolean>|undefined
  protected accessor scrollableHorizontalTabStripPref_:
      PrefObject<boolean>|undefined

  // Resolved once at page load: which pref backs the "float on mouse
  // over" control depends on whether upstream's vertical tabs feature
  // (rather than Brave's own implementation) is the one actually live.
  // See VerticalTabController::SupportsBraveVerticalTabs().
  protected readonly floatingModePrefKey_: string =
      loadTimeData.getBoolean('isUpstreamVerticalTabsFeatureEnabled')
          ? 'vertical_tabs.expand_on_hover'
          : 'brave.tabs.vertical_tabs_floating_enabled'

  // Resolved once at page load: which pref backs the "Use vertical tabs"
  // toggle depends on whether upstream's vertical tabs feature (rather than
  // Brave's own implementation) is the one actually live.
  protected readonly verticalTabsEnabledPrefKey_: string =
      loadTimeData.getBoolean('isUpstreamVerticalTabsFeatureEnabled')
          ? 'vertical_tabs.enabled'
          : 'brave.tabs.vertical_tabs_enabled'

  override connectedCallback() {
    super.connectedCallback()
    sendWithPromise<boolean>('getIsVerticalTabsToggleEnabled').then(
        (enabled: boolean) => { this.verticalTabsToggleEnabled_ = enabled })
    this.addWebUiListener(
        'vertical-tabs-toggle-enabled-changed',
        (enabled: boolean) => { this.verticalTabsToggleEnabled_ = enabled })

    this.mirrorPrefs({
      // Mirror based on which backend is active
      [this.verticalTabsEnabledPrefKey_]: 'verticalTabsEnabledPref_',
      'brave.tabs.vertical_tabs_hide_completely_when_collapsed':
          'verticalTabsHideCompletelyWhenCollapsedPref_',
      'brave.tabs.vertical_tabs_show_toggle_button':
          'verticalTabsShowToggleButtonPref_',
      'brave.tabs.scrollable_horizontal_tab_strip':
          'scrollableHorizontalTabStripPref_',
    })
  }

  // On macOS the tab strip can't be switched while the window is fullscreen,
  // so run the toggle command instead of setting the pref. Like the tab
  // context menu, it shows a toast and switches once fullscreen is exited.
  protected onVerticalTabsToggleSettingsBooleanControlChange_(e: Event) {
    const toggle = e.target
    assert(toggle instanceof SettingsToggleButtonElement)
    if (this.verticalTabsToggleEnabled_) {
      toggle.sendPrefChange()
      return
    }
    chrome.send('toggleVerticalTabs')
    toggle.resetToPrefValue()
  }

  protected isSharedPinnedTabsEnabled_() {
    return loadTimeData.getBoolean('isSharedPinnedTabsEnabled')
  }

  protected onDiscardRingTreatmentLearnMoreSubLabelLinkClicked_() {
    OpenWindowProxyImpl.getInstance().openUrl(
      loadTimeData.getString('discardRingTreatmentLearnMoreUrl'));
  }

  protected isTreeTabsFlagEnabled() {
    return loadTimeData.getBoolean('isTreeTabsFlagEnabled');
  }

  protected isHideVerticalTabCompletelyFlagEnabled() {
    return loadTimeData.getBoolean('isHideVerticalTabCompletelyFlagEnabled');
  }

  private isUpstreamVerticalTabsFeatureEnabled_() {
    return loadTimeData.getBoolean('isUpstreamVerticalTabsFeatureEnabled')
  }

  // Mirrors upstream's SettingsAppearancePageElement.showEverythingMenuToggle_()
  // (chrome/browser/resources/settings/appearance_page/appearance_page.ts).
  // will show toggle button for everything_menu.pinned_to_tabstrip, and it'll
  // show "Show saved tab groups button" item
  protected showEverythingMenuToggle_() {
    return this.isUpstreamVerticalTabsFeatureEnabled_() &&
        !loadTimeData.getBoolean('showOrganizerPanelEnabled') &&
        loadTimeData.getBoolean('showEverythingMenuEnabled')
  }

  // "Float on mouse over" (auto-expand on hover) is forced on, and its
  // checkbox shown as checked and disabled, when there is no other way for
  // the user to expand collapsed vertical tabs: either because the vertical
  // tab strip is fully hidden when collapsed, or because the toggle button
  // used to expand/collapse it is hidden.
  protected shouldForceFloatOnMouseOver_(
      hideCompletelyWhenCollapsed: boolean|undefined,
      showToggleButton: boolean|undefined) {
    return (this.isHideVerticalTabCompletelyFlagEnabled() &&
            !!hideCompletelyWhenCollapsed) ||
        !showToggleButton
  }

  protected isScrollableHorizontalTabStripFlagEnabled() {
    return loadTimeData.getBoolean('isScrollableHorizontalTabStripEnabled');
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-appearance-tabs': SettingsBraveAppearanceTabsElement
  }
}

customElements.define(SettingsBraveAppearanceTabsElement.is, SettingsBraveAppearanceTabsElement)
