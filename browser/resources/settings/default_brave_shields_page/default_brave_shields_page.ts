/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import './brave_adblock_subpage.js'

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {AdBlockOnlyModeMixinLit} from '../ad_block_only_mode_page/ad_block_only_mode_mixin_lit.js'

import {loadTimeData} from '../i18n_setup.js'
import { Router} from '../router.js'
import {SettingsToggleButtonElement} from '../controls/settings_toggle_button.js'

import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js'

import {
  DefaultBraveShieldsBrowserProxy,
  DefaultBraveShieldsBrowserProxyImpl
} from './default_brave_shields_browser_proxy.js'

import {getCss} from './default_brave_shields_page.css.js'
import {getHtml} from './default_brave_shields_page.html.js'

import '../ad_block_only_mode_page/ad_block_only_mode_alert.js'
import '../social_blocking_page/social_blocking_page.js';

export interface BraveShieldsPageElement {
  $: {
    adControlType: HTMLSelectElement,
    cookieControlType: HTMLSelectElement,
    fingerprintingToggleControlType: SettingsToggleButtonElement,
    fingerprintingSelectControlType: HTMLSelectElement,
    forgetFirstPartyStorageControlType: SettingsToggleButtonElement,
    httpsUpgradeControlType: HTMLSelectElement,
    noScriptControlToggle: SettingsToggleButtonElement,
    setContactInfoSaveFlagToggle: SettingsToggleButtonElement,
    allowElementBlockerInPrivateModeToggle: SettingsToggleButtonElement,
  }
}

type ControlType = {
  name: string
  value: string
}

const BraveShieldsPageElementBase =
  AdBlockOnlyModeMixinLit(
    WebUiListenerMixinLit(I18nMixinLit(SettingsViewMixinLit(CrLitElement))))

/**
 * 'settings-default-brave-shields-page' is the settings page containing brave's
 * default shields.
 */
export class BraveShieldsPageElement extends BraveShieldsPageElementBase {
  static get is () {
    return 'settings-default-brave-shields-page'
  }

  static override get styles () {
    return getCss()
  }

  override render () {
    return getHtml.bind(this)()
  }

  static override get properties () {
    return {
      adControlType_: {type: String},
      cookieControlTypes_: {type: Array},
      cookieControlType_: {type: String},
      fingerprintingControlType_: {type: String},
      httpsUpgradeControlType_: {type: String},
      isNoScriptEnabled_: {type: Boolean},
      isForgetFirstPartyStorageEnabled_: {type: Boolean},
      isFingerprintingEnabled_: {type: Boolean},
      isContactInfoSaveFlagEnabled_: {type: Boolean},
      isAllowElementBlockerInPrivateModeEnabled_: {type: Boolean},
    }
  }

  protected readonly adControlTypes_: ControlType[] = [
    {
      value: 'block',
      name: loadTimeData.getString('blockAdsTrackersAggressive'),
    },
    {
      value: 'block_third_party',
      name: loadTimeData.getString('blockAdsTrackersStandard'),
    },
    {
      value: 'allow',
      name: loadTimeData.getString('allowAdsTrackers'),
    }
  ]
  protected readonly fingerprintingControlTypes_: ControlType[] = [
    {
      value: 'block',
      name: loadTimeData.getString('strictFingerprinting'),
    },
    {
      value: 'default',
      name: loadTimeData.getString('standardFingerprinting'),
    },
    {
      value: 'allow',
      name: loadTimeData.getString('allowAllFingerprinting'),
    }
  ]
  protected readonly httpsUpgradeControlTypes_: ControlType[] = [
    { value: 'block',
      name: loadTimeData.getString('strictHttpsUpgrade') },
    { value: 'block_third_party',
      name: loadTimeData.getString('standardHttpsUpgrade') },
    { value: 'allow',
      name: loadTimeData.getString('disabledHttpsUpgrade') }
  ]
  protected readonly isShowBraveShieldsInPageInfoEnabled_: boolean =
    loadTimeData.getBoolean('isShowBraveShieldsInPageInfoEnabled')
  protected readonly isHttpsByDefaultEnabled_: boolean =
    loadTimeData.getBoolean('isHttpsByDefaultEnabled')
  protected readonly showStrictFingerprintingMode_: boolean =
    loadTimeData.getBoolean('showStrictFingerprintingMode')
  protected readonly isForgetFirstPartyStorageFeatureEnabled_: boolean =
    loadTimeData.getBoolean('isForgetFirstPartyStorageFeatureEnabled')
  protected readonly isBlockElementFeatureEnabled_: boolean =
    loadTimeData.getBoolean('isBlockElementFeatureEnabled')

  protected accessor adControlType_: string = ''
  protected accessor cookieControlTypes_: ControlType[] = []
  protected accessor cookieControlType_: string = 'block_third_party'
  protected accessor fingerprintingControlType_: string = ''
  protected accessor httpsUpgradeControlType_: string = ''
  protected accessor isNoScriptEnabled_: boolean = false
  protected accessor isForgetFirstPartyStorageEnabled_: boolean = false
  protected accessor isFingerprintingEnabled_: boolean = true
  protected accessor isContactInfoSaveFlagEnabled_: boolean = true
  protected accessor isAllowElementBlockerInPrivateModeEnabled_: boolean = true

  private browserProxy_: DefaultBraveShieldsBrowserProxy =
    DefaultBraveShieldsBrowserProxyImpl.getInstance()

  override connectedCallback () {
    super.connectedCallback()

    // WebUiListenerMixin drops its listeners on disconnect, so re-register
    // and refresh on every connect to pick up changes made while detached.
    this.onShieldsSettingsChanged_()
    this.addWebUiListener('brave-shields-settings-changed',
      () => { this.onShieldsSettingsChanged_() })
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'adblock':
        return this.shadowRoot.querySelector('#contentFiltersRow')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }

  protected onAdblockPageClick_() {
    const router = Router.getInstance()
    router.navigateTo(router.getRoutes().SHIELDS_ADBLOCK)
  }

  protected controlEqual_ (val1: unknown, val2: unknown) {
    return val1 === val2
  }

  private onShieldsSettingsChanged_ () {
    Promise.all([
      this.browserProxy_.isAdControlEnabled(),
      this.browserProxy_.isFirstPartyCosmeticFilteringEnabled()
    ]).then(([adControlEnabled, hide1pContent]) => {
      // When Adblock Only Mode is enabled, set ad control type to 'allow'
      // (shown as Disabled in UI) based on spec and Figma design.
      if (adControlEnabled && !this.isAdBlockOnlyModeEnabled_) {
        this.adControlType_ = hide1pContent ? 'block' : 'block_third_party'
      } else {
        this.adControlType_ = 'allow'
      }
    })

    this.browserProxy_.getCookieControlType().then(value => {
      this.cookieControlType_ = value
    })

    this.browserProxy_.getHideBlockAllCookieTogle().then(value => {
      const cookieControlTypes = [
        { value: 'block_third_party',
          name: loadTimeData.getString('block3rdPartyCookies') },
        { value: 'allow',
          name: loadTimeData.getString('allowAllCookies') }
      ]
      if (!value) {
        cookieControlTypes.unshift({
          value: 'block',
          name: loadTimeData.getString('blockAllCookies')
        })
      }
      this.cookieControlTypes_ = cookieControlTypes
    })

    this.browserProxy_.getFingerprintingControlType().then(value => {
      this.fingerprintingControlType_ = value
      this.isFingerprintingEnabled_ = value !== 'allow'
    })

    this.browserProxy_.getHttpsUpgradeControlType().then(value => {
      this.httpsUpgradeControlType_ = value
    })

    this.browserProxy_.getNoScriptControlType().then(value => {
      this.isNoScriptEnabled_ = value
    })

    this.browserProxy_.getForgetFirstPartyStorageEnabled().then(value => {
      this.isForgetFirstPartyStorageEnabled_ = value
    })
    this.browserProxy_.getContactInfo().then(value => {
      this.isContactInfoSaveFlagEnabled_ = value.contactInfoSaveFlag
    })

    this.browserProxy_.getAllowElementBlockerInPrivateModeEnabled()
      .then(value => {
        this.isAllowElementBlockerInPrivateModeEnabled_ = value
    })
  }

  protected onAdControlChange_ () {
    const setting = this.$.adControlType.value
    const adControlType = (setting !== 'allow')
    this.browserProxy_.setAdControlType(adControlType)
    this.browserProxy_.setCosmeticFilteringControlType(setting)
  }

  protected onCookieControlChange_ () {
    this.browserProxy_.setCookieControlType(this.$.cookieControlType.value)
  }

  protected onFingerprintingSelectControlChange_ () {
    this.browserProxy_.
      setFingerprintingControlType(this.$.fingerprintingSelectControlType.value)
  }

  protected onFingerprintingToggleSettingsBooleanControlChange_ () {
    this.browserProxy_.setFingerprintingBlockEnabled(
      this.$.fingerprintingToggleControlType.checked)
  }

  protected onHttpsUpgradeControlChange_ () {
    this.browserProxy_.setHttpsUpgradeControlType(
      this.$.httpsUpgradeControlType.value)
  }

  protected onNoScriptSettingsBooleanControlChange_ () {
    this.browserProxy_.
      setNoScriptControlType(this.$.noScriptControlToggle.checked)
  }

  protected onForgetFirstPartyStorageToggleSettingsBooleanControlChange_ () {
    this.browserProxy_.setForgetFirstPartyStorageEnabled(
      this.$.forgetFirstPartyStorageControlType.checked
    )
  }

  protected onAllowElementBlockerInPrivateModeSettingsBooleanControlChange_ () {
    this.browserProxy_.setAllowElementBlockerInPrivateModeEnabled(
      this.$.allowElementBlockerInPrivateModeToggle.checked
    )
  }

  protected onSaveContactInfoSettingsBooleanControlChange_() {
    this.browserProxy_.setContactInfoSaveFlag(
      this.$.setContactInfoSaveFlagToggle.checked
    )
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-default-brave-shields-page': BraveShieldsPageElement
  }
}

customElements.define(
  BraveShieldsPageElement.is, BraveShieldsPageElement)
