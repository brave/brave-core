// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './ai_page_test-chromium.js'

// <if expr="enable_ai_chat">
import {webUIListenerCallback} from 'chrome://resources/js/cr.js'
import type {
  BraveLeoAssistantBrowserProxy,
  Route,
  SettingsToggleButtonElement,
} from 'chrome://settings/settings.js'
import {
  BraveLeoAssistantBrowserProxyImpl,
  loadTimeData,
  PrefService,
  PrefsBrowserProxy,
  Router,
  routes,
} from 'chrome://settings/settings.js'
import {
  assertDeepEquals,
  assertEquals,
  assertFalse,
  assertNotEquals,
  assertNull,
  assertTrue,
} from 'chrome://webui-test/chai_assert.js'
import {FakeChromeEvent} from 'chrome://webui-test/fake_chrome_event.js'
import {TestBrowserProxy} from 'chrome://webui-test/test_browser_proxy.js'
import {
  eventToPromise,
  microtasksFinished,
} from 'chrome://webui-test/test_util.js'

import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js'

// Brave's Leo assistant settings are Lit elements that talk to the browser
// through mojo. The suites below install a test proxy before creating the
// elements, which read the proxy instance when they are constructed.

// Mirrors `ai_chat::mojom::PremiumStatus`.
const PremiumStatus = {
  Unknown: 0,
  Inactive: 1,
  Active: 2,
  ActiveDisconnected: 3,
}

// Mirrors `ai_chat::mojom::OperationResult`.
const OperationResult = {
  Success: 0,
  InvalidUrl: 1,
}

// Mirrors `ollama::mojom::kOllamaEndpoint`.
const OLLAMA_ENDPOINT = 'http://localhost:11434/v1/chat/completions'

// Mirrors `ai_chat::mojom::kMaxMemoryRecordLength`.
const MAX_MEMORY_RECORD_LENGTH = 512

type TestModel =
    NonNullable<HTMLElementTagNameMap['model-config-ui']['modelItem']>

function makeModel(
    key: string, displayName: string,
    endpoint: string = 'https://example.com/v1'): TestModel {
  return {
    key,
    displayName,
    visionSupport: false,
    audioSupport: false,
    videoSupport: false,
    supportsTools: false,
    supportedCapabilities: [],
    isSuggestedModel: false,
    isNearModel: false,
    supportsPrivateInference: false,
    options: {
      customModelOptions: {
        modelRequestName: `${key}-request`,
        endpoint,
        contextSize: 2048,
        apiKey: 'secret',
        modelSystemPrompt: '',
        maxAssociatedContentLength: -1,
        longConversationWarningCharacterLimit: -1,
      },
    },
  }
}

class TestSettingsHelper extends TestBrowserProxy {
  premiumStatus = PremiumStatus.Unknown
  defaultModelKey = ''
  modelsWithSubtitles: Array<{model: TestModel, subtitle: string}> = []
  customModels: TestModel[] = []
  manageUrl = 'https://account.example.com'
  operationResult = OperationResult.Success

  constructor() {
    super([
      'getPremiumStatus',
      'getDefaultModelKey',
      'getModelsWithSubtitles',
      'getCustomModels',
      'getManageUrl',
      'setDefaultModelKey',
      'deleteCustomModel',
      'saveCustomModel',
      'addCustomModel',
    ])
  }

  getPremiumStatus() {
    this.methodCalled('getPremiumStatus')
    return Promise.resolve({status: this.premiumStatus, info: null})
  }

  getDefaultModelKey() {
    this.methodCalled('getDefaultModelKey')
    return Promise.resolve({key: this.defaultModelKey})
  }

  getModelsWithSubtitles() {
    this.methodCalled('getModelsWithSubtitles')
    return Promise.resolve({models: this.modelsWithSubtitles})
  }

  getCustomModels() {
    this.methodCalled('getCustomModels')
    return Promise.resolve({models: this.customModels})
  }

  getManageUrl() {
    this.methodCalled('getManageUrl')
    return Promise.resolve({url: this.manageUrl})
  }

  setDefaultModelKey(key: string) {
    this.methodCalled('setDefaultModelKey', key)
  }

  deleteCustomModel(index: number) {
    this.methodCalled('deleteCustomModel', index)
  }

  saveCustomModel(index: number, model: TestModel) {
    this.methodCalled('saveCustomModel', index, model)
    return Promise.resolve({result: this.operationResult})
  }

  addCustomModel(model: TestModel) {
    this.methodCalled('addCustomModel', model)
    return Promise.resolve({result: this.operationResult})
  }
}

interface Customizations {
  name: string
  job: string
  tone: string
  other: string
}

class TestCustomizationHandler extends TestBrowserProxy {
  customizations: Customizations = {name: '', job: '', tone: '', other: ''}
  memories: string[] = []

  constructor() {
    super([
      'getCustomizations',
      'setCustomizations',
      'getMemories',
      'addMemory',
      'editMemory',
      'deleteMemory',
      'deleteAllMemories',
    ])
  }

  getCustomizations() {
    this.methodCalled('getCustomizations')
    return Promise.resolve({customizations: this.customizations})
  }

  setCustomizations(customizations: Customizations) {
    this.methodCalled('setCustomizations', customizations)
    return Promise.resolve({error: null})
  }

  getMemories() {
    this.methodCalled('getMemories')
    return Promise.resolve({memories: this.memories})
  }

  addMemory(memory: string) {
    this.methodCalled('addMemory', memory)
    return Promise.resolve({error: null})
  }

  editMemory(oldMemory: string, newMemory: string) {
    this.methodCalled('editMemory', oldMemory, newMemory)
    return Promise.resolve({error: null})
  }

  deleteMemory(memory: string) {
    this.methodCalled('deleteMemory', memory)
  }

  deleteAllMemories() {
    this.methodCalled('deleteAllMemories')
  }
}

class TestLeoAssistantBrowserProxy extends TestBrowserProxy {
  settingsHelper = new TestSettingsHelper()
  callbackRouter = {
    onDefaultModelChanged: new FakeChromeEvent(),
    onModelListChanged: new FakeChromeEvent(),
  }
  customizationHandler = new TestCustomizationHandler()
  customizationCallbackRouter = {
    onCustomizationsChanged: new FakeChromeEvent(),
    onMemoriesChanged: new FakeChromeEvent(),
  }
  leoIconVisible = false
  ollamaConnected = false

  constructor() {
    super([
      'resetLeoData',
      'getLeoIconVisibility',
      'toggleLeoIcon',
      'checkOllamaConnection',
    ])
  }

  resetLeoData() {
    this.methodCalled('resetLeoData')
  }

  getLeoIconVisibility() {
    this.methodCalled('getLeoIconVisibility')
    return Promise.resolve(this.leoIconVisible)
  }

  toggleLeoIcon() {
    this.methodCalled('toggleLeoIcon')
  }

  checkOllamaConnection() {
    this.methodCalled('checkOllamaConnection')
    return Promise.resolve({connected: this.ollamaConnected})
  }

  getSettingsHelper() {
    return this.settingsHelper
  }

  getCallbackRouter() {
    return this.callbackRouter
  }

  getCustomizationSettingsHandler() {
    return this.customizationHandler
  }

  getCustomizationSettingsCallbackRouter() {
    return this.customizationCallbackRouter
  }
}

// The members of the Leo elements that the helpers below need.
interface LeoElement extends HTMLElement {
  updateComplete: Promise<boolean>
  shadowRoot: ShadowRoot
}

type LeoModelSelector = HTMLElementTagNameMap['leo-model-selector']
type ModelConfigForm = HTMLElementTagNameMap['model-config-ui']
type LeoIndexElement =
    HTMLElementTagNameMap['settings-brave-leo-assistant-page-index']

type SaveEvent = CustomEvent<{modelConfig: TestModel}>

const B = chrome.settingsPrivate.PrefType.BOOLEAN
const S = chrome.settingsPrivate.PrefType.STRING

// Prefs that the Leo elements read.
function getLeoPrefs(): chrome.settingsPrivate.PrefObject[] {
  const prefs: Array<[string, chrome.settingsPrivate.PrefType,
                      boolean | string]> = [
    ['brave.ai_chat.context_menu_enabled', B, true],
    ['brave.ai_chat.ollama_fetch_enabled', B, true],
    ['brave.ai_chat.storage_enabled', B, true],
    ['brave.ai_chat.tab_organization_enabled', B, true],
    ['brave.ai_chat.tab_organization_model_key', S, 'chat'],
    ['brave.ai_chat.tab_organization_send_page_content', B, false],
    ['brave.ai_chat.user_customization_enabled', B, true],
    ['brave.ai_chat.user_memory_enabled', B, true],
    ['brave.ai_chat.workspace_creation_enabled', B, true],
    ['brave.history_embeddings_enabled', B, true],
  ]
  return prefs.map(([key, type, value]) => ({key, type, value}))
}

// Resets the prefs, router and feature flags, and returns a fresh proxy.
async function resetLeoEnvironment(): Promise<TestLeoAssistantBrowserProxy> {
  PrefsBrowserProxy.setInstance(new TestPrefsBrowserProxy(getLeoPrefs()))
  PrefService.resetInstanceForTesting()
  await PrefService.getInstance().whenInitialized()
  loadTimeData.overrideValues({
    isLeoAssistantHistoryAllowed: true,
    isTabOrganizationFeatureEnabled: true,
    isHistoryEmbeddingsFeatureEnabled: true,
    isWorkspaceToolsFeatureEnabled: true,
  })
  Router.getInstance().navigateTo(routes.BASIC)
  document.body.replaceChildren()
  const proxy = new TestLeoAssistantBrowserProxy()
  // The test proxy only fakes the parts of the mojo interface that the Leo
  // elements use.
  BraveLeoAssistantBrowserProxyImpl.setInstance(
      proxy as unknown as BraveLeoAssistantBrowserProxy)
  return proxy
}

// Creates a Leo element, without attaching it.
function createLeoElement<K extends keyof HTMLElementTagNameMap>(
    tag: K): HTMLElementTagNameMap[K] {
  return document.createElement(tag)
}

// Lets the promises of the proxy resolve and the element render.
async function settled(element: LeoElement) {
  await microtasksFinished()
  await element.updateComplete
  await microtasksFinished()
}

async function attach<T extends LeoElement>(element: T): Promise<T> {
  document.body.appendChild(element)
  await settled(element)
  return element
}

// Leo's web component wrapper turns `@click`, `@input` and `@change` listeners
// into `onClick`-style props that the Svelte components call from their inner
// native controls, so events dispatched on the host never reach them. These
// helpers drive the inner controls, as a user would.
function getInnerControl<T extends HTMLElement = HTMLElement>(
    leo: HTMLElement, selector: string): T {
  const inner = leo.shadowRoot?.querySelector<T>(selector)
  assertTrue(!!inner, `no '${selector}' in <${leo.localName}>`)
  return inner
}

function clickLeo(leo: HTMLElement) {
  getInnerControl(leo, 'button').click()
}

// Types into a leo-input or leo-textarea, and commits the change if asked.
function typeLeo(leo: HTMLElement, value: string, commit: boolean = false) {
  const inner =
      getInnerControl<HTMLInputElement|HTMLTextAreaElement>(
          leo, 'input, textarea')
  inner.value = value
  inner.dispatchEvent(new Event('input', {bubbles: true, composed: true}))
  if (commit) {
    inner.dispatchEvent(new Event('change', {bubbles: true, composed: true}))
  }
}

function isLeoButtonDisabled(button: Element): boolean {
  return button.hasAttribute('isDisabled')
}

function queryAll<T extends HTMLElement = HTMLElement>(
    element: LeoElement, selector: string): T[] {
  return Array.from(element.shadowRoot.querySelectorAll<T>(selector))
}

function query<T extends HTMLElement = HTMLElement>(
    element: LeoElement, selector: string): T {
  const result = element.shadowRoot.querySelector<T>(selector)
  assertTrue(!!result, `couldn't find '${selector}'`)
  return result
}

// Replaces window.confirm, and records the messages it is asked with.
class ConfirmStub {
  private original_ = window.confirm
  private result_: boolean
  messages: string[] = []

  constructor(result: boolean) {
    this.result_ = result
    window.confirm = (message?: string) => {
      this.messages.push(message ?? '')
      return this.result_
    }
  }

  restore() {
    window.confirm = this.original_
  }
}

suite('BraveLeoPersonalization', () => {
  let proxy: TestLeoAssistantBrowserProxy
  let page: LeoElement
  let confirmStub: ConfirmStub|null = null

  setup(async function() {
    if (!customElements.get('brave-leo-personalization')) {
      this.skip()
    }
    proxy = await resetLeoEnvironment()
    proxy.settingsHelper.defaultModelKey = 'chat'
    proxy.settingsHelper.modelsWithSubtitles = [
      {model: makeModel('chat', 'Chat'), subtitle: ''},
      {model: makeModel('other', 'Other'), subtitle: ''},
    ]
  })

  teardown(() => {
    confirmStub?.restore()
    confirmStub = null
    Router.getInstance().resetRouteForTesting()
  })

  async function createPage() {
    page = await attach(
        createLeoElement('brave-leo-personalization'))
  }

  function getSelectors(): LeoModelSelector[] {
    return queryAll<LeoModelSelector>(page, 'leo-model-selector')
  }

  function getHistoryToggle(): SettingsToggleButtonElement {
    return query<SettingsToggleButtonElement>(
        page,
        'settings-toggle-button[pref-key="brave.ai_chat.storage_enabled"]')
  }

  test('model selector shows the default model and premium status',
       async () => {
    proxy.settingsHelper.defaultModelKey = 'other'
    proxy.settingsHelper.premiumStatus = PremiumStatus.Active
    await createPage()

    const selector = getSelectors()[0]!
    assertEquals('other', selector.selectedKey)
    assertEquals(2, selector.models.length)
    assertTrue(selector.isPremiumUser)
  })

  test('inactive subscriptions are not premium', async () => {
    proxy.settingsHelper.premiumStatus = PremiumStatus.Inactive
    await createPage()
    assertFalse(getSelectors()[0]!.isPremiumUser)
  })

  test('default model changes in the browser update the selector',
       async () => {
    await createPage()
    proxy.callbackRouter.onDefaultModelChanged.callListeners('other')
    await settled(page)
    assertEquals('other', getSelectors()[0]!.selectedKey)
  })

  test('model list changes in the browser refetch the models', async () => {
    await createPage()
    assertEquals(2, getSelectors()[0]!.models.length)

    proxy.settingsHelper.modelsWithSubtitles = [
      {model: makeModel('chat', 'Chat'), subtitle: ''},
    ]
    proxy.callbackRouter.onModelListChanged.callListeners([])
    await settled(page)
    assertEquals(1, getSelectors()[0]!.models.length)
  })

  test('choosing a default model tells the browser', async () => {
    await createPage()
    getSelectors()[0]!.dispatchEvent(
        new CustomEvent('model-changed', {detail: {value: 'other'}}))
    assertEquals('other', await proxy.settingsHelper.whenCalled(
                              'setDefaultModelKey'))
  })

  test('tab organisation model selector follows its feature pref',
       async () => {
    await createPage()
    assertEquals(2, getSelectors().length)

    PrefService.getInstance().setPrefValue(
        'brave.ai_chat.tab_organization_enabled', false)
    await settled(page)
    assertEquals(1, getSelectors().length)
  })

  test('tab organisation model selector needs the feature', async () => {
    loadTimeData.overrideValues({isTabOrganizationFeatureEnabled: false})
    await createPage()
    assertEquals(1, getSelectors().length)
  })

  test('choosing a tab organisation model writes its pref', async () => {
    await createPage()
    getSelectors()[1]!.dispatchEvent(
        new CustomEvent('model-changed', {detail: {value: 'other'}}))
    assertEquals(
        'other',
        PrefService.getInstance()
            .getPref<string>('brave.ai_chat.tab_organization_model_key')
            .value)
  })

  test('declining the confirmation keeps history on', async () => {
    confirmStub = new ConfirmStub(false)
    await createPage()
    const toggle = getHistoryToggle()
    assertTrue(toggle.checked)

    const changed = eventToPromise('settings-boolean-control-change', toggle)
    toggle.click()
    await changed
    await settled(page)
    assertEquals(1, confirmStub.messages.length)
    assertTrue(toggle.checked)
  })

  test('accepting the confirmation turns history off', async () => {
    confirmStub = new ConfirmStub(true)
    await createPage()
    const toggle = getHistoryToggle()

    const changed = eventToPromise('settings-boolean-control-change', toggle)
    toggle.click()
    await changed
    await settled(page)
    assertEquals(1, confirmStub.messages.length)
    assertFalse(toggle.checked)
  })

  test('turning history on does not ask for confirmation', async () => {
    PrefService.getInstance().setPrefValue(
        'brave.ai_chat.storage_enabled', false)
    confirmStub = new ConfirmStub(false)
    await createPage()
    const toggle = getHistoryToggle()
    assertFalse(toggle.checked)

    const changed = eventToPromise('settings-boolean-control-change', toggle)
    toggle.click()
    await changed
    await settled(page)
    assertEquals(0, confirmStub.messages.length)
    assertTrue(toggle.checked)
  })

  test('history toggle needs the feature', async () => {
    loadTimeData.overrideValues({isLeoAssistantHistoryAllowed: false})
    await createPage()
    assertNull(page.shadowRoot.querySelector(
        'settings-toggle-button[pref-key="brave.ai_chat.storage_enabled"]'))
  })

  test('customisation link opens the customisation page', async () => {
    await createPage()
    query(page, '#manageCustomization').click()
    assertEquals(
        routes.BRAVE_LEO_CUSTOMIZATION, Router.getInstance().getCurrentRoute())
  })
})

suite('BraveLeoAssistantPage', () => {
  let proxy: TestLeoAssistantBrowserProxy
  let page: LeoElement
  let confirmStub: ConfirmStub|null = null

  setup(async function() {
    if (!customElements.get('settings-brave-leo-assistant-page')) {
      this.skip()
    }
    proxy = await resetLeoEnvironment()
  })

  teardown(() => {
    confirmStub?.restore()
    confirmStub = null
    Router.getInstance().resetRouteForTesting()
  })

  async function createPage() {
    page = await attach(
        createLeoElement('settings-brave-leo-assistant-page'))
  }

  function getToolbarToggle(): SettingsToggleButtonElement {
    return query<SettingsToggleButtonElement>(
        page, 'settings-toggle-button:not([pref-key])')
  }

  function getManageAccountRow(): Element|null {
    return page.shadowRoot.querySelector('cr-link-row[external]')
  }

  test('toolbar toggle reflects the icon visibility', async () => {
    proxy.leoIconVisible = true
    await createPage()
    assertTrue(getToolbarToggle().checked)
  })

  test('toolbar toggle follows changes from the browser', async () => {
    await createPage()
    assertFalse(getToolbarToggle().checked)

    webUIListenerCallback('settings-brave-leo-assistant-changed', true)
    await settled(page)
    assertTrue(getToolbarToggle().checked)
  })

  test('toggling the toolbar icon tells the browser', async () => {
    await createPage()
    getToolbarToggle().click()
    await proxy.whenCalled('toggleLeoIcon')
  })

  test('manage account row is only shown to premium users', async () => {
    await createPage()
    assertNull(getManageAccountRow())

    proxy.settingsHelper.premiumStatus = PremiumStatus.Active
    window.dispatchEvent(new Event('focus'))
    await settled(page)
    assertTrue(!!getManageAccountRow())
  })

  test('premium users that are disconnected keep the manage row',
       async () => {
    proxy.settingsHelper.premiumStatus = PremiumStatus.ActiveDisconnected
    await createPage()
    assertTrue(!!getManageAccountRow())
  })

  test('autocomplete link opens the appearance settings', async () => {
    await createPage()
    query(page, 'cr-link-row:not([external])').click()
    assertEquals(routes.APPEARANCE, Router.getInstance().getCurrentRoute())
  })

  test('feature rows are shown when their features are enabled',
       async () => {
    await createPage()
    assertTrue(!!page.shadowRoot.querySelector('#workspaceCreationEnabled'))
    assertTrue(!!page.shadowRoot.querySelector(
        'settings-toggle-button[pref-key=' +
        '"brave.ai_chat.tab_organization_enabled"]'))
    assertTrue(!!page.shadowRoot.querySelector('.reset-leo'))
  })

  test('feature rows are hidden when their features are disabled',
       async () => {
    loadTimeData.overrideValues({
      isLeoAssistantHistoryAllowed: false,
      isTabOrganizationFeatureEnabled: false,
      isWorkspaceToolsFeatureEnabled: false,
    })
    await createPage()
    assertNull(page.shadowRoot.querySelector('#workspaceCreationEnabled'))
    assertNull(page.shadowRoot.querySelector(
            'settings-toggle-button[pref-key=' +
            '"brave.ai_chat.tab_organization_enabled"]'))
    assertNull(page.shadowRoot.querySelector('.reset-leo'))
  })

  test('resetting the assistant data asks for confirmation', async () => {
    confirmStub = new ConfirmStub(true)
    await createPage()
    query(page, '.reset-leo').click()
    await proxy.whenCalled('resetLeoData')
    assertEquals(1, confirmStub.messages.length)
  })

  test('declining the reset keeps the assistant data', async () => {
    confirmStub = new ConfirmStub(false)
    await createPage()
    query(page, '.reset-leo').click()
    await settled(page)
    assertEquals(1, confirmStub.messages.length)
    assertEquals(0, proxy.getCallCount('resetLeoData'))
  })
})

suite('BraveLeoAssistantPageIndex', () => {
  let index: LeoIndexElement

  setup(async function() {
    if (!customElements.get('settings-brave-leo-assistant-page-index')) {
      this.skip()
    }
    await resetLeoEnvironment()
    index = createLeoElement('settings-brave-leo-assistant-page-index')
    document.body.appendChild(index)
    await settled(index)
  })

  teardown(() => {
    Router.getInstance().resetRouteForTesting()
  })

  async function navigateTo(route: Route) {
    Router.getInstance().navigateTo(route)
    await settled(index)
  }

  function isActive(id: string): boolean {
    return !!index.$.viewManager.querySelector(`#${id}.active[slot=view]`)
  }

  test('shows the assistant, personalisation and models by default',
       async () => {
    await navigateTo(routes.BRAVE_LEO_ASSISTANT)
    assertTrue(isActive('assistant'))
    assertTrue(isActive('personalization'))
    assertTrue(isActive('model-list'))
    assertFalse(isActive('customization'))
    assertFalse(isActive('add-model'))
  })

  test('shows only the customisation page on its route', async () => {
    await navigateTo(routes.BRAVE_LEO_ASSISTANT)
    await navigateTo(routes.BRAVE_LEO_CUSTOMIZATION)
    assertTrue(isActive('customization'))
    assertFalse(isActive('assistant'))
    assertFalse(isActive('model-list'))
  })

  test('shows only the model form on the add model route', async () => {
    await navigateTo(routes.BRAVE_LEO_ASSISTANT)
    await navigateTo(routes.BRAVE_LEO_ADD_MODEL)
    assertTrue(isActive('add-model'))
    assertFalse(isActive('assistant'))
    assertFalse(isActive('model-list'))
  })

  test('returns to the default views from the other pages', async () => {
    await navigateTo(routes.BRAVE_LEO_ADD_MODEL)
    await navigateTo(routes.BRAVE_LEO_ASSISTANT)
    assertTrue(isActive('assistant'))
    assertFalse(isActive('add-model'))
  })
})

suite('BraveLeoCustomizationSubpage', () => {
  let proxy: TestLeoAssistantBrowserProxy
  let page: LeoElement

  setup(async function() {
    if (!customElements.get('leo-customization-subpage')) {
      this.skip()
    }
    proxy = await resetLeoEnvironment()
    proxy.customizationHandler.customizations =
        {name: 'Ada', job: 'Engineer', tone: 'Formal', other: 'Likes tea'}
  })

  teardown(() => {
    Router.getInstance().resetRouteForTesting()
  })

  async function createPage() {
    page = await attach(createLeoElement('leo-customization-subpage'))
  }

  function getInputs(): HTMLElement[] {
    return queryAll(page, '.leo-customization-form leo-input')
  }

  function getSaveButton(): HTMLElement {
    return query(page, '.leo-customization-form .actions leo-button')
  }

  async function typeInto(input: HTMLElement, value: string) {
    typeLeo(input, value)
    await settled(page)
  }

  test('form fields show the saved customisations', async () => {
    await createPage()
    assertDeepEquals(
        ['Ada', 'Engineer', 'Formal', 'Likes tea'],
        getInputs().map(input => input.getAttribute('value')))
  })

  test('form follows customisation changes in the browser', async () => {
    await createPage()
    proxy.customizationCallbackRouter.onCustomizationsChanged.callListeners(
        {name: 'Grace', job: 'Admiral', tone: 'Brisk', other: ''})
    await settled(page)
    assertDeepEquals(
        ['Grace', 'Admiral', 'Brisk', ''],
        getInputs().map(input => input.getAttribute('value')))
  })

  test('form is hidden when customisation is disabled', async () => {
    PrefService.getInstance().setPrefValue(
        'brave.ai_chat.user_customization_enabled', false)
    await createPage()
    assertEquals(0, getInputs().length)

    PrefService.getInstance().setPrefValue(
        'brave.ai_chat.user_customization_enabled', true)
    await settled(page)
    assertEquals(4, getInputs().length)
  })

  test('save is disabled until a field is edited', async () => {
    await createPage()
    assertTrue(isLeoButtonDisabled(getSaveButton()))

    await typeInto(getInputs()[0]!, 'Ada Lovelace')
    assertFalse(isLeoButtonDisabled(getSaveButton()))
  })

  test('over-long input disables save and shows an error', async () => {
    await createPage()
    const input = getInputs()[3]!
    assertFalse(input.hasAttribute('showErrors'))

    await typeInto(input, 'x'.repeat(MAX_MEMORY_RECORD_LENGTH + 1))
    assertTrue(input.hasAttribute('showErrors'))
    assertTrue(isLeoButtonDisabled(getSaveButton()))

    await typeInto(input, 'x'.repeat(MAX_MEMORY_RECORD_LENGTH))
    assertFalse(input.hasAttribute('showErrors'))
    assertFalse(isLeoButtonDisabled(getSaveButton()))
  })

  test('save sends every field and then disables the button', async () => {
    await createPage()
    const idleText = getSaveButton().textContent.trim()
    await typeInto(getInputs()[0]!, 'Ada Lovelace')
    await typeInto(getInputs()[2]!, 'Casual')

    clickLeo(getSaveButton())
    assertDeepEquals(
        {
          name: 'Ada Lovelace',
          job: 'Engineer',
          tone: 'Casual',
          other: 'Likes tea',
        },
        await proxy.customizationHandler.whenCalled('setCustomizations'))
    await settled(page)
    assertTrue(isLeoButtonDisabled(getSaveButton()))
    assertNotEquals(idleText, getSaveButton().textContent.trim())
  })

  test('editing after saving restores the save button', async () => {
    await createPage()
    await typeInto(getInputs()[0]!, 'Ada Lovelace')
    clickLeo(getSaveButton())
    await proxy.customizationHandler.whenCalled('setCustomizations')
    await settled(page)
    const savedText = getSaveButton().textContent.trim()

    await typeInto(getInputs()[1]!, 'Mathematician')
    assertFalse(isLeoButtonDisabled(getSaveButton()))
    assertNotEquals(savedText, getSaveButton().textContent.trim())
  })
})

suite('BraveLeoMemorySection', () => {
  let proxy: TestLeoAssistantBrowserProxy
  let section: LeoElement

  setup(async function() {
    if (!customElements.get('memory-section')) {
      this.skip()
    }
    proxy = await resetLeoEnvironment()
    proxy.customizationHandler.memories = ['apple', 'banana', 'cherry']
  })

  async function createSection() {
    section = await attach(createLeoElement('memory-section'))
  }

  function getMemories(): string[] {
    return queryAll(section, '.memory .label')
        .map(label => label.textContent.trim())
  }

  function getSearchInput(): HTMLElement {
    return query(section, '.search-container leo-input')
  }

  async function search(value: string) {
    typeLeo(getSearchInput(), value)
    await settled(section)
  }

  // Returns the edit or delete button of the row at `index`.
  function getRowButton(index: number, action: 'edit'|'delete'): HTMLElement {
    const row = queryAll(section, '.memory')[index]!
    return row.querySelectorAll<HTMLElement>('leo-button')[
        action === 'edit' ? 0 : 1]!
  }

  async function typeIntoDialog(value: string) {
    typeLeo(query(section, 'cr-dialog leo-input'), value)
    await settled(section)
  }

  test('lists the memories when memory is enabled', async () => {
    await createSection()
    assertDeepEquals(['apple', 'banana', 'cherry'], getMemories())
    assertNull(section.shadowRoot.querySelector('.empty-memories-title'))
  })

  test('hides the list when memory is disabled', async () => {
    PrefService.getInstance().setPrefValue(
        'brave.ai_chat.user_memory_enabled', false)
    await createSection()
    assertNull(section.shadowRoot.querySelector('.list-container'))

    PrefService.getInstance().setPrefValue(
        'brave.ai_chat.user_memory_enabled', true)
    await settled(section)
    assertTrue(!!section.shadowRoot.querySelector('.list-container'))
  })

  test('shows an empty state without memories', async () => {
    proxy.customizationHandler.memories = []
    await createSection()
    assertEquals(0, getMemories().length)
    assertTrue(!!section.shadowRoot.querySelector('.empty-memories-title'))
    assertTrue(getSearchInput().hasAttribute('disabled'))
  })

  test('list follows memory changes in the browser', async () => {
    await createSection()
    proxy.customizationCallbackRouter.onMemoriesChanged.callListeners(
        ['durian'])
    await settled(section)
    assertDeepEquals(['durian'], getMemories())
  })

  test('search filters the list case-insensitively', async () => {
    await createSection()
    await search('AN')
    assertDeepEquals(['banana'], getMemories())
  })

  test('search without matches offers to clear it', async () => {
    await createSection()
    await search('zzz')
    assertEquals(0, getMemories().length)
    assertTrue(!!section.shadowRoot.querySelector('.no-results-title'))

    query(section, '.clear-search-link').click()
    await settled(section)
    assertDeepEquals(['apple', 'banana', 'cherry'], getMemories())
  })

  test('add dialog saves the trimmed memory', async () => {
    await createSection()
    clickLeo(query(section, '.action-box .action-button'))
    await settled(section)
    const saveButton = query(section, '#memoryDialog .action-button')
    assertTrue(isLeoButtonDisabled(saveButton))

    await typeIntoDialog('  durian  ')
    assertFalse(isLeoButtonDisabled(saveButton))
    clickLeo(saveButton)
    assertEquals('durian', await proxy.customizationHandler.whenCalled(
                               'addMemory'))
    await settled(section)
    assertNull(section.shadowRoot.querySelector('#memoryDialog'))
  })

  test('add dialog does not accept an over-long memory', async () => {
    await createSection()
    clickLeo(query(section, '.action-box .action-button'))
    await settled(section)
    await typeIntoDialog('x'.repeat(MAX_MEMORY_RECORD_LENGTH + 1))
    assertTrue(
        isLeoButtonDisabled(query(section, '#memoryDialog .action-button')))
  })

  test('edit dialog starts with the memory and saves the change',
       async () => {
    await createSection()
    clickLeo(getRowButton(1, 'edit'))
    await settled(section)
    assertEquals(
        'banana', query(section, '#memoryDialog leo-input')
                      .getAttribute('value'))

    await typeIntoDialog('blueberry')
    clickLeo(query(section, '#memoryDialog .action-button'))
    assertDeepEquals(
        ['banana', 'blueberry'],
        await proxy.customizationHandler.whenCalled('editMemory'))
  })

  test('deleting a memory asks first and then deletes it', async () => {
    await createSection()
    clickLeo(getRowButton(2, 'delete'))
    await settled(section)
    assertEquals(0, proxy.customizationHandler.getCallCount('deleteMemory'))

    clickLeo(query(section, 'cr-dialog .delete-button'))
    assertEquals('cherry', await proxy.customizationHandler.whenCalled(
                               'deleteMemory'))
    await settled(section)
    assertNull(section.shadowRoot.querySelector('cr-dialog'))
  })

  test('cancelling the delete dialog keeps the memory', async () => {
    await createSection()
    clickLeo(getRowButton(0, 'delete'))
    await settled(section)

    clickLeo(query(section, 'cr-dialog leo-button:not(.delete-button)'))
    await settled(section)
    assertNull(section.shadowRoot.querySelector('cr-dialog'))
    assertEquals(0, proxy.customizationHandler.getCallCount('deleteMemory'))
  })

  test('rows of a filtered list act on the memory they show', async () => {
    await createSection()
    await search('banana')
    clickLeo(getRowButton(0, 'delete'))
    await settled(section)
    clickLeo(query(section, 'cr-dialog .delete-button'))
    assertEquals('banana', await proxy.customizationHandler.whenCalled(
                               'deleteMemory'))
  })

  test('delete all asks first and then deletes every memory', async () => {
    await createSection()
    clickLeo(query(section, '.action-box .delete-button'))
    await settled(section)
    assertEquals(
        0, proxy.customizationHandler.getCallCount('deleteAllMemories'))

    clickLeo(query(section, '#deleteAllDialog .delete-button'))
    await proxy.customizationHandler.whenCalled('deleteAllMemories')
  })
})

suite('BraveLeoModelList', () => {
  let proxy: TestLeoAssistantBrowserProxy
  let section: LeoElement
  let confirmStub: ConfirmStub|null = null

  setup(async function() {
    if (!customElements.get('model-list-section')) {
      this.skip()
    }
    proxy = await resetLeoEnvironment()
    proxy.settingsHelper.customModels =
        [makeModel('first', 'First'), makeModel('second', 'Second')]
  })

  teardown(() => {
    confirmStub?.restore()
    confirmStub = null
    Router.getInstance().resetRouteForTesting()
  })

  async function createSection() {
    section = await attach(createLeoElement('model-list-section'))
  }

  function getRows(): HTMLElement[] {
    return queryAll(section, '.model')
  }

  function getRowNames(): string[] {
    return getRows().map(
        row => row.querySelector('.model-text .label')!.textContent.trim())
  }

  function getRowButtons(index: number): HTMLElement[] {
    return Array.from(
        getRows()[index]!.querySelectorAll<HTMLElement>('cr-icon-button'))
  }

  test('lists the custom models', async () => {
    await createSection()
    assertDeepEquals(['First', 'Second'], getRowNames())
    assertNull(section.shadowRoot.querySelector('leo-alert'))
  })

  test('shows a hint without custom models', async () => {
    proxy.settingsHelper.customModels = []
    await createSection()
    assertEquals(0, getRows().length)
    assertTrue(!!section.shadowRoot.querySelector('leo-alert'))
  })

  test('list follows model list changes in the browser', async () => {
    await createSection()
    proxy.callbackRouter.onModelListChanged.callListeners(
        [makeModel('third', 'Third')])
    await settled(section)
    assertDeepEquals(['Third'], getRowNames())
  })

  test('add button opens the model form', async () => {
    await createSection()
    clickLeo(query(section, '#addNewModel'))
    assertEquals(
        routes.BRAVE_LEO_ADD_MODEL, Router.getInstance().getCurrentRoute())
    assertNull(Router.getInstance().getQueryParameters().get('index'))
  })

  test('edit button opens the model form for that model', async () => {
    await createSection()
    getRowButtons(1)[0]!.click()
    assertEquals(
        routes.BRAVE_LEO_ADD_MODEL, Router.getInstance().getCurrentRoute())
    assertEquals('1', Router.getInstance().getQueryParameters().get('index'))
  })

  test('delete button deletes the model once confirmed', async () => {
    confirmStub = new ConfirmStub(true)
    await createSection()
    getRowButtons(1)[1]!.click()
    assertEquals(1, await proxy.settingsHelper.whenCalled('deleteCustomModel'))
    assertEquals(1, confirmStub.messages.length)
  })

  test('declining the confirmation keeps the model', async () => {
    confirmStub = new ConfirmStub(false)
    await createSection()
    getRowButtons(0)[1]!.click()
    await settled(section)
    assertEquals(1, confirmStub.messages.length)
    assertEquals(0, proxy.settingsHelper.getCallCount('deleteCustomModel'))
  })

  test('Ollama sync toggle needs a connection to Ollama', async () => {
    await createSection()
    assertNull(section.shadowRoot.querySelector('.ollama-toggle'))

    proxy.ollamaConnected = true
    document.body.replaceChildren()
    await createSection()
    assertTrue(!!section.shadowRoot.querySelector('.ollama-toggle'))
  })

  test('models synced from Ollama cannot be deleted', async () => {
    proxy.ollamaConnected = true
    proxy.settingsHelper.customModels = [
      makeModel('mine', 'Mine'),
      makeModel('synced', 'Synced', OLLAMA_ENDPOINT),
    ]
    await createSection()
    assertEquals(2, getRowButtons(0).length)
    assertEquals(1, getRowButtons(1).length)
    assertTrue(!!getRows()[1]!.querySelector('.model-icon'))
    assertNull(getRows()[0]!.querySelector('.model-icon'))
  })

  test('Ollama models can be deleted when sync is off', async () => {
    proxy.ollamaConnected = true
    proxy.settingsHelper.customModels =
        [makeModel('synced', 'Synced', OLLAMA_ENDPOINT)]
    await createSection()
    assertEquals(1, getRowButtons(0).length)

    PrefService.getInstance().setPrefValue(
        'brave.ai_chat.ollama_fetch_enabled', false)
    await settled(section)
    assertEquals(2, getRowButtons(0).length)
  })
})

suite('BraveLeoModelConfigUi', () => {
  let form: ModelConfigForm

  setup(async function() {
    if (!customElements.get('model-config-ui')) {
      this.skip()
    }
    await resetLeoEnvironment()
  })

  async function createForm(model: TestModel|null = null) {
    form = createLeoElement('model-config-ui')
    form.modelItem = model
    await attach(form)
  }

  function getInputs(): HTMLElement[] {
    return queryAll(form, 'leo-input')
  }

  function getSaveButton(): HTMLElement {
    return queryAll(form, '.actions-container leo-button')[0]!
  }

  function getCancelButton(): HTMLElement {
    return queryAll(form, '.actions-container leo-button')[1]!
  }

  async function change(element: HTMLElement, value: string) {
    typeLeo(element, value, /*commit=*/ true)
    await settled(form)
  }

  // Fills in the three required fields.
  async function fillRequiredFields() {
    const [label, requestName, endpoint] = getInputs()
    await change(label!, 'My model')
    await change(requestName!, 'my-model')
    await change(endpoint!, 'https://example.com/v1')
  }

  test('save is disabled until the required fields are filled', async () => {
    await createForm()
    assertTrue(isLeoButtonDisabled(getSaveButton()))

    const [label, requestName, endpoint] = getInputs()
    await change(label!, 'My model')
    assertTrue(isLeoButtonDisabled(getSaveButton()))
    await change(requestName!, 'my-model')
    assertTrue(isLeoButtonDisabled(getSaveButton()))
    await change(endpoint!, 'https://example.com/v1')
    assertFalse(isLeoButtonDisabled(getSaveButton()))
  })

  test('save is disabled for an invalid endpoint', async () => {
    await createForm()
    await fillRequiredFields()
    assertFalse(isLeoButtonDisabled(getSaveButton()))

    form.isUrlInvalid = true
    form.invalidUrlErrorMessage = 'Invalid endpoint'
    await settled(form)
    assertTrue(isLeoButtonDisabled(getSaveButton()))
    assertTrue(getInputs()[2]!.hasAttribute('showErrors'))
  })

  test('editing a model shows its settings', async () => {
    await createForm(makeModel('first', 'First'))
    const inputs = getInputs()
    assertEquals('First', inputs[0]!.getAttribute('value'))
    assertEquals('first-request', inputs[1]!.getAttribute('value'))
    assertEquals('https://example.com/v1', inputs[2]!.getAttribute('value'))
    assertEquals('2048', inputs[3]!.getAttribute('value'))
    assertEquals('secret', inputs[4]!.getAttribute('value'))
    assertFalse(isLeoButtonDisabled(getSaveButton()))
  })

  test('the save button is labelled differently when editing', async () => {
    await createForm()
    const addLabel = getSaveButton().textContent.trim()
    document.body.replaceChildren()
    await createForm(makeModel('first', 'First'))
    assertNotEquals(addLabel, getSaveButton().textContent.trim())
  })

  test('saving a new model sends the entered settings', async () => {
    await createForm()
    await fillRequiredFields()
    await change(getInputs()[3]!, '4096')
    await change(getInputs()[4]!, 'key-123')
    const [vision, tools] = queryAll(form, 'leo-toggle')
    clickLeo(vision!)
    clickLeo(tools!)
    await change(query(form, 'leo-textarea'), 'Be brief.')

    const saved = eventToPromise<SaveEvent>('save', form)
    clickLeo(getSaveButton())
    const options = (await saved).detail.modelConfig
    assertEquals('', options.key)
    assertEquals('My model', options.displayName)
    assertTrue(options.visionSupport)
    assertTrue(options.supportsTools)
    assertDeepEquals(
        {
          modelRequestName: 'my-model',
          endpoint: 'https://example.com/v1',
          contextSize: 4096,
          apiKey: 'key-123',
          modelSystemPrompt: 'Be brief.',
          maxAssociatedContentLength: -1,
          longConversationWarningCharacterLimit: -1,
        },
        options.options.customModelOptions)
  })

  test('saving an edited model keeps its key', async () => {
    await createForm(makeModel('first', 'First'))
    await change(getInputs()[0]!, 'Renamed')

    const saved = eventToPromise<SaveEvent>('save', form)
    clickLeo(getSaveButton())
    const modelConfig = (await saved).detail.modelConfig
    assertEquals('first', modelConfig.key)
    assertEquals('Renamed', modelConfig.displayName)
  })

  test('cancel closes the form', async () => {
    await createForm()
    const closed = eventToPromise('close', form)
    clickLeo(getCancelButton())
    await closed
  })

  test('system prompt shows an estimate of its tokens', async () => {
    await createForm()
    const note = query(form, '.inline-note')
    const before = note.textContent.trim()

    typeLeo(query(form, 'leo-textarea'), 'abcdefgh')
    await settled(form)
    assertNotEquals(before, note.textContent.trim())
    assertTrue(note.textContent.includes('2'))
  })
})

suite('BraveLeoModelConfigSubpage', () => {
  let proxy: TestLeoAssistantBrowserProxy
  let subpage: LeoElement

  setup(async function() {
    if (!customElements.get('model-config-subpage')) {
      this.skip()
    }
    proxy = await resetLeoEnvironment()
    proxy.settingsHelper.customModels =
        [makeModel('first', 'First'), makeModel('second', 'Second')]
    subpage = await attach(createLeoElement('model-config-subpage'))
  })

  teardown(() => {
    Router.getInstance().resetRouteForTesting()
  })

  async function openForm(params?: URLSearchParams) {
    Router.getInstance().navigateTo(routes.BRAVE_LEO_ADD_MODEL, params)
    await settled(subpage)
  }

  function getForm(): ModelConfigForm|null {
    return subpage.shadowRoot.querySelector<ModelConfigForm>('#model-config-ui')
  }

  test('form is not shown outside of its route', () => {
    assertNull(getForm())
  })

  test('add route shows an empty form', async () => {
    await openForm()
    const form = getForm()
    assertTrue(!!form)
    assertNull(form.modelItem)
  })

  test('edit route shows the form for the indexed model', async () => {
    await openForm(new URLSearchParams({index: '1'}))
    const form = getForm()
    assertTrue(!!form)
    assertEquals('second', form.modelItem?.key)
  })

  test('leaving the route removes the form', async () => {
    await openForm()
    assertTrue(!!getForm())

    Router.getInstance().navigateTo(routes.BRAVE_LEO_ASSISTANT)
    await settled(subpage)
    assertNull(getForm())
  })

  test('saving a new model adds it and returns to the assistant page',
       async () => {
    await openForm()
    const modelConfig = makeModel('', 'New')
    getForm()!.dispatchEvent(
        new CustomEvent('save', {detail: {modelConfig}}))

    assertEquals(modelConfig, await proxy.settingsHelper.whenCalled(
                                  'addCustomModel'))
    await settled(subpage)
    assertEquals(
        routes.BRAVE_LEO_ASSISTANT, Router.getInstance().getCurrentRoute())
    assertNull(getForm())
  })

  test('saving an edited model updates it at its index', async () => {
    await openForm(new URLSearchParams({index: '1'}))
    const modelConfig = makeModel('second', 'Renamed')
    getForm()!.dispatchEvent(
        new CustomEvent('save', {detail: {modelConfig}}))

    assertDeepEquals(
        [1, modelConfig],
        await proxy.settingsHelper.whenCalled('saveCustomModel'))
    await settled(subpage)
    assertEquals(
        routes.BRAVE_LEO_ASSISTANT, Router.getInstance().getCurrentRoute())
  })

  test('an invalid endpoint keeps the form open with an error', async () => {
    proxy.settingsHelper.operationResult = OperationResult.InvalidUrl
    await openForm()
    const form = getForm()!
    form.dispatchEvent(
        new CustomEvent('save', {detail: {modelConfig: makeModel('', 'New')}}))

    await proxy.settingsHelper.whenCalled('addCustomModel')
    await settled(subpage)
    assertEquals(
        routes.BRAVE_LEO_ADD_MODEL, Router.getInstance().getCurrentRoute())
    assertTrue(form.isUrlInvalid)
    assertNotEquals('', form.invalidUrlErrorMessage)
  })

  test('closing the form returns to the assistant page', async () => {
    await openForm()
    getForm()!.dispatchEvent(new CustomEvent('close'))
    await settled(subpage)
    assertEquals(
        routes.BRAVE_LEO_ASSISTANT, Router.getInstance().getCurrentRoute())
    assertNull(getForm())
  })
})
// </if>
