// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './privacy_page_test-chromium.js'

import {ClearBrowsingDataBrowserProxyImpl} from 'chrome://settings/lazy_load.js'
import type {SettingsDropdownMenuElement, SettingsPrivacyPageElement} from 'chrome://settings/settings.js'
import {
  loadTimeData,
  MetricsBrowserProxyImpl,
  PrefService,
  PrefsBrowserProxy,
  resetRouterForTesting,
} from 'chrome://settings/settings.js'
import {assertDeepEquals, assertEquals, assertFalse, assertTrue} from 'chrome://webui-test/chai_assert.js'
import {isChildVisible, microtasksFinished} from 'chrome://webui-test/test_util.js'

import {getInitialPrivacyGuideTestPrefs} from './privacy_guide_test_util.js'
import {TestClearBrowsingDataBrowserProxy} from './test_clear_browsing_data_browser_proxy.js'
import {TestMetricsBrowserProxy} from './test_metrics_browser_proxy.js'
import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js'

function pref(
    key: string, type: chrome.settingsPrivate.PrefType,
    value: boolean|number|string): chrome.settingsPrivate.PrefObject {
  return {key, type, value}
}

// The prefs Brave's personalization options bind their toggles to.
function getBravePrefs(): chrome.settingsPrivate.PrefObject[] {
  const {BOOLEAN, NUMBER, STRING} = chrome.settingsPrivate.PrefType
  return [
    pref('brave.history_embeddings_enabled', BOOLEAN, true),
    pref('brave.history.retention_days', NUMBER, 0),
    pref('webrtc.ip_handling_policy', STRING, 'default'),
    pref('brave.gcm.channel_status', BOOLEAN, true),
    pref('brave.de_amp.enabled', BOOLEAN, true),
    pref('brave.debounce.enabled', BOOLEAN, true),
    pref('brave.reduce_language', BOOLEAN, true),
    pref('brave.request_otr.request_otr_action_option', NUMBER, 0),
    pref('brave.psst.settings.enable_psst', BOOLEAN, true),
    pref('enable_do_not_track', BOOLEAN, false),
    pref('brave.local_ai.on_device_speech_model', NUMBER, 0),
  ]
}

// Brave adds its own personalization options to the privacy page and hides the
// rows it replaces, with a lit_mangler. Check the result, since it applies
// silently if upstream changes the template.
suite('BravePrivacyPage', () => {
  let page: SettingsPrivacyPageElement
  let prefsProxy: TestPrefsBrowserProxy

  async function createPage() {
    document.body.replaceChildren()
    page = document.createElement('settings-privacy-page')
    document.body.appendChild(page)
    await microtasksFinished()
  }

  setup(async () => {
    loadTimeData.overrideValues({showPrivacyGuide: true})
    resetRouterForTesting()

    prefsProxy = new TestPrefsBrowserProxy([
      ...getInitialPrivacyGuideTestPrefs(),
      ...getBravePrefs(),
    ])
    PrefsBrowserProxy.setInstance(prefsProxy)
    PrefService.resetInstanceForTesting()
    await PrefService.getInstance().whenInitialized()

    ClearBrowsingDataBrowserProxyImpl.setInstance(
        new TestClearBrowsingDataBrowserProxy())
    MetricsBrowserProxyImpl.setInstance(new TestMetricsBrowserProxy())
    await createPage()
  })

  teardown(() => {
    page.remove()
    resetRouterForTesting()
  })

  test('the personalization options element is defined', () => {
    // It is registered by a separate import, which the mangler can't add.
    assertTrue(!!customElements.get('settings-brave-personalization-options'))
  })

  test('the personalization options follow the site settings row', () => {
    const options = page.$.siteSettingsLinkRow.nextElementSibling
    assertTrue(!!options)
    assertEquals(
        'settings-brave-personalization-options',
        options.tagName.toLowerCase())
  })

  test('the personalization options render', () => {
    const options = page.shadowRoot.querySelector(
        'settings-brave-personalization-options')
    assertTrue(!!options)
    assertTrue(!!options.shadowRoot)
    assertTrue(!!options.shadowRoot.querySelector('#pushMessagingEnabled'))
    assertTrue(!!options.shadowRoot.querySelector('#doNotTrack'))
  })

  test('the third party cookies row is hidden', () => {
    assertTrue(
        !!page.shadowRoot.querySelector('#thirdPartyCookiesLinkRow'))
    assertFalse(isChildVisible(page, '#thirdPartyCookiesLinkRow'))
  })

  test('the privacy guide row is hidden even when it is available', () => {
    // Upstream shows it when `showPrivacyGuide` is set.
    const row =
        page.shadowRoot.querySelector<HTMLElement>('#privacyGuideLinkRow')
    assertTrue(!!row)
    assertTrue(row.hidden)
    assertFalse(isChildVisible(page, '#privacyGuideLinkRow'))
  })

  // Creates Brave's personalization options, and returns their on-device
  // speech model menu. Returns null when the build has no local AI.
  async function createSpeechModelMenu(multilingualAvailable: boolean) {
    loadTimeData.overrideValues({
      isOnDeviceSpeechModelAvailable: true,
      isOnDeviceSpeechMultilingualModelAvailable: multilingualAvailable,
    })
    document.body.replaceChildren()
    const options =
        document.createElement('settings-brave-personalization-options')
    document.body.appendChild(options)
    await microtasksFinished()
    return options.shadowRoot!.querySelector<SettingsDropdownMenuElement>(
        '#onDeviceSpeechModel')
  }

  // The menu stores the values of `local_ai::OnDeviceSpeechModel`, and 0 for
  // no model.
  test('the on-device speech model menu reflects and saves its pref',
       async function() {
    const key = 'brave.local_ai.on_device_speech_model'
    const menu = await createSpeechModelMenu(/*multilingualAvailable=*/ true)
    // Only built with local AI.
    if (!menu) {
      this.skip()
    }
    const select = menu.$.dropdownMenu
    assertEquals('0', select.value)

    for (const value of [1, 2]) {
      select.value = String(value)
      select.dispatchEvent(new CustomEvent('change'))
      await microtasksFinished()
      assertEquals(value, (await prefsProxy.getPref(key)).value)
    }

    prefsProxy.fakeApi.sendPrefChanges([{key, value: 0}])
    await microtasksFinished()
    assertEquals('0', select.value)
  })

  // The menu offers the multilingual model, 2, only while Brave can offer it.
  test('the on-device speech model menu offers the multilingual model ' +
           'only while it is available',
       async function() {
    const unavailable =
        await createSpeechModelMenu(/*multilingualAvailable=*/ false)
    // Only built with local AI.
    if (!unavailable) {
      this.skip()
    }
    assertDeepEquals(
        [0, 1], unavailable.menuOptions.map(option => option.value))

    const available =
        await createSpeechModelMenu(/*multilingualAvailable=*/ true)
    assertTrue(!!available)
    assertDeepEquals(
        [0, 1, 2], available.menuOptions.map(option => option.value))
  })
})
