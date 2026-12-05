// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';
import './brave_default_extensions_page.js';
import './brave_extensions_manifest_v2_subpage.js';

import type { CrViewManagerElement } from 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js';

import { routes } from '../route.js';
import type { Route } from '../router.js';
import { RouteObserverMixinLit } from '../router.js';
import type { SettingsPlugin } from '../settings_main/settings_plugin.js';
import { SearchableViewContainerMixinLit } from '../settings_page/searchable_view_container_mixin_lit.js';

import { getCss } from './brave_extensions_page_index.css.js';
import { getHtml } from './brave_extensions_page_index.html.js';


export interface SettingsBraveExtensionsPageIndexElement {
  $: {
    viewManager: CrViewManagerElement,
  };
}

const SettingsBraveExtensionsPageIndexElementBase =
  SearchableViewContainerMixinLit(RouteObserverMixinLit(CrLitElement));

export class SettingsBraveExtensionsPageIndexElement extends
  SettingsBraveExtensionsPageIndexElementBase implements SettingsPlugin {
  static get is() {
    return 'settings-brave-extensions-page-index';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  private showDefaultViews_() {
    this.$.viewManager.switchViews(
      ['extensions'], 'no-animation', 'no-animation');
  }

  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute);

    // Need to wait for currentRouteChanged observers on child views to run
    // first, before switching views.
    queueMicrotask(() => {
      switch (newRoute) {
        case routes.EXTENSIONS:
        case routes.BASIC:
          this.showDefaultViews_();
          break;
        case routes.EXTENSIONS_V2:
          this.$.viewManager.switchView(
            'manageV2Extensions', 'no-animation', 'no-animation');
          break;
      }
    });
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-extensions-page-index': SettingsBraveExtensionsPageIndexElement;
  }
}

customElements.define(
  SettingsBraveExtensionsPageIndexElement.is, SettingsBraveExtensionsPageIndexElement);
