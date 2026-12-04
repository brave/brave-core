// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Chromium's former Polymer settings/settings_page/settings_view_mixin.ts,
// kept for Brave's Polymer settings pages.

import {assert, assertNotReached} from '//resources/js/assert.js';
import {focusWithoutInk} from '//resources/js/focus_without_ink.js';
import type {PolymerElement} from '//resources/polymer/v3_0/polymer/polymer_bundled.min.js';
import {dedupingMixin} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js';

import type {FocusConfig} from '../focus_config.js';
import {RouteObserverMixin} from '../route_observer_mixin.js';
import type {Route, RouteObserverMixinInterface} from '../router.js';
import {Router} from '../router.js';

type Constructor<T> = new (...args: any[]) => T;

export const SettingsViewMixin = dedupingMixin(
    <T extends Constructor<PolymerElement>>(superClass: T): T&
    Constructor<SettingsViewMixinInterface> => {
      const superClassBase = RouteObserverMixin(superClass) as unknown as T;

      class SettingsViewMixin extends superClassBase {
        private focusConfig_: FocusConfig|null = null;
        private previousRoute_: Route|null = null;

        static get properties() {
          return {
            routePath: String,
          };
        }

        declare routePath: string;

        override ready() {
          super.ready();
          this.focusConfig_ = this.getFocusConfig();
          this.addEventListener('view-enter-start', this.onViewEnterStart_);
        }

        focusBackButton() {}

        getFocusConfig() {
          return null;
        }

        getAssociatedControlFor(_childViewId: string): HTMLElement {
          assertNotReached();
        }

        private onViewEnterStart_() {
          const currentRoute = Router.getInstance().getCurrentRoute();
          const previousRoute =
              this.previousRoute_ || Router.getInstance().getPreviousRoute();
          const isNavigatingBack =
              Router.getInstance().lastRouteChangeWasPopstate() ||
              (!!previousRoute && previousRoute.depth > currentRoute.depth);

          if (previousRoute && !isNavigatingBack) {
            this.focusBackButton();
            return;
          }

          if (!isNavigatingBack) {
            return;
          }

          if (!this.focusConfig_ || !previousRoute) {
            return;
          }

          const fromToKey = `${previousRoute.path}_${currentRoute.path}`;

          let pathConfig = this.focusConfig_.get(fromToKey) ||
              this.focusConfig_.get(previousRoute.path);
          if (pathConfig) {
            let handler;
            if (typeof pathConfig === 'function') {
              handler = pathConfig;
            } else {
              handler = () => {
                if (typeof pathConfig === 'string') {
                  const element = this.shadowRoot!.querySelector(pathConfig);
                  assert(element);
                  pathConfig = element;
                }
                focusWithoutInk(pathConfig as HTMLElement);
              };
            }
            handler();
          }
        }

        currentRouteChanged(_newRoute: Route, oldRoute?: Route) {
          this.previousRoute_ = oldRoute || null;
        }
      }

      return SettingsViewMixin;
    });

export interface SettingsViewMixinInterface extends
    RouteObserverMixinInterface {
  focusBackButton(): void;
  getFocusConfig(): FocusConfig|null;
  getAssociatedControlFor(childViewId: string): HTMLElement;
}
