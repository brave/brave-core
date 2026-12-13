// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import {sendWithPromise} from 'chrome://resources/js/cr.js'

export type ContactInfo = {
  contactInfo: string | null
  contactInfoSaveFlag: boolean
}

export interface DefaultBraveShieldsBrowserProxy {
  isAdControlEnabled: () => Promise<boolean>
  setAdControlType: (value: boolean) => void

  isFirstPartyCosmeticFilteringEnabled: () => Promise<boolean>
  setCosmeticFilteringControlType: (value: string) => void

  getCookieControlType: () => Promise<string>
  setCookieControlType: (value: string) => void

  getFingerprintingControlType: () => Promise<string>
  setFingerprintingControlType: (value: string) => void

  getFingerprintingBlockEnabled: () => Promise<boolean>
  setFingerprintingBlockEnabled: (value: boolean) => void

  getHttpsUpgradeControlType: () => Promise<string>
  setHttpsUpgradeControlType: (value: string) => void

  getNoScriptControlType: () => Promise<boolean>
  setNoScriptControlType: (value: boolean) => void

  getForgetFirstPartyStorageEnabled: () => Promise<boolean>
  setForgetFirstPartyStorageEnabled: (value: boolean) => void

  getSameDomainNavigationOnlyEnabled: () => Promise<boolean>
  setSameDomainNavigationOnlyEnabled: (value: boolean) => void

  setContactInfoSaveFlag: (value: boolean) => void
  getContactInfo: () => Promise<ContactInfo>

  getAllowElementBlockerInPrivateModeEnabled: () => Promise<boolean>
  setAllowElementBlockerInPrivateModeEnabled: (value: boolean) => void

  getHideBlockAllCookieTogle: () => Promise<boolean>
}

export class DefaultBraveShieldsBrowserProxyImpl
implements DefaultBraveShieldsBrowserProxy {
  isAdControlEnabled () {
    return sendWithPromise<boolean>('isAdControlEnabled')
  }

  setAdControlType (value: boolean) {
    chrome.send('setAdControlType', [value])
  }

  isFirstPartyCosmeticFilteringEnabled () {
    return sendWithPromise<boolean>('isFirstPartyCosmeticFilteringEnabled')
  }

  setCosmeticFilteringControlType (value: string) {
    chrome.send('setCosmeticFilteringControlType', [value])
  }

  getCookieControlType () {
    return sendWithPromise<string>('getCookieControlType')
  }

  setCookieControlType (value: string) {
    chrome.send('setCookieControlType', [value])
  }

  getFingerprintingControlType () {
    return sendWithPromise<string>('getFingerprintingControlType')
  }

  setFingerprintingControlType (value: string) {
    chrome.send('setFingerprintingControlType', [value])
  }

  getFingerprintingBlockEnabled () {
    return sendWithPromise<boolean>('getFingerprintingBlockEnabled')
  }

  setFingerprintingBlockEnabled (value: boolean) {
    chrome.send('setFingerprintingBlockEnabled', [value])
  }

  getHttpsUpgradeControlType () {
    return sendWithPromise<string>('getHttpsUpgradeControlType')
  }

  setHttpsUpgradeControlType (value: string) {
    chrome.send('setHttpsUpgradeControlType', [value])
  }

  getNoScriptControlType () {
    return sendWithPromise<boolean>('getNoScriptControlType')
  }

  setNoScriptControlType (value: boolean) {
    chrome.send('setNoScriptControlType', [value])
  }

  getForgetFirstPartyStorageEnabled () {
    return sendWithPromise<boolean>('getForgetFirstPartyStorageEnabled')
  }

  setForgetFirstPartyStorageEnabled (value: boolean) {
    chrome.send('setForgetFirstPartyStorageEnabled', [value])
  }

  getSameDomainNavigationOnlyEnabled () {
    return sendWithPromise<boolean>('getSameDomainNavigationOnlyEnabled')
  }

  setSameDomainNavigationOnlyEnabled (value: boolean) {
    chrome.send('setSameDomainNavigationOnlyEnabled', [value])
  }

  setContactInfoSaveFlag (value: boolean) {
    chrome.send('setContactInfoSaveFlag', [value])
  }

  getContactInfo () {
    return sendWithPromise<ContactInfo>('getContactInfo')
  }

  getHideBlockAllCookieTogle () {
    return sendWithPromise<boolean>('getHideBlockAllCookieTogle')
  }

  getAllowElementBlockerInPrivateModeEnabled () {
    return sendWithPromise<boolean>('getAllowElementBlockerInPrivateModeEnabled')
  }
  setAllowElementBlockerInPrivateModeEnabled (value: boolean) {
    chrome.send('setAllowElementBlockerInPrivateModeEnabled', [value])
  }

  static getInstance(): DefaultBraveShieldsBrowserProxy {
    return instance || (instance = new DefaultBraveShieldsBrowserProxyImpl())
  }
}

let instance: DefaultBraveShieldsBrowserProxy|null = null
