// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {loadTimeData} from '../i18n_setup.js';
import {getCss} from './social_blocking_page.css.js'
import {getHtml} from './social_blocking_page.html.js'

export class SettingsSocialBlockingPageElement extends CrLitElement {
  static get is() {
    return 'settings-social-blocking-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  protected readonly isGoogleSignInFeatureEnabled_: boolean =
      loadTimeData.getBoolean('isGoogleSignInFeatureEnabled')
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-social-blocking-page': SettingsSocialBlockingPageElement
  }
}

customElements.define(SettingsSocialBlockingPageElement.is, SettingsSocialBlockingPageElement);
