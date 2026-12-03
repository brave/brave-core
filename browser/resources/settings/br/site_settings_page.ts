/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js'

import {loadTimeData} from '../i18n_setup.js'
import {routes} from '../route.js'
import {ContentSettingsTypes} from '../site_settings/constants.js'
import type {CategoryListItem} from '../site_settings/site_settings_list.js'
import {SettingsSiteSettingsPageElement} from '../site_settings/site_settings_page.js'

// The lit_mangler override of this element's template binds to this.
declare module '../site_settings/site_settings_page.js' {
  interface SettingsSiteSettingsPageElement {
    getBraveShieldsList_(): CategoryListItem[]
  }
}

interface SiteSettingsLists {
  permissionsBasic: CategoryListItem[]
  permissionsAdvanced: CategoryListItem[]
  contentAdvanced: CategoryListItem[]
}

const PERMISSIONS_BASIC_REMOVE_IDS = [
  ContentSettingsTypes.STORAGE_ACCESS,
]
const PERMISSIONS_ADVANCED_REMOVE_IDS = [
  ContentSettingsTypes.BACKGROUND_SYNC,
]
const CONTENT_ADVANCED_REMOVE_IDS = [
  ContentSettingsTypes.ADS,
  ContentSettingsTypes.ANTI_ABUSE,
  ContentSettingsTypes.PERFORMANCE,
]

function applyBraveLists(lists: SiteSettingsLists) {
  lists.permissionsBasic = lists.permissionsBasic.filter(
    item => !PERMISSIONS_BASIC_REMOVE_IDS.includes(item.id))
  lists.contentAdvanced = lists.contentAdvanced.filter(
    item => !CONTENT_ADVANCED_REMOVE_IDS.includes(item.id))
  lists.permissionsAdvanced = lists.permissionsAdvanced.filter(
    item => !PERMISSIONS_ADVANCED_REMOVE_IDS.includes(item.id))
  if (!loadTimeData.getBoolean('isIdleDetectionFeatureEnabled')) {
    const indexForIdleDetection = lists.permissionsAdvanced.findIndex(
      item => item.id === ContentSettingsTypes.IDLE_DETECTION)
    if (indexForIdleDetection === -1) {
      console.error('Could not find idle detection site settings item')
    } else {
      lists.permissionsAdvanced.splice(indexForIdleDetection, 1)
    }
  }
  let indexForAutoplay = lists.permissionsAdvanced.findIndex(
    item => item.id === ContentSettingsTypes.AUTOMATIC_DOWNLOADS)
  if (indexForAutoplay === -1) {
    console.error('Could not find automatic downloads site settings item')
    return
  }
  indexForAutoplay++
  const autoplayItem = {
    route: routes.SITE_SETTINGS_AUTOPLAY,
    id: ContentSettingsTypes.AUTOPLAY,
    label: 'siteSettingsAutoplay',
    icon: 'autoplay-on',
    enabledLabel: 'siteSettingsAutoplayAllow',
    disabledLabel: 'siteSettingsAutoplayBlock'
  }
  lists.permissionsAdvanced.splice(indexForAutoplay, 0, autoplayItem)
  let currentIndex = indexForAutoplay
  const isGoogleSignInFeatureEnabled =
    loadTimeData.getBoolean('isGoogleSignInFeatureEnabled')
  if (isGoogleSignInFeatureEnabled) {
    currentIndex++
    const googleSignInItem = {
      route: routes.SITE_SETTINGS_GOOGLE_SIGN_IN,
      id: ContentSettingsTypes.GOOGLE_SIGN_IN,
      label: 'siteSettingsGoogleSignIn',
      icon: 'user',
      enabledLabel: 'siteSettingsGoogleSignInAsk',
      disabledLabel: 'siteSettingsGoogleSignInBlock'
    }
    lists.permissionsAdvanced.splice(currentIndex, 0, googleSignInItem)
  }
  // <if expr="enable_ai_chat">
  const isOpenAIChatFromBraveSearchEnabled =
    loadTimeData.getBoolean('isOpenAIChatFromBraveSearchEnabled')
  if (isOpenAIChatFromBraveSearchEnabled) {
    currentIndex++
    const AIChatItem = {
      route: routes.SITE_SETTINGS_BRAVE_OPEN_AI_CHAT,
      id: ContentSettingsTypes.BRAVE_OPEN_AI_CHAT,
      label: 'siteSettingsBraveOpenAIChat',
      icon: 'product-brave-leo',
      enabledLabel: 'siteSettingsBraveOpenAIChatAsk',
      disabledLabel: 'siteSettingsBraveOpenAIChatBlock'
    }
    lists.permissionsAdvanced.splice(currentIndex, 0, AIChatItem)
  }
  // </if>
  // <if expr="enable_brave_wallet">
  const isCardanoDappSupportFeatureEnabled =
    loadTimeData.getBoolean('isCardanoDappSupportFeatureEnabled')
  const isBraveWalletAllowed = loadTimeData.getBoolean('isBraveWalletAllowed')
  if (isBraveWalletAllowed) {
    currentIndex++
    const ethereumItem = {
      route: routes.SITE_SETTINGS_ETHEREUM,
      id: ContentSettingsTypes.ETHEREUM,
      label: 'siteSettingsEthereum',
      icon: 'ethereum-on',
      enabledLabel: 'siteSettingsEthereumAsk',
      disabledLabel: 'siteSettingsEthereumBlock'
    }
    lists.permissionsAdvanced.splice(currentIndex, 0, ethereumItem)
    currentIndex++
    const solanaItem = {
      route: routes.SITE_SETTINGS_SOLANA,
      id: ContentSettingsTypes.SOLANA,
      label: 'siteSettingsSolana',
      icon: 'solana-on',
      enabledLabel: 'siteSettingsSolanaAsk',
      disabledLabel: 'siteSettingsSolanaBlock'
    }
    lists.permissionsAdvanced.splice(currentIndex, 0, solanaItem)
    if (isCardanoDappSupportFeatureEnabled) {
      currentIndex++
      const cardanoItem = {
        route: routes.SITE_SETTINGS_CARDANO,
        id: ContentSettingsTypes.CARDANO,
        label: 'siteSettingsCardano',
        icon: 'cardano-on',
        enabledLabel: 'siteSettingsCardanoAsk',
        disabledLabel: 'siteSettingsCardanoBlock'
      }
      lists.permissionsAdvanced.splice(currentIndex, 0, cardanoItem)
    }
  }
  // </if>
}

// Upstream builds `lists_` per element, in a field initialiser; edit each
// element's lists once, before its first render. Not in connectedCallback():
// custom elements take that from the prototype when they are defined.
const elementsWithBraveLists = new WeakSet<SettingsSiteSettingsPageElement>()
const willUpdate = SettingsSiteSettingsPageElement.prototype.willUpdate
SettingsSiteSettingsPageElement.prototype.willUpdate = function(
    this: SettingsSiteSettingsPageElement,
    changedProperties: PropertyValues<SettingsSiteSettingsPageElement>) {
  if (!elementsWithBraveLists.has(this)) {
    elementsWithBraveLists.add(this)
    applyBraveLists(
        (this as unknown as {lists_: SiteSettingsLists}).lists_)
  }
  willUpdate.call(this, changedProperties)
}

let braveShieldsList: CategoryListItem[] | undefined
SettingsSiteSettingsPageElement.prototype.getBraveShieldsList_ = function() {
  braveShieldsList ??= [
    {
      route: routes.SITE_SETTINGS_SHIELDS_STATUS,
      id: ContentSettingsTypes.BRAVE_SHIELDS,
      label: 'siteSettingsShieldsStatus',
      icon: 'shield-done',
      enabledLabel: 'siteSettingsShieldsDescription',
      disabledLabel: 'siteSettingsShieldsDown'
    }
  ]
  return braveShieldsList
}

// Link rows for each setting are rendered inside settings-site-settings-list
// shadow DOMs, not directly in this page's shadow root, so search through
// them.
const getAssociatedControlFor =
    SettingsSiteSettingsPageElement.prototype.getAssociatedControlFor
SettingsSiteSettingsPageElement.prototype.getAssociatedControlFor = function(
    this: SettingsSiteSettingsPageElement, childViewId: string) {
  const lists = this.shadowRoot.querySelectorAll('settings-site-settings-list')
  for (const list of lists) {
    const child =
        list.shadowRoot.querySelector<HTMLElement>(`#${childViewId}`)
    if (child) {
      return child
    }
  }
  return getAssociatedControlFor.call(this, childViewId)
}
