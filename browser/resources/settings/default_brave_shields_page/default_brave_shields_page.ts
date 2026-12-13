/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import './brave_adblock_subpage.js'
import '../site_settings/md_select.css.js'

import {PolymerElement} from '//resources/polymer/v3_0/polymer/polymer_bundled.min.js'
import {I18nMixin} from 'chrome://resources/cr_elements/i18n_mixin.js'
import {WebUiListenerMixin} from '../web_ui_listener_mixin.js'
import {AdBlockOnlyModeMixin} from '../ad_block_only_mode_page/ad_block_only_mode_mixin.js'

import {loadTimeData} from '../i18n_setup.js'
import { Router} from '../router.js'
import {SettingsToggleButtonElement} from '../controls/settings_toggle_button.js'

import {SettingsViewMixin} from '../settings_page/settings_view_mixin.js';

import {
  DefaultBraveShieldsBrowserProxy,
  DefaultBraveShieldsBrowserProxyImpl
} from './default_brave_shields_browser_proxy.js'

import {getTemplate} from './default_brave_shields_page.html.js'

import '../ad_block_only_mode_page/ad_block_only_mode_alert.js'
import '../social_blocking_page/social_blocking_page.js';

interface BraveShieldsPage {
  $: {
    adControlType: HTMLSelectElement,
    cookieControlType: HTMLSelectElement,
    fingerprintingToggleControlType: SettingsToggleButtonElement,
    fingerprintingSelectControlType: HTMLSelectElement,
    forgetFirstPartyStorageControlType: SettingsToggleButtonElement,
    sameDomainNavigationOnlyControlType: SettingsToggleButtonElement,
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

const BraveShieldsPageBase =
  AdBlockOnlyModeMixin(WebUiListenerMixin(I18nMixin(SettingsViewMixin(PolymerElement))))

/**
 * 'settings-default-brave-shields-page' is the settings page containing brave's
 * default shields.
 */
class BraveShieldsPage extends BraveShieldsPageBase {
  static get is () {
    return 'settings-default-brave-shields-page'
  }

  static get template () {
    return getTemplate()
  }

  static get properties () {
    return {
      adControlTypes_: {
        readOnly: true,
        type: Array,
        value: function () {
          return [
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
        }
      },
      fingerprintingControlTypes_: {
          readOnly: true,
          type: Array,
          value: function () {
            return [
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
          }
      },
      httpsUpgradeControlTypes_: {
          readOnly: true,
          type: Array,
          value: function () {
            return [
                { value: 'block',
                  name: loadTimeData.getString('strictHttpsUpgrade') },
                { value: 'block_third_party',
                  name: loadTimeData.getString('standardHttpsUpgrade') },
                { value: 'allow',
                  name: loadTimeData.getString('disabledHttpsUpgrade') }
            ]
          }
      },
      adControlType_: String,
      cookieControlTypes_: Array,
      cookieControlType_: {
        type: String,
        value: 'block_third_party'
      },
      fingerprintingControlType_: String,
      httpsUpgradeControlType_: String,
      isAdBlockRoute_: {
        type: Boolean,
        value: false
      },
      isShowBraveShieldsInPageInfoEnabled_: {
        type: Boolean,
        value: loadTimeData.getBoolean('isShowBraveShieldsInPageInfoEnabled')
      },
      isHttpsByDefaultEnabled_: {
        type: Boolean,
        value: loadTimeData.getBoolean('isHttpsByDefaultEnabled')
      },
      showStrictFingerprintingMode_: {
        type: Boolean,
        value: loadTimeData.getBoolean('showStrictFingerprintingMode')
      },
      isForgetFirstPartyStorageFeatureEnabled_: {
        type: Boolean,
        value: loadTimeData.getBoolean('isForgetFirstPartyStorageFeatureEnabled')
      },
      isNoScriptEnabled_: {
        type: Boolean,
        value: false,
      },
      isForgetFirstPartyStorageEnabled_: {
        type: Boolean,
        value: false,
      },
      isSameDomainNavigationOnlyEnabled_: {
        type: Boolean,
        value: false,
      },
      isFingerprintingEnabled_: {
        type: Boolean,
        value: true,
      },
      isContactInfoSaveFlagEnabled_: {
        type: Boolean,
        value: true,
      },
      isBlockElementFeatureEnabled_: {
        type: Boolean,
        value: loadTimeData.getBoolean('isBlockElementFeatureEnabled')
      },
      isAllowElementBlockerInPrivateModeEnabled_: {
        type: Boolean,
        value: true,
      }
    }
  }

  private declare adControlTypes_: ControlType[]
  private declare adControlType_: 'allow' | 'block' | 'block_third_party'
  private declare isAdBlockRoute_: boolean
  private declare cookieControlTypes_: ControlType[]
  private declare cookieControlType_: string
  private declare httpsUpgradeControlType_: string
  private declare isNoScriptEnabled_: boolean
  private declare isForgetFirstPartyStorageEnabled_: boolean
  private declare isSameDomainNavigationOnlyEnabled_: boolean
  private declare isFingerprintingEnabled_: boolean
  private declare isContactInfoSaveFlagEnabled_: boolean
  private declare isAllowElementBlockerInPrivateModeEnabled_: boolean
  private declare fingerprintingControlTypes_: ControlType[]
  private declare fingerprintingControlType_: string
  private declare httpsUpgradeControlTypes_: ControlType[]
  private declare isHttpsByDefaultEnabled_: boolean
  private declare showStrictFingerprintingMode_: boolean
  private declare isBlockElementFeatureEnabled_: boolean
  private declare isForgetFirstPartyStorageFeatureEnabled_: boolean
  private declare isShowBraveShieldsInPageInfoEnabled_: boolean

  private browserProxy_: DefaultBraveShieldsBrowserProxy =
    DefaultBraveShieldsBrowserProxyImpl.getInstance()

  private hasConnectedBefore_ = false

  override connectedCallback () {
    super.connectedCallback()

    // WebUiListenerMixin drops its listeners on disconnect, so re-register
    // and refresh on every connect to pick up changes made while detached.
    this.onShieldsSettingsChanged_()
    this.addWebUiListener('brave-shields-settings-changed',
      () => { this.onShieldsSettingsChanged_() })

    // dom-repeat re-inserts its <option>s on reconnect, which resets each
    // <select> to its last option without Polymer's `selected` bindings
    // noticing. Wait for the re-insertion, then resync.
    if (this.hasConnectedBefore_) {
      queueMicrotask(() => {
        this.$.adControlType.value = this.adControlType_
        this.$.httpsUpgradeControlType.value = this.httpsUpgradeControlType_
        this.$.fingerprintingSelectControlType.value =
          this.fingerprintingControlType_
        this.$.cookieControlType.value = this.cookieControlType_
      })
    }
    this.hasConnectedBefore_ = true
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'adblock':
        return this.shadowRoot!.querySelector('#contentFiltersRow')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }

  onAdblockPageClick_() {
    const router = Router.getInstance()
    router.navigateTo(router.getRoutes().SHIELDS_ADBLOCK)
  }

  controlEqual_ (val1: unknown, val2: unknown) {
    return val1 === val2
  }

  onShieldsSettingsChanged_ () {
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
      this.cookieControlTypes_ = [
        { value: 'block_third_party',
          name: loadTimeData.getString('block3rdPartyCookies') },
        { value: 'allow',
          name: loadTimeData.getString('allowAllCookies') }
      ]
      if (!value) {
        this.cookieControlTypes_.unshift({
          value: 'block',
          name: loadTimeData.getString('blockAllCookies')
        })
      }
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
    this.browserProxy_.getSameDomainNavigationOnlyEnabled().then(value => {
      this.isSameDomainNavigationOnlyEnabled_ = value
    })
    this.browserProxy_.getContactInfo().then(value => {
      this.isContactInfoSaveFlagEnabled_ = value.contactInfoSaveFlag
    })

    this.browserProxy_.getAllowElementBlockerInPrivateModeEnabled()
      .then(value => {
        this.isAllowElementBlockerInPrivateModeEnabled_ = value
    })
  }

  onAdControlChange_ () {
    const setting = this.$.adControlType.value
    const adControlType = (setting !== 'allow')
    this.browserProxy_.setAdControlType(adControlType)
    this.browserProxy_.setCosmeticFilteringControlType(setting)
  }

  onCookieControlChange_ () {
    this.browserProxy_.setCookieControlType(this.$.cookieControlType.value)
  }

  onFingerprintingSelectControlChange_ () {
    this.browserProxy_.
      setFingerprintingControlType(this.$.fingerprintingSelectControlType.value)
  }

  onFingerprintingToggleControlChange_ () {
    this.browserProxy_.setFingerprintingBlockEnabled(
      this.$.fingerprintingToggleControlType.checked)
  }

  onHttpsUpgradeControlChange_ () {
    this.browserProxy_.setHttpsUpgradeControlType(
      this.$.httpsUpgradeControlType.value)
  }

  onNoScriptControlChange_ () {
    this.browserProxy_.
      setNoScriptControlType(this.$.noScriptControlToggle.checked)
  }

  onForgetFirstPartyStorageToggleChange_ () {
    this.browserProxy_.setForgetFirstPartyStorageEnabled(
      this.$.forgetFirstPartyStorageControlType.checked
    )
  }

  onSameDomainNavigationOnlyToggleChange_ () {
    this.browserProxy_.setSameDomainNavigationOnlyEnabled(
      this.$.sameDomainNavigationOnlyControlType.checked
    )
  }

  onAllowElementBlockerInPrivateModeToggle_ () {
    this.browserProxy_.setAllowElementBlockerInPrivateModeEnabled(
      this.$.allowElementBlockerInPrivateModeToggle.checked
    )
  }

  onSaveContactInfoToggle_() {
    this.browserProxy_.setContactInfoSaveFlag(
      this.$.setContactInfoSaveFlagToggle.checked
    )
  }
}

customElements.define(
  BraveShieldsPage.is, BraveShieldsPage)
