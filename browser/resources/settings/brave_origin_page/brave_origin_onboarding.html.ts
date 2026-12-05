// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {SettingsBraveOriginOnboardingElement} from './brave_origin_onboarding.js';

export function getHtml(this: SettingsBraveOriginOnboardingElement) {
  return html`<!--_html_template_start_-->
<settings-section page-title="$i18n{braveOriginOnboardingTitle}">
  <div class="settings-box first">
    <div class="flex">
      <div class="label primary-title">$i18n{braveOriginOnboardingHeadingTitle}</div>
      <div class="label secondary secondary-title">
        <p>$i18n{braveOriginOnboardingDescription}</p>
      </div>
    </div>
  </div>
  <div class="cr-row">
    <cr-button class="action-button" @click="${this.onBuyNowClick_}">
      $i18n{braveOriginOnboardingBuyNow}
    </cr-button>
    <cr-button id="restorePurchaseButton"
        @click="${this.onRestorePurchaseClick_}">
      $i18n{braveOriginOnboardingRestorePurchase}
    </cr-button>
    <if expr="is_linux">
      <cr-button id="proceedFreeButton" @click="${this.onProceedFreeClick_}">
        $i18n{braveOriginOnboardingProceedFree}
      </cr-button>
    </if>
    <a id="learnMoreLink" @click="${this.onLearnMoreClick_}">
      $i18n{braveOriginOnboardingLearnMore}
    </a>
  </div>
</settings-section>
<!--_html_template_end_-->`;
}
