// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js';
import {ContentSettingsTypes} from '../site_settings/constants.js';

import {getHtml} from './site_settings_ethereum.html.js';

const SiteSettingsEthereumElementBase = SettingsViewMixinLit(CrLitElement);

export class SiteSettingsEthereumElement extends SiteSettingsEthereumElementBase {
  static get is() {
    return 'site-settings-ethereum';
  }

  override render() {
    return getHtml.bind(this)();
  }

  // Expose ContentSettingsTypes enum to the HTML template.
  protected readonly contentSettingsTypesEnum_ = ContentSettingsTypes;

  // SettingsViewMixin implementation.
  override focusBackButton() {
    this.shadowRoot.querySelector('settings-subpage')!.focusBackButton();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'site-settings-ethereum': SiteSettingsEthereumElement;
  }
}

customElements.define(SiteSettingsEthereumElement.is, SiteSettingsEthereumElement);
