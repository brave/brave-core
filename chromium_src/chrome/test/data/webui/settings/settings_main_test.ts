// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './settings_main_test-chromium.js'

import {webUIListenerCallback} from 'chrome://resources/js/cr.js'
import {PromiseResolver} from 'chrome://resources/js/promise_resolver.js'
import type {
  BraveDefaultExtensionsBrowserProxy,
  // <if expr="enable_tor">
  BraveTorBrowserProxy,
  // </if>
  // <if expr="enable_brave_wallet">
  BraveWalletBrowserProxy,
  BraveWeb3DomainsBrowserProxy,
  // </if>
  // <if expr="enable_tor">
  BridgesCaptchaResponse,
  BridgesConfig,
  // </if>
  ExtensionV2,
  // <if expr="enable_brave_wallet">
  NetworkInfo,
  NetworksList,
  Route,
  // </if>
} from 'chrome://settings/settings.js'
import {
  BraveDefaultExtensionsBrowserProxyImpl,
  // <if expr="enable_tor">
  BraveTorBrowserProxyImpl,
  // </if>
  // <if expr="enable_brave_wallet">
  BraveWalletBrowserProxyImpl,
  BraveWeb3DomainsBrowserProxyImpl,
  // </if>
  loadTimeData,
  PrefService,
  PrefsBrowserProxy,
  // <if expr="enable_brave_wallet">
  resetRouterForTesting,
  // </if>
  Router,
  routes,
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
  // <if expr="enable_brave_wallet">
  whenCheck,
  // </if>
} from 'chrome://webui-test/test_util.js'

import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js'

// The parts of the Brave Origin elements the tests reach into.
interface OriginHandler {
  refreshPurchaseState(): Promise<{isPurchased: boolean}>
  getNeedsRestart(): Promise<{needsRestart: boolean}>
  getPolicyValue(key: string): Promise<{value: boolean|null}>
  setPolicyValue(key: string, value: boolean): Promise<{success: boolean}>
}

interface OriginToggle extends HTMLElement {
  policyKey: string
  inverted: boolean
  checked: boolean
  braveOriginHandler_: OriginHandler
  loadPolicyValue_(): Promise<void>
}

interface OriginPage extends HTMLElement {
  braveOriginHandler_: OriginHandler
  updateComplete: Promise<boolean>
  onResetToDefaultsClick_(): Promise<void>
}

class TestOriginHandler implements OriginHandler {
  isPurchased = true
  needsRestart = false
  policyValues = new Map<string, boolean>()
  setCalls: Array<{key: string, value: boolean}> = []

  refreshPurchaseState() {
    return Promise.resolve({isPurchased: this.isPurchased})
  }

  getNeedsRestart() {
    return Promise.resolve({needsRestart: this.needsRestart})
  }

  getPolicyValue(key: string) {
    return Promise.resolve({value: this.policyValues.get(key) ?? null})
  }

  setPolicyValue(key: string, value: boolean) {
    this.setCalls.push({key, value})
    this.policyValues.set(key, value)
    return Promise.resolve({success: true})
  }
}

// The Brave Origin page is Brave's own Lit element, so nothing upstream
// exercises it.
suite('BraveOriginPage', () => {
  let page: OriginPage
  let handler: TestOriginHandler

  async function createPage() {
    document.body.replaceChildren()
    page = document.createElement('settings-brave-origin-page') as unknown as
        OriginPage
    // The element binds the real handler when it is constructed.
    page.braveOriginHandler_ = handler
    document.body.appendChild(page)
    await settled()
  }

  // Let the handler's promises resolve and the page render.
  async function settled() {
    await microtasksFinished()
    await page.updateComplete
    await microtasksFinished()
  }

  function getToggles(): OriginToggle[] {
    return Array.from(page.shadowRoot!.querySelectorAll<OriginToggle>(
        'origin-toggle-button'))
  }

  function getToggle(id: string): OriginToggle {
    const toggle = page.shadowRoot!.querySelector<OriginToggle>(`#${id}`)
    assertTrue(!!toggle, `couldn't find #${id}`)
    return toggle
  }

  setup(() => {
    handler = new TestOriginHandler()
    // Branded builds are always purchased, without asking the handler.
    loadTimeData.overrideValues({isBraveOriginBrandedBuild: true})
  })

  test('the toggles are bound to their policies', async () => {
    await createPage()

    const p3a = getToggle('toggleP3AButton')
    assertEquals('BraveP3AEnabled', p3a.policyKey)
    assertFalse(p3a.inverted)

    const stats = getToggle('toggleStatsReportingButton')
    assertEquals('BraveStatsPingEnabled', stats.policyKey)
    assertFalse(stats.inverted)

    // <if expr="enable_brave_rewards">
    // The policy disables Rewards, so the toggle is inverted.
    const rewards = getToggle('toggleRewardsButton')
    assertEquals('BraveRewardsDisabled', rewards.policyKey)
    assertTrue(rewards.inverted)
    // </if>

    // <if expr="enable_ai_chat">
    assertEquals('BraveAIChatEnabled', getToggle('toggleLeoAiButton').policyKey)
    // </if>
  })

  test('every toggle names a policy', async () => {
    await createPage()
    const toggles = getToggles()
    assertTrue(toggles.length > 0)
    for (const toggle of toggles) {
      assertTrue(!!toggle.policyKey, `#${toggle.id} has no policy`)
    }
  })

  test('the onboarding is shown instead when not purchased', async () => {
    loadTimeData.overrideValues({isBraveOriginBrandedBuild: false})
    handler.isPurchased = false
    await createPage()

    assertTrue(
        !!page.shadowRoot!.querySelector('settings-brave-origin-onboarding'))
    assertEquals(0, getToggles().length)
  })

  test('the toggles are shown once purchased', async () => {
    loadTimeData.overrideValues({isBraveOriginBrandedBuild: false})
    handler.isPurchased = true
    await createPage()

    assertEquals(
        null,
        page.shadowRoot!.querySelector('settings-brave-origin-onboarding'))
    assertTrue(getToggles().length > 0)
  })

  test('the restart notice is only shown when a restart is needed',
       async () => {
         await createPage()
         assertEquals(null, page.shadowRoot!.querySelector('#needsRestart'))

         handler.needsRestart = true
         await createPage()
         assertTrue(!!page.shadowRoot!.querySelector('#needsRestart'))
         assertTrue(!!page.shadowRoot!.querySelector('#restartButton'))
       })

  test('reset to defaults turns off the enabled toggles', async () => {
    await createPage()

    // Reload the toggles from the test handler, so their state is known.
    // Non-inverted policies are on when true, inverted ones when false.
    handler.policyValues.set('BraveP3AEnabled', true)
    handler.policyValues.set('BraveStatsPingEnabled', false)
    // <if expr="enable_brave_rewards">
    handler.policyValues.set('BraveRewardsDisabled', false)
    // </if>
    for (const toggle of getToggles()) {
      toggle.braveOriginHandler_ = handler
      await toggle.loadPolicyValue_()
    }
    await settled()
    assertTrue(getToggle('toggleP3AButton').checked)
    assertFalse(getToggle('toggleStatsReportingButton').checked)

    handler.setCalls = []
    await page.onResetToDefaultsClick_()

    // Enabled toggles are turned off, accounting for inversion.
    const expected = [{key: 'BraveP3AEnabled', value: false}]
    // <if expr="enable_brave_rewards">
    expected.push({key: 'BraveRewardsDisabled', value: true})
    // </if>
    for (const call of expected) {
      assertTrue(
          handler.setCalls.some(
              (c) => c.key === call.key && c.value === call.value),
          `expected ${JSON.stringify(call)}`)
    }

    // Toggles that were already off are left alone.
    assertFalse(
        handler.setCalls.some((c) => c.key === 'BraveStatsPingEnabled'))

    // Nothing is turned on.
    const inverted = new Set(
        getToggles().filter((t) => t.inverted).map((t) => t.policyKey))
    for (const call of handler.setCalls) {
      assertEquals(inverted.has(call.key), call.value, call.key)
    }
    assertDeepEquals(false, handler.policyValues.get('BraveP3AEnabled'))
  })
})

// <if expr="enable_brave_wallet">
interface InputLike extends HTMLElement {
  value: string
  invalid: boolean
  readonly: boolean
}
// </if>

// <if expr="enable_brave_wallet or enable_tor">
interface DisableableElement extends HTMLElement {
  disabled: boolean
}
// </if>

interface ToggleLike extends HTMLElement {
  checked: boolean
  disabled: boolean
}

// <if expr="enable_brave_wallet">
interface MenuLike extends HTMLElement {
  close(): void
}
// </if>

// Takes the tag as a string, so that the result is not typed as the element
// class the tag is registered with: the Origin elements are reached through
// members that are private there.
function createByTag<T extends HTMLElement>(tag: string): T {
  return document.createElement(tag) as T
}

function query<T extends Element = HTMLElement>(
    element: HTMLElement, selector: string): T {
  const found = element.shadowRoot!.querySelector<T>(selector)
  assertTrue(!!found, `couldn't find ${selector}`)
  return found
}

function maybeQuery<T extends Element = HTMLElement>(
    element: HTMLElement, selector: string): T|null {
  return element.shadowRoot!.querySelector<T>(selector)
}

function queryAll<T extends Element = HTMLElement>(
    element: HTMLElement, selector: string): T[] {
  return Array.from(element.shadowRoot!.querySelectorAll<T>(selector))
}

// <if expr="enable_brave_wallet">
// Simulates the user typing into a cr-input.
function typeInto(input: InputLike, value: string) {
  input.value = value
  input.dispatchEvent(new Event('input'))
}
// </if>

// Simulates the user flipping a settings-toggle-button.
function flipToggle(toggle: ToggleLike, checked: boolean) {
  toggle.checked = checked
  toggle.dispatchEvent(new CustomEvent(
      'settings-boolean-control-change', {bubbles: true, composed: true}))
}

async function setUpPrefs(prefs: chrome.settingsPrivate.PrefObject[]):
    Promise<TestPrefsBrowserProxy> {
  const prefsProxy = new TestPrefsBrowserProxy(prefs)
  PrefsBrowserProxy.setInstance(prefsProxy)
  PrefService.resetInstanceForTesting()
  await PrefService.getInstance().whenInitialized()
  return prefsProxy
}

// <if expr="enable_tor">
// A 1x1 transparent GIF.
const TEST_CAPTCHA =
    'data:image/gif;base64,R0lGODlhAQABAAAAACH5BAEKAAEALAAAAAABAAEAAAICTAEAOw=='
// </if>

// <if expr="enable_brave_wallet">
// ---------------------------------------------------------------------------
// Wallet.

function makeNetwork(
    chainId: string, chainName: string, coin: number = 60): NetworkInfo {
  return {
    chainId,
    chainName,
    blockExplorerUrls: [],
    iconUrls: [],
    activeRpcEndpointIndex: 0,
    rpcUrls: [`https://rpc.${chainName.toLowerCase()}.example`],
    coin,
    is_eip1559: true,
    nativeCurrency: {symbol: 'ETH', name: 'Ether', decimals: 18},
  }
}

class TestWalletBrowserProxy extends TestBrowserProxy implements
    BraveWalletBrowserProxy {
  // 0x1 is the default and a known network, 0x5 is a custom one.
  networksList: NetworksList = {
    defaultNetwork: '0x1',
    networks: [makeNetwork('0x1', 'Mainnet'), makeNetwork('0x5', 'Custom')],
    knownNetworks: ['0x1'],
    customNetworks: ['0x5'],
    hiddenNetworks: [],
  }
  prepopulatedNetworks: NetworkInfo[] = []
  addChainResult: [boolean, string] = [true, '']
  bitcoinEnabled = false
  zcashEnabled = false
  cardanoEnabled = false
  polkadotEnabled = false
  zcashShieldedTxEnabled = false
  cardanoDAppSupportEnabled = false
  transactionSimulationsEnabled = false
  privateWindowsEnabled = false
  autoLockMinutes = 5

  constructor() {
    super([
      'resetWallet',
      'resetZCashSyncState',
      'resetTransactionInfo',
      'getNetworksList',
      'getPrepopulatedNetworksList',
      'removeChain',
      'resetChain',
      'addChain',
      'addHiddenNetwork',
      'removeHiddenNetwork',
      'setDefaultNetwork',
      'getAutoLockMinutes',
      'setWalletInPrivateWindowsEnabled',
    ])
  }

  resetWallet() {
    this.methodCalled('resetWallet')
  }

  resetZCashSyncState() {
    this.methodCalled('resetZCashSyncState')
  }

  resetTransactionInfo() {
    this.methodCalled('resetTransactionInfo')
  }

  getWeb3ProviderList() {
    return Promise.resolve('[]')
  }

  getSolanaProviderOptions() {
    return Promise.resolve([])
  }

  getCardanoProviderOptions() {
    return Promise.resolve([])
  }

  getTransactionSimulationOptInStatusOptions() {
    return Promise.resolve([])
  }

  isBitcoinEnabled() {
    return Promise.resolve(this.bitcoinEnabled)
  }

  isZCashEnabled() {
    return Promise.resolve(this.zcashEnabled)
  }

  isZCashShieldedTxEnabled() {
    return Promise.resolve(this.zcashShieldedTxEnabled)
  }

  isCardanoEnabled() {
    return Promise.resolve(this.cardanoEnabled)
  }

  isPolkadotEnabled() {
    return Promise.resolve(this.polkadotEnabled)
  }

  isCardanoDAppSupportEnabled() {
    return Promise.resolve(this.cardanoDAppSupportEnabled)
  }

  isTransactionSimulationsFeatureEnabled() {
    return Promise.resolve(this.transactionSimulationsEnabled)
  }

  getAutoLockMinutes() {
    this.methodCalled('getAutoLockMinutes')
    return Promise.resolve(this.autoLockMinutes)
  }

  getNetworksList(coin: number) {
    this.methodCalled('getNetworksList', coin)
    return Promise.resolve(this.networksList)
  }

  getPrepopulatedNetworksList() {
    this.methodCalled('getPrepopulatedNetworksList')
    return Promise.resolve(this.prepopulatedNetworks)
  }

  removeChain(chainId: string, coin: number) {
    this.methodCalled('removeChain', chainId, coin)
    return Promise.resolve(true)
  }

  resetChain(chainId: string, coin: number) {
    this.methodCalled('resetChain', chainId, coin)
    return Promise.resolve(true)
  }

  addChain(network: object) {
    this.methodCalled('addChain', network)
    return Promise.resolve(this.addChainResult)
  }

  addHiddenNetwork(chainId: string, coin: number) {
    this.methodCalled('addHiddenNetwork', chainId, coin)
    return Promise.resolve(true)
  }

  removeHiddenNetwork(chainId: string, coin: number) {
    this.methodCalled('removeHiddenNetwork', chainId, coin)
    return Promise.resolve(true)
  }

  setDefaultNetwork(chainId: string, coin: number) {
    this.methodCalled('setDefaultNetwork', chainId, coin)
    return Promise.resolve(true)
  }

  getWalletInPrivateWindowsEnabled() {
    return Promise.resolve(this.privateWindowsEnabled)
  }

  setWalletInPrivateWindowsEnabled(enabled: boolean) {
    this.methodCalled('setWalletInPrivateWindowsEnabled', enabled)
    return Promise.resolve(true)
  }
}

class TestWeb3DomainsBrowserProxy implements BraveWeb3DomainsBrowserProxy {
  getDecentralizedDnsResolveMethodList() {
    return Promise.resolve([])
  }

  getEnsOffchainResolveMethodList() {
    return Promise.resolve([])
  }
}

function walletPrefs(): chrome.settingsPrivate.PrefObject[] {
  const type = chrome.settingsPrivate.PrefType
  return [
    {key: 'brave.wallet.default_wallet2', type: type.NUMBER, value: 1},
    {key: 'brave.wallet.default_solana_wallet', type: type.NUMBER, value: 1},
    {key: 'brave.wallet.default_cardano_wallet', type: type.NUMBER, value: 1},
    {
      key: 'brave.wallet.default_base_currency',
      type: type.STRING,
      value: 'USD',
    },
    {
      key: 'brave.wallet.transaction_simulation_opt_in_status',
      type: type.NUMBER,
      value: 0,
    },
    {key: 'brave.wallet.nft_discovery_enabled', type: type.BOOLEAN,
     value: false},
    {key: 'brave.wallet.auto_lock_minutes', type: type.NUMBER, value: 5},
    {
      key: 'brave.unstoppable_domains.resolve_method',
      type: type.NUMBER,
      value: 1,
    },
    {key: 'brave.ens.resolve_method', type: type.NUMBER, value: 1},
    {key: 'brave.ens.offchain_resolve_method', type: type.NUMBER, value: 1},
    {key: 'brave.sns.resolve_method', type: type.NUMBER, value: 1},
  ]
}

suite('BraveWalletNetworksList', () => {
  let proxy: TestWalletBrowserProxy
  let list: HTMLElementTagNameMap['wallet-networks-list']
  let confirmResult: boolean
  const originalConfirm = window.confirm

  setup(function() {
    if (!customElements.get('wallet-networks-list')) {
      this.skip()
    }
    proxy = new TestWalletBrowserProxy()
    BraveWalletBrowserProxyImpl.setInstance(proxy)
    confirmResult = true
    window.confirm = () => confirmResult
  })

  teardown(() => {
    window.confirm = originalConfirm
  })

  async function createList(addNewAllowed: boolean = false, coin: number = 60) {
    document.body.replaceChildren()
    proxy.resetResolver('getNetworksList')
    list = document.createElement('wallet-networks-list')
    list.coin = coin
    list.addNewAllowed = addNewAllowed
    document.body.appendChild(list)
    await proxy.whenCalled('getNetworksList')
    await microtasksFinished()
  }

  async function openMenu(index: number): Promise<MenuLike> {
    queryAll(list, '.icon-more-vert')[index]!.click()
    await microtasksFinished()
    return query<MenuLike>(list, 'cr-action-menu')
  }

  test('requests the networks of its own coin', async () => {
    await createList(false, 501)
    assertEquals(501, await proxy.whenCalled('getNetworksList'))
  })

  test('shows a row per network', async () => {
    await createList()
    const rows = queryAll(list, '#networksList .settings-box')
    assertDeepEquals(
        ['chain-0x1', 'chain-0x5'],
        rows.map(row => row.getAttribute('data-test-chain-id')))
  })

  test('only offers adding a network when allowed', async () => {
    await createList(false)
    assertEquals(null, maybeQuery(list, 'cr-button'))

    await createList(true)
    assertTrue(!!maybeQuery(list, 'cr-button'))
  })

  test('the add dialog is shown, and removed once it closes', async () => {
    await createList(true)
    assertEquals(null, maybeQuery(list, 'add-wallet-network-dialog'))

    query(list, 'cr-button').click()
    await microtasksFinished()
    const dialog = query(list, 'add-wallet-network-dialog')

    proxy.resetResolver('getNetworksList')
    dialog.dispatchEvent(new CustomEvent('close'))
    await proxy.whenCalled('getNetworksList')
    await microtasksFinished()
    assertEquals(null, maybeQuery(list, 'add-wallet-network-dialog'))
  })

  test('double clicking a network edits it', async () => {
    await createList()
    const rows = queryAll(list, '#networksList > div')
    rows[1]!.dispatchEvent(new MouseEvent('dblclick', {bubbles: true}))
    await microtasksFinished()

    const dialog =
        query<HTMLElementTagNameMap['add-wallet-network-dialog']>(
            list, 'add-wallet-network-dialog')
    assertEquals('0x5', dialog.selected.chainId)
  })

  test('the default network cannot be hidden', async () => {
    await createList()
    const buttons = queryAll<DisableableElement>(list, '.hide-network-button')
    assertTrue(buttons[0]!.disabled)
    assertFalse(buttons[1]!.disabled)
  })

  test('hides a visible network', async () => {
    await createList()
    const buttons = queryAll<DisableableElement>(list, '.hide-network-button')
    assertTrue(buttons[1]!.classList.contains('icon-visibility'))

    buttons[1]!.click()
    assertDeepEquals(['0x5', 60], await proxy.whenCalled('addHiddenNetwork'))
    assertEquals(0, proxy.getCallCount('removeHiddenNetwork'))
  })

  test('shows a hidden network again', async () => {
    proxy.networksList.hiddenNetworks = ['0x5']
    await createList()
    const buttons = queryAll<DisableableElement>(list, '.hide-network-button')
    assertTrue(buttons[1]!.classList.contains('icon-visibility-off'))

    buttons[1]!.click()
    assertDeepEquals(['0x5', 60], await proxy.whenCalled('removeHiddenNetwork'))
    assertEquals(0, proxy.getCallCount('addHiddenNetwork'))
  })

  test('the menu of a custom network offers removing and defaulting',
       async () => {
         await createList()
         await openMenu(1)
         assertFalse(query(list, '#remove').hidden)
         assertTrue(query(list, '#reset').hidden)
         assertFalse(query(list, '#set-default').hidden)
       })

  test('the menu of the default network offers neither', async () => {
    await createList()
    await openMenu(0)
    assertTrue(query(list, '#remove').hidden)
    assertTrue(query(list, '#reset').hidden)
    assertTrue(query(list, '#set-default').hidden)
  })

  test('the menu of a customised known network offers a reset', async () => {
    proxy.networksList.customNetworks = ['0x1', '0x5']
    await createList()
    await openMenu(0)
    assertFalse(query(list, '#reset').hidden)

    query(list, '#reset').click()
    assertDeepEquals(['0x1', 60], await proxy.whenCalled('resetChain'))
  })

  test('sets a network as the default, then refreshes', async () => {
    await createList()
    await openMenu(1)

    proxy.resetResolver('getNetworksList')
    query(list, '#set-default').click()
    assertDeepEquals(['0x5', 60], await proxy.whenCalled('setDefaultNetwork'))
    await proxy.whenCalled('getNetworksList')
  })

  test('removes a network once confirmed', async () => {
    await createList()
    await openMenu(1)
    query(list, '#remove').click()
    assertDeepEquals(['0x5', 60], await proxy.whenCalled('removeChain'))
  })

  test('does not remove a network when not confirmed', async () => {
    confirmResult = false
    await createList()
    await openMenu(1)
    query(list, '#remove').click()
    await microtasksFinished()
    assertEquals(0, proxy.getCallCount('removeChain'))
  })
})

suite('BraveAddWalletNetworkDialog', () => {
  let proxy: TestWalletBrowserProxy
  let dialog: HTMLElementTagNameMap['add-wallet-network-dialog']
  let confirmResult: boolean
  const originalConfirm = window.confirm

  setup(function() {
    if (!customElements.get('add-wallet-network-dialog')) {
      this.skip()
    }
    proxy = new TestWalletBrowserProxy()
    BraveWalletBrowserProxyImpl.setInstance(proxy)
    confirmResult = true
    window.confirm = () => confirmResult
  })

  teardown(() => {
    window.confirm = originalConfirm
  })

  async function createDialog(
      options: {selected?: NetworkInfo, addNewAllowed?: boolean} = {}) {
    document.body.replaceChildren()
    dialog = document.createElement('add-wallet-network-dialog')
    dialog.coin = 60
    dialog.addNewAllowed = options.addNewAllowed ?? true
    dialog.networks = proxy.networksList.networks
    if (options.selected) {
      dialog.selected = options.selected
    }
    document.body.appendChild(dialog)
    await microtasksFinished()
  }

  function input(selector: string): InputLike {
    return query<InputLike>(dialog, selector)
  }

  function submitButton(): DisableableElement {
    return query<DisableableElement>(dialog, '.action-button')
  }

  async function fillRequiredFields() {
    typeInto(input('#chainId'), '137')
    typeInto(input('#chainName'), 'Polygon')
    typeInto(input('.rpc-endpoint'), 'https://rpc.polygon.example')
    await microtasksFinished()
  }

  test('cannot be submitted while empty', async () => {
    await createDialog()
    assertTrue(submitButton().disabled)
  })

  test('can be submitted once the required fields are valid', async () => {
    await createDialog()
    typeInto(input('#chainId'), '137')
    typeInto(input('#chainName'), 'Polygon')
    await microtasksFinished()
    // Still without an RPC endpoint.
    assertTrue(submitButton().disabled)

    typeInto(input('.rpc-endpoint'), 'https://rpc.polygon.example')
    await microtasksFinished()
    assertFalse(submitButton().disabled)
  })

  test('an RPC endpoint must be an http(s) URL', async () => {
    await createDialog()
    typeInto(input('#chainId'), '137')
    typeInto(input('#chainName'), 'Polygon')
    typeInto(input('.rpc-endpoint'), 'not a url')
    await microtasksFinished()
    assertTrue(input('.rpc-endpoint').invalid)
    assertTrue(submitButton().disabled)

    typeInto(input('.rpc-endpoint'), 'ftp://rpc.polygon.example')
    await microtasksFinished()
    assertTrue(input('.rpc-endpoint').invalid)
    assertTrue(submitButton().disabled)
  })

  test('clearing the name disables submitting', async () => {
    await createDialog()
    await fillRequiredFields()
    assertFalse(submitButton().disabled)

    typeInto(input('#chainName'), '  ')
    await microtasksFinished()
    assertTrue(submitButton().disabled)
  })

  test('adds a network and closes', async () => {
    await createDialog()
    await fillRequiredFields()

    const closed = eventToPromise('close', dialog)
    submitButton().click()
    const payload: Partial<NetworkInfo> = await proxy.whenCalled('addChain')
    await closed

    // The chain ID is sent as hex.
    assertEquals('0x89', payload.chainId)
    assertEquals('Polygon', payload.chainName)
    assertEquals(60, payload.coin)
    assertDeepEquals(['https://rpc.polygon.example'], payload.rpcUrls)
    assertEquals(0, payload.activeRpcEndpointIndex)
    assertEquals(undefined, payload.nativeCurrency)
  })

  test('sends the native currency when it is complete', async () => {
    await createDialog()
    await fillRequiredFields()
    typeInto(input('#currencyName'), 'Matic')
    typeInto(input('#currencySymbol'), 'MATIC')
    typeInto(input('#currencyDecimals'), '18')
    await microtasksFinished()

    submitButton().click()
    const payload: Partial<NetworkInfo> = await proxy.whenCalled('addChain')
    assertDeepEquals(
        {name: 'Matic', symbol: 'MATIC', decimals: 18},
        payload.nativeCurrency)
  })

  test('an incomplete native currency is reported, not sent', async () => {
    await createDialog()
    await fillRequiredFields()
    typeInto(input('#currencyName'), 'Matic')
    await microtasksFinished()
    assertTrue(query(dialog, '#currency-error').hidden)

    submitButton().click()
    await microtasksFinished()
    assertFalse(query(dialog, '#currency-error').hidden)
    assertEquals(0, proxy.getCallCount('addChain'))
  })

  test('shows why the browser refused the network', async () => {
    proxy.addChainResult = [false, 'Refused by the browser']
    await createDialog()
    await fillRequiredFields()

    let closed = false
    dialog.addEventListener('close', () => closed = true)
    submitButton().click()
    await proxy.whenCalled('addChain')
    await microtasksFinished()

    const error = query(dialog, '#submission-error')
    assertFalse(error.hidden)
    assertEquals('Refused by the browser', error.textContent.trim())
    assertFalse(closed)
  })

  test('a new endpoint can only be added after filling in the last',
       async () => {
         await createDialog()
         const plus = query<DisableableElement>(dialog, '#rpc-plus-button')
         assertTrue(plus.disabled)

         typeInto(input('.rpc-endpoint'), 'https://rpc.polygon.example')
         await microtasksFinished()
         assertFalse(plus.disabled)

         plus.click()
         await microtasksFinished()
         assertEquals(2, queryAll(dialog, '.rpc-endpoint').length)
         assertTrue(plus.disabled)
       })

  test('editing shows the network, whose chain ID is read only', async () => {
    await createDialog({
      selected: makeNetwork('0x5', 'Custom'),
      addNewAllowed: false,
    })
    assertEquals('0x5', input('#chainId').value)
    assertTrue(input('#chainId').readonly)
    assertEquals('Custom', input('#chainName').value)
    assertEquals('Ether', input('#currencyName').value)
    assertEquals('18', input('#currencyDecimals').value)
    assertEquals(
        'https://rpc.custom.example', input('.rpc-endpoint').value)
    assertFalse(submitButton().disabled)
    // Adding a network is not offered.
    assertEquals(null, maybeQuery(dialog, '#searchDropDown'))
  })

  test('saving an existing network replaces it', async () => {
    await createDialog({
      selected: makeNetwork('0x5', 'Custom'),
      addNewAllowed: false,
    })
    submitButton().click()
    assertDeepEquals(['0x5', 60], await proxy.whenCalled('removeChain'))
    const payload: Partial<NetworkInfo> = await proxy.whenCalled('addChain')
    assertEquals('0x5', payload.chainId)
  })

  test('declining the replacement keeps the network', async () => {
    confirmResult = false
    await createDialog({
      selected: makeNetwork('0x5', 'Custom'),
      addNewAllowed: false,
    })
    submitButton().click()
    await microtasksFinished()
    assertEquals(0, proxy.getCallCount('removeChain'))
    assertEquals(0, proxy.getCallCount('addChain'))
  })
})

suite('BraveWalletNetworksSubpage', () => {
  let proxy: TestWalletBrowserProxy

  setup(function() {
    if (!customElements.get('settings-wallet-networks-subpage')) {
      this.skip()
    }
    proxy = new TestWalletBrowserProxy()
    BraveWalletBrowserProxyImpl.setInstance(proxy)
  })

  async function createSubpage() {
    document.body.replaceChildren()
    const subpage = document.createElement('settings-wallet-networks-subpage')
    document.body.appendChild(subpage)
    await microtasksFinished()
    return subpage
  }

  function getLists(subpage: HTMLElement) {
    return queryAll<HTMLElementTagNameMap['wallet-networks-list']>(
        subpage, 'wallet-networks-list')
  }

  test('always lists the Ethereum, Filecoin and Solana networks', async () => {
    const subpage = await createSubpage()
    assertDeepEquals([60, 461, 501], getLists(subpage).map(l => l.coin))
  })

  test('only Ethereum networks can be added', async () => {
    const subpage = await createSubpage()
    assertDeepEquals(
        [true, false, false], getLists(subpage).map(l => l.addNewAllowed))
  })

  test('lists the other networks when their support is enabled', async () => {
    proxy.bitcoinEnabled = true
    proxy.zcashEnabled = true
    proxy.cardanoEnabled = true
    proxy.polkadotEnabled = true
    const subpage = await createSubpage()
    assertDeepEquals(
        [60, 461, 501, 0, 133, 1815, 354],
        getLists(subpage).map(l => l.coin))
  })
})

suite('BraveWalletPage', () => {
  let proxy: TestWalletBrowserProxy
  let prefsProxy: TestPrefsBrowserProxy
  let page: HTMLElementTagNameMap['settings-brave-wallet-page']
  let promptResult: string|null
  let prompts: string[]
  const originalPrompt = window.prompt
  const originalAlert = window.alert

  setup(async function() {
    if (!customElements.get('settings-brave-wallet-page')) {
      this.skip()
    }
    proxy = new TestWalletBrowserProxy()
    BraveWalletBrowserProxyImpl.setInstance(proxy)
    prefsProxy = await setUpPrefs(walletPrefs())
    prompts = []
    promptResult = null
    window.prompt = (message?: string) => {
      prompts.push(message ?? '')
      return promptResult
    }
    window.alert = () => {}
  })

  teardown(() => {
    window.prompt = originalPrompt
    window.alert = originalAlert
  })

  async function createPage() {
    document.body.replaceChildren()
    page = document.createElement('settings-brave-wallet-page')
    document.body.appendChild(page)
    await proxy.whenCalled('getAutoLockMinutes')
    await microtasksFinished()
  }

  async function getPrefValue(key: string) {
    return (await prefsProxy.getPref(key)).value
  }

  test('shows the stored auto-lock time', async () => {
    proxy.autoLockMinutes = 12
    await createPage()
    assertEquals('12', query<InputLike>(page, '#walletAutoLockMinutes').value)
  })

  test('typing an auto-lock time stores it', async () => {
    await createPage()
    typeInto(query<InputLike>(page, '#walletAutoLockMinutes'), '30')
    await microtasksFinished()
    assertEquals(30, await getPrefValue('brave.wallet.auto_lock_minutes'))
  })

  test('an out of range auto-lock time is not stored', async () => {
    await createPage()
    const autoLock = query<InputLike>(page, '#walletAutoLockMinutes')
    typeInto(autoLock, '0')
    typeInto(autoLock, '10081')
    typeInto(autoLock, 'abc')
    await microtasksFinished()
    assertEquals(5, await getPrefValue('brave.wallet.auto_lock_minutes'))
  })

  test('the Cardano wallet is only offered when supported', async () => {
    await createPage()
    assertTrue(
        !!query(page, '#defaultCardanoWalletType').closest('div[hidden]'))

    proxy.cardanoDAppSupportEnabled = true
    await createPage()
    assertEquals(
        null, query(page, '#defaultCardanoWalletType').closest('div[hidden]'))
  })

  test('the transaction simulation setting is only offered when enabled',
       async () => {
         await createPage()
         assertTrue(!!query(page, '#transactionSimulationOptInStatus')
                          .closest('div[hidden]'))

         proxy.transactionSimulationsEnabled = true
         await createPage()
         assertEquals(
             null,
             query(page, '#transactionSimulationOptInStatus')
                 .closest('div[hidden]'))
       })

  test('resetting ZCash sync state is only offered when shielded transactions '
       + 'are enabled', async () => {
    await createPage()
    assertEquals(1, queryAll(page, '.reset-transaction-info').length)

    proxy.zcashShieldedTxEnabled = true
    await createPage()
    assertEquals(2, queryAll(page, '.reset-transaction-info').length)
  })

  test('only restarts once the private windows change differs from the '
       + 'stored one', async () => {
    await createPage()
    assertEquals(null, maybeQuery(page, '#needsRestart'))

    const toggle = query<ToggleLike>(page, '#enablePrivateWindows')
    flipToggle(toggle, true)
    await microtasksFinished()
    assertTrue(!!maybeQuery(page, '#needsRestart'))
    assertTrue(!!maybeQuery(page, '#restartButton'))

    flipToggle(toggle, false)
    await microtasksFinished()
    assertEquals(null, maybeQuery(page, '#needsRestart'))
    // The pref is only written on restart.
    assertEquals(0, proxy.getCallCount('setWalletInPrivateWindowsEnabled'))
  })

  test('resetting the wallet needs the confirmation phrase', async () => {
    await createPage()
    promptResult = 'not the phrase'
    query(page, '.reset-wallet').click()
    assertEquals(1, prompts.length)
    assertEquals(0, proxy.getCallCount('resetWallet'))

    promptResult = loadTimeData.getString('walletResetConfirmationPhrase')
    query(page, '.reset-wallet').click()
    await proxy.whenCalled('resetWallet')
  })

  test('resetting the transaction info needs the confirmation phrase',
       async () => {
         await createPage()
         promptResult = null
         query(page, '.reset-transaction-info').click()
         assertEquals(0, proxy.getCallCount('resetTransactionInfo'))

         promptResult =
             loadTimeData.getString('walletResetConfirmationPhrase')
         query(page, '.reset-transaction-info').click()
         await proxy.whenCalled('resetTransactionInfo')
       })

  test('opens the networks subpage', async () => {
    if (!routes.BRAVE_WALLET_NETWORKS) {
      return
    }
    await createPage()
    query(page, '#walletNetworksLinkRow').click()
    assertEquals(
        routes.BRAVE_WALLET_NETWORKS, Router.getInstance().getCurrentRoute())
  })
})

suite('BraveWalletPageIndex', () => {
  let index: HTMLElementTagNameMap['settings-wallet-page-index']

  setup(async function() {
    if (!customElements.get('settings-wallet-page-index') ||
        !routes.BRAVE_WEB3) {
      this.skip()
    }
    document.body.replaceChildren()
    resetRouterForTesting()
    BraveWalletBrowserProxyImpl.setInstance(new TestWalletBrowserProxy())
    BraveWeb3DomainsBrowserProxyImpl.setInstance(
        new TestWeb3DomainsBrowserProxy())
    await setUpPrefs(walletPrefs())
    index = document.createElement('settings-wallet-page-index')
    Router.getInstance().navigateTo(routes.BASIC)
    document.body.appendChild(index)
    await microtasksFinished()
  })

  function getView(id: string): HTMLElement {
    const view = index.$.viewManager.querySelector<HTMLElement>(`#${id}`)
    assertTrue(!!view, `couldn't find #${id}`)
    return view
  }

  async function navigateTo(route: Route, ...activeViews: string[]) {
    Router.getInstance().navigateTo(route)
    for (const id of activeViews) {
      const view = getView(id)
      await whenCheck(view, () => view.classList.contains('active'))
    }
  }

  test('shows the wallet and the Web3 domains by default', async () => {
    await navigateTo(routes.BRAVE_WEB3, 'parent', 'web3Domains')
  })

  test('the networks are a subpage of the wallet', async () => {
    assertEquals('parent', getView('networks').dataset['parentViewId'])
    await navigateTo(routes.BRAVE_WALLET_NETWORKS, 'networks')
  })

  test('goes back from the networks to the wallet', async () => {
    await navigateTo(routes.BRAVE_WALLET_NETWORKS, 'networks')
    await navigateTo(routes.BRAVE_WEB3, 'parent', 'web3Domains')
  })
})
// </if>

// <if expr="enable_tor">
// ---------------------------------------------------------------------------
// Tor.

class TestTorBrowserProxy extends TestBrowserProxy implements
    BraveTorBrowserProxy {
  bridgesConfig: BridgesConfig = {
    use_bridges: 0,
    use_builtin_bridges: 1,
    requested_bridges: [],
    provided_bridges: [],
  }
  torEnabled = false
  torManaged = false
  snowflakeAllowed = true
  snowflakeEnabled = false
  enableSnowflakeFails = false
  captchaFails = false
  resolveCaptchaFails = false
  resolvedBridges: BridgesCaptchaResponse['bridges'] = []
  // The bridge line the browser refuses, if any.
  invalidBridge: string|null = null

  constructor() {
    super([
      'getBridgesConfig',
      'setBridgesConfig',
      'requestBridgesCaptcha',
      'resolveBridgesCaptcha',
      'setTorEnabled',
      'enableSnowflakeExtension',
    ])
  }

  getBridgesConfig() {
    this.methodCalled('getBridgesConfig')
    return Promise.resolve(this.bridgesConfig)
  }

  setBridgesConfig(config: BridgesConfig) {
    this.methodCalled('setBridgesConfig', config)
    if (this.invalidBridge !== null) {
      return Promise.reject(this.invalidBridge)
    }
    return Promise.resolve()
  }

  requestBridgesCaptcha() {
    this.methodCalled('requestBridgesCaptcha')
    if (this.captchaFails) {
      return Promise.reject(new Error('no captcha'))
    }
    return Promise.resolve({captcha: TEST_CAPTCHA})
  }

  resolveBridgesCaptcha(captcha: string) {
    this.methodCalled('resolveBridgesCaptcha', captcha)
    if (this.resolveCaptchaFails) {
      return Promise.reject(new Error('wrong solution'))
    }
    return Promise.resolve({bridges: this.resolvedBridges})
  }

  setTorEnabled(value: boolean) {
    this.methodCalled('setTorEnabled', value)
  }

  isTorEnabled() {
    return Promise.resolve(this.torEnabled)
  }

  isTorManaged() {
    return Promise.resolve(this.torManaged)
  }

  isSnowflakeExtensionAllowed() {
    return Promise.resolve(this.snowflakeAllowed)
  }

  isSnowflakeExtensionEnabled() {
    return Promise.resolve(this.snowflakeEnabled)
  }

  enableSnowflakeExtension(enable: boolean) {
    this.methodCalled('enableSnowflakeExtension', enable)
    if (this.enableSnowflakeFails) {
      return Promise.reject('installation failed')
    }
    return Promise.resolve(true)
  }
}

suite('BraveTorBridgesDialog', () => {
  let proxy: TestTorBrowserProxy
  let dialog: HTMLElementTagNameMap['brave-tor-bridges-dialog']

  setup(function() {
    if (!customElements.get('brave-tor-bridges-dialog')) {
      this.skip()
    }
    proxy = new TestTorBrowserProxy()
    BraveTorBrowserProxyImpl.setInstance(proxy)
  })

  async function createDialog() {
    document.body.replaceChildren()
    dialog = document.createElement('brave-tor-bridges-dialog')
    document.body.appendChild(dialog)
    await proxy.whenCalled('requestBridgesCaptcha')
    await microtasksFinished()
  }

  function renewButton(): DisableableElement {
    return query<DisableableElement>(dialog, '#renew')
  }

  function submitButton(): DisableableElement {
    return query<DisableableElement>(dialog, '#submit')
  }

  test('shows the captcha it asks for', async () => {
    await createDialog()
    assertEquals(
        TEST_CAPTCHA, query<HTMLImageElement>(dialog, '#captchaImage').src)
    assertEquals(
        loadTimeData.getString('torRequestBridgeDialogSolve'),
        query(dialog, '#status').textContent.trim())
    assertFalse(renewButton().disabled)
  })

  test('reports when no captcha can be had', async () => {
    proxy.captchaFails = true
    await createDialog()
    assertEquals(
        loadTimeData.getString('torRequestBridgeDialogError'),
        query(dialog, '#status').textContent.trim())
    // The user can try again.
    assertFalse(renewButton().disabled)
  })

  test('asks for a new captcha on renewing', async () => {
    await createDialog()
    assertEquals(1, proxy.getCallCount('requestBridgesCaptcha'))
    renewButton().click()
    await microtasksFinished()
    assertEquals(2, proxy.getCallCount('requestBridgesCaptcha'))
  })

  test('cannot be submitted without a solution', async () => {
    await createDialog()
    assertTrue(submitButton().disabled)

    const solution = query(dialog, '#captchaResolve')
    solution.dispatchEvent(
        new CustomEvent('value-changed', {detail: {value: 'abc'}}))
    await microtasksFinished()
    assertFalse(submitButton().disabled)
  })

  test('a correct solution provides the bridges and closes', async () => {
    proxy.resolvedBridges = [{bridge: 'obfs4 1.2.3.4:443'}]
    await createDialog()
    query(dialog, '#captchaResolve')
        .dispatchEvent(
            new CustomEvent('value-changed', {detail: {value: 'abc'}}))
    await microtasksFinished()

    const closed = eventToPromise('close', dialog)
    submitButton().click()
    assertEquals('abc', await proxy.whenCalled('resolveBridgesCaptcha'))
    await closed
    assertDeepEquals([{bridge: 'obfs4 1.2.3.4:443'}], dialog.bridges_)
  })

  test('a wrong solution gets a new captcha', async () => {
    proxy.resolveCaptchaFails = true
    await createDialog()
    query(dialog, '#captchaResolve')
        .dispatchEvent(
            new CustomEvent('value-changed', {detail: {value: 'wrong'}}))
    await microtasksFinished()

    submitButton().click()
    await proxy.whenCalled('resolveBridgesCaptcha')
    await microtasksFinished()
    assertEquals(2, proxy.getCallCount('requestBridgesCaptcha'))
    assertDeepEquals([], dialog.bridges_)
  })

  test('cancelling closes without bridges', async () => {
    await createDialog()
    const closed = eventToPromise('close', dialog)
    query(dialog, '#cancel').click()
    await closed
    assertEquals(0, proxy.getCallCount('resolveBridgesCaptcha'))
  })
})

suite('BraveTorSnowflakeInstallFailedDialog', () => {
  setup(function() {
    if (!customElements.get('tor-snowflake-install-failed-dialog')) {
      this.skip()
    }
  })

  test('closes when acknowledged', async () => {
    document.body.replaceChildren()
    const dialog = document.createElement('tor-snowflake-install-failed-dialog')
    document.body.appendChild(dialog)
    await microtasksFinished()

    const closed = eventToPromise('close', dialog)
    query(dialog, '#cancel').click()
    await closed
  })
})

suite('BraveTorSubpage', () => {
  let proxy: TestTorBrowserProxy
  let subpage: HTMLElementTagNameMap['settings-brave-tor-subpage']

  setup(function() {
    if (!customElements.get('settings-brave-tor-subpage')) {
      this.skip()
    }
    proxy = new TestTorBrowserProxy()
    BraveTorBrowserProxyImpl.setInstance(proxy)
    proxy.torEnabled = true
  })

  async function createSubpage() {
    document.body.replaceChildren()
    subpage = document.createElement('settings-brave-tor-subpage')
    document.body.appendChild(subpage)
    await proxy.whenCalled('getBridgesConfig')
    await microtasksFinished()
  }

  function applyButton(): HTMLElement|null {
    return maybeQuery(subpage, '#apply')
  }

  function clickApply() {
    query(subpage, '#apply').click()
  }

  test('shows whether Tor is enabled', async () => {
    await createSubpage()
    assertTrue(query<ToggleLike>(subpage, '#torEnabled').checked)

    webUIListenerCallback('tor-enabled-changed', false)
    await microtasksFinished()
    assertFalse(query<ToggleLike>(subpage, '#torEnabled').checked)
  })

  test('turning Tor on or off tells the browser', async () => {
    proxy.torEnabled = false
    await createSubpage()
    flipToggle(query<ToggleLike>(subpage, '#torEnabled'), true)
    assertTrue(await proxy.whenCalled('setTorEnabled'))
  })

  test('hides the Tor toggle when it is managed', async () => {
    proxy.torManaged = true
    await createSubpage()
    assertEquals(null, maybeQuery(subpage, '#torEnabled'))
  })

  test('bridges cannot be used while Tor is off', async () => {
    proxy.torEnabled = false
    await createSubpage()
    assertTrue(query<ToggleLike>(subpage, '#useBridges').disabled)
    assertTrue(query(subpage, '#bridgesGroup').hidden)
  })

  test('shows the bridge options once bridges are used', async () => {
    proxy.bridgesConfig.use_bridges = 1
    await createSubpage()
    assertTrue(query<ToggleLike>(subpage, '#useBridges').checked)
    assertFalse(query(subpage, '#bridgesGroup').hidden)
  })

  test('shows the stored bridges', async () => {
    proxy.bridgesConfig.use_bridges = 3
    proxy.bridgesConfig.provided_bridges = ['obfs4 a', 'obfs4 b']
    proxy.bridgesConfig.requested_bridges = ['obfs4 c']
    await createSubpage()
    assertEquals(
        'obfs4 a\nobfs4 b',
        query<HTMLTextAreaElement>(subpage, '#providedBridges').value)
    assertEquals(
        'obfs4 c',
        query<HTMLTextAreaElement>(subpage, '#requestedBridges').value)
  })

  test('applying is only offered once the configuration changed', async () => {
    await createSubpage()
    assertEquals(null, applyButton())

    flipToggle(query<ToggleLike>(subpage, '#useBridges'), true)
    await microtasksFinished()
    assertTrue(!!applyButton())

    flipToggle(query<ToggleLike>(subpage, '#useBridges'), false)
    await microtasksFinished()
    assertEquals(null, applyButton())
  })

  test('turning bridges on applies the built-in ones', async () => {
    await createSubpage()
    flipToggle(query<ToggleLike>(subpage, '#useBridges'), true)
    await microtasksFinished()

    clickApply()
    assertDeepEquals(
        {
          use_bridges: 1,
          use_builtin_bridges: 1,
          requested_bridges: [],
          provided_bridges: [],
        },
        await proxy.whenCalled('setBridgesConfig'))
    await microtasksFinished()
    // What was applied is now the stored configuration.
    assertEquals(null, applyButton())
  })

  test('typing bridges applies them, a line each', async () => {
    proxy.bridgesConfig.use_bridges = 3
    await createSubpage()
    // Nothing to apply without bridges.
    assertEquals(null, applyButton())

    const provided = query<HTMLTextAreaElement>(subpage, '#providedBridges')
    provided.value = 'obfs4 a\nobfs4 b\n'
    provided.dispatchEvent(new Event('input'))
    await microtasksFinished()

    clickApply()
    const config: BridgesConfig = await proxy.whenCalled('setBridgesConfig')
    assertEquals(3, config.use_bridges)
    assertDeepEquals(['obfs4 a', 'obfs4 b'], config.provided_bridges)
  })

  test('shows the bridge the browser refused, and keeps applying possible',
       async () => {
         proxy.bridgesConfig.use_bridges = 3
         proxy.invalidBridge = 'obfs4 broken'
         await createSubpage()
         assertEquals(null, maybeQuery(subpage, '#invalidBridge'))

         const provided =
             query<HTMLTextAreaElement>(subpage, '#providedBridges')
         provided.value = 'obfs4 broken'
         provided.dispatchEvent(new Event('input'))
         await microtasksFinished()
         clickApply()
         await proxy.whenCalled('setBridgesConfig')
         await microtasksFinished()

         assertEquals(
             'obfs4 broken',
             query(subpage, '#invalidBridge .bridge-line').textContent.trim())
         assertTrue(!!applyButton())
       })

  test('requested bridges are filled in from the dialog', async () => {
    proxy.bridgesConfig.use_bridges = 2
    proxy.resolvedBridges = ['obfs4 requested']
    await createSubpage()
    query(subpage, '#useRequested cr-button').click()
    await proxy.whenCalled('requestBridgesCaptcha')
    await microtasksFinished()

    const dialog = query<HTMLElementTagNameMap['brave-tor-bridges-dialog']>(
        subpage, '#requestBridgesDialog')
    query(dialog, '#captchaResolve')
        .dispatchEvent(
            new CustomEvent('value-changed', {detail: {value: 'abc'}}))
    await microtasksFinished()
    const closed = eventToPromise('close', dialog)
    query(dialog, '#submit').click()
    await closed
    await microtasksFinished()

    assertEquals(
        'obfs4 requested',
        query<HTMLTextAreaElement>(subpage, '#requestedBridges').value)
    assertEquals(null, maybeQuery(subpage, '#requestBridgesDialog'))
  })

  test('the Snowflake extension cannot be toggled when not allowed',
       async function() {
         proxy.snowflakeAllowed = false
         await createSubpage()
         const snowflake = maybeQuery<ToggleLike>(subpage, '#torSnowflake')
         if (!snowflake) {
           // Built without extensions.
           this.skip()
         }
         assertTrue(snowflake.disabled)
       })

  test('toggling the Snowflake extension tells the browser',
       async function() {
         await createSubpage()
         const snowflake = maybeQuery<ToggleLike>(subpage, '#torSnowflake')
         if (!snowflake) {
           this.skip()
         }
         flipToggle(snowflake, true)
         assertTrue(await proxy.whenCalled('enableSnowflakeExtension'))
         await microtasksFinished()
         assertEquals(
             null,
             maybeQuery(subpage, '#torSnowflakeInstallFailedDialog'))
       })

  test('a failed Snowflake installation is reported and undone',
       async function() {
         proxy.enableSnowflakeFails = true
         await createSubpage()
         const snowflake = maybeQuery<ToggleLike>(subpage, '#torSnowflake')
         if (!snowflake) {
           this.skip()
         }
         flipToggle(snowflake, true)
         await proxy.whenCalled('enableSnowflakeExtension')
         await microtasksFinished()

         assertFalse(snowflake.checked)
         const dialog = query(subpage, '#torSnowflakeInstallFailedDialog')

         // Closing the dialog removes it.
         dialog.dispatchEvent(new CustomEvent('close'))
         await microtasksFinished()
         assertEquals(
             null, maybeQuery(subpage, '#torSnowflakeInstallFailedDialog'))
       })
})
// </if>

// ---------------------------------------------------------------------------
// Default extensions.

class TestDefaultExtensionsBrowserProxy extends TestBrowserProxy implements
    BraveDefaultExtensionsBrowserProxy {
  widevineEnabled = false
  restartNeeded = false
  signInEnabledAtStartup = true
  mediaRouterEnabled = false
  extensions: ExtensionV2[] = []
  // Why enabling an extension fails, if it does.
  enableFailure: string|null = null
  // When set, enabling an extension waits for it.
  enableGate: PromiseResolver<boolean>|null = null

  constructor() {
    super([
      'setWidevineEnabled',
      'getRestartNeeded',
      'getExtensionsManifestV2',
      'enableExtensionManifestV2',
      'removeExtensionManifestV2',
    ])
  }

  setWidevineEnabled(value: boolean) {
    this.methodCalled('setWidevineEnabled', value)
  }

  setMediaRouterEnabled(_value: boolean) {}

  isWidevineEnabled() {
    return Promise.resolve(this.widevineEnabled)
  }

  getRestartNeeded() {
    this.methodCalled('getRestartNeeded')
    return Promise.resolve(this.restartNeeded)
  }

  wasSignInEnabledAtStartup() {
    return this.signInEnabledAtStartup
  }

  isMediaRouterEnabled() {
    return this.mediaRouterEnabled
  }

  getExtensionsManifestV2() {
    this.methodCalled('getExtensionsManifestV2')
    return Promise.resolve(this.extensions)
  }

  enableExtensionManifestV2(id: string, enabled: boolean) {
    this.methodCalled('enableExtensionManifestV2', id, enabled)
    if (this.enableGate) {
      return this.enableGate.promise
    }
    if (this.enableFailure !== null) {
      return Promise.reject(this.enableFailure)
    }
    return Promise.resolve(true)
  }

  removeExtensionManifestV2(id: string) {
    this.methodCalled('removeExtensionManifestV2', id)
    return Promise.resolve(true)
  }
}

suite('BraveDefaultExtensionsPage', () => {
  let proxy: TestDefaultExtensionsBrowserProxy
  let page: HTMLElementTagNameMap['settings-brave-default-extensions-page']

  setup(async function() {
    if (!customElements.get('settings-brave-default-extensions-page')) {
      this.skip()
    }
    proxy = new TestDefaultExtensionsBrowserProxy()
    BraveDefaultExtensionsBrowserProxyImpl.setInstance(proxy)
    const type = chrome.settingsPrivate.PrefType
    await setUpPrefs([
      {key: 'signin.allowed_on_next_startup', type: type.BOOLEAN, value: true},
      {
        key: 'brave.enable_media_router_on_restart',
        type: type.BOOLEAN,
        value: false,
      },
    ])
  })

  async function createPage(manifestV2Feature: boolean = false) {
    document.body.replaceChildren()
    loadTimeData.overrideValues(
        {extensionsManifestV2Feature: manifestV2Feature})
    page = document.createElement('settings-brave-default-extensions-page')
    document.body.appendChild(page)
    await proxy.whenCalled('getRestartNeeded')
    await microtasksFinished()
  }

  test('shows whether Widevine is enabled', async () => {
    proxy.widevineEnabled = true
    await createPage()
    assertTrue(query<ToggleLike>(page, '#widevineEnabled').checked)

    webUIListenerCallback('widevine-enabled-changed', false)
    await microtasksFinished()
    assertFalse(query<ToggleLike>(page, '#widevineEnabled').checked)
  })

  test('toggling Widevine tells the browser', async () => {
    await createPage()
    flipToggle(query<ToggleLike>(page, '#widevineEnabled'), true)
    assertTrue(await proxy.whenCalled('setWidevineEnabled'))
  })

  test('the restart notice follows the browser', async () => {
    await createPage()
    assertEquals(null, maybeQuery(page, '#needsRestart'))

    webUIListenerCallback('brave-needs-restart-changed', true)
    await microtasksFinished()
    assertTrue(!!maybeQuery(page, '#needsRestart'))

    webUIListenerCallback('brave-needs-restart-changed', false)
    await microtasksFinished()
    assertEquals(null, maybeQuery(page, '#needsRestart'))
  })

  test('shows the restart notice when one is already needed', async () => {
    proxy.restartNeeded = true
    await createPage()
    assertTrue(!!maybeQuery(page, '#needsRestart'))
  })

  test('Google sign-in only offers a restart when it differs from startup',
       async () => {
         await createPage()
         assertEquals(
             null, maybeQuery(page, '#googleLoginForExtensions cr-button'))

         proxy.signInEnabledAtStartup = false
         await createPage()
         assertTrue(
             !!maybeQuery(page, '#googleLoginForExtensions cr-button'))
       })

  test('Media Router only offers a restart when it differs from startup',
       async () => {
         await createPage()
         assertEquals(
             null, maybeQuery(page, '#mediaRouterEnabled cr-button'))

         proxy.mediaRouterEnabled = true
         await createPage()
         assertTrue(!!maybeQuery(page, '#mediaRouterEnabled cr-button'))
       })

  test('the Manifest V2 extensions are only offered when the feature is on',
       async () => {
         await createPage(false)
         assertTrue(query(page, '#manageV2ExtensionsRow').hidden)

         await createPage(true)
         assertFalse(query(page, '#manageV2ExtensionsRow').hidden)
       })

  test('opens the Manifest V2 extensions subpage', async () => {
    await createPage(true)
    query(page, '#manageV2Extensions').click()
    assertEquals(
        routes.EXTENSIONS_V2, Router.getInstance().getCurrentRoute())
  })
})

suite('BraveExtensionsManifestV2Subpage', () => {
  let proxy: TestDefaultExtensionsBrowserProxy
  let subpage: HTMLElementTagNameMap['brave-extensions-manifest-v2-subpage']

  setup(function() {
    if (!customElements.get('brave-extensions-manifest-v2-subpage')) {
      this.skip()
    }
    proxy = new TestDefaultExtensionsBrowserProxy()
    BraveDefaultExtensionsBrowserProxyImpl.setInstance(proxy)
    proxy.extensions = [
      {
        id: 'enabledext',
        sources: 'https://example.com/enabled',
        name: 'Enabled',
        description: 'An enabled extension',
        installed: true,
        enabled: true,
      },
      {
        id: 'disabledext',
        sources: 'https://example.com/disabled',
        name: 'Disabled',
        description: 'An installed, but disabled extension',
        installed: true,
        enabled: false,
      },
      {
        id: 'missingext',
        sources: 'https://example.com/missing',
        name: 'Missing',
        description: 'An extension that is not installed',
        installed: false,
        enabled: false,
      },
    ]
  })

  async function createSubpage() {
    document.body.replaceChildren()
    loadTimeData.overrideValues({extensionsManifestV2Feature: true})
    proxy.resetResolver('getExtensionsManifestV2')
    subpage = document.createElement('brave-extensions-manifest-v2-subpage')
    document.body.appendChild(subpage)
    await proxy.whenCalled('getExtensionsManifestV2')
    await microtasksFinished()
  }

  function toggle(id: string): ToggleLike {
    return query<ToggleLike>(subpage, `settings-toggle-button#${id}`)
  }

  test('lists the extensions with their state', async () => {
    await createSubpage()
    assertDeepEquals(
        ['enabledext', 'disabledext', 'missingext'],
        queryAll(subpage, 'settings-toggle-button').map(t => t.id))
    assertTrue(toggle('enabledext').checked)
    assertFalse(toggle('disabledext').checked)
    assertFalse(toggle('missingext').checked)
  })

  test('only installed, disabled extensions can be removed', async () => {
    await createSubpage()
    assertEquals(null, maybeQuery(subpage, 'cr-button[id=enabledext]'))
    assertTrue(!!maybeQuery(subpage, 'cr-button[id=disabledext]'))
    assertEquals(null, maybeQuery(subpage, 'cr-button[id=missingext]'))
  })

  test('removing an extension tells the browser', async () => {
    await createSubpage()
    query(subpage, 'cr-button[id=disabledext]').click()
    assertEquals('disabledext',
                 await proxy.whenCalled('removeExtensionManifestV2'))
  })

  test('enabling an extension tells the browser, then refreshes', async () => {
    await createSubpage()
    proxy.resetResolver('getExtensionsManifestV2')
    flipToggle(toggle('disabledext'), true)
    assertDeepEquals(
        ['disabledext', true],
        await proxy.whenCalled('enableExtensionManifestV2'))
    await proxy.whenCalled('getExtensionsManifestV2')
  })

  test('the extensions are locked while one is being installed', async () => {
    proxy.enableGate = new PromiseResolver<boolean>()
    await createSubpage()
    flipToggle(toggle('disabledext'), true)
    await microtasksFinished()
    assertTrue(toggle('enabledext').disabled)
    assertTrue(toggle('missingext').disabled)

    proxy.enableGate.resolve(true)
    await microtasksFinished()
    assertFalse(toggle('enabledext').disabled)
    assertFalse(toggle('missingext').disabled)
  })

  test('a failure is shown, and the toggle put back', async () => {
    proxy.enableFailure = 'Could not install'
    await createSubpage()
    assertEquals(null, maybeQuery(subpage, '#errorMessage'))

    flipToggle(toggle('missingext'), true)
    await proxy.whenCalled('enableExtensionManifestV2')
    await microtasksFinished()

    assertEquals(
        'Could not install',
        query(subpage, '#errorMessage .toast').textContent.trim())
    assertFalse(toggle('missingext').checked)

    query(subpage, '#errorMessage .close').click()
    await microtasksFinished()
    assertEquals(null, maybeQuery(subpage, '#errorMessage'))
  })

  test('refreshes when the browser reports a change', async () => {
    await createSubpage()
    proxy.resetResolver('getExtensionsManifestV2')
    proxy.extensions = proxy.extensions.slice(0, 1)
    webUIListenerCallback('brave-extension-manifest-v2-changed')
    await proxy.whenCalled('getExtensionsManifestV2')
    await microtasksFinished()
    assertEquals(1, queryAll(subpage, 'settings-toggle-button').length)
  })
})

// ---------------------------------------------------------------------------
// Origin.

class FailingOriginHandler extends TestOriginHandler {
  override setPolicyValue(key: string, value: boolean) {
    this.setCalls.push({key, value})
    return Promise.resolve({success: false})
  }
}

suite('BraveOriginToggleButton', () => {
  let handler: TestOriginHandler

  setup(function() {
    if (!customElements.get('origin-toggle-button')) {
      this.skip()
    }
    handler = new TestOriginHandler()
  })

  async function createToggle(
      policyKey: string = 'BraveP3AEnabled', inverted: boolean = false):
      Promise<OriginToggle> {
    document.body.replaceChildren()
    const toggle = createByTag<OriginToggle>('origin-toggle-button')
    // The element binds the real handler when it is constructed.
    toggle.braveOriginHandler_ = handler
    toggle.policyKey = policyKey
    toggle.inverted = inverted
    document.body.appendChild(toggle)
    await microtasksFinished()
    return toggle
  }

  test('shows the value of its policy', async () => {
    handler.policyValues.set('BraveP3AEnabled', true)
    assertTrue((await createToggle()).checked)
  })

  test('is off while the policy has no value', async () => {
    assertFalse((await createToggle()).checked)
  })

  test('an inverted policy is shown the other way around', async () => {
    handler.policyValues.set('BraveRewardsDisabled', true)
    assertFalse((await createToggle('BraveRewardsDisabled', true)).checked)

    handler.policyValues.set('BraveRewardsDisabled', false)
    assertTrue((await createToggle('BraveRewardsDisabled', true)).checked)
  })

  test('clicking the row sets the policy and says so', async () => {
    const toggle = await createToggle()
    const changed = eventToPromise('policy-value-changed', toggle)
    query(toggle, '#outerRow').click()
    await changed
    assertDeepEquals([{key: 'BraveP3AEnabled', value: true}], handler.setCalls)
    assertTrue(toggle.checked)

    query(toggle, '#outerRow').click()
    await microtasksFinished()
    assertDeepEquals(
        [
          {key: 'BraveP3AEnabled', value: true},
          {key: 'BraveP3AEnabled', value: false},
        ],
        handler.setCalls)
    assertFalse(toggle.checked)
  })

  test('clicking the switch sets the policy once', async () => {
    const toggle = await createToggle()
    const crToggle = query(toggle, 'cr-toggle')
    // Brave's cr-toggle wraps a Leo switch and ignores clicks on its host, so
    // click the switch's own input. It fires `change` asynchronously.
    const leoToggle = crToggle.shadowRoot!.querySelector('leo-toggle')
    assertTrue(!!leoToggle)
    const switched = eventToPromise('change', crToggle)
    leoToggle.shadowRoot!.querySelector<HTMLElement>('button, input, [role=switch]')!.click()
    await switched
    await microtasksFinished()
    assertDeepEquals([{key: 'BraveP3AEnabled', value: true}], handler.setCalls)
    assertTrue(toggle.checked)
  })

  test('sets an inverted policy the other way around', async () => {
    const toggle = await createToggle('BraveRewardsDisabled', true)
    // Shown as off, as the policy is unset.
    query(toggle, '#outerRow').click()
    await microtasksFinished()
    assertTrue(toggle.checked)
    assertDeepEquals(
        [{key: 'BraveRewardsDisabled', value: false}], handler.setCalls)
  })

  test('goes back when the policy could not be set', async () => {
    handler = new FailingOriginHandler()
    const toggle = await createToggle()
    let changed = false
    toggle.addEventListener('policy-value-changed', () => changed = true)

    query(toggle, '#outerRow').click()
    await microtasksFinished()
    assertEquals(1, handler.setCalls.length)
    assertFalse(toggle.checked)
    assertFalse(changed)
  })

  test('does nothing without a policy', async () => {
    const toggle = await createToggle('')
    query(toggle, '#outerRow').click()
    await microtasksFinished()
    assertEquals(0, handler.setCalls.length)
  })
})

suite('BraveOriginOnboarding', () => {
  let onboarding: HTMLElement
  let opened: Array<{url: string|URL|undefined, target?: string,
                     features?: string}>
  const originalOpen = window.open

  setup(async function() {
    if (!customElements.get('settings-brave-origin-onboarding')) {
      this.skip()
    }
    opened = []
    window.open = (url?: string|URL, target?: string, features?: string) => {
      opened.push({url, target, features})
      return null
    }
    loadTimeData.overrideValues({
      braveOriginBuyUrl: 'https://example.com/buy',
      braveOriginRestoreUrl: 'https://example.com/restore',
    })
    document.body.replaceChildren()
    onboarding = document.createElement('settings-brave-origin-onboarding')
    document.body.appendChild(onboarding)
    await microtasksFinished()
  })

  teardown(() => {
    window.open = originalOpen
  })

  test('buying opens the store without leaking the opener', () => {
    query(onboarding, 'cr-button.action-button').click()
    assertDeepEquals(
        [{url: 'https://example.com/buy', target: '_blank',
          features: 'noopener'}],
        opened)
  })

  test('restoring a purchase opens the restore page', () => {
    query(onboarding, '#restorePurchaseButton').click()
    assertDeepEquals(
        [{url: 'https://example.com/restore', target: '_blank',
          features: 'noopener'}],
        opened)
  })

  test('learning more opens the support article', () => {
    query(onboarding, '#learnMoreLink').click()
    assertEquals(1, opened.length)
    assertEquals('_blank', opened[0]!.target)
    assertEquals('noopener', opened[0]!.features)
    assertTrue(String(opened[0]!.url).startsWith('https://support.brave.app/'))
  })
})

// <if expr="enable_brave_wallet">
// ---------------------------------------------------------------------------
// Searchable drop down, which only the wallet's network dialog uses.

suite('BraveSearchableDropDownCros', () => {
  let dropDown: HTMLElementTagNameMap['searchable-drop-down-cros']

  setup(function() {
    if (!customElements.get('searchable-drop-down-cros')) {
      this.skip()
    }
  })

  async function createDropDown(
      updateValueOnInput: boolean = false, value: string = '') {
    document.body.replaceChildren()
    dropDown = document.createElement('searchable-drop-down-cros')
    dropDown.items = ['Alpha', 'Beta', 'Alphabet']
    dropDown.value = value
    dropDown.updateValueOnInput = updateValueOnInput
    document.body.appendChild(dropDown)
    await microtasksFinished()
  }

  function listedItems(): string[] {
    return queryAll(dropDown, '.list-item').map(i => i.textContent.trim())
  }

  function isOpen(): boolean {
    return dropDown.$.dropdown.matches(':popover-open')
  }

  function pressKey(key: string) {
    dropDown.$.search.dispatchEvent(
        new KeyboardEvent('keydown', {key, cancelable: true}))
  }

  test('lists all the items', async () => {
    await createDropDown()
    assertDeepEquals(['Alpha', 'Beta', 'Alphabet'], listedItems())
  })

  test('typing opens the list, and choosing an item closes it', async () => {
    await createDropDown()
    assertFalse(isOpen())

    typeInto(dropDown.$.search, 'alph')
    await microtasksFinished()
    assertTrue(isOpen())

    queryAll(dropDown, '.list-item')[0]!.click()
    await microtasksFinished()
    assertFalse(isOpen())
  })

  test('the keyboard picks an item', async () => {
    await createDropDown()
    typeInto(dropDown.$.search, 'bet')
    await microtasksFinished()

    pressKey('ArrowDown')
    pressKey('Enter')
    assertEquals('Beta', dropDown.value)
    assertFalse(isOpen())
  })

  test('tabbing away closes the list', async () => {
    await createDropDown()
    typeInto(dropDown.$.search, 'alph')
    await microtasksFinished()
    assertTrue(isOpen())

    pressKey('Tab')
    assertFalse(isOpen())
  })

  test('typing filters the items, ignoring case', async () => {
    await createDropDown()
    typeInto(dropDown.$.search, 'ALPH')
    await microtasksFinished()
    assertDeepEquals(['Alpha', 'Alphabet'], listedItems())

    typeInto(dropDown.$.search, 'zzz')
    await microtasksFinished()
    assertDeepEquals([], listedItems())

    typeInto(dropDown.$.search, '')
    await microtasksFinished()
    assertDeepEquals(['Alpha', 'Beta', 'Alphabet'], listedItems())
  })

  test('choosing an item sets the value and says so', async () => {
    await createDropDown()
    const changed = eventToPromise<CustomEvent<{value: string}>>(
        'value-changed', dropDown)
    queryAll(dropDown, '.list-item')[1]!.click()
    assertEquals('Beta', (await changed).detail.value)
    assertEquals('Beta', dropDown.value)

    await microtasksFinished()
    assertEquals('Beta', dropDown.$.search.value)
  })

  test('choosing from a filtered list picks the filtered item', async () => {
    await createDropDown()
    typeInto(dropDown.$.search, 'bet')
    await microtasksFinished()
    queryAll(dropDown, '.list-item')[0]!.click()
    assertEquals('Beta', dropDown.value)

    // The filter is cleared by the choice.
    await microtasksFinished()
    assertDeepEquals(['Alpha', 'Beta', 'Alphabet'], listedItems())
  })

  test('text that is not the value is invalid', async () => {
    await createDropDown(false, 'Alpha')
    assertFalse(dropDown.invalid)

    typeInto(dropDown.$.search, 'Alp')
    assertTrue(dropDown.invalid)
    // The value only changes by choosing.
    assertEquals('Alpha', dropDown.value)

    typeInto(dropDown.$.search, 'Alpha')
    assertFalse(dropDown.invalid)
  })

  test('the value follows the text when asked to, and is never invalid',
       async () => {
         await createDropDown(true)
         const changed = eventToPromise('value-changed', dropDown)
         typeInto(dropDown.$.search, 'anything')
         await changed
         assertEquals('anything', dropDown.value)
         assertFalse(dropDown.invalid)
       })
})
// </if>
