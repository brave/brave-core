// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';
import 'chrome://resources/cr_elements/icons.html.js';
import '../settings_page/settings_subpage.js';
import '../settings_vars.css.js';
import './brave_sync_subpage.js';
import './brave_sync_manage_devices_page.js';
import type {CrViewManagerElement} from 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';

import {SyncBrowserProxy, SyncBrowserProxyImpl, SyncPrefs} from '/shared/settings/people_page/sync_browser_proxy.js';
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {Route, RouteObserverMixinLit} from '../router.js';
import {routes} from '../route.js';
import type {SettingsPlugin} from '../settings_main/settings_plugin.js';
import {SearchableViewContainerMixinLit} from '../settings_page/searchable_view_container_mixin_lit.js';


import {BraveSyncBrowserProxy, BraveSyncStatus} from './brave_sync_browser_proxy.js';
import {getCss} from './brave_sync_page_index.css.js'
import {getHtml} from './brave_sync_page_index.html.js'

/**
 * @fileoverview
 * 'settings-brave-sync-page-index' is the settings page containing brave's
 * custom sync.
 */

const SettingsBraveSyncPageIndexElementBase =
  SearchableViewContainerMixinLit(RouteObserverMixinLit(
      I18nMixinLit(WebUiListenerMixinLit(CrLitElement))))

export interface SettingsBraveSyncPageIndexElement {
  $: {
    viewManager: CrViewManagerElement,
  };
}

export class SettingsBraveSyncPageIndexElement extends SettingsBraveSyncPageIndexElementBase implements SettingsPlugin {
  static get is() {
    return 'settings-brave-sync-page-index'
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
       * The current sync status, supplied by SyncBrowserProxy.
       */
      syncStatus_: {type: Object},
      isEncryptionSet_: {type: Boolean},
    };
  }

  protected accessor syncStatus_: BraveSyncStatus | undefined = undefined;
  private accessor isEncryptionSet_: boolean = false;

  browserProxy_: SyncBrowserProxy = SyncBrowserProxyImpl.getInstance();
  braveBrowserProxy_: BraveSyncBrowserProxy = BraveSyncBrowserProxy.getInstance();

  protected syncLabel_(): string {
    if (this.syncStatus_ !== undefined &&
        this.syncStatus_.hasSyncWordsDecryptionError) {
        return this.i18n('braveSyncCouldNotSyncActionLabel');
    }
    const isAlreadySetup = this.syncStatus_ !== undefined &&
        !this.syncStatus_.firstSetupInProgress;
    const key = isAlreadySetup ? 'braveSyncManageActionLabel' : 'braveSyncSetupActionLabel';
    return this.i18n(key);
  }

  override connectedCallback() {
    super.connectedCallback()
    const onSyncStatus = this.handleSyncStatus_.bind(this)
    this.braveBrowserProxy_.getSyncStatus().then(
        (status: BraveSyncStatus) => onSyncStatus(status));
    this.addWebUiListener(
      'sync-prefs-changed', this.handleSyncPrefsChanged_.bind(this));
    this.addWebUiListener('sync-status-changed', onSyncStatus);
  }

  /**
   * Handler for when the sync state is pushed from the browser.
   */
  handleSyncStatus_(syncStatus: BraveSyncStatus) {
    this.syncStatus_ = syncStatus;
  }

  /**
   * Handler for when the sync preferences are updated.
   */
  async handleSyncPrefsChanged_(syncPrefs: SyncPrefs) {
    if (this.syncStatus_ && !this.syncStatus_.firstSetupInProgress) {
      const pureSyncCode = await this.braveBrowserProxy_.getPureSyncCode()
      if (syncPrefs.passphraseRequired) {
        await this.browserProxy_.setDecryptionPassphrase(pureSyncCode);
      } else if (!this.isEncryptionSet_) {
        this.browserProxy_.setEncryptionPassphrase(pureSyncCode)
        .then(successfullySet => {
          this.isEncryptionSet_ = successfullySet
        })
      }
    }
  }

  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute);

    // Need to wait for currentRouteChanged observers on child views to run
    // first, before switching views.
    queueMicrotask(() => {
      switch (newRoute) {
        case routes.BRAVE_SYNC:
        case routes.BASIC:
          this.$.viewManager.switchView(
              'braveSync', 'no-animation', 'no-animation');
          break;
        case routes.BRAVE_SYNC_SETUP:
          this.$.viewManager.switchView(
              'setup', 'no-animation', 'no-animation');
          break;
      }
    });
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-sync-page-index': SettingsBraveSyncPageIndexElement;
  }
}

customElements.define(
  SettingsBraveSyncPageIndexElement.is, SettingsBraveSyncPageIndexElement)
