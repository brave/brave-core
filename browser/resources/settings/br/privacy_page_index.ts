/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { loadTimeData } from '../i18n_setup.js'
import { SettingsPrivacyPageIndexElement } from '../privacy_page/privacy_page_index.js'
// <if expr="enable_tor">
import { pageVisibility } from './page_visibility.js'
// </if>
import '../site_settings/site_settings_autoplay.js'
// <if expr="enable_brave_wallet">
import '../site_settings/site_settings_cardano.js'
import '../site_settings/site_settings_ethereum.js'
import '../site_settings/site_settings_solana.js'
// </if>
import '../site_settings/site_settings_google.js'
import '../site_settings/site_settings_shields.js'
import '../site_settings/site_settings_brave_ai.js'

// The lit_mangler override of this element's template binds to these.
declare module '../privacy_page/privacy_page_index.js' {
  interface SettingsPrivacyPageIndexElement {
    showBraveTorView_(): boolean
    showBraveGoogleSignInView_(): boolean
    showBraveAIChatView_(): boolean
    showBraveWalletViews_(): boolean
    showBraveCardanoView_(): boolean
  }
}

function showBraveTorView() {
  let show = false
  // <if expr="enable_tor">
  show = pageVisibility.braveTor ?? false
  // </if>
  return show
}

function showBraveAIChatView() {
  let show = false
  // <if expr="enable_ai_chat">
  show = loadTimeData.getBoolean('isOpenAIChatFromBraveSearchEnabled')
  // </if>
  return show
}

function showBraveWalletViews() {
  let show = false
  // <if expr="enable_brave_wallet">
  show = loadTimeData.getBoolean('isBraveWalletAllowed')
  // </if>
  return show
}

const prototype = SettingsPrivacyPageIndexElement.prototype
prototype.showBraveTorView_ = showBraveTorView
prototype.showBraveGoogleSignInView_ = () =>
  loadTimeData.getBoolean('isGoogleSignInFeatureEnabled')
prototype.showBraveAIChatView_ = showBraveAIChatView
prototype.showBraveWalletViews_ = showBraveWalletViews
prototype.showBraveCardanoView_ = () =>
  showBraveWalletViews()
  && loadTimeData.getBoolean('isCardanoDappSupportFeatureEnabled')

interface PrivacyPageIndexInternals {
  showPrivacyGuidePromo_: boolean
  getDefaultViews_(): string[]
  updatePrivacyGuidePromoVisibility_(): void
}
const internals = prototype as unknown as PrivacyPageIndexInternals

// Brave has its own privacy guide entry points: never show the promo, nor
// count an impression of it.
internals.updatePrivacyGuidePromoVisibility_ = function (
  this: PrivacyPageIndexInternals,
) {
  this.showPrivacyGuidePromo_ = false
}

const getDefaultViews = internals.getDefaultViews_
internals.getDefaultViews_ = function (this: PrivacyPageIndexInternals) {
  const views = getDefaultViews
    .call(this)
    .filter((v: string) => v !== 'privacyGuidePromo')
  views.splice(1, 0, 'dataCollection')
  if (showBraveTorView()) {
    views.splice(1, 0, 'tor')
  }
  return views
}
