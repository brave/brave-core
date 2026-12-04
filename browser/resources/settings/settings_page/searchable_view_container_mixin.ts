// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Chromium's former Polymer
// settings/settings_page/searchable_view_container_mixin.ts, kept for Brave's
// Polymer settings pages.

import {assert} from '//resources/js/assert.js';
import type {PolymerElement} from '//resources/polymer/v3_0/polymer/polymer_bundled.min.js';
import type {CrViewManagerElement} from 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';
import {dedupingMixin} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js';

import {RouteObserverMixin} from '../route_observer_mixin.js';
import type {Route, RouteObserverMixinInterface} from '../router.js';
import {combineSearchResults, getSearchManager, showBubble} from '../search_settings.js';
import type {SearchResult} from '../search_settings.js';
import type {SettingsPlugin} from '../settings_main/settings_plugin.js';
import type {SettingsViewMixinInterface} from '../settings_page/settings_view_mixin.js';

const HIDDEN_BY_SEARCH: string = 'hidden-by-search';

type Constructor<T> = new (...args: any[]) => T;

export const SearchableViewContainerMixin = dedupingMixin(
    <T extends Constructor<PolymerElement>>(superClass: T): T&
    Constructor<SearchableViewContainerMixinInterface> => {
      const superClassBase = RouteObserverMixin(superClass) as unknown as T;

      class SearchableViewContainerMixin extends superClassBase {
        static get properties() {
          return {
            inSearchMode: {
              type: Boolean,
              value: false,
            },

            currentRoute: {
              type: Object,
              value: null,
            },

            shouldShowAll: {
              type: Boolean,
              computed: 'computeShouldShowAll_(inSearchMode, currentRoute)',
            },
          };
        }

        declare inSearchMode: boolean;
        declare currentRoute: Route|null;
        declare shouldShowAll: boolean;

        private getCrViewManager_(): CrViewManagerElement {
          const viewManager = this.shadowRoot!.querySelector('cr-view-manager');
          assert(!!viewManager);
          return viewManager;
        }

        currentRouteChanged(route: Route) {
          this.currentRoute = route;
        }

        async searchContents(query: string): Promise<SearchResult> {
          const parentViews = this.getCrViewManager_().querySelectorAll(
              '[slot=view]:not([data-parent-view-id])');
          const parentPromises = Array.from(parentViews).map(view => {
            return getSearchManager().search(query, view).then(request => {
              const result = request.getSearchResult();
              if (result.wasClearSearch) {
                view.removeAttribute(HIDDEN_BY_SEARCH);
                return result;
              }

              view.toggleAttribute(HIDDEN_BY_SEARCH, result.matchCount === 0);
              return result;
            });
          });

          const parentsResult =
              combineSearchResults(await Promise.all(parentPromises));
          if (parentsResult.canceled) {
            return parentsResult;
          }

          const childViews =
              this.getCrViewManager_().querySelectorAll<HTMLElement>(
                  '[slot=view][data-parent-view-id]');
          const childPromises = Array.from(childViews).map(view => {
            return getSearchManager().search(query, view).then(request => {
              const result = request.getSearchResult();
              if (result.wasClearSearch || result.matchCount === 0) {
                return result;
              }

              const parentView =
                  this.getCrViewManager_()
                      .querySelector<HTMLElement&SettingsViewMixinInterface>(
                          `#${view.dataset['parentViewId']}`);
              assert(parentView);
              parentView.removeAttribute(HIDDEN_BY_SEARCH);

              const associatedControl =
                  parentView.getAssociatedControlFor(view.id);
              showBubble(
                  associatedControl, result.matchCount, request.bubbles,
                  /*horizontallyCenter=*/ false);
              return result;
            });
          });

          return combineSearchResults(
              await Promise.all([...parentPromises, ...childPromises]));
        }

        private computeShouldShowAll_(): boolean {
          return this.inSearchMode && !!this.currentRoute &&
              !this.currentRoute.isSubpage();
        }
      }

      return SearchableViewContainerMixin;
    });

export interface SearchableViewContainerMixinInterface extends
    RouteObserverMixinInterface, SettingsPlugin {
  inSearchMode: boolean;
  shouldShowAll: boolean;
  currentRoute: Route|null;
}
