/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import {loadTimeData} from 'chrome://resources/js/load_time_data.js'

import {
  pageVisibility as chromiumPageVisibility,
  resetPageVisibilityForTesting
} from '../page_visibility.js'

import type { PageVisibility } from '../page_visibility.js'

// Merge our interface additions with upstream's interface
declare module '../page_visibility.js' {
  export interface PageVisibility {
    braveSync?: boolean
    braveWallet?: boolean
    // <if expr="enable_containers">
    containers?: boolean
    // </if>
    // <if expr="enable_traffic_control">
    trafficControl?: boolean
    // </if>
    content?: boolean
    getStarted?: boolean
    leoAssistant?: boolean
    leoPersonalization?: boolean
    leoModels?: boolean
    newTab?: boolean
    origin?: boolean
    playlist?: boolean
    shields?: boolean
    socialBlocking?: boolean
    // <if expr="enable_speedreader">
    speedreader?: boolean
    // </if>
    braveTor?: boolean,
    emailAliases?: boolean
  }
}

function getPageVisibility (): PageVisibility {
  // Use Chromium value defined in page_visibility.ts in guest mode
  // which hides most sections, and add Brave sections to hide.
  if (loadTimeData.getBoolean('isGuest')) {
    // Hide appropriate brave sections as well as chromium ones
    return {
      ...chromiumPageVisibility,
      braveSync: false,
      braveWallet: false,
      // <if expr="enable_containers">
      containers: false,
      // </if>
      // <if expr="enable_traffic_control">
      trafficControl: false,
      // </if>
      content: false,
      getStarted: false,
      leoAssistant: false,
      leoPersonalization: false,
      leoModels: false,
      newTab: false,
      origin: false,
      playlist: false,
      shields: true,
      socialBlocking: true,
      // <if expr="enable_speedreader">
      speedreader: false,
      // </if>
      braveTor: false,
      emailAliases: false,
    }
  }
  // Upstream treats a missing key as hidden, so every Brave key is set.
  return {
    ...chromiumPageVisibility,
    ai: false,
    people: false,
    defaultBrowser: false,
    onStartup: false,
    braveSync: !loadTimeData.getBoolean('isSyncDisabled'),
    // <if expr="enable_brave_wallet">
    braveWallet: loadTimeData.getBoolean('isBraveWalletAllowed'),
    // </if>
    // <if expr="not enable_brave_wallet">
    braveWallet: false,
    // </if>
    // <if expr="enable_ai_chat">
    leoAssistant: loadTimeData.getBoolean('isLeoAssistantAllowed'),
    leoPersonalization: loadTimeData.getBoolean('isLeoAssistantAllowed'),
    leoModels: loadTimeData.getBoolean('isLeoAssistantAllowed'),
    // </if>
    // <if expr="not enable_ai_chat">
    leoAssistant: false,
    leoPersonalization: false,
    leoModels: false,
    // </if>
    // <if expr="enable_containers">
    containers: loadTimeData.getBoolean('isContainersEnabled'),
    // </if>
    // <if expr="enable_traffic_control">
    trafficControl: loadTimeData.getBoolean('isTrafficControlEnabled'),
    // </if>
    content: true,
    getStarted: true,
    newTab: true,
    playlist: loadTimeData.getBoolean('isPlaylistFeatureEnabled') &&
              !loadTimeData.getBoolean('isPlaylistDisabledByPolicy'),
    // <if expr="enable_speedreader">
    speedreader: loadTimeData.getBoolean('isSpeedreaderAllowed'),
    // </if>
    // <if expr="enable_tor">
    braveTor: !loadTimeData.getBoolean('braveTorDisabledByPolicy') ||
              loadTimeData.getBoolean('shouldExposeElementsForTesting'),
    // </if>
    // <if expr="enable_email_aliases">
    emailAliases: loadTimeData.getBoolean('isEmailAliasesEnabled'),
    // </if>
    origin: loadTimeData.getBoolean('isBraveOriginPurchased') &&
            !loadTimeData.getBoolean('isBraveOriginBrandedBuild'),
    shields: true,
    socialBlocking: true,
  }
}

// Provide an export in case our overrides want to explicitly import this
// override. Even though we are modifying chromium's override, the es module
// eval timing may result in the unoverridden value being obtained.
export const pageVisibility = getPageVisibility()
resetPageVisibilityForTesting(pageVisibility)
