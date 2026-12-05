// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';

import type { CrViewManagerElement } from 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';
import { WebUiListenerMixinLit } from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js';
import { loadTimeData } from '../i18n_setup.js'

import { PerformanceBrowserProxy, PerformanceBrowserProxyImpl } from '../performance_page/performance_browser_proxy.js'

import { routes } from '../route.js';
import { RouteObserverMixinLit, Router } from '../router.js';
import type { Route } from '../router.js';
import type { SettingsPlugin } from '../settings_main/settings_plugin.js';
import { SearchableViewContainerMixinLit } from '../settings_page/searchable_view_container_mixin_lit.js';

import { getCss } from './brave_system_page_index.css.js';
import { getHtml } from './brave_system_page_index.html.js';
import * as BraveOriginMojom from '../brave_origin_settings.mojom-webui.js'

// <if expr="enable_brave_vpn_wireguard">
import '../brave_system_page/brave_vpn_page.js'
// </if>
import '../brave_origin_page/brave_origin_onboarding.js'
import '../shortcuts_page/shortcuts_page.js'

export interface SettingsBraveSystemPageIndexElement {
  $: {
    viewManager: CrViewManagerElement,
  };
}

let initialHasBattery = false;
const performanceBrowserProxy = PerformanceBrowserProxyImpl.getInstance()

// Try and determine battery status when the file is loaded - if we don't then the first search won't find the battery section.
performanceBrowserProxy.getDeviceHasBattery().then((hasBattery) => {
  initialHasBattery = hasBattery;
})

const SettingsBraveExtensionsPageIndexElementBase =
  SearchableViewContainerMixinLit(
    RouteObserverMixinLit(WebUiListenerMixinLit(CrLitElement)));

export class SettingsBraveSystemPageIndexElement extends
  SettingsBraveExtensionsPageIndexElementBase implements SettingsPlugin {
  static get is() {
    return 'settings-brave-system-page-index';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      showBatterySettings_: {type: Boolean},
      // <if expr="enable_brave_vpn_wireguard">
      showVPNPage_: {type: Boolean},
      // </if>
      showOriginOnboarding_: {type: Boolean},
    };
  }

  /**
   * Used to hide battery settings section if the device has no battery
   */
  protected accessor showBatterySettings_: boolean = false;
  protected readonly showShortcutsPage_: boolean =
    loadTimeData.getBoolean('areShortcutsSupported');
  protected accessor showOriginOnboarding_: boolean =
    loadTimeData.getBoolean('isBraveOriginFeatureEnabled') &&
    !loadTimeData.getBoolean('isBraveOriginBrandedBuild');

  // <if expr="enable_brave_vpn_wireguard">
  protected accessor showVPNPage_: boolean =
    loadTimeData.getBoolean('isBraveVPNEnabled')
    // <if expr="is_macosx">
    && loadTimeData.getBoolean('isBraveVPNWireguardEnabledOnMac')
    // </if>
    ;
  // </if>

  private braveOriginHandler_:
      BraveOriginMojom.BraveOriginSettingsHandlerRemote | null = null
  private boundOnVisibilityChange_: (() => void) | null = null

  constructor() {
    super();

    this.addWebUiListener(
      'device-has-battery-changed', this.hasBatteryChanged_)
    this.hasBatteryChanged_(initialHasBattery)

    // Note: In case the battery status is not known yet, try and fetch it again. This can happen if you load the page on a search for
    // 'battery'.
    if (!initialHasBattery) {
      performanceBrowserProxy.getDeviceHasBattery().then(this.hasBatteryChanged_)
    }

    // If Origin onboarding is enabled, check if the user has already purchased
    // and hide it if so.
    if (this.showOriginOnboarding_) {
      this.braveOriginHandler_ =
          BraveOriginMojom.BraveOriginSettingsHandler.getRemote()
      this.checkOriginPurchaseState_()

      // Re-check when tab becomes visible (user may return from account page)
      this.boundOnVisibilityChange_ = this.onVisibilityChange_.bind(this)
      document.addEventListener('visibilitychange',
          this.boundOnVisibilityChange_)
    }
  }

  override disconnectedCallback() {
    super.disconnectedCallback()
    if (this.boundOnVisibilityChange_) {
      document.removeEventListener('visibilitychange',
          this.boundOnVisibilityChange_)
      this.boundOnVisibilityChange_ = null
    }
  }

  private onVisibilityChange_() {
    if (document.visibilityState === 'visible' &&
        this.showOriginOnboarding_) {
      this.checkOriginPurchaseState_()
    }
  }

  private async checkOriginPurchaseState_() {
    if (!this.braveOriginHandler_) {
      return
    }
    const {isPurchased} =
        await this.braveOriginHandler_.refreshPurchaseState()
    if (isPurchased && this.showOriginOnboarding_) {
      this.showOriginOnboarding_ = false
      this.showDefaultViews_()
    }
  }

  private hasBatteryChanged_ = (hasBattery: boolean) => {
    this.showBatterySettings_ = hasBattery;

    // If we get informed whether we have a battery while on the system page,
    // show the default views again to show/hide the battery section.
    const currentRoute = Router.getInstance().currentRoute;
    if (currentRoute === routes.SYSTEM || currentRoute === routes.BASIC) {
      queueMicrotask(() => {
        this.showDefaultViews_();
      })
    }
  }

  private async showDefaultViews_() {
    const views = ['system']
    // <if expr="enable_brave_vpn_wireguard">
    if (this.showVPNPage_) {
      views.push('vpn')
    }
    // </if>

    views.push('memory')

    if (this.showBatterySettings_) {
      views.push('battery')
    }

    if (this.showOriginOnboarding_) {
      views.push('origin-onboarding')
    }

    // The views are only stamped once the pending render has completed.
    await this.updateComplete;
    this.$.viewManager.switchViews(views, 'no-animation', 'no-animation');
  }

  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute);

    // Need to wait for currentRouteChanged observers on child views to run
    // first, before switching views.
    queueMicrotask(() => {
      switch (newRoute) {
        case routes.SYSTEM:
        case routes.BASIC:
          this.showDefaultViews_();
          break;
        case routes.SHORTCUTS:
          this.$.viewManager.switchView(
            'shortcuts', 'no-animation', 'no-animation');
          break;
      }
    });
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-system-page-index': SettingsBraveSystemPageIndexElement;
  }
}

customElements.define(
  SettingsBraveSystemPageIndexElement.is, SettingsBraveSystemPageIndexElement);
