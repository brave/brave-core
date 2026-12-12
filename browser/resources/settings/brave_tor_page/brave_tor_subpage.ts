// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import './brave_tor_bridges_dialog.js'
import './brave_tor_snowflake_install_failed_dialog.js'

import type {CrInputElement} from 'chrome://resources/cr_elements/cr_input/cr_input.js'
import type {CrRadioGroupElement} from 'chrome://resources/cr_elements/cr_radio_group/cr_radio_group.js'
import type {SettingsToggleButtonElement} from '../controls/settings_toggle_button.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {loadTimeData} from '../i18n_setup.js'
import {RouteObserverMixinLit} from '../router.js'

import type {BraveTorBridgesDialogElement} from './brave_tor_bridges_dialog.js'

import {
  BraveTorBrowserProxy,
  BraveTorBrowserProxyImpl
} from './brave_tor_browser_proxy.js'
import type {BridgesConfig} from './brave_tor_browser_proxy.js'

import {getCss} from './brave_tor_subpage.css.js'
import {getHtml} from './brave_tor_subpage.html.js'

export interface SettingsBraveTorSubpageElement {
  $: {
    bridgesGroup: CrRadioGroupElement,
    builtInBridgesType: HTMLSelectElement,
  }
}

const SettingsBraveTorSubpageElementBase =
  I18nMixinLit(RouteObserverMixinLit(WebUiListenerMixinLit(CrLitElement)))

const Usage = Object.freeze({
  NOT_USED: 0,
  USE_BUILT_IN: 1,
  USE_REQUESTED: 2,
  USE_PROVIDED: 3,
})

/**
 * 'settings-brave-tor-page' is the settings page containing
 * brave's Tor settings.
 */
export class SettingsBraveTorSubpageElement extends
    SettingsBraveTorSubpageElementBase {
  static get is() {
    return 'settings-brave-tor-subpage'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      loadedConfig_: {type: Object},
      useBridges_: {type: Number},
      builtinBridges_: {type: Number},
      requestedBridges_: {type: String},
      providedBridges_: {type: String},
      isUsingBridges_: {type: Boolean},

      // The bridge line the browser refused, or '' if the last submission was
      // accepted or none has been made yet.
      invalidBridge_: {type: String},

      isTorManaged_: {type: Boolean},
      torEnabled_: {type: Boolean},
      torSnowflakeExtensionEnabled_: {type: Boolean},
      torSnowflakeExtensionAllowed_: {type: Boolean},
      showRequestBridgesDialog_: {type: Boolean},
      showTorSnowflakeInstallFailed_: {type: Boolean},
    }
  }

  private accessor loadedConfig_: BridgesConfig | null = null
  private accessor useBridges_: number = Usage.NOT_USED
  protected readonly builtInBridgesTypes_: { name: string, value: number }[] = [
    { name: "obfs4", value: 1 },
    { name: "Snowflake", value: 0 },
    { name: "meek-azure", value: 2 }
  ]
  protected accessor builtinBridges_: number = Usage.USE_BUILT_IN
  protected accessor requestedBridges_: string = ''
  protected accessor providedBridges_: string = ''
  accessor isUsingBridges_: boolean = false
  protected accessor invalidBridge_: string = ''
  protected accessor isTorManaged_: boolean = false
  protected accessor torEnabled_: boolean = false
  protected accessor torSnowflakeExtensionEnabled_: boolean = false
  protected accessor torSnowflakeExtensionAllowed_: boolean = false
  protected accessor showRequestBridgesDialog_: boolean = false
  protected accessor showTorSnowflakeInstallFailed_: boolean = false

  private browserProxy_: BraveTorBrowserProxy =
    BraveTorBrowserProxyImpl.getInstance()

  override connectedCallback() {
    super.connectedCallback()

    // WebUiListenerMixinLit drops its listeners on disconnect, so re-register
    // and refresh on every connect.
    this.addWebUiListener('tor-enabled-changed', (enabled: boolean) => {
      this.torEnabled_ = enabled
    })
    this.browserProxy_.isTorEnabled().then((enabled: boolean) => {
      this.torEnabled_ = enabled
    })
    this.browserProxy_.isTorManaged().then((managed: boolean) => {
      this.isTorManaged_ = managed
    })

    if (loadTimeData.getBoolean('enable_extensions')) {
      this.browserProxy_.
        isSnowflakeExtensionAllowed().then((allowed: boolean) => {
          this.torSnowflakeExtensionAllowed_ = allowed
        })
      this.addWebUiListener('tor-snowflake-extension-enabled',
        (enabled: boolean) => {
          this.torSnowflakeExtensionEnabled_ = enabled
      })
      this.browserProxy_.
        isSnowflakeExtensionEnabled().then((enabled:boolean) => {
          this.torSnowflakeExtensionEnabled_ = enabled
      })
    }
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    if (changedProperties.has('isUsingBridges_')) {
      this.isUsingBridgesChanged_(this.isUsingBridges_)
    }
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)

    if (loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      window.testing = window.testing || {}
      window.testing['torSubpage'] = this.shadowRoot
    }

    this.browserProxy_.getBridgesConfig().then((config) => {
      this.loadedConfig_ = config
      this.isUsingBridges_ = config.use_bridges !== Usage.NOT_USED
      this.useBridges_ = config.use_bridges
      this.builtinBridges_ = config.use_builtin_bridges
      this.requestedBridges_ = config.requested_bridges.join('\n')
      this.providedBridges_ = config.provided_bridges.join('\n')
    })
  }

  override currentRouteChanged() {
    // This is intentional. currentRouteChanged() should be overridden.
  }

  protected onSlotClick_(event: Event) {
    event.stopPropagation()
  }

  private getCurrentConfig_() {
    const bridgesConfig = {
      use_bridges: this.useBridges_,
      use_builtin_bridges: this.builtinBridges_,
      requested_bridges: this.requestedBridges_.
        split(/\r\n|\r|\n/).filter(Boolean),
      provided_bridges: this.providedBridges_.
        split(/\r\n|\r|\n/).filter(Boolean)
    }
    return bridgesConfig
  }

  protected useBridgesValue_() {
    switch (this.useBridges_) {
      case Usage.NOT_USED:
      default:
        return ''
      case Usage.USE_BUILT_IN:
        return 'useBuiltIn'
      case Usage.USE_REQUESTED:
        return 'useRequested'
      case Usage.USE_PROVIDED:
        return 'useProvided'
    }
  }

  protected onUseBridgesSelectedChanged_(event: CustomEvent<{value: string}>) {
    switch (event.detail.value) {
      case 'useBuiltIn':
        this.useBridges_ = Usage.USE_BUILT_IN
        break
      case 'useRequested':
        this.useBridges_ = Usage.USE_REQUESTED
        break
      case 'useProvided':
        this.useBridges_ = Usage.USE_PROVIDED
        break
    }
  }

  private isUsingBridgesChanged_(value: boolean) {
    if (value) {
      if (this.loadedConfig_ &&
          this.loadedConfig_.use_bridges !== Usage.NOT_USED) {
        this.useBridges_ = this.loadedConfig_.use_bridges
      } else {
        this.useBridges_ = Usage.USE_BUILT_IN
      }
    } else {
      this.useBridges_ = Usage.NOT_USED
    }
  }

  protected onBuiltInBridgesChange_(event: Event) {
    const target = event.target as CrInputElement
    if (target.invalid) {
      return
    }

    this.builtinBridges_ = Number(target.value)
  }

  protected onProvidedBridgesInput_(event: Event) {
    this.providedBridges_ = (event.target as HTMLTextAreaElement).value
  }

  protected isConfigChanged_() {
    const isObject = (object: unknown) => {
      return object != null && typeof object === 'object'
    }

    const matches = (object1: Object, object2: Object) => {
      const keys1 = Object.keys(object1)
      const keys2 = Object.keys(object2)
      if (keys1.length !== keys2.length) {
        return false
      }

      for (const key of keys1) {
        const val1 = object1[key as keyof Object]
        const val2 = object2[key as keyof Object]
        const areObjects = isObject(val1) && isObject(val2)
        if ((areObjects && !matches(val1, val2)) ||
          (!areObjects && val1 !== val2)) {
          return false
        }
      }
      return true
    }

    if (!this.loadedConfig_ || !this.torEnabled_) {
      return false
    }

    const currentConfig = this.getCurrentConfig_()
    if ((currentConfig.use_bridges === Usage.USE_PROVIDED &&
      currentConfig.provided_bridges.length === 0) ||
      (currentConfig.use_bridges === Usage.USE_REQUESTED &&
        currentConfig.requested_bridges.length === 0)) {
      return false
    }

    return !matches(this.getCurrentConfig_(), this.loadedConfig_)
  }

  protected requestedBridgesPlaceholder_() {
    if (this.useBridges_ === Usage.USE_REQUESTED) {
      return this.i18n('torRequestedBridgesPlaceholder')
    }
    return ''
  }

  protected providedBridgesPlaceholder_() {
    if (this.useBridges_ === Usage.USE_PROVIDED) {
      return this.i18n('torProvidedBridgesPlaceholder')
    }
    return ''
  }

  protected shouldShowBridgesGroup_() {
    return this.isUsingBridges_ && this.torEnabled_
  }

  protected builtInTypeEqual_(item: unknown, selection: unknown) {
    return item === selection
  }

  protected usageEqual_(usage: unknown, current: unknown) {
    return usage === current
  }

  protected onTorEnabledSettingsBooleanControlChange_(event: Event) {
    event.stopPropagation()
    this.browserProxy_.
      setTorEnabled((event.target as SettingsToggleButtonElement).checked)
  }

  protected onUseBridgesSettingsBooleanControlChange_(event: Event) {
    event.stopPropagation()
    this.isUsingBridges_ =
      (event.target as SettingsToggleButtonElement).checked
    setTimeout(() => {
      this.$.bridgesGroup.scrollIntoView()
    })
  }

  protected onSetBridgesConfigClick_(event: Event) {
    event.stopPropagation()
    const newConfig = this.getCurrentConfig_()
    this.invalidBridge_ = ''
    this.browserProxy_.setBridgesConfig(newConfig).then(() => {
      this.loadedConfig_ = newConfig
    }, (invalidBridge: string) => {
      // Nothing was stored, so leave loadedConfig_ alone: the Apply button
      // stays available and what the user typed is still on screen.
      this.invalidBridge_ = invalidBridge
    })
  }

  protected onRequestBridgesClick_() {
    this.showRequestBridgesDialog_ = true
  }

  protected onRequestBridgesDialogClose_(event: Event) {
    this.showRequestBridgesDialog_ = false
    const currentTarget = event.currentTarget as BraveTorBridgesDialogElement
    if (currentTarget.bridges_) {
      this.requestedBridges_ = currentTarget.bridges_.join('\n')
    }
  }

  protected onTorSnowflakeExtensionSettingsBooleanControlChange_(event: Event) {
    event.stopPropagation()
    const toggle = event.target as SettingsToggleButtonElement
    this.browserProxy_.enableSnowflakeExtension(toggle.checked).
      catch((reason: String) => {
        console.log(reason)
        // The toggle already flipped itself; reset it directly since the
        // bound value may not change.
        toggle.checked = false
        this.torSnowflakeExtensionEnabled_ = false
        this.showTorSnowflakeInstallFailed_ = true
      })
  }

  protected onTorSnowflakeInstallFailedDialogClose_() {
    this.showTorSnowflakeInstallFailed_ = false
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-tor-subpage': SettingsBraveTorSubpageElement
  }
}

customElements.define(
  SettingsBraveTorSubpageElement.is, SettingsBraveTorSubpageElement)
