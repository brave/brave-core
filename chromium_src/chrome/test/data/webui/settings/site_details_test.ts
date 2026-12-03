// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './site_details_test-chromium.js'

import type {SiteDetailsElement} from 'chrome://settings/lazy_load.js'
import {
  ContentSettingsTypes,
  SiteSettingsBrowserProxyImpl,
} from 'chrome://settings/lazy_load.js'
import {
  loadTimeData,
  PrefService,
  PrefsBrowserProxy,
} from 'chrome://settings/settings.js'
import {
  assertDeepEquals,
  assertEquals,
  assertFalse,
  assertTrue,
} from 'chrome://webui-test/chai_assert.js'
import {microtasksFinished} from 'chrome://webui-test/test_util.js'

import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js'
import {TestSiteSettingsBrowserProxy} from './test_site_settings_browser_proxy.js'

// The loadTimeData flags of the wallet and AI chat only exist in builds that
// have them, so these have to be read before the tests override them.
const hasAiChat =
    loadTimeData.valueExists('isOpenAIChatFromBraveSearchEnabled')
const hasWallet = loadTimeData.valueExists('isBraveWalletAllowed')

interface BraveRow {
  category: ContentSettingsTypes
  icon: string
  label: string
  // Whether the build has the category at all.
  available: boolean
  // The flag that turns it on, if any.
  enabledBy?: string
}

const braveRows: BraveRow[] = [
  {
    category: ContentSettingsTypes.AUTOPLAY,
    icon: 'autoplay-on',
    label: 'siteSettingsAutoplay',
    available: true,
  },
  {
    category: ContentSettingsTypes.GOOGLE_SIGN_IN,
    icon: 'user',
    label: 'siteSettingsGoogleSignIn',
    available: true,
    enabledBy: 'isGoogleSignInFeatureEnabled',
  },
  {
    category: ContentSettingsTypes.BRAVE_OPEN_AI_CHAT,
    icon: 'user',
    label: 'siteSettingsBraveOpenAIChat',
    available: hasAiChat,
    enabledBy: 'isOpenAIChatFromBraveSearchEnabled',
  },
  {
    category: ContentSettingsTypes.ETHEREUM,
    icon: 'ethereum-on',
    label: 'siteSettingsEthereum',
    available: hasWallet,
    enabledBy: 'isBraveWalletAllowed',
  },
  {
    category: ContentSettingsTypes.SOLANA,
    icon: 'solana-on',
    label: 'siteSettingsSolana',
    available: hasWallet,
    enabledBy: 'isBraveWalletAllowed',
  },
  {
    category: ContentSettingsTypes.CARDANO,
    icon: 'cardano-on',
    label: 'siteSettingsCardano',
    available: hasWallet,
    enabledBy: 'isCardanoDappSupportFeatureEnabled',
  },
]

// Brave adds its own permission rows to the site details page, hides some of
// upstream's and swaps an icon, with a lit_mangler. Check the result, since it
// applies silently if upstream changes the template.
suite('BraveSiteDetails', () => {
  let details: SiteDetailsElement

  setup(async () => {
    document.body.replaceChildren()
    PrefService.resetInstanceForTesting()
    PrefsBrowserProxy.setInstance(new TestPrefsBrowserProxy([
      {
        key: 'generated.javascript_optimizer',
        type: chrome.settingsPrivate.PrefType.NUMBER,
        value: 0,
      },
    ]))
    await PrefService.getInstance().whenInitialized()
    SiteSettingsBrowserProxyImpl.setInstance(new TestSiteSettingsBrowserProxy())
  })

  async function createDetails(overrides: Record<string, unknown> = {}) {
    loadTimeData.overrideValues({
      isIdleDetectionFeatureEnabled: true,
      isGoogleSignInFeatureEnabled: true,
      isOpenAIChatFromBraveSearchEnabled: true,
      isBraveWalletAllowed: true,
      isCardanoDappSupportFeatureEnabled: true,
      ...overrides,
    })
    document.body.replaceChildren()
    details = document.createElement('site-details')
    document.body.appendChild(details)
    await microtasksFinished()
  }

  function getRows() {
    return Array.from(
        details.shadowRoot.querySelectorAll('site-details-permission'))
  }

  function getRow(category: ContentSettingsTypes) {
    const row = getRows().find(row => row.category === category)
    assertTrue(!!row, `Missing row for ${category}`)
    return row
  }

  function getCategories() {
    return getRows().map(row => row.category)
  }

  test('adds the Brave categories before upstream\'s', async () => {
    await createDetails()
    const categories = getCategories()
    const expected = braveRows.filter(row => row.available)
                         .map(row => row.category)
    assertDeepEquals(
        expected,
        categories.slice(
            0, categories.indexOf(ContentSettingsTypes.GEOLOCATION)))
  })

  test('labels the Brave categories', async () => {
    await createDetails()
    for (const {category, icon, label, available} of braveRows) {
      if (!available) {
        continue
      }
      const row = getRow(category)
      assertEquals(icon, row.icon, category)
      assertEquals(loadTimeData.getString(label), row.label, category)
    }
  })

  test('only adds the categories of enabled features', async () => {
    const flags: Record<string, boolean> = {}
    for (const row of braveRows) {
      if (row.enabledBy) {
        flags[row.enabledBy] = false
      }
    }
    await createDetails(flags)
    assertDeepEquals(
        [ContentSettingsTypes.AUTOPLAY],
        getCategories().filter(
            category =>
                braveRows.some(row => row.category === category)))
  })

  test('hides the Ads category', async () => {
    await createDetails()
    assertTrue(getRow(ContentSettingsTypes.ADS).hidden)
    assertFalse(getRow(ContentSettingsTypes.GEOLOCATION).hidden)
  })

  test('hides idle detection unless its feature is enabled', async () => {
    await createDetails({isIdleDetectionFeatureEnabled: false})
    assertTrue(getRow(ContentSettingsTypes.IDLE_DETECTION).hidden)

    await createDetails({isIdleDetectionFeatureEnabled: true})
    assertFalse(getRow(ContentSettingsTypes.IDLE_DETECTION).hidden)
  })

  test('uses a separate icon for AR', async () => {
    await createDetails()
    assertEquals('smartphone-hand', getRow(ContentSettingsTypes.AR).icon)
    assertTrue(
        getRow(ContentSettingsTypes.VR).icon !==
        getRow(ContentSettingsTypes.AR).icon)
  })

  test('drops ad personalization from the clear storage dialog', async () => {
    await createDetails()
    const dialog = details.$.confirmClearStorage
    assertEquals(null, dialog.querySelector('#adPersonalization'))
    // The rest of the list is still there.
    assertTrue(dialog.querySelectorAll('.detail').length > 0)
  })

  test('pads the usage section', async () => {
    await createDetails()
    // What the Leo token resolves to, since upstream has no padding there.
    const probe = document.createElement('div')
    probe.style.paddingTop = 'var(--leo-spacing-l)'
    document.body.appendChild(probe)
    const padding = getComputedStyle(probe).paddingTop
    probe.remove()
    assertTrue(padding !== '0px' && padding !== '')
    assertEquals(padding, getComputedStyle(details.$.usage).paddingTop)
  })
})
