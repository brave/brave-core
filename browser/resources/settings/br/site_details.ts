/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import {loadTimeData} from '../i18n_setup.js'
import {SiteDetailsElement} from '../site_settings/site_details.js'

interface BraveSiteSettingsFeatures {
  idleDetection: boolean
  googleSignIn: boolean
  aiChat: boolean
  wallet: boolean
  cardano: boolean
}

// The lit_mangler override of this element's template binds to this.
declare module '../site_settings/site_details.js' {
  interface SiteDetailsElement {
    getBraveSiteSettings_(): BraveSiteSettingsFeatures
  }
}

// Which of Brave's permission rows are available. The override binds to this
// at runtime because it runs after the buildflag preprocessing, and the
// loadTimeData flags behind a buildflag don't exist when it is off.
SiteDetailsElement.prototype.getBraveSiteSettings_ = function() {
  let aiChat = false
  // <if expr="enable_ai_chat">
  aiChat = loadTimeData.getBoolean('isOpenAIChatFromBraveSearchEnabled')
  // </if>
  let wallet = false
  let cardano = false
  // <if expr="enable_brave_wallet">
  wallet = loadTimeData.getBoolean('isBraveWalletAllowed')
  cardano =
    wallet && loadTimeData.getBoolean('isCardanoDappSupportFeatureEnabled')
  // </if>
  return {
    idleDetection: loadTimeData.getBoolean('isIdleDetectionFeatureEnabled'),
    googleSignIn: loadTimeData.getBoolean('isGoogleSignInFeatureEnabled'),
    aiChat,
    wallet,
    cardano,
  }
}
