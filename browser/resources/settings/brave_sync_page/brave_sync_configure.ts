// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import './brave_sync_code_dialog.js';
import './brave_sync_delete_account_dialog.js';

import {SyncStatus} from '/shared/settings/people_page/sync_browser_proxy.js';
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {Router} from '../router.js';

import {BraveDeviceInfo, BraveSyncBrowserProxy} from './brave_sync_browser_proxy.js';
import {getCss} from './brave_sync_configure.css.js'
import {getHtml} from './brave_sync_configure.html.js'

/**
 * @fileoverview
 * 'settings-brave-sync-configure' is the set of controls which fetches, displays
 * and updates the sync configuration.
 */

type SyncCodeDialogType = 'qr' | 'words' | 'input' | 'choose' | null

const SettingsBraveSyncConfigureElementBase =
  I18nMixinLit(WebUiListenerMixinLit(CrLitElement))

export class SettingsBraveSyncConfigureElement extends SettingsBraveSyncConfigureElementBase {
  static get is() {
    return 'settings-brave-sync-configure'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      /**
       * The current sync status, supplied by parent element.
       */
      syncStatus: {type: Object},
      /**
       * Configured sync code
       */
      syncCode: {
        type: String,
        notify: true,
      },
      /**
       * List of devices in sync chain
       */
      deviceList_: {type: Array},
      /**
       * Sync code dialog type. Can only have 1 at a time, so use a single property.
       * 'qr' | 'words' | 'input' | 'choose' | null
       */
      syncCodeDialogType_: {type: String},
      /**
       * Displaying delete account dialog when true
       */
      syncDoingDeleteAccount_: {type: Boolean},
    };
  }

  accessor syncStatus: SyncStatus|undefined = undefined;
  accessor syncCode: string | undefined = undefined;
  protected accessor deviceList_: BraveDeviceInfo[] = [];
  protected accessor syncCodeDialogType_: SyncCodeDialogType = null;
  protected accessor syncDoingDeleteAccount_: boolean = false;

  browserProxy_: BraveSyncBrowserProxy = BraveSyncBrowserProxy.getInstance();

  override async connectedCallback() {
    super.connectedCallback()
    const deviceList = await this.browserProxy_.getDeviceList()
    this.addWebUiListener(
      'device-info-changed', this.handleDeviceInfo_.bind(this))
    this.handleDeviceInfo_(deviceList)
  }

  handleDeviceInfo_(deviceList: BraveDeviceInfo[]) {
    this.deviceList_ = deviceList
  }

  getDeviceDisplayDate(device: BraveDeviceInfo): string {
    const displayDate = new Date(0)
    displayDate.setUTCSeconds(device.lastUpdatedTimestamp)
    return displayDate.toDateString()
  }

  /*
   * This only sets sync code when it is not already set. It needs to be cleared
   * when sync chain reset
   */
  async ensureSetSyncCode_() {
    if (!!this.syncCode)
      return
    const syncCode = await this.browserProxy_.getSyncCode()
    this.syncCode = syncCode
  }

  protected async onViewSyncCodeClick_() {
    await this.ensureSetSyncCode_()
    this.syncCodeDialogType_ = 'words'
  }

  protected async onAddDeviceClick_() {
    await this.ensureSetSyncCode_()
    this.syncCodeDialogType_ = 'choose'
  }

  protected onCodeTypeChanged_(e: CustomEvent<{value: SyncCodeDialogType}>) {
    this.syncCodeDialogType_ = e.detail.value
  }

  protected onDoingDeleteAccountChanged_(e: CustomEvent<{value: boolean}>) {
    this.syncDoingDeleteAccount_ = e.detail.value
  }

  protected onSyncCodeDialogDone_() {
    this.syncCodeDialogType_ = null
  }

  protected async onResetSyncChainClick_() {
    const messageText = this.i18n('braveSyncResetConfirmation')
    const shouldReset = confirm(messageText)
    if (!shouldReset) {
      return
    }
    await this.browserProxy_.resetSyncChain();
    // Clear sync code because user might use the same page to create a new sync
    // chain without reload
    this.syncCode = undefined
    const router = Router.getInstance();
    router.navigateTo(router.getRoutes().BRAVE_SYNC);
  }

  protected onPermanentlyDeleteSyncAccountClick_() {
    // Clear sync code because after permanently deleting the chain user might
    // use the same page to create a new sync chain without reload. In worse
    // case, we will reload the sync code
    this.syncCode = undefined
    this.syncDoingDeleteAccount_ = true;
  }

  protected async onDeleteDeviceClick_(e: Event) {
    const messageText = this.i18n('braveSyncDeleteDeviceConfirmation')
    const shouldDeleteDevice = confirm(messageText)
    if (!shouldDeleteDevice) {
      return
    }
    const index = Number((e.currentTarget as HTMLElement).dataset['index'])
    const device: BraveDeviceInfo = this.deviceList_[index]!
    await this.browserProxy_.deleteDevice(device.guid);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-sync-configure': SettingsBraveSyncConfigureElement;
  }
}

customElements.define(
  SettingsBraveSyncConfigureElement.is, SettingsBraveSyncConfigureElement)
