// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './privacy_page_test-chromium.js'

import {webUIListenerCallback} from 'chrome://resources/js/cr.js'
import {ClearBrowsingDataBrowserProxyImpl} from 'chrome://settings/lazy_load.js'
import type {SettingsDropdownMenuElement, SettingsPrivacyPageElement, SettingsToggleButtonElement} from 'chrome://settings/settings.js'
import {
  BraveDataCollectionBrowserProxyImpl,
  loadTimeData,
  MetricsBrowserProxyImpl,
  PrefService,
  PrefsBrowserProxy,
  resetRouterForTesting,
} from 'chrome://settings/settings.js'
import {assertDeepEquals, assertEquals, assertFalse, assertTrue} from 'chrome://webui-test/chai_assert.js'
import {TestBrowserProxy} from 'chrome://webui-test/test_browser_proxy.js'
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

function boolPrefs(keys: string[]): chrome.settingsPrivate.PrefObject[] {
  return keys.map(
      key => pref(key, chrome.settingsPrivate.PrefType.BOOLEAN, true))
}

// Serves `prefs` to the settings elements.
async function installPrefs(prefs: chrome.settingsPrivate.PrefObject[]) {
  PrefsBrowserProxy.setInstance(new TestPrefsBrowserProxy(prefs))
  PrefService.resetInstanceForTesting()
  await PrefService.getInstance().whenInitialized()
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
    return options.shadowRoot.querySelector<SettingsDropdownMenuElement>(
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

  // The restart button shows once the pref differs from its value at startup.
  test('the push messaging toggle offers a restart once it is changed',
       async () => {
    const key = 'brave.gcm.channel_status'
    loadTimeData.overrideValues({pushMessagingEnabledAtStartup: true})
    document.body.replaceChildren()
    const options =
        document.createElement('settings-brave-personalization-options')
    document.body.appendChild(options)
    await microtasksFinished()
    const restart = () => options.shadowRoot.querySelector(
        '#pushMessagingEnabled cr-button[slot="more-actions"]')
    assertFalse(!!restart())

    prefsProxy.fakeApi.sendPrefChanges([{key, value: false}])
    await microtasksFinished()
    assertTrue(!!restart())

    prefsProxy.fakeApi.sendPrefChanges([{key, value: true}])
    await microtasksFinished()
    assertFalse(!!restart())
  })
})

class TestBraveDataCollectionBrowserProxy extends TestBrowserProxy {
  p3aEnabled = true
  statsUsagePingEnabled = true
  metricsReporting = {enabled: false, managed: false}

  constructor() {
    super([
      'getP3AEnabled',
      'setP3AEnabled',
      'getStatsUsagePingEnabled',
      'setStatsUsagePingEnabled',
      'setMetricsReportingEnabled',
      'getMetricsReporting',
    ])
  }

  getP3AEnabled() {
    this.methodCalled('getP3AEnabled')
    return Promise.resolve(this.p3aEnabled)
  }

  setP3AEnabled(value: boolean) {
    this.methodCalled('setP3AEnabled', value)
  }

  getStatsUsagePingEnabled() {
    this.methodCalled('getStatsUsagePingEnabled')
    return Promise.resolve(this.statsUsagePingEnabled)
  }

  setStatsUsagePingEnabled(value: boolean) {
    this.methodCalled('setStatsUsagePingEnabled', value)
  }

  setMetricsReportingEnabled(enabled: boolean) {
    this.methodCalled('setMetricsReportingEnabled', enabled)
  }

  getMetricsReporting() {
    this.methodCalled('getMetricsReporting')
    return Promise.resolve(this.metricsReporting)
  }
}

suite('BraveDataCollectionPage', () => {
  let page: HTMLElementTagNameMap['settings-brave-data-collection-page']
  let proxy: TestBraveDataCollectionBrowserProxy

  async function createPage() {
    document.body.replaceChildren()
    page = document.createElement('settings-brave-data-collection-page')
    document.body.appendChild(page)
    await Promise.all([
      proxy.whenCalled('getP3AEnabled'),
      proxy.whenCalled('getStatsUsagePingEnabled'),
      proxy.whenCalled('getMetricsReporting'),
    ])
    await microtasksFinished()
  }

  function getToggle(id: string) {
    return page.shadowRoot.querySelector<SettingsToggleButtonElement>(`#${id}`)
  }

  setup(async () => {
    loadTimeData.overrideValues({
      isP3AEnabledManaged: false,
      isStatsReportingEnabledManaged: false,
    })
    await installPrefs(
        [...boolPrefs(['brave.brave_ads.sponsored.enabled'])])
    proxy = new TestBraveDataCollectionBrowserProxy()
    BraveDataCollectionBrowserProxyImpl.setInstance(proxy)
    await createPage()
  })

  teardown(() => {
    page.remove()
  })

  test('the P3A toggle reflects the setting and saves a change', async () => {
    const toggle = getToggle('p3aEnabled')
    assertTrue(!!toggle)
    assertTrue(toggle.checked)

    toggle.click()
    assertFalse((await proxy.whenCalled('setP3AEnabled')))
  })

  test('the P3A toggle follows changes from the browser', async () => {
    webUIListenerCallback('p3a-enabled-changed', false, false)
    await microtasksFinished()
    const toggle = getToggle('p3aEnabled')
    assertTrue(!!toggle)
    assertFalse(toggle.checked)
  })

  test('the P3A toggle is removed when the setting is managed', async () => {
    webUIListenerCallback('p3a-enabled-changed', true, true)
    await microtasksFinished()
    assertFalse(!!getToggle('p3aEnabled'))
  })

  test('the usage ping toggle reflects the setting and saves a change',
       async () => {
    const toggle = getToggle('statsUsagePingEnabled')
    assertTrue(!!toggle)
    assertTrue(toggle.checked)

    toggle.click()
    assertFalse((await proxy.whenCalled('setStatsUsagePingEnabled')))
  })

  test('the usage ping toggle is removed when the setting is managed',
       async () => {
    webUIListenerCallback('stats-usage-ping-enabled-changed', true, true)
    await microtasksFinished()
    assertFalse(!!getToggle('statsUsagePingEnabled'))
  })

  test('the metrics reporting toggle saves a change', async () => {
    const toggle = page.$.metricsReportingControl
    assertFalse(toggle.checked)

    toggle.click()
    assertTrue((await proxy.whenCalled('setMetricsReportingEnabled')))
  })

  test('a metrics reporting change offers a restart', async () => {
    const restart = () => page.shadowRoot.querySelector('#restart')
    // The initial value needs no restart.
    assertFalse(!!restart())

    webUIListenerCallback(
        'metrics-reporting-change', {enabled: true, managed: false})
    await microtasksFinished()
    assertTrue(!!restart())
    assertFalse(page.$.metricsReportingControl.disabled)

    // A managed value can't be changed, so there is nothing to restart for.
    webUIListenerCallback(
        'metrics-reporting-change', {enabled: true, managed: true})
    await microtasksFinished()
    assertFalse(!!restart())
    assertTrue(page.$.metricsReportingControl.disabled)
  })
})

suite('BraveSocialBlockingPage', () => {
  let page: HTMLElementTagNameMap['settings-social-blocking-page']

  async function createPage(googleSignInFeatureEnabled: boolean) {
    loadTimeData.overrideValues(
        {isGoogleSignInFeatureEnabled: googleSignInFeatureEnabled})
    document.body.replaceChildren()
    page = document.createElement('settings-social-blocking-page')
    document.body.appendChild(page)
    await microtasksFinished()
  }

  setup(async () => {
    await installPrefs(boolPrefs([
      'brave.google_login_default',
      'brave.shields.fb_embed_default',
      'brave.shields.twitter_embed_default',
      'brave.shields.linkedin_embed_default',
    ]))
  })

  teardown(() => {
    page.remove()
  })

  test('the Google sign in toggle shows without the sign in feature',
       async () => {
    await createPage(/*googleSignInFeatureEnabled=*/ false)
    assertTrue(!!page.shadowRoot.querySelector('#googleLoginControlType'))
    assertTrue(!!page.shadowRoot.querySelector('#fbEmbedControlType'))
  })

  test('the Google sign in toggle is removed with the sign in feature',
       async () => {
    await createPage(/*googleSignInFeatureEnabled=*/ true)
    assertFalse(!!page.shadowRoot.querySelector('#googleLoginControlType'))
    // The other embed toggles are unaffected.
    assertTrue(!!page.shadowRoot.querySelector('#fbEmbedControlType'))
  })
})
