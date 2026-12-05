// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import './brave_tor_bridges_dialog.js'
import './brave_tor_snowflake_install_failed_dialog.js'

import type {CrInputElement} from 'chrome://resources/cr_elements/cr_input/cr_input.js'
import type {CrRadioGroupElement} from 'chrome://resources/cr_elements/cr_radio_group/cr_radio_group.js'
import type {SettingsToggleButtonElement} from '../controls/settings_toggle_button.js'
import {I18nMixin} from 'chrome://resources/cr_elements/i18n_mixin.js'
import {WebUiListenerMixin} from '/shared/settings/web_ui_listener_mixin.js'
import {PolymerElement} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js'

import {loadTimeData} from '../i18n_setup.js'
import {RouteObserverMixin} from '../router.js'

import type {RequestBridgesDialog} from './brave_tor_bridges_dialog.js'

import {
  BraveTorBrowserProxy,
  BraveTorBrowserProxyImpl
} from './brave_tor_browser_proxy.js'
import type {BridgesConfig, CustomProxy} from './brave_tor_browser_proxy.js'

import {getTemplate} from './brave_tor_subpage.html.js'

interface SettingsBraveTorPageElement {
  $: {
    bridgesGroup: CrRadioGroupElement,
    builtInBridgesType: HTMLSelectElement,
  }
}

const SettingBraveTorPageElementBase =
  I18nMixin(RouteObserverMixin(WebUiListenerMixin(PolymerElement)))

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
class SettingsBraveTorPageElement extends SettingBraveTorPageElementBase {
  static get is() {
    return 'settings-brave-tor-subpage'
  }

  static get template() {
    return getTemplate()
  }

  static get properties() {
    return {
      loadedConfig_: Object,

      useBridges_: {
        type: Number,
        notify: true
      },

      useBridgesValue_: {
        type: String,
        computed: 'computeUseBridgesValue_(useBridges_)',
        notify: true,
      },

      builtInBridgesTypes_: {
        type: Array,
        readOnly: true,
        value: [
          { name: "obfs4", value: 1 },
          { name: "Snowflake", value: 0 },
          { name: "meek-azure", value: 2 }
        ]
      },

      builtinBridges_: {
        type: Number,
        notify: true,
      },

      requestedBridges_: {
        type: String,
        value: '',
        notify: true,
      },

      providedBridges_: {
        type: String,
        value: '',
        notify: true
      },

      isUsingBridges_: Boolean,

      // The custom proxy stored in prefs; an empty address means the
      // bundled Tor.
      loadedCustomProxy_: {
        type: Object,
        value: () => ({address: '', port: 0}),
      },

      // What the address and port fields show.
      customProxyAddress_: {
        type: String,
        value: '',
      },

      customProxyPort_: {
        type: String,
        value: '',
      },

      isUsingCustomProxy_: {
        type: Boolean,
        value: false,
      },

      // Set when the browser refused the last submitted address.
      isCustomProxyInvalid_: {
        type: Boolean,
        value: false,
      },

      shouldShowCustomProxy_: {
        type: Boolean,
        computed: 'computeShouldShowCustomProxy_(isUsingCustomProxy_, torEnabled_)'
      },

      isCustomProxyChanged_: {
        type: Boolean,
        computed: 'computeIsCustomProxyChanged_(isUsingCustomProxy_, customProxyAddress_, customProxyPort_, loadedCustomProxy_, torEnabled_)'
      },

      // Bridges only configure the bundled Tor.
      canUseBridges_: {
        type: Boolean,
        computed: 'computeCanUseBridges_(torEnabled_, loadedCustomProxy_)'
      },

      shouldShowBridgesGroup_: {
        type: Boolean,
        value: false,
        computed: 'computeShouldShowBridgesGroup_(isUsingBridges_, canUseBridges_)'
      },

      requestedBridgesPlaceholder_: {
        type: String,
        value: '',
        computed: 'computeRequestedBridgesPlaceholder_(useBridges_, providedBridges_)'
      },

      providedBridgesPlaceholder_: {
        type: String,
        value: '',
        computed: 'computeProvidedBridgesPlaceholder_(useBridges_, providedBridges_)'
      },

      // The bridge line the browser refused, or '' if the last submission was
      // accepted or none has been made yet.
      invalidBridge_: {
        type: String,
        value: ''
      },

      isTorManaged_: Boolean,

      torEnabled_: Boolean,

      torSnowflakeExtensionEnabled_: {
        type: Boolean,
        value: false,
      },

      torSnowflakeExtensionAllowed_: {
        type: Boolean,
        value: false,
      },

      showRequestBridgesDialog_: Boolean,

      isConfigChanged_: {
        type: Boolean,
        computed: 'computeIsConfigChanged_(useBridges_, builtinBridges_, requestedBridges_, providedBridges_, loadedConfig_, shouldShowBridgesGroup_, canUseBridges_)',
        value: false,
        notify: true
      },

      showTorSnowflakeInstallFailed_: Boolean,
    }
  }

  static get observers() {
    return [
      'isUsingBridgesChanged_(isUsingBridges_)'
    ]
  }

  private declare loadedConfig_: BridgesConfig | null
  private declare useBridges_: number
  private declare useBridgesValue_: string
  private declare builtInBridgesTypes_: { name: string, value: number }[]
  private declare builtinBridges_: number
  private declare requestedBridges_: string
  private declare providedBridges_: string
  private declare isUsingBridges_: boolean
  private declare loadedCustomProxy_: CustomProxy
  private declare customProxyAddress_: string
  private declare customProxyPort_: string
  private declare isUsingCustomProxy_: boolean
  private declare isCustomProxyInvalid_: boolean
  private declare shouldShowCustomProxy_: boolean
  private declare isCustomProxyChanged_: boolean
  private declare canUseBridges_: boolean
  private declare shouldShowBridgesGroup_: boolean
  private declare requestedBridgesPlaceholder_: string
  private declare providedBridgesPlaceholder_: string
  private declare invalidBridge_: string
  private declare isTorManaged_: boolean
  private declare torEnabled_: boolean
  private declare torSnowflakeExtensionEnabled_: boolean
  private declare torSnowflakeExtensionAllowed_: boolean
  private declare showRequestBridgesDialog_: boolean
  private declare isConfigChanged_: boolean
  private declare showTorSnowflakeInstallFailed_: boolean

  private browserProxy_: BraveTorBrowserProxy =
    BraveTorBrowserProxyImpl.getInstance()

  private hasConnectedBefore_ = false

  override connectedCallback() {
    super.connectedCallback()
    // dom-repeat re-inserts its <option>s on reconnect, which resets the
    // <select> to its last option without Polymer's `selected` bindings
    // noticing. Wait for the re-insertion, then resync.
    if (this.hasConnectedBefore_ && this.builtinBridges_ !== undefined) {
      queueMicrotask(() => {
        this.$.builtInBridgesType.value = String(this.builtinBridges_)
      })
    }
    this.hasConnectedBefore_ = true

    // WebUiListenerMixin drops its listeners on disconnect, so re-register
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

  override ready() {
    super.ready()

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

    this.browserProxy_.getCustomProxy().then((proxy: CustomProxy) => {
      this.showCustomProxy_(proxy)
      this.isUsingCustomProxy_ = proxy.address !== ''
    })
  }

  override currentRouteChanged() {
    // This is intentional. currentRouteChanged() should be overridden.
  }

  private onSlotClick_(event: Event) {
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

  private computeUseBridgesValue_() {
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

  private onUseBridgesValueChanged_(event: CustomEvent) {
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

  private onBuiltInBridgesSelect_(event: Event) {
    const target = event.target as CrInputElement
    if (target.invalid) {
      return
    }

    this.builtinBridges_ = Number(target.value)
  }

  private computeIsConfigChanged_() {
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

    if (!this.loadedConfig_ || !this.canUseBridges_) {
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

  private computeRequestedBridgesPlaceholder_() {
    if (this.useBridges_ === Usage.USE_REQUESTED) {
      return this.i18n('torRequestedBridgesPlaceholder')
    }
    return ''
  }

  private computeProvidedBridgesPlaceholder_() {
    if (this.useBridges_ === Usage.USE_PROVIDED) {
      return this.i18n('torProvidedBridgesPlaceholder')
    }
    return ''
  }

  private computeShouldShowBridgesGroup_() {
    return this.isUsingBridges_ && this.canUseBridges_
  }

  private computeCanUseBridges_() {
    return this.torEnabled_ && this.loadedCustomProxy_.address === ''
  }

  private computeShouldShowCustomProxy_() {
    return this.isUsingCustomProxy_ && this.torEnabled_
  }

  private showCustomProxy_(proxy: CustomProxy) {
    this.loadedCustomProxy_ = proxy
    this.customProxyAddress_ = proxy.address
    this.customProxyPort_ = proxy.address === '' ? '' : String(proxy.port)
  }

  // The proxy the fields would store: an empty address when the toggle is off.
  private getCurrentCustomProxy_(): CustomProxy {
    if (!this.isUsingCustomProxy_) {
      return {address: '', port: 0}
    }
    return {
      address: this.customProxyAddress_.trim(),
      port: Number(this.customProxyPort_),
    }
  }

  private computeIsCustomProxyChanged_() {
    if (!this.torEnabled_) {
      return false
    }
    const current = this.getCurrentCustomProxy_()
    if (this.isUsingCustomProxy_ &&
        (current.address === '' || this.customProxyPort_ === '')) {
      return false
    }
    return current.address !== this.loadedCustomProxy_.address ||
        current.port !== this.loadedCustomProxy_.port
  }

  private onUseCustomProxyChange_(event: Event) {
    event.stopPropagation()
    this.isUsingCustomProxy_ =
      (event.target as SettingsToggleButtonElement).checked
    this.isCustomProxyInvalid_ = false
  }

  private onCustomProxyInput_() {
    this.isCustomProxyInvalid_ = false
  }

  private setCustomProxy_(event: Event) {
    event.stopPropagation()
    const proxy = this.getCurrentCustomProxy_()
    this.isCustomProxyInvalid_ = false
    this.browserProxy_.setCustomProxy(proxy).then(() => {
      this.showCustomProxy_(proxy)
    }, () => {
      // Nothing was stored, so the Apply button stays available and what the
      // user typed is still on screen.
      this.isCustomProxyInvalid_ = true
    })
  }

  private builtInTypeEqual_(item: unknown, selection: unknown) {
    return item === selection
  }

  private usageEqual_(usage: unknown, current: unknown) {
    return usage === current
  }

  private onTorEnabledChange_(event: Event) {
    event.stopPropagation()
    this.browserProxy_.
      setTorEnabled((event.target as SettingsToggleButtonElement).checked)
  }

  private onUseBridgesChange_(event: Event) {
    event.stopPropagation()
    this.isUsingBridges_ =
      (event.target as SettingsToggleButtonElement).checked
    setTimeout(() => {
      this.$.bridgesGroup.scrollIntoView()
    })
  }

  private setBridgesConfig_(event: Event) {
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

  private requestBridges_() {
    this.showRequestBridgesDialog_ = true
  }

  private showRequestBridgesDialogClosed_(event: Event) {
    this.showRequestBridgesDialog_ = false
    const currentTarget = event.currentTarget as RequestBridgesDialog
    if (currentTarget.bridges_) {
      this.requestedBridges_ = currentTarget.bridges_.join('\n')
    }
  }

  private onTorSnowflakeExtensionChange_(event: Event) {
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

  private torSnowflakeInstallFailedDialogClosed_() {
    this.showTorSnowflakeInstallFailed_ = false
  }
}

customElements.define(
  SettingsBraveTorPageElement.is, SettingsBraveTorPageElement)
