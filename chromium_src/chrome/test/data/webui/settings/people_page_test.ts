// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import './people_page_test-chromium.js'

import 'chrome://settings/lazy_load.js'

import {assert} from 'chrome://resources/js/assert.js'
import {webUIListenerCallback} from 'chrome://resources/js/cr.js'
import {
  BraveSyncBrowserProxy,
  resetRouterForTesting,
  Router,
  routes,
  SignedInState,
  SyncBrowserProxyImpl,
} from 'chrome://settings/settings.js'
import type {
  BraveDeviceInfo,
  BraveSyncStatus,
  SyncStatus,
} from 'chrome://settings/settings.js'
import {
  assertEquals,
  assertFalse,
  assertTrue,
} from 'chrome://webui-test/chai_assert.js'
import {TestBrowserProxy} from 'chrome://webui-test/test_browser_proxy.js'
import {
  eventToPromise,
  microtasksFinished,
} from 'chrome://webui-test/test_util.js'

import {getSyncAllPrefs} from './sync_test_util.js'
import {TestSyncBrowserProxy} from './test_sync_browser_proxy.js'

type CodeDialog = HTMLElementTagNameMap['settings-brave-sync-code-dialog']
type Configure = HTMLElementTagNameMap['settings-brave-sync-configure']
type DeleteAccountDialog =
    HTMLElementTagNameMap['settings-brave-sync-delete-account-dialog']
type ManageDevicesPage =
    HTMLElementTagNameMap['settings-brave-sync-manage-devices-page']
type PageIndex = HTMLElementTagNameMap['settings-brave-sync-page-index']
type Setup = HTMLElementTagNameMap['settings-brave-sync-setup']
type Subpage = HTMLElementTagNameMap['settings-brave-sync-subpage']

// Records the calls Brave Sync elements make instead of reaching the browser.
class TestBraveSyncBrowserProxy extends TestBrowserProxy implements
    BraveSyncBrowserProxy {
  syncCode = 'alpha bravo charlie'
  pureSyncCode = 'pure-code'
  qrCodeUrl = 'data:image/png;base64,AAAA'
  wordsCount = 7
  deviceList: BraveDeviceInfo[] = []
  syncStatus: BraveSyncStatus = makeStatus()
  // A string rejects the call with it, as the real handler does.
  setSyncCodeResult: boolean|string = true
  deleteAccountResult: boolean|string = true
  // Replaces the delete account response, for holding it in flight.
  deleteAccountPromise: Promise<boolean>|null = null

  constructor() {
    super([
      'getSyncCode',
      'getPureSyncCode',
      'getQRCode',
      'copySyncCodeToClipboard',
      'getDeviceList',
      'setSyncCode',
      'resetSyncChain',
      'deleteDevice',
      'getSyncStatus',
      'permanentlyDeleteSyncAccount',
      'getWordsCount',
    ])
  }

  getSyncCode() {
    this.methodCalled('getSyncCode')
    return Promise.resolve(this.syncCode)
  }

  getPureSyncCode() {
    this.methodCalled('getPureSyncCode')
    return Promise.resolve(this.pureSyncCode)
  }

  getQRCode(syncCode: string) {
    this.methodCalled('getQRCode', syncCode)
    return Promise.resolve(this.qrCodeUrl)
  }

  copySyncCodeToClipboard(syncCode: string) {
    this.methodCalled('copySyncCodeToClipboard', syncCode)
    return Promise.resolve(true)
  }

  getDeviceList() {
    this.methodCalled('getDeviceList')
    return Promise.resolve(this.deviceList)
  }

  setSyncCode(syncCode: string) {
    this.methodCalled('setSyncCode', syncCode)
    return typeof this.setSyncCodeResult === 'string' ?
        Promise.reject(this.setSyncCodeResult) :
        Promise.resolve(this.setSyncCodeResult)
  }

  resetSyncChain() {
    this.methodCalled('resetSyncChain')
    return Promise.resolve(true)
  }

  deleteDevice(deviceId: string) {
    this.methodCalled('deleteDevice', deviceId)
    return Promise.resolve(true)
  }

  getSyncStatus() {
    this.methodCalled('getSyncStatus')
    return Promise.resolve(this.syncStatus)
  }

  permanentlyDeleteSyncAccount() {
    this.methodCalled('permanentlyDeleteSyncAccount')
    if (this.deleteAccountPromise) {
      return this.deleteAccountPromise
    }
    return typeof this.deleteAccountResult === 'string' ?
        Promise.reject(this.deleteAccountResult) :
        Promise.resolve(this.deleteAccountResult)
  }

  getWordsCount(syncCode: string) {
    this.methodCalled('getWordsCount', syncCode)
    return Promise.resolve(this.wordsCount)
  }
}

function makeDevice(overrides: Partial<BraveDeviceInfo> = {}): BraveDeviceInfo {
  return {
    name: 'Device',
    guid: 'guid',
    id: 'id',
    os: 'linux',
    type: 'desktop_or_laptop',
    chromeVersion: '1.0',
    lastUpdatedTimestamp: 1700000000,
    supportsSelfDelete: true,
    isCurrentDevice: false,
    hasSharingInfo: false,
    ...overrides,
  }
}

function makeStatus(overrides: Partial<BraveSyncStatus> = {}): BraveSyncStatus {
  return {
    hasSyncWordsDecryptionError: false,
    isOsEncryptionAvailable: false,
    ...overrides,
  }
}

// The elements ask for confirmation with window.confirm().
const originalConfirm = window.confirm
let confirmResult = true
let confirmCount = 0

function stubConfirm() {
  confirmResult = true
  confirmCount = 0
  window.confirm = () => {
    confirmCount++
    return confirmResult
  }
}

function restoreConfirm() {
  window.confirm = originalConfirm
}

function query<T extends Element>(root: ParentNode, selector: string): T {
  const element = root.querySelector<T>(selector)
  assert(element, `No element matches ${selector}`)
  return element
}

function typeInto(textarea: HTMLTextAreaElement, value: string) {
  textarea.value = value
  textarea.dispatchEvent(new Event('input', {bubbles: true}))
}

suite('BraveSyncCodeDialog', () => {
  let proxy: TestBraveSyncBrowserProxy
  let dialog: CodeDialog
  const code = 'alpha bravo charlie'

  async function createDialog(
      codeType: CodeDialog['codeType'],
      syncCode: string|undefined) {
    dialog = document.createElement('settings-brave-sync-code-dialog')
    dialog.codeType = codeType
    dialog.syncCode = syncCode
    document.body.appendChild(dialog)
    await microtasksFinished()
  }

  setup(() => {
    document.body.replaceChildren()
    proxy = new TestBraveSyncBrowserProxy()
    BraveSyncBrowserProxy.setInstance(proxy)
  })

  test('choosing a computer shows the words', async () => {
    await createDialog('choose', code)
    query<HTMLElement>(dialog.shadowRoot, '.device.computer').click()
    await microtasksFinished()
    assertEquals('words', dialog.codeType)
    assertEquals(
        code,
        query<HTMLTextAreaElement>(dialog.shadowRoot, '.sync-code-text').value)
  })

  test('choosing a mobile device shows the QR code', async () => {
    await createDialog('choose', code)
    query<HTMLElement>(dialog.shadowRoot, '.device.mobile').click()
    await proxy.whenCalled('getQRCode')
    await microtasksFinished()
    assertEquals('qr', dialog.codeType)
    assertEquals(
        proxy.qrCodeUrl,
        query<HTMLImageElement>(dialog.shadowRoot, '.qr-image')
            .getAttribute('src'))
  })

  test('the QR code is requested for the sync code', async () => {
    await createDialog('qr', 'one two three')
    assertEquals('one two three', await proxy.whenCalled('getQRCode'))
  })

  test('the words dialog counts the words', async () => {
    await createDialog('words', code)
    assertEquals(code, await proxy.whenCalled('getWordsCount'))
    await microtasksFinished()
    assertTrue(query(dialog.shadowRoot, '.sync-code-footer')
                   .textContent.includes(String(proxy.wordsCount)))
  })

  test('copying the words uses the clipboard and shows feedback', async () => {
    await createDialog('words', code)
    assertEquals(
        0, dialog.shadowRoot.querySelectorAll('.is-success-true').length)
    query<HTMLElement>(dialog.shadowRoot, '.clipboard-button').click()
    assertEquals(code, await proxy.whenCalled('copySyncCodeToClipboard'))
    await microtasksFinished()
    assertEquals(
        1, dialog.shadowRoot.querySelectorAll('.is-success-true').length)
  })

  test('the done button fires done', async () => {
    await createDialog('words', code)
    const done = eventToPromise('done', dialog)
    query<HTMLElement>(dialog.shadowRoot, '.action-button').click()
    await done
  })

  test('typing a code fires sync-code-changed and counts words', async () => {
    await createDialog('input', undefined)
    proxy.resetResolver('getWordsCount')
    const changed = eventToPromise<CustomEvent<{value: string}>>(
        'sync-code-changed', dialog)
    typeInto(
        query<HTMLTextAreaElement>(dialog.shadowRoot, '.sync-code-text'),
        'one two')
    const event = await changed
    assertEquals('one two', event.detail.value)
    assertEquals('one two', dialog.syncCode)
    assertEquals('one two', await proxy.whenCalled('getWordsCount'))
  })

  test('the validation error is shown in input mode', async () => {
    await createDialog('input', 'bad code')
    assertEquals(0, dialog.shadowRoot.querySelectorAll('.invalid-sync-code').length)
    dialog.syncCodeValidationError = 'Invalid sync code'
    await microtasksFinished()
    assertEquals(
        'Invalid sync code',
        query(dialog.shadowRoot, '.invalid-sync-code').textContent.trim())
  })

  test('closing clears the type and the validation error', async () => {
    await createDialog('input', 'bad code')
    dialog.syncCodeValidationError = 'Invalid sync code'
    await microtasksFinished()
    const changed = eventToPromise('code-type-changed', dialog)
    query(dialog.shadowRoot, 'cr-dialog').dispatchEvent(new CustomEvent('close'))
    await changed
    await microtasksFinished()
    assertEquals(null, dialog.codeType)
    assertEquals('', dialog.syncCodeValidationError)
    assertEquals(0, dialog.shadowRoot.querySelectorAll('cr-dialog').length)
  })
})

suite('BraveSyncSetup', () => {
  let proxy: TestBraveSyncBrowserProxy
  let setupElement: Setup

  function getCodeDialog() {
    return setupElement.shadowRoot.querySelector(
        'settings-brave-sync-code-dialog')
  }

  setup(async () => {
    document.body.replaceChildren()
    stubConfirm()
    proxy = new TestBraveSyncBrowserProxy()
    BraveSyncBrowserProxy.setInstance(proxy)
    setupElement = document.createElement('settings-brave-sync-setup')
    document.body.appendChild(setupElement)
    await microtasksFinished()
  })

  teardown(restoreConfirm)

  // Joins a chain and types a code into the dialog.
  async function joinWithCode(code: string) {
    query<HTMLElement>(setupElement.shadowRoot, '.actions cr-button:not(.action-button)').click()
    await microtasksFinished()
    const dialog = getCodeDialog()
    assert(dialog)
    typeInto(
        query<HTMLTextAreaElement>(dialog.shadowRoot, '.sync-code-text'), code)
    await microtasksFinished()
    return dialog
  }

  test('no dialog is shown initially', () => {
    assertEquals(null, getCodeDialog())
  })

  test('starting a chain fetches a code and offers the devices', async () => {
    query<HTMLElement>(setupElement.shadowRoot, '.action-button').click()
    await proxy.whenCalled('getSyncCode')
    await microtasksFinished()
    const dialog = getCodeDialog()
    assert(dialog)
    assertEquals('choose', dialog.codeType)
    assertEquals(proxy.syncCode, dialog.syncCode)
    assertEquals('choose', setupElement.syncCodeDialogType)
    assertEquals(proxy.syncCode, setupElement.syncCode)
  })

  test('joining a chain opens an empty input dialog', async () => {
    query<HTMLElement>(setupElement.shadowRoot, '.actions cr-button:not(.action-button)').click()
    await microtasksFinished()
    const dialog = getCodeDialog()
    assert(dialog)
    assertEquals('input', dialog.codeType)
    assertEquals(undefined, setupElement.syncCode)
  })

  test('a typed code reaches the setup element', async () => {
    await joinWithCode('one two three')
    assertEquals('one two three', setupElement.syncCode)
  })

  test('declining the security warning does not submit', async () => {
    const dialog = await joinWithCode('one two three')
    confirmResult = false
    dialog.dispatchEvent(new CustomEvent('done'))
    await microtasksFinished()
    assertEquals(1, confirmCount)
    assertEquals(0, proxy.getCallCount('setSyncCode'))
    assertTrue(!!getCodeDialog())
  })

  test('accepting submits the code and reports success', async () => {
    const dialog = await joinWithCode('one two three')
    const success = eventToPromise('setup-success', setupElement)
    dialog.dispatchEvent(new CustomEvent('done'))
    assertEquals('one two three', await proxy.whenCalled('setSyncCode'))
    await success
    await microtasksFinished()
    assertEquals(null, setupElement.syncCodeDialogType)
    assertEquals(null, getCodeDialog())
  })

  test('a rejected code shows the error and keeps the dialog', async () => {
    proxy.setSyncCodeResult = 'Invalid sync code'
    const dialog = await joinWithCode('bad code')
    let succeeded = false
    setupElement.addEventListener('setup-success', () => succeeded = true)
    dialog.dispatchEvent(new CustomEvent('done'))
    await proxy.whenCalled('setSyncCode')
    await microtasksFinished()
    assertFalse(succeeded)
    const stillOpen = getCodeDialog()
    assert(stillOpen)
    assertEquals('input', stillOpen.codeType)
    assertEquals(
        'Invalid sync code',
        query(stillOpen.shadowRoot, '.invalid-sync-code').textContent.trim())
  })
})

suite('BraveSyncDeleteAccountDialog', () => {
  let proxy: TestBraveSyncBrowserProxy
  let dialog: DeleteAccountDialog

  setup(async () => {
    document.body.replaceChildren()
    proxy = new TestBraveSyncBrowserProxy()
    BraveSyncBrowserProxy.setInstance(proxy)
    dialog = document.createElement('settings-brave-sync-delete-account-dialog')
    dialog.doingDeleteAccount = true
    document.body.appendChild(dialog)
    await microtasksFinished()
  })

  test('cancelling closes the dialog without deleting', async () => {
    const changed = eventToPromise<CustomEvent<{value: boolean}>>(
        'doing-delete-account-changed', dialog)
    query<HTMLElement>(dialog.shadowRoot, 'cr-button:not(.action-button)').click()
    const event = await changed
    assertFalse(event.detail.value)
    assertFalse(dialog.doingDeleteAccount)
    assertEquals(0, proxy.getCallCount('permanentlyDeleteSyncAccount'))
  })

  test('deleting closes the dialog on success', async () => {
    query<HTMLElement>(dialog.shadowRoot, '.action-button').click()
    await proxy.whenCalled('permanentlyDeleteSyncAccount')
    await microtasksFinished()
    assertFalse(dialog.doingDeleteAccount)
    assertEquals(
        0, dialog.shadowRoot.querySelectorAll('.delete-account-error').length)
  })

  test('a failure shows the error and keeps the dialog open', async () => {
    proxy.deleteAccountResult = 'Could not delete'
    query<HTMLElement>(dialog.shadowRoot, '.action-button').click()
    await proxy.whenCalled('permanentlyDeleteSyncAccount')
    await microtasksFinished()
    assertTrue(dialog.doingDeleteAccount)
    assertEquals(
        'Could not delete',
        query(dialog.shadowRoot, '.delete-account-error').textContent.trim())
  })

  test('the buttons are hidden while deleting', async () => {
    let finishDelete: (success: boolean) => void = () => {}
    proxy.deleteAccountPromise =
        new Promise((resolve) => {finishDelete = resolve})
    query<HTMLElement>(dialog.shadowRoot, '.action-button').click()
    await proxy.whenCalled('permanentlyDeleteSyncAccount')
    await microtasksFinished()
    assertEquals(
        1, dialog.shadowRoot.querySelectorAll('.delete-account-in-progress').length)
    assertEquals(0, dialog.shadowRoot.querySelectorAll('cr-button').length)

    finishDelete(true)
    await microtasksFinished()
    assertFalse(dialog.doingDeleteAccount)
  })
})

suite('BraveSyncConfigure', () => {
  let proxy: TestBraveSyncBrowserProxy
  let configure: Configure

  async function createConfigure(syncCode?: string) {
    configure = document.createElement('settings-brave-sync-configure')
    configure.syncCode = syncCode
    document.body.appendChild(configure)
    await proxy.whenCalled('getDeviceList')
    await microtasksFinished()
  }

  function getRows() {
    return configure.shadowRoot.querySelectorAll('.device-list tbody tr')
  }

  function getDeviceActionButtons() {
    return configure.shadowRoot.querySelectorAll<HTMLElement>(
        '.device-actions cr-button')
  }

  function getChainActionButtons() {
    return configure.shadowRoot.querySelectorAll<HTMLElement>(
        '.chain-actions cr-button')
  }

  setup(() => {
    document.body.replaceChildren()
    resetRouterForTesting()
    SyncBrowserProxyImpl.setInstance(new TestSyncBrowserProxy())
    stubConfirm()
    proxy = new TestBraveSyncBrowserProxy()
    BraveSyncBrowserProxy.setInstance(proxy)
    proxy.deviceList = [
      makeDevice({name: 'Laptop', guid: 'laptop-guid', isCurrentDevice: true,
                  supportsSelfDelete: false}),
      makeDevice({name: 'Phone', guid: 'phone-guid'}),
    ]
  })

  teardown(restoreConfirm)

  test('lists the devices and allows removing only some', async () => {
    await createConfigure()
    const rows = getRows()
    assertEquals(2, rows.length)
    assertEquals(0, rows[0]!.querySelectorAll('.delete-button').length)
    assertEquals(1, rows[1]!.querySelectorAll('.delete-button').length)
    assertTrue(rows[0]!.textContent.includes('Laptop'))
    assertTrue(rows[1]!.textContent.includes('Phone'))
  })

  test('updates the list when the devices change', async () => {
    await createConfigure()
    webUIListenerCallback(
        'device-info-changed', [makeDevice({name: 'Tablet'})])
    await microtasksFinished()
    const rows = getRows()
    assertEquals(1, rows.length)
    assertTrue(rows[0]!.textContent.includes('Tablet'))
  })

  test('removing a device asks for confirmation', async () => {
    await createConfigure()
    query<HTMLElement>(getRows()[1]!, '.delete-button').click()
    assertEquals('phone-guid', await proxy.whenCalled('deleteDevice'))
    assertEquals(1, confirmCount)
  })

  test('declining the confirmation keeps the device', async () => {
    await createConfigure()
    confirmResult = false
    query<HTMLElement>(getRows()[1]!, '.delete-button').click()
    await microtasksFinished()
    assertEquals(1, confirmCount)
    assertEquals(0, proxy.getCallCount('deleteDevice'))
  })

  test('viewing the code fetches it and shows the words', async () => {
    await createConfigure()
    getDeviceActionButtons()[0]!.click()
    await proxy.whenCalled('getSyncCode')
    await microtasksFinished()
    const dialog = query<CodeDialog>(
        configure.shadowRoot, 'settings-brave-sync-code-dialog')
    assertEquals('words', dialog.codeType)
    assertEquals(proxy.syncCode, dialog.syncCode)
    assertEquals(proxy.syncCode, configure.syncCode)
  })

  test('a known code is not fetched again', async () => {
    await createConfigure('known code')
    getDeviceActionButtons()[0]!.click()
    await microtasksFinished()
    assertEquals(0, proxy.getCallCount('getSyncCode'))
    assertEquals(
        'known code',
        query<CodeDialog>(
            configure.shadowRoot, 'settings-brave-sync-code-dialog').syncCode)
  })

  test('adding a device offers the device chooser', async () => {
    await createConfigure('known code')
    getDeviceActionButtons()[1]!.click()
    await microtasksFinished()
    assertEquals(
        'choose',
        query<CodeDialog>(
            configure.shadowRoot, 'settings-brave-sync-code-dialog').codeType)
  })

  test('the code dialog is removed when it is done or closed', async () => {
    await createConfigure('known code')
    getDeviceActionButtons()[0]!.click()
    await microtasksFinished()
    const dialog = query<CodeDialog>(
        configure.shadowRoot, 'settings-brave-sync-code-dialog')
    dialog.dispatchEvent(new CustomEvent('done'))
    await microtasksFinished()
    assertEquals(
        null,
        configure.shadowRoot.querySelector('settings-brave-sync-code-dialog'))

    getDeviceActionButtons()[0]!.click()
    await microtasksFinished()
    const reopened = query<CodeDialog>(
        configure.shadowRoot, 'settings-brave-sync-code-dialog')
    query(reopened.shadowRoot, 'cr-dialog').dispatchEvent(new CustomEvent('close'))
    await microtasksFinished()
    assertEquals(
        null,
        configure.shadowRoot.querySelector('settings-brave-sync-code-dialog'))
  })

  test('resetting the chain clears the code and returns to setup', async () => {
    await createConfigure('known code')
    Router.getInstance().navigateTo(routes.BRAVE_SYNC_SETUP)
    getChainActionButtons()[0]!.click()
    await proxy.whenCalled('resetSyncChain')
    await microtasksFinished()
    assertEquals(1, confirmCount)
    assertEquals(undefined, configure.syncCode)
    assertEquals(routes.BRAVE_SYNC, Router.getInstance().getCurrentRoute())
  })

  test('declining the reset keeps the chain', async () => {
    await createConfigure('known code')
    confirmResult = false
    getChainActionButtons()[0]!.click()
    await microtasksFinished()
    assertEquals(0, proxy.getCallCount('resetSyncChain'))
    assertEquals('known code', configure.syncCode)
  })

  test('deleting the account opens its dialog, which closes itself', async () => {
    await createConfigure('known code')
    getChainActionButtons()[1]!.click()
    await microtasksFinished()
    assertEquals(undefined, configure.syncCode)
    const dialog = query<DeleteAccountDialog>(
        configure.shadowRoot, 'settings-brave-sync-delete-account-dialog')
    query<HTMLElement>(dialog.shadowRoot, 'cr-button:not(.action-button)').click()
    await microtasksFinished()
    assertEquals(
        null,
        configure.shadowRoot.querySelector(
            'settings-brave-sync-delete-account-dialog'))
  })
})

suite('BraveSyncSubpage', () => {
  let syncProxy: TestSyncBrowserProxy
  let braveProxy: TestBraveSyncBrowserProxy
  let subpage: Subpage

  async function createSubpage(syncStatus: Partial<BraveSyncStatus>) {
    subpage = document.createElement('settings-brave-sync-subpage')
    subpage.syncStatus = makeStatus(syncStatus)
    document.body.appendChild(subpage)
    await microtasksFinished()
  }

  function getMessageRows() {
    return subpage.shadowRoot.querySelectorAll<HTMLElement>('.cr-row.first')
  }

  setup(() => {
    document.body.replaceChildren()
    resetRouterForTesting()
    stubConfirm()
    syncProxy = new TestSyncBrowserProxy()
    SyncBrowserProxyImpl.setInstance(syncProxy)
    braveProxy = new TestBraveSyncBrowserProxy()
    BraveSyncBrowserProxy.setInstance(braveProxy)
  })

  teardown(() => {
    // Removing the subpage unregisters its window listeners.
    document.body.replaceChildren()
    restoreConfirm()
  })

  test('shows setup during the first setup', async () => {
    await createSubpage({firstSetupInProgress: true})
    assertTrue(!!subpage.shadowRoot.querySelector('settings-brave-sync-setup'))
    assertEquals(
        null, subpage.shadowRoot.querySelector('settings-brave-sync-configure'))
  })

  test('shows the configuration once set up', async () => {
    await createSubpage({firstSetupInProgress: false})
    assertEquals(
        null, subpage.shadowRoot.querySelector('settings-brave-sync-setup'))
    assertTrue(
        !!subpage.shadowRoot.querySelector('settings-brave-sync-configure'))
  })

  test('follows the status changing', async () => {
    await createSubpage({firstSetupInProgress: true})
    subpage.syncStatus = makeStatus({firstSetupInProgress: false})
    await microtasksFinished()
    assertEquals(
        null, subpage.shadowRoot.querySelector('settings-brave-sync-setup'))
    assertTrue(
        !!subpage.shadowRoot.querySelector('settings-brave-sync-configure'))
  })

  test('hides the sync section when sync is disabled', async () => {
    await createSubpage({disabled: true})
    assertEquals(null, subpage.shadowRoot.querySelector('#sync-section'))
    assertFalse(
        query<HTMLElement>(subpage.shadowRoot, '#sync-separator').hidden)
  })

  test('shows only the administrator message when managed', async () => {
    await createSubpage({managed: true, disabled: true})
    const rows = getMessageRows()
    assertFalse(rows[0]!.hidden)
    assertTrue(rows[1]!.hidden)
    assertTrue(rows[2]!.hidden)
  })

  test('shows the locked safe storage message', async () => {
    await createSubpage(
        {hasSyncWordsDecryptionError: true, isOsEncryptionAvailable: false})
    const rows = getMessageRows()
    assertTrue(rows[0]!.hidden)
    assertFalse(rows[1]!.hidden)
    assertTrue(rows[2]!.hidden)
    assertEquals(null, subpage.shadowRoot.querySelector('#sync-section'))
  })

  test('offers to rejoin when the code cannot be decrypted', async () => {
    await createSubpage(
        {hasSyncWordsDecryptionError: true, isOsEncryptionAvailable: true})
    const rows = getMessageRows()
    assertTrue(rows[0]!.hidden)
    assertTrue(rows[1]!.hidden)
    assertFalse(rows[2]!.hidden)
  })

  test('rejoining resets the chain and asks for a code', async () => {
    await createSubpage(
        {hasSyncWordsDecryptionError: true, isOsEncryptionAvailable: true})
    const changed = eventToPromise('sync-code-dialog-type-changed', subpage)
    query<HTMLElement>(getMessageRows()[2]!, 'cr-button').click()
    await braveProxy.whenCalled('resetSyncChain')
    await changed
    assertEquals(1, confirmCount)
    assertEquals('input', subpage.syncCodeDialogType)
  })

  test('declining the rejoin keeps the chain', async () => {
    await createSubpage(
        {hasSyncWordsDecryptionError: true, isOsEncryptionAvailable: true})
    confirmResult = false
    query<HTMLElement>(getMessageRows()[2]!, 'cr-button').click()
    await microtasksFinished()
    assertEquals(0, braveProxy.getCallCount('resetSyncChain'))
    assertEquals(null, subpage.syncCodeDialogType)
  })

  test('the code dialog type of setup is passed on', async () => {
    await createSubpage({firstSetupInProgress: true})
    const setupElement = query<Setup>(
        subpage.shadowRoot, 'settings-brave-sync-setup')
    setupElement.syncCodeDialogType = 'input'
    await microtasksFinished()
    assertEquals('input', subpage.syncCodeDialogType)
  })

  test('notifies the browser when visiting the setup route', async () => {
    Router.getInstance().navigateTo(routes.BRAVE_SYNC_SETUP)
    await createSubpage({firstSetupInProgress: true})
    await syncProxy.whenCalled('didNavigateToSyncPage')

    Router.getInstance().navigateTo(routes.BRAVE_SYNC)
    // Leaving without completing the setup aborts it.
    assertTrue(await syncProxy.whenCalled('didNavigateAwayFromSyncPage'))
  })

  test('completing setup leaves the setup route without aborting', async () => {
    Router.getInstance().navigateTo(routes.BRAVE_SYNC_SETUP)
    await createSubpage({firstSetupInProgress: true})
    await syncProxy.whenCalled('didNavigateToSyncPage')

    query(subpage.shadowRoot, 'settings-brave-sync-setup')
        .dispatchEvent(new CustomEvent('setup-success'))
    assertFalse(await syncProxy.whenCalled('didNavigateAwayFromSyncPage'))
    assertEquals(routes.BRAVE_SYNC, Router.getInstance().getCurrentRoute())
  })
})

suite('BraveSyncManageDevicesPage', () => {
  let page: ManageDevicesPage

  setup(async () => {
    document.body.replaceChildren()
    resetRouterForTesting()
    page = document.createElement('settings-brave-sync-manage-devices-page')
    page.label = 'Manage sync'
    document.body.appendChild(page)
    await microtasksFinished()
  })

  test('the row shows the label', () => {
    assertEquals('Manage sync', query(page.shadowRoot, '#brave-sync-setup')
                                    .getAttribute('label'))
  })

  test('clicking the row opens the sync setup subpage', async () => {
    query<HTMLElement>(page.shadowRoot, '#brave-sync-setup').click()
    await microtasksFinished()
    assertEquals(
        routes.BRAVE_SYNC_SETUP, Router.getInstance().getCurrentRoute())
  })
})

suite('BraveSyncPageIndex', () => {
  let syncProxy: TestSyncBrowserProxy
  let braveProxy: TestBraveSyncBrowserProxy
  let pageIndex: PageIndex

  async function createPageIndex(syncStatus: Partial<BraveSyncStatus>) {
    braveProxy.syncStatus = makeStatus(syncStatus)
    pageIndex = document.createElement('settings-brave-sync-page-index')
    document.body.appendChild(pageIndex)
    await braveProxy.whenCalled('getSyncStatus')
    await microtasksFinished()
  }

  function getLabel() {
    return query<ManageDevicesPage>(
               pageIndex.shadowRoot, 'settings-brave-sync-manage-devices-page')
        .label
  }

  async function sendSyncPrefs(passphraseRequired: boolean) {
    webUIListenerCallback(
        'sync-prefs-changed', {...getSyncAllPrefs(), passphraseRequired})
    await microtasksFinished()
  }

  setup(() => {
    document.body.replaceChildren()
    resetRouterForTesting()
    syncProxy = new TestSyncBrowserProxy()
    SyncBrowserProxyImpl.setInstance(syncProxy)
    braveProxy = new TestBraveSyncBrowserProxy()
    BraveSyncBrowserProxy.setInstance(braveProxy)
  })

  test('the label asks to set up during the first setup', async () => {
    await createPageIndex({firstSetupInProgress: true})
    assertEquals(
        pageIndex.i18n('braveSyncSetupActionLabel'), getLabel())
  })

  test('the label offers to manage once set up', async () => {
    await createPageIndex({firstSetupInProgress: false})
    assertEquals(
        pageIndex.i18n('braveSyncManageActionLabel'), getLabel())
  })

  test('the label reports a decryption error', async () => {
    await createPageIndex({hasSyncWordsDecryptionError: true})
    assertEquals(
        pageIndex.i18n('braveSyncCouldNotSyncActionLabel'), getLabel())
  })

  test('the label follows status changes pushed by the browser', async () => {
    await createPageIndex({firstSetupInProgress: true})
    const status: SyncStatus = {
      firstSetupInProgress: false,
      signedInState: SignedInState.SYNCING,
    }
    webUIListenerCallback('sync-status-changed', status)
    await microtasksFinished()
    assertEquals(
        pageIndex.i18n('braveSyncManageActionLabel'), getLabel())
  })

  test('the status is passed to the subpage', async () => {
    await createPageIndex({firstSetupInProgress: true})
    const subpage = query<Subpage>(
        pageIndex.shadowRoot, 'settings-brave-sync-subpage')
    assertTrue(!!subpage.syncStatus?.firstSetupInProgress)
  })

  test('the code is not used as a passphrase during first setup', async () => {
    await createPageIndex({firstSetupInProgress: true})
    await sendSyncPrefs(false)
    assertEquals(0, braveProxy.getCallCount('getPureSyncCode'))
    assertEquals(0, syncProxy.getCallCount('setEncryptionPassphrase'))
  })

  test('the code becomes the encryption passphrase once set up', async () => {
    await createPageIndex({firstSetupInProgress: false})
    await sendSyncPrefs(false)
    assertEquals(
        braveProxy.pureSyncCode,
        await syncProxy.whenCalled('setEncryptionPassphrase'))
    assertEquals(0, syncProxy.getCallCount('setDecryptionPassphrase'))
  })

  test('the code is used to decrypt when a passphrase is required', async () => {
    await createPageIndex({firstSetupInProgress: false})
    await sendSyncPrefs(true)
    assertEquals(
        braveProxy.pureSyncCode,
        await syncProxy.whenCalled('setDecryptionPassphrase'))
    assertEquals(0, syncProxy.getCallCount('setEncryptionPassphrase'))
  })
})
