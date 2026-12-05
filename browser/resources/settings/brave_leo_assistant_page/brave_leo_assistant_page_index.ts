// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';

import type {CrViewManagerElement} from 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {routes} from '../route.js';
import type {Route} from '../router.js';
import {RouteObserverMixinLit} from '../router.js';
import type {SettingsPlugin} from '../settings_main/settings_plugin.js';
import {SearchableViewContainerMixinLit} from '../settings_page/searchable_view_container_mixin_lit.js';

import {getCss} from './brave_leo_assistant_page_index.css.js';
import {getHtml} from './brave_leo_assistant_page_index.html.js';

// Subpages
import './brave_leo_assistant_page.js';
import './model_config_subpage.js';


export interface BraveLeoAssistantPageIndexElement {
  $: {
    viewManager: CrViewManagerElement,
  };
}

const BraveLeoAssistantPageIndexElementBase =
    SearchableViewContainerMixinLit(RouteObserverMixinLit(CrLitElement));

export class BraveLeoAssistantPageIndexElement extends
    BraveLeoAssistantPageIndexElementBase implements SettingsPlugin {
  static get is() {
    return 'settings-brave-leo-assistant-page-index';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  private showDefaultViews_() {
    this.$.viewManager.switchViews(
        ['assistant', 'personalization', 'model-list'], 'no-animation', 'no-animation');
  }

  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute);

    // Need to wait for currentRouteChanged observers on child views to run
    // first, before switching views.
    queueMicrotask(() => {
      switch (newRoute) {
        case routes.BRAVE_LEO_ASSISTANT:
          this.showDefaultViews_();
          break;
        case routes.BRAVE_LEO_CUSTOMIZATION:
          this.$.viewManager.switchView(
              'customization', 'no-animation', 'no-animation');
          break;
        case routes.BRAVE_LEO_ADD_MODEL:
          this.$.viewManager.switchView(
              'add-model', 'no-animation', 'no-animation');
          break;
        case routes.BASIC:
          // Switch back to the default view in case they are part of search
          // results.
          this.showDefaultViews_();
          break;
        default:
          // Nothing to do. Other parent elements are responsible for updating
          // the displayed contents.
          break;
      }
    });
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-leo-assistant-page-index': BraveLeoAssistantPageIndexElement;
  }
}

customElements.define(
  BraveLeoAssistantPageIndexElement.is, BraveLeoAssistantPageIndexElement);
