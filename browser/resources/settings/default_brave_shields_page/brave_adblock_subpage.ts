/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import './components/brave_adblock_editor.js'
import './components/brave_adblock_scriptlet_list.js'
import './components/brave_adblock_subscribe_dropdown.js'
import 'chrome://resources/brave/leo.bundle.js'

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import {
  BraveAdblockBrowserProxy,
  BraveAdblockBrowserProxyImpl,
  FilterList,
  Scriptlet,
  SubscriptionInfo
} from './brave_adblock_browser_proxy.js'

import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js'

import {getCss} from './brave_adblock_subpage.css.js'
import {getHtml} from './brave_adblock_subpage.html.js'

const AdblockSubpageElementBase = SettingsViewMixinLit(
  PrefServiceObserverMixinLit(I18nMixinLit(CrLitElement)))

export class AdblockSubpageElement extends AdblockSubpageElementBase {
  static get is() {
    return 'adblock-subpage'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      filterList_: {type: Array},
      filterListTitle_: {type: String},
      subscriptionList_: {type: Array},
      customFilters_: {type: String},
      subscribeUrl_: {type: String},
      listsUpdatingState_: {type: String},
      hasListExpanded_: {type: Boolean},
      shouldShowCustomFilters_: {type: Boolean},
      shouldShowCustomScriptlets_: {type: Boolean},
      customScriptlets_: {type: Array},
      developerModePref_: {type: Object}
    }
  }

  accessor filterList_: FilterList[] = []
  accessor filterListTitle_: string = ''
  protected accessor subscriptionList_: SubscriptionInfo[] = []
  accessor customFilters_: string|undefined
  protected accessor subscribeUrl_: string = ''
  protected accessor listsUpdatingState_: string = ''
  protected accessor hasListExpanded_: boolean = false
  protected accessor shouldShowCustomFilters_: boolean = false
  protected accessor shouldShowCustomScriptlets_: boolean = false
  accessor customScriptlets_: Scriptlet[]|undefined
  accessor developerModePref_:
    chrome.settingsPrivate.PrefObject<boolean>|undefined

  private browserProxy_: BraveAdblockBrowserProxy =
    BraveAdblockBrowserProxyImpl.getInstance()

  override connectedCallback() {
    super.connectedCallback()

    this.mirrorPref('brave.ad_block.developer_mode', 'developerModePref_')
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    if (changedProperties.has('developerModePref_') ||
        changedProperties.has('customFilters_') ||
        changedProperties.has('customScriptlets_')) {
      this.updateState_()
    }

    if (changedProperties.has('filterListTitle_')) {
      this.hasListExpanded_ = !!this.filterListTitle_
    }
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)

    this.browserProxy_.getRegionalLists().then(value => {
      this.filterList_ = value
    })

    this.browserProxy_.getListSubscriptions().then(value => {
      this.subscriptionList_ = value
    })

    this.browserProxy_.getCustomFilters().then(value => {
      this.customFilters_ = value
    })

    this.browserProxy_.getCustomScriptlets().then((value: Scriptlet[]) => {
      this.customScriptlets_ = value
    })

    this.browserProxy_.addWebUiListener(
      'brave_adblock.onGetListSubscriptions', (value: SubscriptionInfo[]) => {
        this.subscriptionList_ = value
    })
    this.browserProxy_.addWebUiListener(
      'brave_adblock.onCustomFiltersChanged',
      (value: string) => {
        this.customFilters_ = value
      }
    )
    this.browserProxy_.addWebUiListener(
      'brave_adblock.onCustomResourcesChanged',
      () => {
        this.browserProxy_.getCustomScriptlets().then((value: Scriptlet[]) => {
          this.customScriptlets_ = value
        })
      },
    )
  }

  private updateState_() {
    const devMode = this.developerModePref_?.value
    const customFilters = this.customFilters_
    const customScriptlets = this.customScriptlets_

    this.shouldShowCustomScriptlets_ =
      devMode !== undefined &&
      customScriptlets !== undefined &&
      (customScriptlets.length > 0 || devMode)

    this.shouldShowCustomFilters_ =
      devMode !== undefined &&
      customFilters !== undefined &&
      (customFilters.trim().length > 0 || devMode)
  }

  protected onFilterListTitleValueChanged_(e: CustomEvent<{value: string}>) {
    this.filterListTitle_ = e.detail.value
  }

  private matchesFilterListTitle_(item: FilterList) {
    if (!this.filterListTitle_) {
      return true
    }

    const title = this.filterListTitle_.toLowerCase()
    return item.title?.toLowerCase().includes(title) ||
           item.desc?.toLowerCase().includes(title)
  }

  // Keeps each list's index in the full list, which the change handler uses.
  protected getMatchingFilterLists_() {
    return this.filterList_
        .map((item, index) => ({item, index}))
        .filter(({item}) => this.matchesFilterListTitle_(item))
  }

  protected onShowListClick_() {
    if (!this.hasListExpanded_) {
      this.hasListExpanded_ = true
    }
  }

  protected onUpdateListsClick_() {
    if (this.listsUpdatingState_ === 'updating') {
      return
    }

    this.listsUpdatingState_ = 'updating'

    this.browserProxy_.updateFilterLists().then(() => {
      this.listsUpdatingState_ = 'updated'
    }, () => {
      this.listsUpdatingState_ = 'failed'
    })
  }

  protected onFilterListItemChange_(e: Event) {
    const target = e.currentTarget as HTMLElement & {checked: boolean}
    const filterList = this.filterList_[Number(target.dataset['index'])]!
    filterList.enabled = target.checked
    this.filterList_ = [...this.filterList_]
    this.browserProxy_.enableFilterList(filterList.uuid, filterList.enabled)
  }

  protected onSubscribeUrlItemChange_(e: Event) {
    const target = e.currentTarget as HTMLElement & {checked: boolean}
    const subscriptionInfo =
      this.subscriptionList_[Number(target.dataset['index'])]!
    subscriptionInfo.enabled = target.checked
    this.subscriptionList_ = [...this.subscriptionList_]
    this.browserProxy_.setSubscriptionEnabled(
      subscriptionInfo.subscription_url, subscriptionInfo.enabled)
  }

  protected onSubscribeUrlValueChanged_(e: CustomEvent<{value: string}>) {
    this.subscribeUrl_ = e.detail.value
  }

  protected onSubscribeUrlKeyup_(e: KeyboardEvent) {
    if (e.keyCode === 13) {
      this.submitUrl_()
    }
  }

  protected onSubmitUrlClick_() {
    this.submitUrl_()
  }

  private submitUrl_() {
    const url = this.subscribeUrl_.trim()
    if (!url) return

    this.browserProxy_.addSubscription(url)
    this.subscribeUrl_ = ''
  }

  protected onCustomFiltersValueChanged_(e: CustomEvent<{value: string}>) {
    this.customFilters_ = e.detail.value
  }

  protected onCustomFiltersSave_(e: CustomEvent<{value: string}>) {
    const value = e.detail.value
    this.browserProxy_.updateCustomFilters(value)
  }

  private getSubscriptionForEvent_(e: Event) {
    return this.subscriptionList_[
      Number((e.currentTarget as HTMLElement).dataset['index'])]!
  }

  protected onUpdateSubscription_(e: Event) {
    this.browserProxy_.updateSubscription(
      this.getSubscriptionForEvent_(e).subscription_url)
  }

  protected onDeleteSubscription_(e: Event) {
    this.browserProxy_.deleteSubscription(
      this.getSubscriptionForEvent_(e).subscription_url)
  }

  protected onViewSubscription_(e: Event) {
    this.browserProxy_.viewSubscription(
      this.getSubscriptionForEvent_(e).subscription_url)
  }

  protected getStringHtml_(id: string, link: string) {
    return this.i18nAdvanced(id, { substitutions: [ link ]})
  }

  protected isEqual_(lhs: unknown, rhs: unknown) {
    return lhs === rhs
  }

  protected isFailedUpdate_(item: SubscriptionInfo) {
    return item.last_successful_update_attempt !== 0 &&
           item.last_successful_update_attempt !== item.last_update_attempt
  }

  protected isLastAttemptFailed_(item: SubscriptionInfo) {
    return item.last_successful_update_attempt !== 0 &&
           item.last_successful_update_attempt === item.last_update_attempt
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'adblock-subpage': AdblockSubpageElement
  }
}

customElements.define(AdblockSubpageElement.is, AdblockSubpageElement)
