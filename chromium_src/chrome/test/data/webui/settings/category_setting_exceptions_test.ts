// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './category_setting_exceptions_test-chromium.js'

import type {CrActionMenuElement} from 'chrome://resources/cr_elements/cr_action_menu/cr_action_menu.js'
import type {CrButtonElement} from 'chrome://resources/cr_elements/cr_button/cr_button.js'
import type {CrCheckboxElement} from 'chrome://resources/cr_elements/cr_checkbox/cr_checkbox.js'
import type {CrDialogElement} from 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js'
import type {CrIconButtonElement} from 'chrome://resources/cr_elements/cr_icon_button/cr_icon_button.js'
import type {CrInputElement} from 'chrome://resources/cr_elements/cr_input/cr_input.js'
import {webUIListenerCallback} from 'chrome://resources/js/cr.js'
import {PromiseResolver} from 'chrome://resources/js/promise_resolver.js'
import type {
  CategorySettingExceptionsElement,
  SettingsCategoryDefaultRadioGroupElement,
} from 'chrome://settings/lazy_load.js'
import {
  ContentSettingsTypes,
  SiteSettingsBrowserProxyImpl,
} from 'chrome://settings/lazy_load.js'
import type {
  BraveAdblockBrowserProxy,
  DefaultBraveShieldsBrowserProxy,
  FilterList,
  Route,
  SettingsToggleButtonElement,
  SubscriptionInfo,
} from 'chrome://settings/settings.js'
import {
  BraveAdblockBrowserProxyImpl,
  BraveAdblockErrorCode,
  DefaultBraveShieldsBrowserProxyImpl,
  loadTimeData,
  PrefService,
  PrefsBrowserProxy,
  resetRouterForTesting,
  Router,
  routes,
  Scriptlet,
} from 'chrome://settings/settings.js'
import {
  assertDeepEquals,
  assertEquals,
  assertFalse,
  assertTrue,
} from 'chrome://webui-test/chai_assert.js'
import {TestBrowserProxy} from 'chrome://webui-test/test_browser_proxy.js'
import {eventToPromise, microtasksFinished} from 'chrome://webui-test/test_util.js'

import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js'
import {TestSiteSettingsBrowserProxy} from './test_site_settings_browser_proxy.js'
import {createSiteSettingsPrefs} from './test_util.js'

const SUBSCRIPTION_URL = 'https://subscription.example/list.txt'

function createFilterLists(): FilterList[] {
  return [
    {
      uuid: 'uuid-a',
      url: 'https://a.example/list.txt',
      title: 'Alpha list',
      desc: 'Blocks things',
      support_url: '',
      component_id: 'a',
      enabled: false,
    },
    {
      uuid: 'uuid-b',
      url: 'https://b.example/list.txt',
      title: 'Beta list',
      desc: 'Blocks other stuff',
      support_url: '',
      component_id: 'b',
      enabled: true,
    },
  ]
}

function createSubscription(
    override: Partial<SubscriptionInfo> = {}): SubscriptionInfo {
  return {
    subscription_url: SUBSCRIPTION_URL,
    last_update_attempt: 10,
    last_successful_update_attempt: 10,
    last_updated_pretty_text: 'Yesterday',
    enabled: true,
    title: 'Subscribed list',
    ...override,
  }
}

function createScriptlet(name: string, content: string): Scriptlet {
  return Object.assign(new Scriptlet(), {name, content})
}

class TestBraveAdblockBrowserProxy extends TestBrowserProxy implements
    BraveAdblockBrowserProxy {
  filterLists = createFilterLists()
  customFilters = 'example.com##.ad'
  subscriptions = [createSubscription()]
  scriptlets: Scriptlet[] = []
  // Tests replace these to hold or fail a call.
  updateFilterListsResult: Promise<boolean> = Promise.resolve(true)
  scriptletResult: BraveAdblockErrorCode = BraveAdblockErrorCode.kOK
  private listeners = new Map<string, Function[]>()

  constructor() {
    super([
      'getRegionalLists',
      'enableFilterList',
      'updateFilterLists',
      'getCustomFilters',
      'updateCustomFilters',
      'getListSubscriptions',
      'setSubscriptionEnabled',
      'addSubscription',
      'updateSubscription',
      'deleteSubscription',
      'viewSubscription',
      'getCustomScriptlets',
      'addCustomScriptlet',
      'updateCustomScriptlet',
      'removeCustomScriptlet',
    ])
  }

  getRegionalLists() {
    this.methodCalled('getRegionalLists')
    return Promise.resolve(structuredClone(this.filterLists))
  }

  enableFilterList(uuid: string, enabled: boolean) {
    this.methodCalled('enableFilterList', uuid, enabled)
  }

  updateFilterLists() {
    this.methodCalled('updateFilterLists')
    return this.updateFilterListsResult
  }

  getCustomFilters() {
    this.methodCalled('getCustomFilters')
    return Promise.resolve(this.customFilters)
  }

  updateCustomFilters(value: string) {
    this.methodCalled('updateCustomFilters', value)
  }

  getListSubscriptions() {
    this.methodCalled('getListSubscriptions')
    return Promise.resolve(structuredClone(this.subscriptions))
  }

  setSubscriptionEnabled(url: string, enabled: boolean) {
    this.methodCalled('setSubscriptionEnabled', url, enabled)
  }

  addSubscription(url: string) {
    this.methodCalled('addSubscription', url)
  }

  updateSubscription(url: string) {
    this.methodCalled('updateSubscription', url)
  }

  deleteSubscription(url: string) {
    this.methodCalled('deleteSubscription', url)
  }

  viewSubscription(url: string) {
    this.methodCalled('viewSubscription', url)
  }

  getCustomScriptlets() {
    this.methodCalled('getCustomScriptlets')
    return Promise.resolve(structuredClone(this.scriptlets))
  }

  addCustomScriptlet(scriptlet: Scriptlet) {
    this.methodCalled('addCustomScriptlet', structuredClone(scriptlet))
    return Promise.resolve(this.scriptletResult)
  }

  updateCustomScriptlet(name: string, scriptlet: Scriptlet) {
    this.methodCalled(
        'updateCustomScriptlet', name, structuredClone(scriptlet))
    return Promise.resolve(this.scriptletResult)
  }

  removeCustomScriptlet(name: string) {
    this.methodCalled('removeCustomScriptlet', name)
    return Promise.resolve(BraveAdblockErrorCode.kOK)
  }

  addWebUiListener(eventName: string, callback: Function) {
    const callbacks = this.listeners.get(eventName) ?? []
    callbacks.push(callback)
    this.listeners.set(eventName, callbacks)
  }

  // Simulates the browser pushing an event.
  fireWebUiEvent(eventName: string, ...args: unknown[]) {
    for (const callback of this.listeners.get(eventName) ?? []) {
      callback(...args)
    }
  }
}

class TestDefaultBraveShieldsBrowserProxy extends TestBrowserProxy implements
    DefaultBraveShieldsBrowserProxy {
  adControlEnabled = true
  firstPartyCosmeticFilteringEnabled = false
  cookieControlType = 'block_third_party'
  fingerprintingControlType = 'default'
  httpsUpgradeControlType = 'block_third_party'
  noScriptEnabled = false
  forgetFirstPartyStorageEnabled = false
  contactInfoSaveFlag = true
  allowElementBlockerInPrivateMode = true
  hideBlockAllCookieToggle = false

  constructor() {
    super([
      'isAdControlEnabled',
      'setAdControlType',
      'isFirstPartyCosmeticFilteringEnabled',
      'setCosmeticFilteringControlType',
      'getCookieControlType',
      'setCookieControlType',
      'getFingerprintingControlType',
      'setFingerprintingControlType',
      'getFingerprintingBlockEnabled',
      'setFingerprintingBlockEnabled',
      'getHttpsUpgradeControlType',
      'setHttpsUpgradeControlType',
      'getNoScriptControlType',
      'setNoScriptControlType',
      'getForgetFirstPartyStorageEnabled',
      'setForgetFirstPartyStorageEnabled',
      'setContactInfoSaveFlag',
      'getContactInfo',
      'getAllowElementBlockerInPrivateModeEnabled',
      'setAllowElementBlockerInPrivateModeEnabled',
      'getHideBlockAllCookieTogle',
    ])
  }

  isAdControlEnabled() {
    this.methodCalled('isAdControlEnabled')
    return Promise.resolve(this.adControlEnabled)
  }

  setAdControlType(value: boolean) {
    this.methodCalled('setAdControlType', value)
  }

  isFirstPartyCosmeticFilteringEnabled() {
    this.methodCalled('isFirstPartyCosmeticFilteringEnabled')
    return Promise.resolve(this.firstPartyCosmeticFilteringEnabled)
  }

  setCosmeticFilteringControlType(value: string) {
    this.methodCalled('setCosmeticFilteringControlType', value)
  }

  getCookieControlType() {
    this.methodCalled('getCookieControlType')
    return Promise.resolve(this.cookieControlType)
  }

  setCookieControlType(value: string) {
    this.methodCalled('setCookieControlType', value)
  }

  getFingerprintingControlType() {
    this.methodCalled('getFingerprintingControlType')
    return Promise.resolve(this.fingerprintingControlType)
  }

  setFingerprintingControlType(value: string) {
    this.methodCalled('setFingerprintingControlType', value)
  }

  getFingerprintingBlockEnabled() {
    this.methodCalled('getFingerprintingBlockEnabled')
    return Promise.resolve(this.fingerprintingControlType !== 'allow')
  }

  setFingerprintingBlockEnabled(value: boolean) {
    this.methodCalled('setFingerprintingBlockEnabled', value)
  }

  getHttpsUpgradeControlType() {
    this.methodCalled('getHttpsUpgradeControlType')
    return Promise.resolve(this.httpsUpgradeControlType)
  }

  setHttpsUpgradeControlType(value: string) {
    this.methodCalled('setHttpsUpgradeControlType', value)
  }

  getNoScriptControlType() {
    this.methodCalled('getNoScriptControlType')
    return Promise.resolve(this.noScriptEnabled)
  }

  setNoScriptControlType(value: boolean) {
    this.methodCalled('setNoScriptControlType', value)
  }

  getForgetFirstPartyStorageEnabled() {
    this.methodCalled('getForgetFirstPartyStorageEnabled')
    return Promise.resolve(this.forgetFirstPartyStorageEnabled)
  }

  setForgetFirstPartyStorageEnabled(value: boolean) {
    this.methodCalled('setForgetFirstPartyStorageEnabled', value)
  }

  setContactInfoSaveFlag(value: boolean) {
    this.methodCalled('setContactInfoSaveFlag', value)
  }

  getContactInfo() {
    this.methodCalled('getContactInfo')
    return Promise.resolve(
        {contactInfo: null, contactInfoSaveFlag: this.contactInfoSaveFlag})
  }

  getAllowElementBlockerInPrivateModeEnabled() {
    this.methodCalled('getAllowElementBlockerInPrivateModeEnabled')
    return Promise.resolve(this.allowElementBlockerInPrivateMode)
  }

  setAllowElementBlockerInPrivateModeEnabled(value: boolean) {
    this.methodCalled('setAllowElementBlockerInPrivateModeEnabled', value)
  }

  getHideBlockAllCookieTogle() {
    this.methodCalled('getHideBlockAllCookieTogle')
    return Promise.resolve(this.hideBlockAllCookieToggle)
  }
}

let adblockProxy: TestBraveAdblockBrowserProxy
let shieldsProxy: TestDefaultBraveShieldsBrowserProxy

// Has to run before the elements are created, as they take their proxies on
// construction.
function installProxies() {
  adblockProxy = new TestBraveAdblockBrowserProxy()
  BraveAdblockBrowserProxyImpl.setInstance(adblockProxy)
  shieldsProxy = new TestDefaultBraveShieldsBrowserProxy()
  DefaultBraveShieldsBrowserProxyImpl.setInstance(shieldsProxy)
}

async function setUpPrefs(developerMode: boolean = false):
    Promise<TestPrefsBrowserProxy> {
  const keys: Array<[string, boolean]> = [
    ['brave.ad_block.developer_mode', developerMode],
    ['brave.shields.stats_badge_visible', true],
    ['brave.shields.adblock_only_mode_enabled', false],
    ['brave.google_login_default', true],
    ['brave.shields.fb_embed_default', true],
    ['brave.shields.twitter_embed_default', true],
    ['brave.shields.linkedin_embed_default', true],
  ]
  const proxy = new TestPrefsBrowserProxy(keys.map(([key, value]) => ({
    key,
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value,
  })))
  PrefsBrowserProxy.setInstance(proxy)
  PrefService.resetInstanceForTesting()
  await PrefService.getInstance().whenInitialized()
  return proxy
}

function getRoot(element: Element): ShadowRoot {
  const root = element.shadowRoot
  assertTrue(!!root, `<${element.localName}> has no shadow root`)
  return root
}

function getElement<T extends Element>(
    parent: ParentNode, selector: string): T {
  const element = parent.querySelector<T>(selector)
  assertTrue(!!element, `Missing element '${selector}'`)
  return element
}

type EditorElement = HTMLElementTagNameMap['adblock-scriptlet-editor']

function getText(element: Element): string {
  return (element.textContent ?? '').trim()
}

function fireValueChanged(element: Element, value: string) {
  element.dispatchEvent(new CustomEvent('value-changed', {detail: {value}}))
}

suite('BraveAdblockSubpage', () => {
  let prefsProxy: TestPrefsBrowserProxy
  let page: HTMLElementTagNameMap['adblock-subpage']

  setup(() => {
    document.body.replaceChildren()
    installProxies()
  })

  teardown(() => {
    document.body.replaceChildren()
  })

  async function createPage(developerMode: boolean = false) {
    prefsProxy = await setUpPrefs(developerMode)
    page = document.createElement('adblock-subpage')
    document.body.appendChild(page)
    await microtasksFinished()
  }

  function getFilterListCheckboxes() {
    return page.shadowRoot.querySelectorAll<CrCheckboxElement>(
        '.filter-list-item cr-checkbox')
  }

  function getUpdateButton() {
    return getElement<CrButtonElement>(
        page.shadowRoot, '.list-actions-box [class^="update-lists-"] cr-button')
  }

  function getUrlInput() {
    return getElement<CrInputElement>(page.shadowRoot, 'cr-input[type=url]')
  }

  function getAddButton() {
    return getElement<CrButtonElement>(
        page.shadowRoot, '.subscribe-url-form cr-button')
  }

  test('lists the regional filter lists', async () => {
    await createPage()
    assertDeepEquals(
        [false, true],
        Array.from(getFilterListCheckboxes()).map(box => box.checked))
  })

  test('enables a filter list when its checkbox is ticked', async () => {
    await createPage()
    getFilterListCheckboxes()[0]!.click()
    assertDeepEquals(
        ['uuid-a', true], await adblockProxy.whenCalled('enableFilterList'))
  })

  test('filters the lists by title and description', async () => {
    await createPage()
    const input = getElement<CrInputElement>(page.shadowRoot, 'cr-input')

    fireValueChanged(input, 'beta')
    await microtasksFinished()
    assertEquals(1, getFilterListCheckboxes().length)

    fireValueChanged(input, 'BLOCKS THINGS')
    await microtasksFinished()
    assertEquals(1, getFilterListCheckboxes().length)

    fireValueChanged(input, 'nothing matches this')
    await microtasksFinished()
    assertEquals(0, getFilterListCheckboxes().length)
  })

  test('expands the list on request', async () => {
    await createPage()
    const box = getElement<HTMLElement>(page.shadowRoot, '.filter-list-box')
    assertTrue(box.classList.contains('expanded-false'))

    getElement<CrButtonElement>(
        page.shadowRoot, '.list-actions-box > div:first-child cr-button')
        .click()
    await microtasksFinished()
    assertTrue(box.classList.contains('expanded-true'))
  })

  test('shows the progress of updating the lists', async () => {
    await createPage()
    const result = new PromiseResolver<boolean>()
    adblockProxy.updateFilterListsResult = result.promise

    getUpdateButton().click()
    await adblockProxy.whenCalled('updateFilterLists')
    await microtasksFinished()
    assertTrue(!!page.shadowRoot.querySelector('.update-lists-updating'))

    result.resolve(true)
    await microtasksFinished()
    assertTrue(!!page.shadowRoot.querySelector('.update-lists-updated'))
  })

  test('shows when updating the lists failed', async () => {
    await createPage()
    const result = new PromiseResolver<boolean>()
    adblockProxy.updateFilterListsResult = result.promise

    getUpdateButton().click()
    await adblockProxy.whenCalled('updateFilterLists')
    result.reject(false)
    await microtasksFinished()
    assertTrue(!!page.shadowRoot.querySelector('.update-lists-failed'))
  })

  test('subscribes to the entered URL and clears the input', async () => {
    await createPage()
    fireValueChanged(getUrlInput(), `  ${SUBSCRIPTION_URL}  `)
    await microtasksFinished()

    getAddButton().click()
    assertEquals(
        SUBSCRIPTION_URL, await adblockProxy.whenCalled('addSubscription'))
    await microtasksFinished()
    assertEquals('', getUrlInput().value)
  })

  test('subscribes when Enter is pressed in the URL input', async () => {
    await createPage()
    fireValueChanged(getUrlInput(), SUBSCRIPTION_URL)
    await microtasksFinished()

    getUrlInput().dispatchEvent(new KeyboardEvent('keyup', {keyCode: 13}))
    assertEquals(
        SUBSCRIPTION_URL, await adblockProxy.whenCalled('addSubscription'))
  })

  test('does not subscribe to an empty URL', async () => {
    await createPage()
    fireValueChanged(getUrlInput(), '   ')
    await microtasksFinished()

    getAddButton().click()
    await microtasksFinished()
    assertEquals(0, adblockProxy.getCallCount('addSubscription'))
  })

  test('toggles a subscription', async () => {
    await createPage()
    getElement<CrCheckboxElement>(
        page.shadowRoot, '.subscribe-url-item cr-checkbox')
        .click()
    assertDeepEquals(
        [SUBSCRIPTION_URL, false],
        await adblockProxy.whenCalled('setSubscriptionEnabled'))
  })

  test('flags a subscription that failed to download', async () => {
    adblockProxy.subscriptions = [createSubscription({
      last_update_attempt: 5,
      last_successful_update_attempt: 0,
    })]
    await createPage()
    const mark = getElement<HTMLElement>(
        page.shadowRoot, '.subscribe-url-item mark')
    assertEquals(
        loadTimeData.getString('adblockSubscribeUrlDownloadFailed'),
        getText(mark))
  })

  test('forwards the subscription menu actions', async () => {
    await createPage()
    const dropdown =
        getElement<HTMLElement>(page.shadowRoot, 'adblock-subscribe-dropdown')
    const actions: Array<[string, string]> = [
      ['update-subscription', 'updateSubscription'],
      ['view-subscription', 'viewSubscription'],
      ['delete-subscription', 'deleteSubscription'],
    ]
    for (const [event, message] of actions) {
      dropdown.dispatchEvent(new CustomEvent(event))
      assertEquals(
          SUBSCRIPTION_URL, await adblockProxy.whenCalled(message), message)
    }
  })

  test('updates the subscriptions when the browser pushes them', async () => {
    await createPage()
    adblockProxy.fireWebUiEvent('brave_adblock.onGetListSubscriptions', [
      createSubscription({title: 'First'}),
      createSubscription({title: 'Second'}),
    ])
    await microtasksFinished()
    assertEquals(
        2, page.shadowRoot.querySelectorAll('.subscribe-url-item-name').length)
  })

  test('saves custom filters typed into the editor', async () => {
    await createPage(/*developerMode=*/ true)
    const editor = getElement<HTMLElementTagNameMap['adblock-editor']>(
        page.shadowRoot, 'adblock-editor')
    const textarea =
        getElement<HTMLTextAreaElement>(editor.shadowRoot, 'textarea')
    assertEquals('example.com##.ad', textarea.value)

    textarea.value = 'example.org##.banner'
    textarea.dispatchEvent(new Event('input'))
    await microtasksFinished()
    getElement<CrButtonElement>(editor.shadowRoot, 'cr-button').click()
    assertEquals(
        'example.org##.banner',
        await adblockProxy.whenCalled('updateCustomFilters'))
  })

  test('shows custom filters pushed by the browser', async () => {
    await createPage(/*developerMode=*/ true)
    adblockProxy.fireWebUiEvent('brave_adblock.onCustomFiltersChanged', 'a##.b')
    await microtasksFinished()
    const editor = getElement<HTMLElementTagNameMap['adblock-editor']>(
        page.shadowRoot, 'adblock-editor')
    assertEquals(
        'a##.b', getElement<HTMLTextAreaElement>(editor.shadowRoot, 'textarea')
                     .value)
  })

  test('shows existing custom filters outside developer mode', async () => {
    await createPage()
    assertTrue(!!page.shadowRoot.querySelector('adblock-editor'))
  })

  test('hides empty custom filters outside developer mode', async () => {
    adblockProxy.customFilters = '  '
    await createPage()
    assertFalse(!!page.shadowRoot.querySelector('adblock-editor'))
  })

  test('shows the custom scriptlets that exist', async () => {
    adblockProxy.scriptlets = [createScriptlet('user-a.js', 'a')]
    await createPage()
    assertTrue(!!page.shadowRoot.querySelector('adblock-scriptlet-list'))
  })

  test('hides empty custom scriptlets outside developer mode', async () => {
    await createPage()
    assertFalse(!!page.shadowRoot.querySelector('adblock-scriptlet-list'))
  })

  test('reveals the empty custom sections in developer mode', async () => {
    adblockProxy.customFilters = ''
    await createPage()
    assertFalse(!!page.shadowRoot.querySelector('adblock-editor'))
    assertFalse(!!page.shadowRoot.querySelector('adblock-scriptlet-list'))

    prefsProxy.fakeApi.sendPrefChanges(
        [{key: 'brave.ad_block.developer_mode', value: true}])
    await microtasksFinished()
    assertTrue(!!page.shadowRoot.querySelector('adblock-editor'))
    assertTrue(!!page.shadowRoot.querySelector('adblock-scriptlet-list'))
  })
})

suite('BraveAdblockEditor', () => {
  let prefsProxy: TestPrefsBrowserProxy
  let editor: HTMLElementTagNameMap['adblock-editor']

  setup(() => {
    document.body.replaceChildren()
  })

  async function createEditor(developerMode: boolean, value: string = '') {
    prefsProxy = await setUpPrefs(developerMode)
    editor = document.createElement('adblock-editor')
    editor.value = value
    document.body.appendChild(editor)
    await microtasksFinished()
  }

  function getTextarea() {
    return getElement<HTMLTextAreaElement>(editor.shadowRoot, 'textarea')
  }

  test('shows its value', async () => {
    await createEditor(true, 'example.com##.ad')
    assertEquals('example.com##.ad', getTextarea().value)
  })

  test('is read-only until developer mode is on', async () => {
    await createEditor(false)
    assertTrue(getTextarea().disabled)
    assertTrue(
        getElement<CrButtonElement>(editor.shadowRoot, 'cr-button').disabled)

    prefsProxy.fakeApi.sendPrefChanges(
        [{key: 'brave.ad_block.developer_mode', value: true}])
    await microtasksFinished()
    assertFalse(getTextarea().disabled)
    assertFalse(
        getElement<CrButtonElement>(editor.shadowRoot, 'cr-button').disabled)
  })

  test('notifies of the typed text', async () => {
    await createEditor(true)
    const changed =
        eventToPromise<CustomEvent<{value: string}>>('value-changed', editor)
    getTextarea().value = 'typed'
    getTextarea().dispatchEvent(new Event('input'))
    assertEquals('typed', (await changed).detail.value)
  })

  test('fires save with the current text', async () => {
    await createEditor(true, 'saved')
    const saved = eventToPromise<CustomEvent<{value: string}>>('save', editor)
    getElement<CrButtonElement>(editor.shadowRoot, 'cr-button').click()
    assertEquals('saved', (await saved).detail.value)
  })
})

suite('BraveAdblockSubscribeDropdown', () => {
  let dropdown: HTMLElementTagNameMap['adblock-subscribe-dropdown']

  setup(async () => {
    document.body.replaceChildren()
    dropdown = document.createElement('adblock-subscribe-dropdown')
    document.body.appendChild(dropdown)
    await microtasksFinished()
  })

  function getMenu() {
    return getElement<CrActionMenuElement>(
        dropdown.shadowRoot, 'cr-action-menu')
  }

  async function openMenu() {
    getElement<CrIconButtonElement>(dropdown.shadowRoot, '.icon-more-vert')
        .click()
    await microtasksFinished()
    assertTrue(getMenu().getDialog().open)
  }

  test('opens its menu from the more button', async () => {
    assertFalse(getMenu().getDialog().open)
    await openMenu()
  })

  const items: Array<[string, string]> = [
    ['update-subscription', 'Update'],
    ['view-subscription', 'View'],
    ['delete-subscription', 'Delete'],
  ]
  items.forEach(([event, name], index) => {
    test(`${name} fires ${event} and closes the menu`, async () => {
      await openMenu()
      const fired = eventToPromise(event, dropdown)
      dropdown.shadowRoot
          .querySelectorAll<HTMLElement>('.dropdown-item')[index]!.click()
      await fired
      assertFalse(getMenu().getDialog().open)
    })
  })
})

suite('BraveAdblockScriptletList', () => {
  let list: HTMLElementTagNameMap['adblock-scriptlet-list']

  setup(() => {
    document.body.replaceChildren()
    // Deleting asks for confirmation unless this is set.
    loadTimeData.overrideValues({shouldExposeElementsForTesting: true})
    installProxies()
    adblockProxy.scriptlets =
        [createScriptlet('user-a.js', 'a'), createScriptlet('user-b.js', 'b')]
  })

  teardown(() => {
    document.body.replaceChildren()
  })

  async function createList(developerMode: boolean = true) {
    await setUpPrefs(developerMode)
    list = document.createElement('adblock-scriptlet-list')
    document.body.appendChild(list)
    await adblockProxy.whenCalled('getCustomScriptlets')
    await microtasksFinished()
  }

  function getNames() {
    return Array.from(list.shadowRoot.querySelectorAll('.scriptlet .label'))
        .map(label => getText(label))
  }

  function getButtons(id: string) {
    return list.shadowRoot.querySelectorAll<CrIconButtonElement>(`#${id}`)
  }

  test('lists the custom scriptlets', async () => {
    await createList()
    assertDeepEquals(['user-a.js', 'user-b.js'], getNames())
  })

  test('refreshes when the custom resources change', async () => {
    await createList()
    adblockProxy.scriptlets = [createScriptlet('user-c.js', 'c')]
    adblockProxy.fireWebUiEvent('brave_adblock.onCustomResourcesChanged')
    await microtasksFinished()
    assertDeepEquals(['user-c.js'], getNames())
  })

  test('disables editing outside developer mode', async () => {
    await createList(/*developerMode=*/ false)
    assertTrue(getElement<CrButtonElement>(
                   list.shadowRoot, '#add-custom-scriptlet')
                   .disabled)
    assertTrue(getButtons('edit')[0]!.disabled)
    assertTrue(getButtons('delete')[0]!.disabled)
  })

  test('opens an empty editor to add a scriptlet', async () => {
    await createList()
    assertFalse(!!list.shadowRoot.querySelector('adblock-scriptlet-editor'))

    getElement<CrButtonElement>(list.shadowRoot, '#add-custom-scriptlet')
        .click()
    await microtasksFinished()
    const editor = getElement<EditorElement>(
        list.shadowRoot, 'adblock-scriptlet-editor')
    assertEquals(
        '',
        getElement<CrInputElement>(editor.shadowRoot, '#scriptlet-name').value)
  })

  test('opens the editor on the scriptlet to edit', async () => {
    await createList()
    getButtons('edit')[1]!.click()
    await microtasksFinished()
    const editor = getElement<EditorElement>(
        list.shadowRoot, 'adblock-scriptlet-editor')
    assertEquals(
        'b',
        getElement<CrInputElement>(editor.shadowRoot, '#scriptlet-name').value)
  })

  test('removes the editor when it closes', async () => {
    await createList()
    getButtons('edit')[0]!.click()
    await microtasksFinished()
    const editor = getElement<EditorElement>(
        list.shadowRoot, 'adblock-scriptlet-editor')

    editor.dispatchEvent(new CustomEvent('close'))
    await microtasksFinished()
    assertFalse(!!list.shadowRoot.querySelector('adblock-scriptlet-editor'))
  })

  test('deletes the chosen scriptlet', async () => {
    await createList()
    getButtons('delete')[1]!.click()
    assertEquals(
        'user-b.js', await adblockProxy.whenCalled('removeCustomScriptlet'))
  })
})

suite('BraveAdblockScriptletEditor', () => {
  let editor: HTMLElementTagNameMap['adblock-scriptlet-editor']

  setup(() => {
    document.body.replaceChildren()
    installProxies()
  })

  teardown(() => {
    document.body.replaceChildren()
  })

  async function createEditor(scriptlet?: Scriptlet) {
    editor = document.createElement('adblock-scriptlet-editor')
    if (scriptlet) {
      editor.scriptlet = scriptlet
    }
    document.body.appendChild(editor)
    await microtasksFinished()
  }

  function getNameInput() {
    return getElement<CrInputElement>(editor.shadowRoot, '#scriptlet-name')
  }

  function getDialog() {
    return getElement<CrDialogElement>(editor.shadowRoot, '#dialog')
  }

  async function typeName(name: string) {
    const input = getNameInput()
    input.value = name
    input.dispatchEvent(new Event('input'))
    await microtasksFinished()
  }

  function typeContent(content: string) {
    const textarea =
        getElement<HTMLTextAreaElement>(editor.shadowRoot, '#scriptlet-content')
    textarea.value = content
    textarea.dispatchEvent(new Event('input'))
  }

  function click(id: string) {
    getElement<CrButtonElement>(editor.shadowRoot, id).click()
  }

  test('starts empty when adding', async () => {
    await createEditor()
    assertEquals('', getNameInput().value)
    assertEquals(
        loadTimeData.getString('adblockAddCustomScriptletDialogTitle'),
        getText(getElement<HTMLElement>(editor.shadowRoot, '[slot=title]')))
  })

  test('shows the name without the prefix and suffix when editing',
       async () => {
         await createEditor(createScriptlet('user-foo.js', 'x'))
         assertEquals('foo', getNameInput().value)
         assertEquals(
             loadTimeData.getString('adblockEditCustomScriptletDialogTitle'),
             getText(
                 getElement<HTMLElement>(editor.shadowRoot, '[slot=title]')))
       })

  test('flags an invalid name', async () => {
    await createEditor()
    await typeName('not valid!')
    assertTrue(getNameInput().invalid)
    assertEquals(
        loadTimeData.getString('adblockCustomScriptletInvalidNameError'),
        getNameInput().errorMessage)

    await typeName('valid-name')
    assertFalse(getNameInput().invalid)
  })

  test('does not save an invalid name', async () => {
    await createEditor()
    await typeName('not valid!')
    click('#save')
    await microtasksFinished()
    assertEquals(0, adblockProxy.getCallCount('addCustomScriptlet'))
    assertTrue(getDialog().open)
  })

  test('adds a new scriptlet and closes', async () => {
    await createEditor()
    await typeName('my-script')
    typeContent('console.log(1)')

    const closed = eventToPromise('close', editor)
    click('#save')
    const scriptlet = await adblockProxy.whenCalled('addCustomScriptlet')
    assertEquals('user-my-script.js', scriptlet.name)
    assertEquals('console.log(1)', scriptlet.content)
    await closed
    assertFalse(getDialog().open)
  })

  test('updates an existing scriptlet and closes', async () => {
    await createEditor(createScriptlet('user-foo.js', 'old'))
    await typeName('bar')

    const closed = eventToPromise('close', editor)
    click('#save')
    const [originalName, scriptlet] =
        await adblockProxy.whenCalled('updateCustomScriptlet')
    assertEquals('user-foo.js', originalName)
    assertEquals('user-bar.js', scriptlet.name)
    await closed
  })

  test('stays open and shows the error when the browser rejects', async () => {
    adblockProxy.scriptletResult = BraveAdblockErrorCode.kAlreadyExists
    await createEditor()
    await typeName('taken')

    click('#save')
    await adblockProxy.whenCalled('addCustomScriptlet')
    await microtasksFinished()
    assertTrue(getDialog().open)
    assertTrue(getNameInput().invalid)
    assertEquals(
        loadTimeData.getString('adblockCustomScriptletAlreadyExistsError'),
        getNameInput().errorMessage)
  })

  test('discards the edits on cancel', async () => {
    const scriptlet = createScriptlet('user-foo.js', '')
    scriptlet.content = 'original'
    await createEditor(scriptlet)
    typeContent('changed')
    assertEquals('changed', scriptlet.content)

    const closed = eventToPromise('close', editor)
    click('#cancel')
    await closed
    assertEquals('original', scriptlet.content)
  })
})

suite('BraveDefaultShieldsPage', () => {
  let page: HTMLElementTagNameMap['settings-default-brave-shields-page']

  setup(() => {
    document.body.replaceChildren()
    resetRouterForTesting()
    installProxies()
  })

  teardown(() => {
    document.body.replaceChildren()
  })

  async function createPage(
      flags: Record<string, boolean> = {}) {
    // Read once, when the element is created.
    loadTimeData.overrideValues({
      isHttpsByDefaultEnabled: true,
      showStrictFingerprintingMode: false,
      isForgetFirstPartyStorageFeatureEnabled: true,
      isBlockElementFeatureEnabled: true,
      ...flags,
    })
    await setUpPrefs()
    page = document.createElement('settings-default-brave-shields-page')
    document.body.appendChild(page)
    await shieldsProxy.whenCalled('getHideBlockAllCookieTogle')
    await microtasksFinished()
  }

  function getSelect(id: string) {
    return getElement<HTMLSelectElement>(page.shadowRoot, `#${id}`)
  }

  function getToggle(id: string) {
    return getElement<SettingsToggleButtonElement>(page.shadowRoot, `#${id}`)
  }

  function choose(id: string, value: string) {
    const select = getSelect(id)
    select.value = value
    select.dispatchEvent(new Event('change'))
  }

  test('shows blocking ads and trackers as standard by default', async () => {
    await createPage()
    assertEquals('block_third_party', getSelect('adControlType').value)
  })

  test('shows aggressive blocking when first party content is hidden',
       async () => {
         shieldsProxy.firstPartyCosmeticFilteringEnabled = true
         await createPage()
         assertEquals('block', getSelect('adControlType').value)
       })

  test('shows ads and trackers as allowed when blocking is off', async () => {
    shieldsProxy.adControlEnabled = false
    await createPage()
    assertEquals('allow', getSelect('adControlType').value)
  })

  test('sets the ad control type', async () => {
    await createPage()
    choose('adControlType', 'block')
    assertTrue(await shieldsProxy.whenCalled('setAdControlType'))
    assertEquals(
        'block',
        await shieldsProxy.whenCalled('setCosmeticFilteringControlType'))
  })

  test('turns ad blocking off when allowing', async () => {
    await createPage()
    choose('adControlType', 'allow')
    assertFalse(await shieldsProxy.whenCalled('setAdControlType'))
    assertEquals(
        'allow',
        await shieldsProxy.whenCalled('setCosmeticFilteringControlType'))
  })

  test('sets the cookie control type', async () => {
    await createPage()
    assertEquals('block_third_party', getSelect('cookieControlType').value)
    choose('cookieControlType', 'allow')
    assertEquals('allow', await shieldsProxy.whenCalled('setCookieControlType'))
  })

  test('offers blocking all cookies unless the browser hides it', async () => {
    await createPage()
    const values = () =>
        Array.from(getSelect('cookieControlType').options)
            .map(option => option.value)
    assertTrue(values().includes('block'))

    shieldsProxy.hideBlockAllCookieToggle = true
    webUIListenerCallback('brave-shields-settings-changed')
    await microtasksFinished()
    assertFalse(values().includes('block'))
  })

  test('sets the HTTPS upgrade control type', async () => {
    await createPage()
    assertEquals(
        'block_third_party', getSelect('httpsUpgradeControlType').value)
    choose('httpsUpgradeControlType', 'block')
    assertEquals(
        'block',
        await shieldsProxy.whenCalled('setHttpsUpgradeControlType'))
  })

  test('refreshes when the Shields settings change', async () => {
    await createPage()
    shieldsProxy.cookieControlType = 'allow'
    webUIListenerCallback('brave-shields-settings-changed')
    await microtasksFinished()
    assertEquals('allow', getSelect('cookieControlType').value)
  })

  test('sets the fingerprinting mode from the select', async () => {
    await createPage({showStrictFingerprintingMode: true})
    assertEquals('default', getSelect('fingerprintingSelectControlType').value)
    choose('fingerprintingSelectControlType', 'block')
    assertEquals(
        'block',
        await shieldsProxy.whenCalled('setFingerprintingControlType'))
  })

  test('toggles fingerprinting protection', async () => {
    shieldsProxy.fingerprintingControlType = 'allow'
    await createPage()
    const toggle = getToggle('fingerprintingToggleControlType')
    assertFalse(toggle.checked)

    toggle.click()
    assertTrue(await shieldsProxy.whenCalled('setFingerprintingBlockEnabled'))
  })

  test('toggles script blocking', async () => {
    await createPage()
    const toggle = getToggle('noScriptControlToggle')
    assertFalse(toggle.checked)

    toggle.click()
    assertTrue(await shieldsProxy.whenCalled('setNoScriptControlType'))
  })

  test('toggles forgetting first party storage', async () => {
    await createPage()
    getToggle('forgetFirstPartyStorageControlType').click()
    assertTrue(
        await shieldsProxy.whenCalled('setForgetFirstPartyStorageEnabled'))
  })

  test('toggles saving contact info', async () => {
    await createPage()
    const toggle = getToggle('setContactInfoSaveFlagToggle')
    assertTrue(toggle.checked)

    toggle.click()
    assertFalse(await shieldsProxy.whenCalled('setContactInfoSaveFlag'))
  })

  test('toggles the element blocker in private windows', async () => {
    await createPage()
    const toggle = getToggle('allowElementBlockerInPrivateModeToggle')
    assertTrue(toggle.checked)

    toggle.click()
    const value = await shieldsProxy.whenCalled(
        'setAllowElementBlockerInPrivateModeEnabled')
    assertFalse(value)
  })

  test('opens the content filters subpage', async () => {
    await createPage()
    getElement<HTMLElement>(page.shadowRoot, '#contentFiltersRow').click()
    assertEquals(routes.SHIELDS_ADBLOCK, Router.getInstance().currentRoute)
  })
})

suite('BraveShieldsPageIndex', () => {
  let index: HTMLElementTagNameMap['settings-shields-page-index']

  setup(() => {
    document.body.replaceChildren()
    resetRouterForTesting()
    installProxies()
  })

  teardown(() => {
    document.body.replaceChildren()
  })

  async function createIndex(adBlockOnlyMode: boolean = false) {
    loadTimeData.overrideValues({
      isAdBlockOnlyModeSupportedAndFeatureEnabled: adBlockOnlyMode,
      isHttpsByDefaultEnabled: true,
      showStrictFingerprintingMode: false,
      isForgetFirstPartyStorageFeatureEnabled: true,
      isBlockElementFeatureEnabled: true,
    })
    await setUpPrefs()
    Router.getInstance().navigateTo(routes.BASIC)
    index = document.createElement('settings-shields-page-index')
    document.body.appendChild(index)
    await microtasksFinished()
  }

  async function navigateTo(route: Route) {
    Router.getInstance().navigateTo(route)
    await microtasksFinished()
  }

  function isActive(id: string): boolean {
    return !!getElement<HTMLElement>(index.shadowRoot, 'cr-view-manager')
                 .querySelector(`#${id}.active[slot=view]`)
  }

  test('shows the Shields and social blocking views', async () => {
    await createIndex()
    await navigateTo(routes.SHIELDS)
    assertTrue(isActive('parent'))
    assertTrue(isActive('socialBlocking'))
    assertFalse(isActive('adblock'))
  })

  test('shows the content filters subpage on its own', async () => {
    await createIndex()
    await navigateTo(routes.SHIELDS_ADBLOCK)
    assertTrue(isActive('adblock'))
    assertFalse(isActive('parent'))
    assertFalse(isActive('socialBlocking'))
  })

  test('returns to the default views from the subpage', async () => {
    await createIndex()
    await navigateTo(routes.SHIELDS_ADBLOCK)
    await navigateTo(routes.SHIELDS)
    assertTrue(isActive('parent'))
    assertFalse(isActive('adblock'))
  })

  test('shows the Ad Block Only mode view when supported', async () => {
    await createIndex(/*adBlockOnlyMode=*/ true)
    await navigateTo(routes.SHIELDS)
    assertTrue(isActive('adBlockOnlyMode'))
  })

  test('hides the Ad Block Only mode view otherwise', async () => {
    await createIndex(/*adBlockOnlyMode=*/ false)
    await navigateTo(routes.SHIELDS)
    assertFalse(isActive('adBlockOnlyMode'))
  })
})

interface SiteSettingsPage {
  tag: string
  category: ContentSettingsTypes
  hasDefaultGroup: boolean
  readOnlyList: boolean
}

const siteSettingsPages: SiteSettingsPage[] = [
  {
    tag: 'site-settings-autoplay',
    category: ContentSettingsTypes.AUTOPLAY,
    hasDefaultGroup: true,
    readOnlyList: false,
  },
  {
    tag: 'site-settings-brave-ai',
    category: ContentSettingsTypes.BRAVE_OPEN_AI_CHAT,
    hasDefaultGroup: true,
    readOnlyList: true,
  },
  {
    tag: 'site-settings-cardano',
    category: ContentSettingsTypes.CARDANO,
    hasDefaultGroup: true,
    readOnlyList: true,
  },
  {
    tag: 'site-settings-ethereum',
    category: ContentSettingsTypes.ETHEREUM,
    hasDefaultGroup: true,
    readOnlyList: true,
  },
  {
    tag: 'site-settings-google',
    category: ContentSettingsTypes.GOOGLE_SIGN_IN,
    hasDefaultGroup: true,
    readOnlyList: false,
  },
  {
    tag: 'site-settings-shields',
    category: ContentSettingsTypes.BRAVE_SHIELDS,
    hasDefaultGroup: false,
    readOnlyList: false,
  },
  {
    tag: 'site-settings-solana',
    category: ContentSettingsTypes.SOLANA,
    hasDefaultGroup: true,
    readOnlyList: true,
  },
]

// Each Brave site settings page is a template that binds its category to the
// default setting and exceptions controls, so a mix-up would silently edit the
// wrong category.
suite('BraveSiteSettingsPages', () => {
  setup(async () => {
    document.body.replaceChildren()
    const proxy = new TestSiteSettingsBrowserProxy()
    proxy.setPrefs(createSiteSettingsPrefs([], []))
    SiteSettingsBrowserProxyImpl.setInstance(proxy)
    await setUpPrefs()
  })

  async function createPage(tag: string) {
    const page = document.createElement(tag)
    document.body.appendChild(page)
    await microtasksFinished()
    return getRoot(page)
  }

  for (const {tag, category, hasDefaultGroup, readOnlyList} of
           siteSettingsPages) {
    test(`${tag} binds its category`, async function() {
      if (!customElements.get(tag)) {
        // Not built into this configuration, e.g. without the wallet.
        this.skip()
      }
      const root = await createPage(tag)

      const exceptions = getElement<CategorySettingExceptionsElement>(
          root, 'category-setting-exceptions')
      assertEquals(category, exceptions.category)
      assertEquals(readOnlyList, exceptions.readOnlyList)

      const group =
          root.querySelector<SettingsCategoryDefaultRadioGroupElement>(
              'settings-category-default-radio-group')
      if (hasDefaultGroup) {
        assertTrue(!!group)
        assertEquals(category, group.category)
      } else {
        assertFalse(!!group)
      }
    })
  }
})
