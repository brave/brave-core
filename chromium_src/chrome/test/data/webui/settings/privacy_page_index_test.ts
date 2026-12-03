// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './privacy_page_index_test-chromium.js'

import {SiteSettingsBrowserProxyImpl} from 'chrome://settings/lazy_load.js'
import type {
  Route,
  SettingsPrivacyPageIndexElement,
} from 'chrome://settings/settings.js'
import {
  loadTimeData,
  PrefService,
  resetPageVisibilityForTesting,
  resetRouterForTesting,
  Router,
  routes,
} from 'chrome://settings/settings.js'
import {
  assertEquals,
  assertFalse,
  assertTrue,
} from 'chrome://webui-test/chai_assert.js'
import {microtasksFinished} from 'chrome://webui-test/test_util.js'

import {TestSiteSettingsBrowserProxy} from './test_site_settings_browser_proxy.js'

// Brave adds its own views to the privacy page, hides the privacy guide promo
// and shows Safety Hub last.
suite('BravePrivacyPageIndex', () => {
  let index: SettingsPrivacyPageIndexElement

  setup(async () => {
    document.body.replaceChildren()
    loadTimeData.overrideValues({showPrivacyGuide: true})
    resetPageVisibilityForTesting()
    resetRouterForTesting()
    SiteSettingsBrowserProxyImpl.setInstance(
        new TestSiteSettingsBrowserProxy())
    index = document.createElement('settings-privacy-page-index')
    Router.getInstance().navigateTo(routes.BASIC)
    document.body.appendChild(index)
    await PrefService.getInstance().whenInitialized()
    await index.whenViewSwitchingDone()
    await microtasksFinished()
  })

  async function navigateTo(route: Route) {
    Router.getInstance().navigateTo(route)
    await index.whenViewSwitchingDone()
    await microtasksFinished()
  }

  function isActive(id: string): boolean {
    return !!index.$.viewManager.querySelector(`#${id}.active[slot=view]`)
  }

  test('shows the data collection view by default', async () => {
    await navigateTo(routes.PRIVACY)
    assertTrue(isActive('privacy'))
    assertTrue(isActive('dataCollection'))
  })

  test('hides the privacy guide promo', async () => {
    await navigateTo(routes.PRIVACY)
    assertFalse(isActive('privacyGuidePromo'))
    const promo =
        index.$.viewManager.querySelector<HTMLElement>('#privacyGuidePromo')
    assertTrue(!promo || promo.hidden)
  })

  test('shows Safety Hub last', async () => {
    await navigateTo(routes.PRIVACY)
    const views = index.$.viewManager.querySelectorAll('[slot=view]')
    assertEquals('safetyHubEntryPoint', views[views.length - 1]!.id)
  })

  test('routes to the Brave site settings views', async () => {
    const braveViews: Array<[Route, string]> = [
      [routes.SITE_SETTINGS_SHIELDS_STATUS, 'braveShields'],
      [routes.SITE_SETTINGS_AUTOPLAY, 'autoplay'],
    ]
    for (const [route, id] of braveViews) {
      await navigateTo(route)
      assertTrue(isActive(id), `Failed for route '${route.path}'`)
      const view = index.$.viewManager.querySelector(`#${id}`)!
      assertEquals('privacy', view.getAttribute('data-parent-view-id'))
      assertEquals(route.path, view.getAttribute('route-path'))
    }
  })
})
