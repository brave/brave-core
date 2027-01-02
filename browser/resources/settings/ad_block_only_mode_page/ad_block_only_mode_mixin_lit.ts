// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import type {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {loadTimeData} from '../i18n_setup.js'

const AD_BLOCK_ONLY_MODE_ENABLED_PREF = 'brave.shields.adblock_only_mode_enabled'

type Constructor<T> = new (...args: any[]) => T;

export interface AdBlockOnlyModeMixinLitInterface {
  setAdBlockOnlyModeEnabled(enabled: boolean): void;
  isAdBlockOnlyModeEnabled_: boolean;
}

export const AdBlockOnlyModeMixinLit =
    <T extends Constructor<CrLitElement>>(superClass: T): T&
    Constructor<AdBlockOnlyModeMixinLitInterface> => {
      class AdBlockOnlyModeMixinLit extends superClass implements
      AdBlockOnlyModeMixinLitInterface {
        static get properties() {
          return {
            isAdBlockOnlyModeEnabled_: {type: Boolean},
          }
        }

        accessor isAdBlockOnlyModeEnabled_: boolean = false

        private onPrefsChangedListener_ =
            (prefs: chrome.settingsPrivate.PrefObject[]) => {
              const pref =
                  prefs.find(p => p.key === AD_BLOCK_ONLY_MODE_ENABLED_PREF)
              if (pref) {
                this.onAdBlockOnlyModeEnabledPrefChanged(pref)
              }
            }

        override connectedCallback() {
          super.connectedCallback()

          chrome.settingsPrivate.getPref(AD_BLOCK_ONLY_MODE_ENABLED_PREF)
              .then((pref: chrome.settingsPrivate.PrefObject) =>
                this.onAdBlockOnlyModeEnabledPrefChanged(pref))

          chrome.settingsPrivate.onPrefsChanged.addListener(
              this.onPrefsChangedListener_)
        }

        override disconnectedCallback() {
          super.disconnectedCallback()

          chrome.settingsPrivate.onPrefsChanged.removeListener(
              this.onPrefsChangedListener_)
        }

        onAdBlockOnlyModeEnabledPrefChanged(pref: chrome.settingsPrivate.PrefObject): void {
          this.isAdBlockOnlyModeEnabled_ =
              pref.value &&
              loadTimeData.getBoolean('isAdBlockOnlyModeSupportedAndFeatureEnabled')
          }

        setAdBlockOnlyModeEnabled(enabled: boolean): void {
          chrome.settingsPrivate.setPref(AD_BLOCK_ONLY_MODE_ENABLED_PREF, enabled);
        }
      }

      return AdBlockOnlyModeMixinLit
    }
