// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/cr_icon/cr_icon.js'
import 'chrome://resources/cr_elements/cr_icon_button/cr_icon_button.js'
import 'chrome://resources/cr_elements/icons.html.js'
import 'chrome://resources/cr_elements/cr_shared_vars.css.js'
import '../settings_vars.css.js'
import '../people_page/sync_controls.js'
import './brave_sync_configure.js'
import './brave_sync_setup.js'

import {
  StatusAction,
  SyncBrowserProxyImpl
} from '/shared/settings/people_page/sync_browser_proxy.js'

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {assert} from 'chrome://resources/js/assert.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {Router, RouteObserverMixinLit} from '../router.js'

import {
  BraveSyncBrowserProxy,
  BraveSyncStatus
} from './brave_sync_browser_proxy.js'

import {getCss} from './brave_sync_subpage.css.js'
import {getHtml} from './brave_sync_subpage.html.js'

type PageStatus = 'configure' | 'setup' | 'spinner'

type SyncCodeDialogType = 'qr' | 'words' | 'input' | 'choose' | null

const SettingsBraveSyncSubpageElementBase =
  I18nMixinLit(RouteObserverMixinLit(CrLitElement))

export class SettingsBraveSyncSubpageElement extends SettingsBraveSyncSubpageElementBase {
  static get is() {
    return 'settings-brave-sync-subpage'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      pageStatus_: {type: String},

      /** @type {BraveSyncStatus} */
      syncStatus: {type: Object},

      syncLabel: {type: String},

      syncCodeDialogType: {
        type: String,
        notify: true,
      },
    }
  }

  private accessor pageStatus_: PageStatus = 'configure'
  accessor syncStatus: BraveSyncStatus | undefined = undefined
  accessor syncLabel: string = ''
  accessor syncCodeDialogType: SyncCodeDialogType = null

  private browserProxy_ = SyncBrowserProxyImpl.getInstance()

  private braveSyncBrowserProxy_: BraveSyncBrowserProxy =
    BraveSyncBrowserProxy.getInstance()

  /**
   * The beforeunload callback is used to show the 'Leave site' dialog. This
   * makes sure that the user has the chance to go back and confirm the sync
   * opt-in before leaving.
   *
   * This property is non-null if the user is currently navigated on the sync
   * settings route.
   */
  private beforeunloadCallback_: ((e: Event) => void) | null = null

  /**
   * The unload callback is used to cancel the sync setup when the user hits
   * the browser back button after arriving on the page.
   * Note: Cases like closing the tab or reloading don't need to be handled,
   * because they are already caught in |PeopleHandler::~PeopleHandler|
   * from the C++ code.
   */
  private unloadCallback_: ((e: Event) => void) | null = null

  /**
   * Whether the user completed setup successfully.
   */
  private setupSuccessful_: boolean = false

  protected syncDisabledByAdmin_(): boolean {
    return !!this.syncStatus?.managed
  }

  protected hasLockedSafeStorage_(): boolean {
    return !!this.syncStatus &&
      this.syncStatus.hasSyncWordsDecryptionError &&
      !this.syncStatus.isOsEncryptionAvailable
  }

  protected hasUnlockedSafeStorageCannotDecryptSeed_(): boolean {
    return !!this.syncStatus &&
      this.syncStatus.hasSyncWordsDecryptionError &&
      this.syncStatus.isOsEncryptionAvailable
  }

  protected syncSectionDisabled_(): boolean {
    return this.syncStatus !== undefined &&
      (!!this.syncStatus.disabled ||
       this.syncStatus.hasSyncWordsDecryptionError ||
       (!!this.syncStatus.hasError &&
        this.syncStatus.statusAction !==
          StatusAction.ENTER_PASSPHRASE &&
        this.syncStatus.statusAction !==
          StatusAction.RETRIEVE_TRUSTED_VAULT_KEYS))
  }

  override currentRouteChanged() {
    const router = Router.getInstance()
    if (router.getCurrentRoute() === router.getRoutes().BRAVE_SYNC_SETUP) {
      this.onNavigateToPage_()
      return
    }

    if (router.getRoutes().BRAVE_SYNC_SETUP.
      contains(router.getCurrentRoute())) {
      return
    }

    this.onNavigateAwayFromPage_()
  }

  override connectedCallback() {
    super.connectedCallback()
    const router = Router.getInstance()
    if (router.getCurrentRoute() === router.getRoutes().BRAVE_SYNC_SETUP) {
      this.onNavigateToPage_()
    }
  }

  override disconnectedCallback() {
    const router = Router.getInstance()
    if (router.getRoutes().BRAVE_SYNC_SETUP.
      contains(router.getCurrentRoute())) {
      this.onNavigateAwayFromPage_()
    }

    if (this.beforeunloadCallback_) {
      window.removeEventListener('beforeunload', this.beforeunloadCallback_)
      this.beforeunloadCallback_ = null
    }
    if (this.unloadCallback_) {
      window.removeEventListener('unload', this.unloadCallback_)
      this.unloadCallback_ = null
    }

    super.disconnectedCallback()
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    if (changedProperties.has('syncStatus')) {
      this.updatePageStatus_()
    }
  }

  private updatePageStatus_() {
    const isFirstSetup = this.syncStatus && this.syncStatus.firstSetupInProgress
    this.pageStatus_ = isFirstSetup ? 'setup' : 'configure'
  }

  protected isStatus_(expectedPageStatus: PageStatus): boolean {
    return expectedPageStatus === this.pageStatus_
  }

  private onNavigateToPage_() {
    const router = Router.getInstance()
    assert(router.getCurrentRoute() === router.getRoutes().BRAVE_SYNC_SETUP)
    if (this.beforeunloadCallback_) {
      return
    }

    // Triggers push of prefs to our handler
    this.browserProxy_.didNavigateToSyncPage()

    this.beforeunloadCallback_ = event => {
      // When the user tries to leave the sync setup, show the 'Leave site'
      // dialog.
      if (this.syncStatus && this.syncStatus.firstSetupInProgress) {
        event.preventDefault()
        event.returnValue = false

        chrome.metricsPrivate.recordUserAction(
          'Signin_Signin_AbortAdvancedSyncSettings')
      }
    }
    window.addEventListener('beforeunload', this.beforeunloadCallback_)

    this.unloadCallback_ = this.onNavigateAwayFromPage_.bind(this)
    window.addEventListener('unload', this.unloadCallback_)
  }

  private onNavigateAwayFromPage_() {
    if (!this.beforeunloadCallback_) {
      return
    }

    this.browserProxy_.didNavigateAwayFromSyncPage(!this.setupSuccessful_)

    // Reset state as this component could actually be kept around even though
    // it is hidden.
    this.setupSuccessful_ = false

    window.removeEventListener('beforeunload', this.beforeunloadCallback_)
    this.beforeunloadCallback_ = null

    if (this.unloadCallback_) {
      window.removeEventListener('unload', this.unloadCallback_)
      this.unloadCallback_ = null
    }
  }

  protected onSyncCodeDialogTypeChanged_(
      e: CustomEvent<{value: SyncCodeDialogType}>) {
    this.syncCodeDialogType = e.detail.value
  }

  /**
   * Called when setup is complete and sync code is set
   */
  protected onSetupSuccess_() {
    this.setupSuccessful_ = true
    // This navigation causes the firstSetupInProgress flag to be marked as
    // false via `didNavigateAwayFromSyncPage`.
    const router = Router.getInstance()
    if (router.getCurrentRoute() === router.getRoutes().BRAVE_SYNC_SETUP) {
      router.navigateTo(router.getRoutes().BRAVE_SYNC)
    }
  }

  /**
   * Called when we see that OS safe storage is not locked, but we can't decrypt
   * the passphrase. So we proposing user to clear data and re-join the chain.
   */
  protected async onRejoinClick_() {
    const messageText = this.i18n('braveSyncResetConfirmation')
    const shouldReset = confirm(messageText)
    if (!shouldReset) {
      return
    }
    this.pageStatus_ = 'spinner'
    await this.braveSyncBrowserProxy_.resetSyncChain()

    this.syncCodeDialogType = 'input'
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-sync-subpage': SettingsBraveSyncSubpageElement;
  }
}

customElements.define(
  SettingsBraveSyncSubpageElement.is, SettingsBraveSyncSubpageElement)
