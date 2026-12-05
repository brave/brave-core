/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import { assert } from 'chrome://resources/js/assert.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {SettingsToggleButtonElement} from '../controls/settings_toggle_button.js'
import { SettingsViewMixinLit } from '../settings_page/settings_view_mixin_lit.js'

import {BraveDataCollectionBrowserProxyImpl} from './brave_data_collection_browser_proxy.js'
import {getCss} from './brave_data_collection_page.css.js'
import {getHtml} from './brave_data_collection_page.html.js'

import {MetricsReporting} from '../privacy_page/privacy_page_browser_proxy.js'

import {loadTimeData} from "../i18n_setup.js"

const SettingBraveDataCollectionPageElementBase =
  WebUiListenerMixinLit(SettingsViewMixinLit(CrLitElement))

export interface SettingsBraveDataCollectionPageElement {
  $: {
    metricsReportingControl: SettingsToggleButtonElement,
  }
}

/**
 * 'settings-brave-data-collection-page' is the settings page containing
 * Brave's data collection settings.
 */
export class SettingsBraveDataCollectionPageElement
extends SettingBraveDataCollectionPageElementBase
{
  static get is() {
    return 'settings-brave-data-collection-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      p3aEnabled_: {type: Boolean},
      statsUsagePingEnabled_: {type: Boolean},
      metricsReportingEnabled_: {type: Boolean},
      isMetricsReportingManaged_: {type: Boolean},
      showRestartForMetricsReporting_: {type: Boolean},
      isStatsReportingEnabledManaged_: {type: Boolean},
      isP3AEnabledManaged_: {type: Boolean},
    }
  }

  protected accessor p3aEnabled_: boolean = false
  protected accessor statsUsagePingEnabled_: boolean = false
  protected accessor metricsReportingEnabled_: boolean = false
  protected accessor isMetricsReportingManaged_: boolean = false
  private hasMetricsReporting_ = false
  protected accessor showRestartForMetricsReporting_: boolean = false
  // <if expr="enable_brave_ads">
  protected readonly showSponsoredAdsEnabledToggle_: boolean =
    loadTimeData.getBoolean('isSponsoredAdsAllowed')
  // </if>
  protected accessor isStatsReportingEnabledManaged_: boolean =
    loadTimeData.getBoolean('isStatsReportingEnabledManaged')
  protected accessor isP3AEnabledManaged_: boolean =
    loadTimeData.getBoolean('isP3AEnabledManaged')

  browserProxy_ = BraveDataCollectionBrowserProxyImpl.getInstance()

  override connectedCallback() {
    super.connectedCallback()

    const setP3AEnabled = (userEnabled: boolean, isManaged: boolean) =>
      this.setP3AEnabled_(userEnabled, isManaged)

    this.addWebUiListener('p3a-enabled-changed', setP3AEnabled)
    this.browserProxy_.getP3AEnabled().then(
      (enabled: boolean) => setP3AEnabled(enabled, this.isP3AEnabledManaged_))

    const setMetricsReporting = (metricsReporting: MetricsReporting) =>
        this.setMetricsReporting_(metricsReporting)
    this.addWebUiListener('metrics-reporting-change', setMetricsReporting)
    this.browserProxy_.getMetricsReporting().then(setMetricsReporting)

    const setStatsUsagePingEnabled = (userEnabled: boolean, isManaged: boolean) =>
      this.setStatsUsagePingEnabled_(userEnabled, isManaged)
    this.addWebUiListener(
      'stats-usage-ping-enabled-changed', setStatsUsagePingEnabled)
    this.browserProxy_.getStatsUsagePingEnabled().then(
      (enabled: boolean) => setStatsUsagePingEnabled(enabled, this.isStatsReportingEnabledManaged_))
  }

  setP3AEnabled_(userEnabled: boolean, isManaged: boolean) {
    this.p3aEnabled_ = userEnabled
    this.isP3AEnabledManaged_ = isManaged
  }

  onP3ASettingsBooleanControlChange_(event: Event) {
    const target = event.target
    assert(target instanceof SettingsToggleButtonElement)
    this.browserProxy_.setP3AEnabled(target.checked)
  }

  setStatsUsagePingEnabled_(userEnabled: boolean, isManaged: boolean) {
    this.statsUsagePingEnabled_ = userEnabled
    this.isStatsReportingEnabledManaged_ = isManaged
  }

  onStatsUsagePingSettingsBooleanControlChange_(event: Event) {
    const target = event.target
    assert(target instanceof SettingsToggleButtonElement)
    this.browserProxy_.
      setStatsUsagePingEnabled(target.checked)
  }

  // Metrics related code is copied from
  // chrome/browser/resources/settings/privacy_page/personalization_options.ts
  // as we hide that upstream option and put it in this page.
  onMetricsReportingSettingsBooleanControlChange_() {
    const enabled = this.$.metricsReportingControl.checked
    this.browserProxy_.setMetricsReportingEnabled(enabled)
  }

  setMetricsReporting_(metricsReporting: MetricsReporting) {
    const hadPreviousValue = this.hasMetricsReporting_
    this.hasMetricsReporting_ = true
    this.metricsReportingEnabled_ = metricsReporting.enabled
    this.isMetricsReportingManaged_ = metricsReporting.managed

    // TODO(dbeam): remember whether metrics reporting was enabled when Chrome
    // started.
    if (metricsReporting.managed) {
      this.showRestartForMetricsReporting_ = false
    } else if (hadPreviousValue) {
      this.showRestartForMetricsReporting_ = true
    }
  }

  onRestartClick_(e: Event) {
    e.stopPropagation()
    window.open("chrome://restart", "_self")
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-data-collection-page':
        SettingsBraveDataCollectionPageElement
  }
}

customElements.define(
  SettingsBraveDataCollectionPageElement.is,
  SettingsBraveDataCollectionPageElement)
