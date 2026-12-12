// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './search_engines_page_test-chromium.js'

import {webUIListenerCallback} from 'chrome://resources/js/cr.js'
import type {CrToastElement} from 'chrome://resources/cr_elements/cr_toast/cr_toast.js'
import type {
  BraveSearchEnginesPageBrowserProxy,
  SearchEngine,
} from 'chrome://settings/settings.js'
import {
  BraveSearchEnginesPageBrowserProxyImpl,
  ChoiceMadeLocation,
  loadTimeData,
  PrefService,
  PrefsBrowserProxy,
  resetRouterForTesting,
  Router,
  routes,
  SearchEnginesBrowserProxyImpl,
} from 'chrome://settings/settings.js'
import {
  assertDeepEquals,
  assertEquals,
  assertFalse,
  assertTrue,
} from 'chrome://webui-test/chai_assert.js'
import {TestBrowserProxy} from 'chrome://webui-test/test_browser_proxy.js'
import {
  eventToPromise,
  microtasksFinished,
} from 'chrome://webui-test/test_util.js'

import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js'
import {
  createSampleSearchEngine,
  engineId,
  TestSearchEnginesBrowserProxy,
} from './test_search_engines_browser_proxy.js'

const BRAVE_SEARCH_NAME = 'Brave Search'

// The list the dialogs are given: Brave Search (which the dialogs promote),
// then two other engines, the last of which is the default.
function createEngines(): SearchEngine[] {
  return [
    createSampleSearchEngine({
      id: engineId('db:0'),
      name: BRAVE_SEARCH_NAME,
      isPrepopulated: true,
    }),
    createSampleSearchEngine({id: engineId('db:1'), name: 'Engine B'}),
    createSampleSearchEngine(
        {id: engineId('db:2'), name: 'Engine C', default: true}),
  ]
}

type EngineListDialog =
    HTMLElementTagNameMap['settings-normal-search-engine-list-dialog']|
    HTMLElementTagNameMap['settings-private-search-engine-list-dialog']

function getBodyRadioButtons(dialog: EngineListDialog) {
  return dialog.shadowRoot.querySelectorAll<HTMLElement>(
      '.dialog-body cr-radio-button')
}

function getHeaderRadioButtons(dialog: EngineListDialog) {
  return dialog.shadowRoot.querySelectorAll<HTMLElement>(
      '.dialog-header cr-radio-button')
}

function getSearchEngineChangedDetail() {
  return {searchEngine: createEngines()[1]!}
}

class TestBraveSearchEnginesPageBrowserProxy extends TestBrowserProxy
    implements BraveSearchEnginesPageBrowserProxy {
  private engines_: SearchEngine[] = []

  constructor() {
    super(['getPrivateSearchEnginesList', 'setDefaultPrivateSearchEngine'])
  }

  setEngines(engines: SearchEngine[]) {
    this.engines_ = engines
  }

  getPrivateSearchEnginesList() {
    this.methodCalled('getPrivateSearchEnginesList')
    return Promise.resolve(this.engines_)
  }

  setDefaultPrivateSearchEngine(id: string) {
    this.methodCalled('setDefaultPrivateSearchEngine', id)
  }
}

// The Brave search engines page replaces Chromium's two-way bindings with
// events and route changes, and hides parts of itself depending on policy.
suite('BraveSearchEnginesPage', () => {
  const BOOLEAN = chrome.settingsPrivate.PrefType.BOOLEAN
  let page: HTMLElementTagNameMap['settings-brave-search-engines-page']
  let prefsProxy: TestPrefsBrowserProxy
  let browserProxy: TestBraveSearchEnginesPageBrowserProxy

  setup(async () => {
    document.body.replaceChildren()
    loadTimeData.overrideValues({isGuest: false})
    prefsProxy = new TestPrefsBrowserProxy([
      {
        key: 'default_search_provider_data.template_url_data',
        type: chrome.settingsPrivate.PrefType.DICTIONARY,
        value: {},
      },
      {key: 'search.suggest_enabled', type: BOOLEAN, value: true},
      {key: 'brave.web_discovery_enabled', type: BOOLEAN, value: false},
    ])
    PrefsBrowserProxy.setInstance(prefsProxy)
    PrefService.resetInstanceForTesting()
    await PrefService.getInstance().whenInitialized()
    resetRouterForTesting()
    Router.getInstance().navigateTo(routes.SEARCH)

    browserProxy = new TestBraveSearchEnginesPageBrowserProxy()
    browserProxy.setEngines(createEngines())
    BraveSearchEnginesPageBrowserProxyImpl.setInstance(browserProxy)
  })

  async function createPage() {
    page = document.createElement('settings-brave-search-engines-page')
    document.body.appendChild(page)
    await browserProxy.whenCalled('getPrivateSearchEnginesList')
    await microtasksFinished()
  }

  function getChangeButton() {
    return page.shadowRoot.querySelector<HTMLElement>(
        '#openPrivateDialogButton')
  }

  function getDialog() {
    return page.shadowRoot.querySelector(
        'settings-private-search-engine-list-dialog')
  }

  test('shows the default private search engine', async () => {
    await createPage()
    assertEquals(
        'Engine C',
        page.shadowRoot.querySelector('.search-engine-name')!.textContent
            .trim())
  })

  test('follows changes to the private search engines', async () => {
    await createPage()
    const engines = createEngines()
    engines[1]!.default = true
    engines[2]!.default = false
    webUIListenerCallback('private-search-engines-changed', engines)
    await microtasksFinished()
    assertEquals(
        'Engine B',
        page.shadowRoot.querySelector('.search-engine-name')!.textContent
            .trim())
  })

  test('hides the private search engine when the default is enforced',
       async () => {
         await createPage()
         assertTrue(!!getChangeButton())

         prefsProxy.fakeApi.sendPrefChanges([{
           key: 'default_search_provider_data.template_url_data',
           enforcement: chrome.settingsPrivate.Enforcement.ENFORCED,
         }])
         await microtasksFinished()
         assertEquals(null, getChangeButton())
       })

  test('hides the private search engine and suggestions in guest mode',
       async () => {
         loadTimeData.overrideValues({isGuest: true})
         await createPage()
         assertEquals(null, getChangeButton())
         assertEquals(
             null, page.shadowRoot.querySelector('#searchSuggestToggle'))
       })

  test('shows the search suggestions toggle', async () => {
    await createPage()
    const toggle = page.shadowRoot.querySelector('#searchSuggestToggle')
    assertTrue(!!toggle)
  })

  test('hides the web discovery toggle when it is enforced', async function() {
    await createPage()
    // The toggle is only built with web discovery.
    if (!page.shadowRoot.querySelector('#webDiscoveryEnabledExtension')) {
      this.skip()
    }

    prefsProxy.fakeApi.sendPrefChanges([{
      key: 'brave.web_discovery_enabled',
      enforcement: chrome.settingsPrivate.Enforcement.ENFORCED,
    }])
    await microtasksFinished()
    assertEquals(
        null, page.shadowRoot.querySelector('#webDiscoveryEnabledExtension'))
  })

  test('opens the dialog through the route and returns on close',
       async () => {
         await createPage()
         assertEquals(null, getDialog())

         getChangeButton()!.click()
         await microtasksFinished()
         assertEquals(
             routes.PRIVATE_SEARCH, Router.getInstance().getCurrentRoute())
         const dialog = getDialog()
         assertTrue(!!dialog)
         assertDeepEquals(createEngines(), dialog.searchEngines)

         const closed = eventToPromise('close', dialog)
         dialog.shadowRoot.querySelector<HTMLElement>('#cancelButton')!.click()
         await closed
         await microtasksFinished()
         assertEquals(routes.SEARCH, Router.getInstance().getCurrentRoute())
         assertEquals(null, getDialog())
       })

  test('confirms the private search engine choice with a toast', async () => {
    await createPage()
    getChangeButton()!.click()
    await microtasksFinished()

    const toast = page.shadowRoot.querySelector<CrToastElement>(
        '#confirmationToast')!
    assertFalse(toast.open)
    getDialog()!.fire(
        'private-search-engine-changed', getSearchEngineChangedDetail())
    await microtasksFinished()
    assertTrue(toast.open)
    assertTrue(toast.textContent.includes('Engine B'))
  })
})

suite('BravePrivateSearchEngineListDialog', () => {
  let dialog: HTMLElementTagNameMap['settings-private-search-engine-list-dialog']
  let browserProxy: TestBraveSearchEnginesPageBrowserProxy

  setup(() => {
    document.body.replaceChildren()
    loadTimeData.overrideValues(
        {isLocaleJapan: false, braveSearchEngineName: BRAVE_SEARCH_NAME})
    browserProxy = new TestBraveSearchEnginesPageBrowserProxy()
    BraveSearchEnginesPageBrowserProxyImpl.setInstance(browserProxy)
  })

  async function createDialog(engines: SearchEngine[]) {
    dialog = document.createElement('settings-private-search-engine-list-dialog')
    dialog.searchEngines = engines
    document.body.appendChild(dialog)
    await microtasksFinished()
  }

  test('selects the default engine', async () => {
    await createDialog(createEngines())
    for (const group of dialog.shadowRoot.querySelectorAll('cr-radio-group')) {
      assertEquals('db:2', group.selected)
    }
  })

  test('promotes Brave Search above the list', async () => {
    await createDialog(createEngines())
    const header = getHeaderRadioButtons(dialog)
    assertEquals(1, header.length)
    assertEquals('db:0', header[0]!.getAttribute('name'))
    // The promoted engine is not repeated in the list.
    const hidden = Array.from(getBodyRadioButtons(dialog))
                       .filter(button => button.hasAttribute('hidden'))
    assertEquals(1, hidden.length)
    assertEquals('db:0', hidden[0]!.getAttribute('name'))
  })

  test('does not promote Brave Search in Japan', async () => {
    loadTimeData.overrideValues({isLocaleJapan: true})
    await createDialog(createEngines())
    assertEquals(0, getHeaderRadioButtons(dialog).length)
  })

  test('sets the chosen engine as the private default', async () => {
    await createDialog(createEngines())
    getBodyRadioButtons(dialog)[1]!.click()
    await microtasksFinished()

    const changed = eventToPromise<CustomEvent<{searchEngine: SearchEngine}>>(
        'private-search-engine-changed', dialog)
    dialog.shadowRoot.querySelector<HTMLElement>('#setAsDefaultButton')!.click()
    const event = await changed
    assertEquals('db:1', event.detail.searchEngine.id)
    assertEquals('db:1', await browserProxy.whenCalled(
                             'setDefaultPrivateSearchEngine'))
    assertFalse(dialog.$.dialog.open)
  })

  test('cancelling changes nothing', async () => {
    await createDialog(createEngines())
    getBodyRadioButtons(dialog)[1]!.click()
    await microtasksFinished()

    dialog.shadowRoot.querySelector<HTMLElement>('#cancelButton')!.click()
    assertFalse(dialog.$.dialog.open)
    assertEquals(
        0, browserProxy.getCallCount('setDefaultPrivateSearchEngine'))
  })

  test('cannot set a default without engines', async () => {
    await createDialog([])
    assertTrue(dialog.shadowRoot.querySelector<HTMLButtonElement>(
                   '#setAsDefaultButton')!.disabled)
  })
})

suite('BraveNormalSearchEngineListDialog', () => {
  let dialog: HTMLElementTagNameMap['settings-normal-search-engine-list-dialog']
  let browserProxy: TestSearchEnginesBrowserProxy

  setup(() => {
    document.body.replaceChildren()
    loadTimeData.overrideValues(
        {isLocaleJapan: false, braveSearchEngineName: BRAVE_SEARCH_NAME})
    browserProxy = new TestSearchEnginesBrowserProxy()
    SearchEnginesBrowserProxyImpl.setInstance(browserProxy)
  })

  async function createDialog(engines: SearchEngine[]) {
    dialog = document.createElement('settings-normal-search-engine-list-dialog')
    dialog.searchEngines = engines
    document.body.appendChild(dialog)
    await browserProxy.whenCalled('getSaveGuestChoice')
    await microtasksFinished()
  }

  function getGuestCheckbox() {
    return dialog.shadowRoot.querySelector<HTMLElement>(
        '#saveGuestChoiceCheckbox')
  }

  test('normal dialog: selects the default engine', async () => {
    await createDialog(createEngines())
    for (const group of dialog.shadowRoot.querySelectorAll('cr-radio-group')) {
      assertEquals('db:2', group.selected)
    }
  })

  test('normal dialog: promotes Brave Search above the list', async () => {
    await createDialog(createEngines())
    const header = getHeaderRadioButtons(dialog)
    assertEquals(1, header.length)
    assertEquals('db:0', header[0]!.getAttribute('name'))
  })

  test('normal dialog: does not promote Brave Search in Japan', async () => {
    loadTimeData.overrideValues({isLocaleJapan: true})
    await createDialog(createEngines())
    assertEquals(0, getHeaderRadioButtons(dialog).length)
  })

  test('sets the chosen engine as the default', async () => {
    await createDialog(createEngines())
    getBodyRadioButtons(dialog)[1]!.click()
    await microtasksFinished()

    const changed = eventToPromise<CustomEvent<{searchEngine: SearchEngine}>>(
        'search-engine-changed', dialog)
    dialog.shadowRoot.querySelector<HTMLElement>('#setAsDefaultButton')!.click()
    const [id, location, saveGuestChoice] =
        await browserProxy.whenCalled('setDefaultSearchEngine')
    assertEquals('db:1', id)
    assertEquals(ChoiceMadeLocation.SEARCH_SETTINGS, location)
    assertEquals(null, saveGuestChoice)
    const event = await changed
    assertEquals('db:1', event.detail.searchEngine.id)
    assertFalse(dialog.$.dialog.open)
  })

  test('hides the guest checkbox when there is no guest choice', async () => {
    await createDialog(createEngines())
    assertEquals(null, getGuestCheckbox())
  })

  test('passes the guest choice on', async () => {
    browserProxy.setSaveGuestChoice(false)
    await createDialog(createEngines())
    const checkbox = getGuestCheckbox()
    assertTrue(!!checkbox)

    checkbox.click()
    await microtasksFinished()
    dialog.shadowRoot.querySelector<HTMLElement>('#setAsDefaultButton')!.click()
    const args = await browserProxy.whenCalled('setDefaultSearchEngine')
    assertEquals('db:2', args[0])
    assertTrue(args[2])
  })

  test('normal dialog: cancelling changes nothing', async () => {
    await createDialog(createEngines())
    dialog.shadowRoot.querySelector<HTMLElement>('#cancelButton')!.click()
    assertFalse(dialog.$.dialog.open)
    assertEquals(0, browserProxy.getCallCount('setDefaultSearchEngine'))
  })
})
