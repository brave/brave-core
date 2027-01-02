// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './search_page_test-chromium.js'

import {webUIListenerCallback} from 'chrome://resources/js/cr.js'
import type {
  BraveNewTabBrowserProxy,
  NewTabOption,
} from 'chrome://settings/settings.js'
import {
  BraveNewTabBrowserProxyImpl,
  PrefService,
  PrefsBrowserProxy,
} from 'chrome://settings/settings.js'
import {
  assertDeepEquals,
  assertEquals,
  assertFalse,
  assertTrue,
} from 'chrome://webui-test/chai_assert.js'
import {TestBrowserProxy} from 'chrome://webui-test/test_browser_proxy.js'
import {microtasksFinished} from 'chrome://webui-test/test_util.js'

import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js'

class TestBraveNewTabBrowserProxy extends TestBrowserProxy implements
    BraveNewTabBrowserProxy {
  showsOptions: NewTabOption[] = []
  showDashboardSettings = false

  constructor() {
    super(['getNewTabShowsOptionsList', 'shouldShowNewTabDashboardSettings'])
  }

  getNewTabShowsOptionsList() {
    this.methodCalled('getNewTabShowsOptionsList')
    return Promise.resolve(this.showsOptions)
  }

  shouldShowNewTabDashboardSettings() {
    this.methodCalled('shouldShowNewTabDashboardSettings')
    return Promise.resolve(this.showDashboardSettings)
  }
}

// The new tab page section gets its options and the visibility of the widgets
// row from the browser, both when it is created and later through a listener.
suite('BraveNewTabPage', () => {
  let page: HTMLElementTagNameMap['settings-brave-new-tab-page']
  let browserProxy: TestBraveNewTabBrowserProxy

  setup(async () => {
    document.body.replaceChildren()
    PrefsBrowserProxy.setInstance(new TestPrefsBrowserProxy([{
      key: 'brave.new_tab_page.shows_options',
      type: chrome.settingsPrivate.PrefType.NUMBER,
      value: 0,
    }]))
    PrefService.resetInstanceForTesting()
    await PrefService.getInstance().whenInitialized()
    browserProxy = new TestBraveNewTabBrowserProxy()
    BraveNewTabBrowserProxyImpl.setInstance(browserProxy)
    browserProxy.showsOptions = [
      {name: 'Dashboard', value: 0},
      {name: 'Homepage', value: 1},
    ]
  })

  async function createPage() {
    page = document.createElement('settings-brave-new-tab-page')
    document.body.appendChild(page)
    await browserProxy.whenCalled('getNewTabShowsOptionsList')
    await browserProxy.whenCalled('shouldShowNewTabDashboardSettings')
    await microtasksFinished()
  }

  function getWidgetsRow() {
    return page.shadowRoot.querySelector('cr-link-row')
  }

  test('offers the options the browser provides', async () => {
    await createPage()
    const dropdown = page.shadowRoot.querySelector('settings-dropdown-menu')
    assertTrue(!!dropdown)
    assertDeepEquals(browserProxy.showsOptions, dropdown.menuOptions)
  })

  test('hides the widgets row by default', async () => {
    await createPage()
    assertEquals(null, getWidgetsRow())
  })

  test('shows the widgets row when the browser asks for it', async () => {
    browserProxy.showDashboardSettings = true
    await createPage()
    assertTrue(!!getWidgetsRow())
  })

  test('follows changes to the widgets row visibility', async () => {
    await createPage()
    assertFalse(!!getWidgetsRow())

    webUIListenerCallback('show-new-tab-dashboard-settings-changed', true)
    await microtasksFinished()
    assertTrue(!!getWidgetsRow())

    webUIListenerCallback('show-new-tab-dashboard-settings-changed', false)
    await microtasksFinished()
    assertEquals(null, getWidgetsRow())
  })
})
