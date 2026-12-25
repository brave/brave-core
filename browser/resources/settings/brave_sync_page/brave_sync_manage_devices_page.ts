// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '../settings_vars.css.js';

import { I18nMixinLit } from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { Router } from '../router.js';
import { SettingsViewMixinLit } from '../settings_page/settings_view_mixin_lit.js';

import { getCss } from './brave_sync_manage_devices_page.css.js'
import { getHtml } from './brave_sync_manage_devices_page.html.js'

const SettingsBraveSyncManageDevicesPageElementBase =
  SettingsViewMixinLit(I18nMixinLit(CrLitElement))

export class SettingsBraveSyncManageDevicesPageElement extends SettingsBraveSyncManageDevicesPageElementBase {
  static get is() {
    return 'settings-brave-sync-manage-devices-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      label: {
        type: String,
      },
    };
  }

  accessor label: string = '';

  protected onSyncClick_() {
    // Users can go to sync subpage regardless of sync status.
    const router = Router.getInstance();
    router.navigateTo(router.getRoutes().BRAVE_SYNC_SETUP);
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'setup':
        return this.shadowRoot.querySelector('#brave-sync-setup')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-sync-manage-devices-page': SettingsBraveSyncManageDevicesPageElement;
  }
}

customElements.define(
  SettingsBraveSyncManageDevicesPageElement.is, SettingsBraveSyncManageDevicesPageElement)
