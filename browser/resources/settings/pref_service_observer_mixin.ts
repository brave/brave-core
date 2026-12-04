// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Chromium's former Polymer settings/pref_service_observer_mixin.ts, kept for
// Brave's Polymer settings pages.

import {PrefService} from '/shared/settings/prefs2/pref_service.js';
import type {PolymerElement} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js';
import {dedupingMixin} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js';

type PrefObject<T> = chrome.settingsPrivate.PrefObject<T>;
type ObserverCallback<T> = (pref: Readonly<PrefObject<T>>) => void;

type Constructor<T> = new (...args: any[]) => T;

export const PrefServiceObserverMixin = dedupingMixin(
    <T extends Constructor<PolymerElement>>(superClass: T): T&
    Constructor<PrefServiceObserverMixinInterface> => {
      class PrefServiceObserverMixin extends superClass {
        private prefServiceObserverIds_: number[] = [];

        override disconnectedCallback() {
          super.disconnectedCallback();
          for (const id of this.prefServiceObserverIds_) {
            PrefService.getInstance().removeObserver(id);
          }
          this.prefServiceObserverIds_ = [];
        }

        addPrefObserver<T>(prefKey: string, callback: ObserverCallback<T>):
            number {
          const id =
              PrefService.getInstance().addObserver<T>(prefKey, callback);
          this.prefServiceObserverIds_.push(id);
          return id;
        }

        removePrefObserver(id: number) {
          PrefService.getInstance().removeObserver(id);
          const index = this.prefServiceObserverIds_.indexOf(id);
          if (index !== -1) {
            this.prefServiceObserverIds_.splice(index, 1);
          }
        }

        mirrorPref(prefKey: string, propName: string) {
          this.addPrefObserver(prefKey, pref => {
            this.set(propName, pref);
          });
        }

        mirrorPrefs(prefMap: Record<string, string>) {
          for (const [prefKey, propName] of Object.entries(prefMap)) {
            this.mirrorPref(prefKey, propName);
          }
        }
      }

      return PrefServiceObserverMixin;
    });

export interface PrefServiceObserverMixinInterface {
  addPrefObserver<T>(prefKey: string, callback: ObserverCallback<T>): number;
  removePrefObserver(id: number): void;
  mirrorPref(prefKey: string, propName: string): void;
  mirrorPrefs(prefMap: Record<string, string>): void;
}
