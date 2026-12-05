// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';

import type { CrViewManagerElement } from 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type { Route } from '../router.js';
import { RouteObserverMixinLit } from '../router.js';
import { routes } from '../route.js';

import type { SettingsPlugin } from '../settings_main/settings_plugin.js';
import { SearchableViewContainerMixinLit } from '../settings_page/searchable_view_container_mixin_lit.js';

import { getCss } from './content_page_index.css.js';
import { getHtml } from './content_page_index.html.js';

import {pageVisibility} from '../page_visibility.js';
import type {PageVisibility} from '../page_visibility.js';

export interface SettingsBraveContentPageIndexElement {
  $: {
    viewManager: CrViewManagerElement,
  };
}

const SettingsBraveContentPageIndexElementBase =
  SearchableViewContainerMixinLit(RouteObserverMixinLit(CrLitElement));

export class SettingsBraveContentPageIndexElement extends
SettingsBraveContentPageIndexElementBase implements SettingsPlugin {
  static get is() {
    return 'settings-brave-content-page-index';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      pageVisibility_: {type: Object},
    };
  }

  protected accessor pageVisibility_: PageVisibility = pageVisibility || {};

  private showDefaultViews_() {
    const views = ['parent'];
    // <if expr="enable_containers">
    if (this.pageVisibility_.containers) {
      views.push('containers');
    }
    // </if>
    // <if expr="enable_traffic_control">
    if (this.pageVisibility_.trafficControl) {
      views.push('trafficControl');
    }
    // </if>
    if (this.showPage_(this.pageVisibility_.playlist)) {
      views.push('playlist');
    }
    // <if expr="enable_speedreader">
    if (this.showPage_(this.pageVisibility_.speedreader)) {
      views.push('speedreader');
    }
    // </if>
    this.$.viewManager.switchViews(views, 'no-animation', 'no-animation');
  }

  protected showPage_(visibility?: boolean): boolean {
    return visibility !== false;
  }

  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute);

    // Need to wait for currentRouteChanged observers on child views to run
    // first, before switching views.
    queueMicrotask(() => {
      switch (newRoute) {
        case routes.BRAVE_CONTENT:
        case routes.BASIC:
          this.showDefaultViews_();
          break;
        case routes.FONTS:
          this.$.viewManager.switchView('fonts', 'no-animation', 'no-animation');
          break;
      }
    });
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-content-page-index': SettingsBraveContentPageIndexElement;
  }
}

customElements.define(
  SettingsBraveContentPageIndexElement.is, SettingsBraveContentPageIndexElement);
