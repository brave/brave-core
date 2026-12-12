// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';

import type { CrViewManagerElement } from 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js';

import { routes } from '../route.js';
import { RouteObserverMixinLit } from '../router.js';
import type { Route } from '../router.js';
import type { SettingsPlugin } from '../settings_main/settings_plugin.js';
import { SearchableViewContainerMixinLit } from '../settings_page/searchable_view_container_mixin_lit.js';
import { loadTimeData } from '../i18n_setup.js'

import { getCss } from './shields_page_index.css.js';
import { getHtml } from './shields_page_index.html.js';

// Subpages
import './default_brave_shields_page.js';
import './brave_adblock_subpage.js';
import '../ad_block_only_mode_page/ad_block_only_mode_page.js'


export interface SettingsShieldsPageIndexElement {
  $: {
    viewManager: CrViewManagerElement,
  };
}

const SettingsShieldsPageIndexElementBase =
  SearchableViewContainerMixinLit(RouteObserverMixinLit(CrLitElement));

export class SettingsShieldsPageIndexElement extends
  SettingsShieldsPageIndexElementBase implements SettingsPlugin {
  static get is() {
    return 'settings-shields-page-index';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  private showDefaultViews_() {
    const views = ['parent']
    if (loadTimeData.getBoolean('isAdBlockOnlyModeSupportedAndFeatureEnabled')) {
      views.push('adBlockOnlyMode')
    }
    views.push('socialBlocking')

    this.$.viewManager.switchViews(views, 'no-animation', 'no-animation');
  }

  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute);

    // Need to wait for currentRouteChanged observers on child views to run
    // first, before switching views.
    queueMicrotask(() => {
      switch (newRoute) {
        case routes.SHIELDS:
        case routes.BASIC:
          this.showDefaultViews_();
          break;
        case routes.SHIELDS_ADBLOCK:
          this.$.viewManager.switchView(
            'adblock', 'no-animation', 'no-animation');
          break;
      }
    });
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-shields-page-index': SettingsShieldsPageIndexElement;
  }
}

customElements.define(
  SettingsShieldsPageIndexElement.is, SettingsShieldsPageIndexElement);
