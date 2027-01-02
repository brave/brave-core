// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './appearance_page_test-chromium.js'

import {sendWithPromise, webUIListenerCallback} from 'chrome://resources/js/cr.js'
import type {SettingsDropdownMenuElement, SettingsToggleButtonElement} from 'chrome://settings/settings.js'
import {AppearanceBrowserProxyImpl, loadTimeData, pageVisibility, PrefService, PrefsBrowserProxy, resetPageVisibilityForTesting} from 'chrome://settings/settings.js'
import {assertDeepEquals, assertEquals, assertFalse, assertTrue} from 'chrome://webui-test/chai_assert.js'
import {eventToPromise, microtasksFinished} from 'chrome://webui-test/test_util.js'

import {TestAppearanceBrowserProxy} from './test_appearance_browser_proxy.js'
import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js'

function pref(
    key: string, type: chrome.settingsPrivate.PrefType,
    value: boolean|number|string): chrome.settingsPrivate.PrefObject {
  return {key, type, value}
}

function boolPrefs(
    keys: string[], value: boolean = false):
    chrome.settingsPrivate.PrefObject[] {
  return keys.map(
      key => pref(key, chrome.settingsPrivate.PrefType.BOOLEAN, value))
}

// Serves `prefs` to the settings elements, and returns the proxy to inspect
// and change them.
async function installPrefs(prefs: chrome.settingsPrivate.PrefObject[]) {
  const proxy = new TestPrefsBrowserProxy(prefs)
  PrefsBrowserProxy.setInstance(proxy)
  PrefService.resetInstanceForTesting()
  await PrefService.getInstance().whenInitialized()
  return proxy
}

// Brave removes upstream's Ctrl+Tab MRU toggle with a lit_mangler, since its own
// Content-page toggle drives the same browser.ctrl_tab_mru pref. Check the
// result, as the override applies silently if upstream moves the row.
suite('BraveAppearancePage', () => {
  test('upstream ctrl+tab MRU toggle is removed', async () => {
    const page = document.createElement('settings-appearance-page')
    document.body.appendChild(page)
    await microtasksFinished()

    // Brave's own section, so an unrendered page can't pass the check below.
    assertTrue(
      !!page.shadowRoot.querySelector('settings-brave-appearance-toolbar'))
    assertFalse(!!page.shadowRoot.querySelector('#ctrlTabMru'))
  })

  test('night mode toggle sits below the theme row', async () => {
    document.body.replaceChildren()
    const page = document.createElement('settings-appearance-page')
    document.body.appendChild(page)
    await microtasksFinished()

    const toggle = page.shadowRoot.querySelector<SettingsToggleButtonElement>(
      '#forceDarkMode')
    assertTrue(!!toggle)
    assertEquals(
      'webkit.webprefs.force_dark_mode_enabled', toggle.getAttribute('pref-key'))
    assertEquals('themeRow', toggle.previousElementSibling?.id)
    assertTrue(toggle.classList.contains('hr'))
  })
})

// On macOS the tab strip can't be switched while the window is fullscreen, so
// the "Use vertical tabs" toggle asks the browser to switch once fullscreen is
// exited. BraveAppearanceTabsFullscreenWebUITest enters fullscreen before this
// suite runs and checks the toast and the switch afterwards.
suite('BraveAppearanceTabsFullscreen', () => {
  test('vertical tabs toggle defers the switch', async () => {
    await PrefService.getInstance().whenInitialized()
    document.body.replaceChildren()
    const tabs = document.createElement('settings-brave-appearance-tabs')
    document.body.appendChild(tabs)
    // Resolves after the page's own request, so the page also knows that the
    // tab strip can't be switched now.
    assertFalse(
        await sendWithPromise<boolean>('getIsVerticalTabsToggleEnabled'))
    await microtasksFinished()

    const toggle = tabs.shadowRoot.querySelector<SettingsToggleButtonElement>(
        'settings-toggle-button.first')
    assertTrue(!!toggle)
    assertFalse(toggle.checked)

    const changed = eventToPromise('settings-boolean-control-change', toggle)
    toggle.click()
    await changed
    // The switch is applied later, so the toggle keeps its current value.
    assertFalse(toggle.checked)
  })
})

suite('BraveAppearanceSidebar', () => {
  let prefsProxy: TestPrefsBrowserProxy
  let sidebar: HTMLElementTagNameMap['settings-brave-appearance-sidebar']

  const showOptionKey = 'brave.sidebar.sidebar_show_option'

  function getSubLabel() {
    const label = sidebar.shadowRoot.querySelector('#sub-label-text')
    assertTrue(!!label)
    return (label.textContent ?? '').trim()
  }

  setup(async () => {
    const {NUMBER, BOOLEAN} = chrome.settingsPrivate.PrefType
    prefsProxy = await installPrefs([
      pref(showOptionKey, NUMBER, 0),
      pref('side_panel.is_right_aligned', BOOLEAN, false),
    ])
    document.body.replaceChildren()
    sidebar = document.createElement('settings-brave-appearance-sidebar')
    document.body.appendChild(sidebar)
    await microtasksFinished()
  })

  teardown(() => {
    sidebar.remove()
  })

  test('the description follows the show option pref', async () => {
    assertEquals(
        loadTimeData.getString('appearanceSettingsSidebarEnabledDesc'),
        getSubLabel())

    prefsProxy.fakeApi.sendPrefChanges([{key: showOptionKey, value: 3}])
    await microtasksFinished()
    assertEquals(
        loadTimeData.getString('appearanceSettingsSidebarDisabledDesc'),
        getSubLabel())

    prefsProxy.fakeApi.sendPrefChanges([{key: showOptionKey, value: 1}])
    await microtasksFinished()
    assertEquals(
        loadTimeData.getString('appearanceSettingsSidebarEnabledDesc'),
        getSubLabel())
  })

  test('the menu offers always, on mouse over and never', () => {
    const menu = sidebar.shadowRoot.querySelector<SettingsDropdownMenuElement>(
        'settings-dropdown-menu')
    assertTrue(!!menu)
    assertDeepEquals([0, 1, 3], menu.menuOptions.map(option => option.value))
  })

  test('the menu saves the show option and updates the description',
       async () => {
    const menu = sidebar.shadowRoot.querySelector<SettingsDropdownMenuElement>(
        'settings-dropdown-menu')
    assertTrue(!!menu)
    const select = menu.$.dropdownMenu
    select.value = '3'
    select.dispatchEvent(new CustomEvent('change'))
    await microtasksFinished()
    assertEquals(3, (await prefsProxy.getPref(showOptionKey)).value)
    assertEquals(
        loadTimeData.getString('appearanceSettingsSidebarDisabledDesc'),
        getSubLabel())
  })
})

suite('BraveAppearanceToolbar', () => {
  let prefsProxy: TestPrefsBrowserProxy
  let toolbar: HTMLElementTagNameMap['settings-brave-appearance-toolbar']

  const showHomeButtonKey = 'browser.show_home_button'
  const autocompleteKey = 'brave.autocomplete_enabled'
  const historyKey = 'brave.omnibox.history_suggestions_enabled'

  setup(async () => {
    prefsProxy = await installPrefs([
      ...boolPrefs([
        'browser.show_home_button',
        'homepage_is_newtabpage',
        'brave.subtle_app_menu_logo',
        'bookmark_bar.show_tab_groups',
        'auto_pin_new_tab_groups',
        autocompleteKey,
        'brave.top_site_suggestions_enabled',
        historyKey,
        'brave.omnibox.bookmark_suggestions_enabled',
        'brave.omnibox.commander_suggestions_enabled',
        'brave.ai_chat.autocomplete_provider_enabled',
        'brave.location_bar_is_wide',
        'omnibox.prevent_url_elisions',
        'browser.show_fullscreen_toolbar',
        'brave.tabs.compact_horizontal_tabs',
        'brave.web_view_rounded_corners',
      ]),
      // The home page input only accepts a URL pref.
      pref('homepage', chrome.settingsPrivate.PrefType.URL, ''),
    ])
    await createToolbar()
  })

  teardown(() => {
    toolbar.remove()
  })

  async function createToolbar() {
    document.body.replaceChildren()
    toolbar = document.createElement('settings-brave-appearance-toolbar')
    document.body.appendChild(toolbar)
    await microtasksFinished()
  }

  function getHistoryCheckbox() {
    return toolbar.shadowRoot.querySelector(
        `settings-checkbox[pref-key="${historyKey}"]`)
  }

  function getHomeButtonToggle() {
    return toolbar.shadowRoot.querySelector<SettingsToggleButtonElement>(
        `settings-toggle-button[pref-key="${showHomeButtonKey}"]`)
  }

  function getHomeButtonOptions() {
    return toolbar.shadowRoot.querySelector<HTMLElement>('#home-button-options')
  }

  // The toolbar reads the page visibility once, when it is created.
  async function createToolbarWithHomeButtonVisibility(visible: boolean) {
    const original = pageVisibility
    resetPageVisibilityForTesting({...original, homeButton: visible})
    try {
      await createToolbar()
    } finally {
      // The no-argument reset would drop Brave's own visibility overrides.
      resetPageVisibilityForTesting(original)
    }
  }

  test('the home button toggle is shown', () => {
    const toggle = getHomeButtonToggle()
    assertTrue(!!toggle)
    assertFalse(toggle.hidden)
  })

  test('the home page options show only while the home button is on',
       async () => {
    assertFalse(!!getHomeButtonOptions())

    prefsProxy.fakeApi.sendPrefChanges([{key: showHomeButtonKey, value: true}])
    await microtasksFinished()
    const options = getHomeButtonOptions()
    assertTrue(!!options)
    assertFalse(options.hidden)

    prefsProxy.fakeApi.sendPrefChanges([{key: showHomeButtonKey, value: false}])
    await microtasksFinished()
    assertFalse(!!getHomeButtonOptions())
  })

  test('the home button controls are hidden when the page visibility says so',
       async () => {
    await createToolbarWithHomeButtonVisibility(false)
    prefsProxy.fakeApi.sendPrefChanges([{key: showHomeButtonKey, value: true}])
    await microtasksFinished()

    const toggle = getHomeButtonToggle()
    assertTrue(!!toggle)
    assertTrue(toggle.hidden)
    const options = getHomeButtonOptions()
    assertTrue(!!options)
    assertTrue(options.hidden)
  })

  test('the home button controls are shown when the page visibility allows it',
       async () => {
    await createToolbarWithHomeButtonVisibility(true)
    const toggle = getHomeButtonToggle()
    assertTrue(!!toggle)
    assertFalse(toggle.hidden)
  })

  test('the suggestion sources show only while autocomplete is on',
       async () => {
    assertFalse(!!getHistoryCheckbox())

    prefsProxy.fakeApi.sendPrefChanges([{key: autocompleteKey, value: true}])
    await microtasksFinished()
    assertTrue(!!getHistoryCheckbox())

    prefsProxy.fakeApi.sendPrefChanges([{key: autocompleteKey, value: false}])
    await microtasksFinished()
    assertFalse(!!getHistoryCheckbox())
  })

  test('the home button toggle is visible', () => {
    const toggle = toolbar.shadowRoot.querySelector<SettingsToggleButtonElement>(
        'settings-toggle-button[pref-key="browser.show_home_button"]')
    assertTrue(!!toggle)
    assertFalse(toggle.hidden)
  })

  test('the compact mode toggle follows the browser', async () => {
    // Resolves after the toolbar's own request, so its answer is applied.
    await sendWithPromise<boolean>('getIsCompactModeToggleEnabled')
    await microtasksFinished()
    const toggle = toolbar.shadowRoot.querySelector<SettingsToggleButtonElement>(
        '#compactModeToggle')
    assertTrue(!!toggle)

    webUIListenerCallback('compact-mode-toggle-enabled-changed', false)
    await microtasksFinished()
    assertTrue(toggle.disabled)

    webUIListenerCallback('compact-mode-toggle-enabled-changed', true)
    await microtasksFinished()
    assertFalse(toggle.disabled)
  })
})

suite('BraveAppearanceTabs', () => {
  let prefsProxy: TestPrefsBrowserProxy
  let tabs: HTMLElementTagNameMap['settings-brave-appearance-tabs']

  const enabledKey = loadTimeData.getBoolean('isUpstreamVerticalTabsFeatureEnabled') ?
      'vertical_tabs.enabled' :
      'brave.tabs.vertical_tabs_enabled'
  const floatingKey =
      loadTimeData.getBoolean('isUpstreamVerticalTabsFeatureEnabled') ?
      'vertical_tabs.expand_on_hover' :
      'brave.tabs.vertical_tabs_floating_enabled'
  const hideCompletelyKey =
      'brave.tabs.vertical_tabs_hide_completely_when_collapsed'
  const showToggleButtonKey = 'brave.tabs.vertical_tabs_show_toggle_button'
  const scrollbarKey = 'brave.tabs.vertical_tabs_show_scrollbar'

  async function createTabs() {
    document.body.replaceChildren()
    tabs = document.createElement('settings-brave-appearance-tabs')
    document.body.appendChild(tabs)
    // Resolves after the tabs' own request, so its answer is applied.
    await sendWithPromise<boolean>('getIsVerticalTabsToggleEnabled')
    await microtasksFinished()
  }

  function getScrollbarCheckbox() {
    return tabs.shadowRoot.querySelector(
        `settings-checkbox[pref-key="${scrollbarKey}"]`)
  }

  // The "Float on mouse over" checkbox which is forced on, if any.
  function getForcedFloatCheckbox() {
    return tabs.shadowRoot.querySelector(
        'settings-checkbox[disabled][checked]:not([pref-key])')
  }

  setup(async () => {
    const {NUMBER} = chrome.settingsPrivate.PrefType
    prefsProxy = await installPrefs([
      ...boolPrefs([
        enabledKey,
        floatingKey,
        hideCompletelyKey,
        showToggleButtonKey,
        scrollbarKey,
        'everything_menu.pinned_to_tabstrip',
        'brave.tabs.vertical_tabs_show_title_on_window',
        'brave.tabs.vertical_tabs_expanded_state_per_window',
        'brave.tabs.tree_tabs_enabled',
        'brave.tabs.vertical_tabs_on_right',
        'brave.tabs.shared_pinned_tab',
        'brave.tabs.mute_indicator_not_clickable',
        'brave.tabs.always_hide_tab_close_button',
        'brave.tabs.middle_click_close_tab_enabled',
        'brave.tabs.scrollable_horizontal_tab_strip',
        'brave.tabs.show_horizontal_tab_scroll_buttons',
        'browser.hovercard.memory_usage_enabled',
        'performance_tuning.discard_ring_treatment.enabled',
      ]),
      pref('brave.tabs.min_width_mode', NUMBER, 1),
      pref('brave.tabs.hover_mode', NUMBER, 1),
    ])
    await createTabs()
  })

  teardown(() => {
    tabs.remove()
  })

  test('the vertical tab options show only while vertical tabs are on',
       async () => {
    assertFalse(!!getScrollbarCheckbox())

    prefsProxy.fakeApi.sendPrefChanges([{key: enabledKey, value: true}])
    await microtasksFinished()
    assertTrue(!!getScrollbarCheckbox())

    prefsProxy.fakeApi.sendPrefChanges([{key: enabledKey, value: false}])
    await microtasksFinished()
    assertFalse(!!getScrollbarCheckbox())
  })

  test('the vertical tabs toggle saves the pref', async () => {
    const toggle = tabs.shadowRoot.querySelector<SettingsToggleButtonElement>(
        'settings-toggle-button.first')
    assertTrue(!!toggle)
    assertFalse(toggle.checked)

    toggle.click()
    await microtasksFinished()
    assertTrue((await prefsProxy.getPref(enabledKey)).value)
    assertTrue(toggle.checked)
  })

  test('float on mouse over is a free choice while the toggle button shows',
       async () => {
    prefsProxy.fakeApi.sendPrefChanges([
      {key: enabledKey, value: true},
      {key: showToggleButtonKey, value: true},
    ])
    await microtasksFinished()

    assertFalse(!!getForcedFloatCheckbox())
    assertTrue(!!tabs.shadowRoot.querySelector(
        `settings-checkbox[pref-key="${floatingKey}"]`))
  })

  test('float on mouse over is forced on while the toggle button is hidden',
       async () => {
    prefsProxy.fakeApi.sendPrefChanges([
      {key: enabledKey, value: true},
      {key: showToggleButtonKey, value: false},
    ])
    await microtasksFinished()

    assertTrue(!!getForcedFloatCheckbox())
    assertFalse(!!tabs.shadowRoot.querySelector(
        `settings-checkbox[pref-key="${floatingKey}"]`))
  })

  test('float on mouse over is forced on while the strip is hidden',
       async function() {
    if (!loadTimeData.getBoolean('isHideVerticalTabCompletelyFlagEnabled')) {
      this.skip()
    }
    prefsProxy.fakeApi.sendPrefChanges([
      {key: enabledKey, value: true},
      {key: showToggleButtonKey, value: true},
      {key: hideCompletelyKey, value: true},
    ])
    await microtasksFinished()
    assertTrue(!!getForcedFloatCheckbox())

    prefsProxy.fakeApi.sendPrefChanges([{key: hideCompletelyKey, value: false}])
    await microtasksFinished()
    assertFalse(!!getForcedFloatCheckbox())
  })
})

suite('BraveContentContent', () => {
  let prefsProxy: TestPrefsBrowserProxy
  let content: HTMLElementTagNameMap['settings-brave-content-content']

  const fontSizeKey = 'webkit.webprefs.default_font_size'
  const fixedFontSizeKey = 'webkit.webprefs.default_fixed_font_size'
  const waybackKey = 'brave.wayback_machine_enabled'
  const waybackAutoCheckKey = 'brave.wayback_machine_auto_check_enabled'

  async function createContent() {
    document.body.replaceChildren()
    content = document.createElement('settings-brave-content-content')
    document.body.appendChild(content)
    await microtasksFinished()
  }

  setup(async () => {
    const {NUMBER} = chrome.settingsPrivate.PrefType
    loadTimeData.overrideValues({
      presetZoomFactors: '[0.5, 1, 1.25, 1.5]',
      isWaybackMachineAutoCheckFeatureEnabled: true,
    })
    AppearanceBrowserProxyImpl.setInstance(new TestAppearanceBrowserProxy())
    prefsProxy = await installPrefs([
      pref(fontSizeKey, NUMBER, 16),
      pref(fixedFontSizeKey, NUMBER, 13),
      ...boolPrefs([
        'browser.ctrl_tab_mru',
        'browser.split_view_drag_and_drop_enabled',
        'webkit.webprefs.tabs_to_links',
        waybackKey,
        waybackAutoCheckKey,
      ]),
    ])
    await createContent()
  })

  teardown(() => {
    content.remove()
  })

  test('the zoom menu lists the preset factors', () => {
    const options = Array.from(content.$.zoomLevel.options)
    assertDeepEquals(
        ['50%', '100%', '125%', '150%'],
        options.map(option => (option.textContent ?? '').trim()))
    assertEquals('1', content.$.zoomLevel.value)
  })

  test('the fixed font size follows the font size by a constant offset',
       async () => {
    const select = content.$.defaultFontSize.$.dropdownMenu
    select.value = '20'
    select.dispatchEvent(new CustomEvent('change'))
    await microtasksFinished()

    assertEquals(20, (await prefsProxy.getPref(fontSizeKey)).value)
    assertEquals(17, (await prefsProxy.getPref(fixedFontSizeKey)).value)
  })

  test('the wayback machine auto check follows the wayback machine toggle',
       async function() {
    const autoCheck = content.shadowRoot.querySelector<HTMLElement>(
        `settings-toggle-button[pref-key="${waybackAutoCheckKey}"]`)
    // Only built with the wayback machine.
    if (!autoCheck) {
      this.skip()
    }
    assertTrue(autoCheck.hidden)

    prefsProxy.fakeApi.sendPrefChanges([{key: waybackKey, value: true}])
    await microtasksFinished()
    assertFalse(autoCheck.hidden)

    prefsProxy.fakeApi.sendPrefChanges([{key: waybackKey, value: false}])
    await microtasksFinished()
    assertTrue(autoCheck.hidden)
  })

  test('the wayback machine toggle is hidden when managed', async function() {
    const toggle = content.shadowRoot.querySelector<HTMLElement>(
        `settings-toggle-button[pref-key="${waybackKey}"]`)
    // Only built with the wayback machine.
    if (!toggle) {
      this.skip()
    }
    assertFalse(toggle.hidden)

    prefsProxy.fakeApi.sendPrefChanges([{
      key: waybackKey,
      enforcement: chrome.settingsPrivate.Enforcement.ENFORCED,
    }])
    await microtasksFinished()
    assertTrue(toggle.hidden)
  })
})
