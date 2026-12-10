// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './site_settings_page_test-chromium.js'

import type {SettingsSiteSettingsPageElement} from 'chrome://settings/lazy_load.js'
import {
  ContentSetting,
  ContentSettingsTypes,
  CookieControlsMode,
  SettingsState,
} from 'chrome://settings/lazy_load.js'
import {
  loadTimeData,
  PrefService,
  PrefsBrowserProxy,
} from 'chrome://settings/settings.js'
import {
  assertEquals,
  assertFalse,
  assertTrue,
} from 'chrome://webui-test/chai_assert.js'
import {microtasksFinished} from 'chrome://webui-test/test_util.js'

import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js'

interface SiteSettingsListElement extends HTMLElement {
  categoryList: Array<{id: ContentSettingsTypes}>
  updateComplete: Promise<boolean>
}

// Brave adds a Shields section to the site settings page, drops some upstream
// categories and adds its own.
suite('BraveSiteSettingsPage', () => {
  let page: SettingsSiteSettingsPageElement

  setup(async () => {
    document.body.replaceChildren()
    PrefService.resetInstanceForTesting()
    PrefsBrowserProxy.setInstance(new TestPrefsBrowserProxy([
      {
        key: 'generated.notification',
        type: chrome.settingsPrivate.PrefType.NUMBER,
        value: SettingsState.LOUD,
      },
      {
        key: 'generated.cookie_default_content_setting',
        type: chrome.settingsPrivate.PrefType.STRING,
        value: ContentSetting.ALLOW,
      },
      {
        key: 'generated.geolocation',
        type: chrome.settingsPrivate.PrefType.NUMBER,
        value: SettingsState.LOUD,
      },
      {
        key: 'profile.cookie_controls_mode',
        type: chrome.settingsPrivate.PrefType.NUMBER,
        value: CookieControlsMode.OFF,
      },
      {
        key: 'safety_hub.unused_site_permissions_revocation.enabled',
        type: chrome.settingsPrivate.PrefType.BOOLEAN,
        value: true,
      },
      {
        key: 'compose.proactive_nudge_enabled',
        type: chrome.settingsPrivate.PrefType.BOOLEAN,
        value: true,
      },
    ]))
    await PrefService.getInstance().whenInitialized()
    page = document.createElement('settings-site-settings-page')
    document.body.appendChild(page)
    await microtasksFinished()
  })

  function getList(id: string): SiteSettingsListElement {
    const list =
        page.shadowRoot.querySelector<SiteSettingsListElement>(`#${id}`)
    assertTrue(!!list)
    return list
  }

  function getIds(id: string): ContentSettingsTypes[] {
    return getList(id).categoryList.map(item => item.id)
  }

  test('shows the Shields section', () => {
    const heading = page.shadowRoot.querySelector('#braveShields')
    assertTrue(!!heading)
    assertEquals(loadTimeData.getString('siteSettingsShields'),
        heading.textContent.trim())
    assertEquals(ContentSettingsTypes.BRAVE_SHIELDS,
        getIds('basicShieldsList').join())
  })

  test('drops the categories Brave removes', () => {
    assertFalse(getIds('basicPermissionsList').includes(
        ContentSettingsTypes.STORAGE_ACCESS))
    assertFalse(getIds('advancedPermissionsList').includes(
        ContentSettingsTypes.BACKGROUND_SYNC))
    const contentAdvanced = getIds('advancedContentList')
    assertFalse(contentAdvanced.includes(ContentSettingsTypes.ADS))
    assertFalse(contentAdvanced.includes(ContentSettingsTypes.ANTI_ABUSE))
    assertFalse(contentAdvanced.includes(ContentSettingsTypes.PERFORMANCE))
  })

  test('adds autoplay after automatic downloads', () => {
    const ids = getIds('advancedPermissionsList')
    const index = ids.indexOf(ContentSettingsTypes.AUTOMATIC_DOWNLOADS)
    assertTrue(index !== -1)
    assertEquals(ContentSettingsTypes.AUTOPLAY, ids[index + 1])
  })

  test('shows the Brave rows with their own icons', async () => {
    async function getRowIcon(listId: string, rowId: ContentSettingsTypes) {
      const list = getList(listId)
      await list.updateComplete
      const row = list.shadowRoot!.querySelector<HTMLElement&{
        startIcon: string,
      }>(`cr-link-row#${rowId}`)
      assertTrue(!!row)
      return row.startIcon
    }
    assertEquals('shield-done',
        await getRowIcon('basicShieldsList', ContentSettingsTypes.BRAVE_SHIELDS))
    assertEquals('autoplay-on',
        await getRowIcon('advancedPermissionsList',
            ContentSettingsTypes.AUTOPLAY))
  })

  test('finds search bubble anchors inside the lists', async () => {
    const list = getList('basicShieldsList')
    await list.updateComplete
    const row = list.shadowRoot!.querySelector<HTMLElement>('cr-link-row')
    assertTrue(!!row)
    assertEquals(ContentSettingsTypes.BRAVE_SHIELDS, row.id)
    assertEquals(row, page.getAssociatedControlFor(row.id))
  })
})
