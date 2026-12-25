// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { PrefServiceObserverMixinLit } from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import { WebUiListenerMixinLit } from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { loadTimeData } from '../i18n_setup.js'

import { getCss } from './brave_personalization_options.css.js'
import { getHtml } from './brave_personalization_options.html.js'
import {
  BravePrivacyBrowserProxy,
  BravePrivacyBrowserProxyImpl,
} from './brave_privacy_page_browser_proxy.js'

// <if expr="is_win">
import { assert } from 'chrome://resources/js/assert.js'
// </if>
import type { DropdownMenuOptionList } from '../controls/settings_dropdown_menu.js'
// <if expr="is_win">
import { SettingsToggleButtonElement } from '../controls/settings_toggle_button.js'
// </if>

import 'chrome://resources/cr_elements/cr_icon/cr_icon.js'
import '../controls/settings_dropdown_menu.js'
import '../privacy_page/do_not_track_toggle.js'

const SettingsBravePersonalizationOptionsElementBase = WebUiListenerMixinLit(
  PrefServiceObserverMixinLit(CrLitElement),
)

export class SettingsBravePersonalizationOptionsElement extends SettingsBravePersonalizationOptionsElementBase {
  static get is() {
    return 'settings-brave-personalization-options'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      // <if expr="enable_local_ai">
      semanticHistorySearchPref_: { type: Object },
      // </if>
      pushMessagingPref_: { type: Object },
      // <if expr="is_win">
      windowsRecallDisabled_: { type: Boolean },
      // </if>
    }
  }

  protected readonly webRTCPolicies_: DropdownMenuOptionList = [
    { value: 'default', name: loadTimeData.getString('webRTCDefault') },
    {
      value: 'default_public_and_private_interfaces',
      name: loadTimeData.getString('defaultPublicAndPrivateInterfaces'),
    },
    {
      value: 'default_public_interface_only',
      name: loadTimeData.getString('defaultPublicInterfaceOnly'),
    },
    {
      value: 'disable_non_proxied_udp',
      name: loadTimeData.getString('disableNonProxiedUdp'),
    },
  ]
  protected readonly historyRetentionOptions_: DropdownMenuOptionList = [
    { value: 1, name: loadTimeData.getString('historyRetentionOneDay') },
    {
      value: 7,
      name: loadTimeData.getString('historyRetentionOneWeek'),
    },
    {
      value: 30,
      name: loadTimeData.getString('historyRetentionOneMonth'),
    },
    {
      value: 90,
      name: loadTimeData.getString('historyRetentionThreeMonths'),
    },
    {
      value: 180,
      name: loadTimeData.getString('historyRetentionSixMonths'),
    },
    {
      value: 365,
      name: loadTimeData.getString('historyRetentionOneYear'),
    },
    {
      value: 365 * 5,
      name: loadTimeData.getString('historyRetentionFiveYears'),
    },
    {
      value: -1,
      name: loadTimeData.getString('historyRetentionForever'),
    },
  ]
  protected readonly isDebounceFeatureEnabled_: boolean =
    loadTimeData.getBoolean('isDebounceFeatureEnabled')
  protected readonly isRequestOTRFeatureEnabled_: boolean =
    loadTimeData.getBoolean('isRequestOTRFeatureEnabled')
  // <if expr="enable_psst">
  protected readonly isPsstFeatureEnabled_: boolean =
    loadTimeData.getBoolean('isPsstFeatureEnabled')
  // </if>
  // <if expr="enable_local_ai">
  protected readonly isSemanticHistorySearchAvailable_: boolean =
    loadTimeData.getBoolean('isSemanticHistorySearchAvailable')
  protected readonly isOnDeviceSpeechModelAvailable_: boolean =
    loadTimeData.getBoolean('isOnDeviceSpeechModelAvailable')
  protected accessor semanticHistorySearchPref_:
    | chrome.settingsPrivate.PrefObject<boolean>
    | undefined
  // The values of `local_ai::OnDeviceSpeechModel`, and 0 for no model. The
  // multilingual model also serves English.
  protected readonly onDeviceSpeechModelOptions_: DropdownMenuOptionList = (() => {
    const options = [
      { value: 0, name: loadTimeData.getString('onDeviceSpeechModelOff') },
      {
        value: 1,
        name: loadTimeData.getString('onDeviceSpeechModelEnglish'),
      },
    ]
    if (loadTimeData.getBoolean('isOnDeviceSpeechMultilingualModelAvailable')) {
      options.push({
        value: 2,
        name: loadTimeData.getString('onDeviceSpeechModelMultilingual'),
      })
    }
    return options
  })()
  // </if>
  protected readonly requestOTRActions_: DropdownMenuOptionList = [
    { value: 0, name: loadTimeData.getString('requestOTRDefault') },
    { value: 1, name: loadTimeData.getString('requestOTRAlways') },
    { value: 2, name: loadTimeData.getString('requestOTRNever') },
  ]
  protected accessor pushMessagingPref_:
    | chrome.settingsPrivate.PrefObject<boolean>
    | undefined
  // <if expr="is_win">
  protected readonly isWindowsRecallAvailable_: boolean =
    loadTimeData.getBoolean('isWindowsRecallAvailable')
  protected accessor windowsRecallDisabled_: boolean | undefined
  // </if>

  browserProxy_: BravePrivacyBrowserProxy =
    BravePrivacyBrowserProxyImpl.getInstance()

  protected shouldShowRestart_(enabled: boolean) {
    return enabled != this.browserProxy_.wasPushMessagingEnabledAtStartup()
  }

  // <if expr="is_win">
  protected shouldShowRestartWindowsRecall_(disabled: boolean) {
    return disabled != this.browserProxy_.wasWindowsRecallDisabledAtStartup()
  }
  // </if>

  // <if expr="enable_local_ai">
  // The index is built at profile setup, so the toggle only takes effect on
  // the next launch. `semanticHistorySearchEnabledAtStartup` is the value the
  // embedding services were built with and is fixed for the session, so
  // comparing against it survives a reload of this page.
  protected shouldShowRestartSemanticHistorySearch_(enabled: boolean) {
    return (
      enabled !=
      loadTimeData.getBoolean('semanticHistorySearchEnabledAtStartup')
    )
  }
  // </if>

  // <if expr="is_win">
  protected onWindowsRecallSettingsBooleanControlChange_(event: Event) {
    const target = event.target
    assert(target instanceof SettingsToggleButtonElement)
    this.browserProxy_.setWindowsRecallDisabled(target.checked)
  }

  private setWindowsRecallDisabled_(disabled: boolean) {
    this.windowsRecallDisabled_ = disabled
  }
  // </if>

  protected onRestartClick_(e: Event) {
    e.stopPropagation()
    window.open('chrome://restart', '_self')
  }

  override connectedCallback() {
    super.connectedCallback()

    this.mirrorPref('brave.gcm.channel_status', 'pushMessagingPref_')
    // <if expr="enable_local_ai">
    this.mirrorPref(
      'brave.history_embeddings_enabled',
      'semanticHistorySearchPref_',
    )
    // </if>

    // <if expr="is_win">
    if (this.isWindowsRecallAvailable_) {
      this.addWebUiListener(
        'windows-recall-disabled-changed',
        this.setWindowsRecallDisabled_.bind(this),
      )
      this.browserProxy_
        .isWindowsRecallDisabled()
        .then(this.setWindowsRecallDisabled_.bind(this))
    }
    // </if>
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-personalization-options':
      SettingsBravePersonalizationOptionsElement
  }
}

customElements.define(
  SettingsBravePersonalizationOptionsElement.is,
  SettingsBravePersonalizationOptionsElement,
)
