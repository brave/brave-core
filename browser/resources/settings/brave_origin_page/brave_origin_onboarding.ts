// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_button/cr_button.js';

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js';
import {loadTimeData} from 'chrome://resources/js/load_time_data.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

// <if expr="is_linux">
import * as BraveOriginMojom from '../brave_origin_settings.mojom-webui.js';
// </if>
import {getCss} from './brave_origin_onboarding.css.js';
import {getHtml} from './brave_origin_onboarding.html.js';

const SettingsBraveOriginOnboardingElementBase = I18nMixinLit(CrLitElement);

/**
 * 'settings-brave-origin-onboarding' is the settings section for
 * introducing Brave Origin to users who don't have it enabled yet.
 */
export class SettingsBraveOriginOnboardingElement extends
    SettingsBraveOriginOnboardingElementBase {
  static get is() {
    return 'settings-brave-origin-onboarding';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  protected onBuyNowClick_() {
    window.open(
        loadTimeData.getString('braveOriginBuyUrl'),
        '_blank',
        'noopener');
  }

  protected onRestorePurchaseClick_() {
    window.open(
        loadTimeData.getString('braveOriginRestoreUrl'),
        '_blank',
        'noopener');
  }

  protected onLearnMoreClick_() {
    window.open(
        'https://support.brave.app/hc/en-us/articles/38561489788173',
        '_blank',
        'noopener');
  }

  // <if expr="is_linux">
  protected async onProceedFreeClick_() {
    const handler =
        BraveOriginMojom.BraveOriginSettingsHandler.getRemote();
    await handler.proceedFree();
    window.location.assign('chrome://settings/origin');
  }
  // </if>
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-origin-onboarding': SettingsBraveOriginOnboardingElement;
  }
}

customElements.define(
    SettingsBraveOriginOnboardingElement.is,
    SettingsBraveOriginOnboardingElement);
