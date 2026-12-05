/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js'
import 'chrome://resources/cr_elements/cr_radio_button/cr_radio_button.js'
import 'chrome://resources/cr_elements/cr_radio_group/cr_radio_group.js'
import 'chrome://resources/cr_elements/cr_shared_vars.css.js'
import '../search_page/search_engine_icon.js';
import '../site_favicon.js'

import type {CrDialogElement} from 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js'
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js'
import {assert} from 'chrome://resources/js/assert.js'
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {loadTimeData} from '../i18n_setup.js'

import type {SearchEngine} from '../search_page/search_engines_browser_proxy.js'
import type {BraveSearchEnginesPageBrowserProxy} from './brave_search_engines_page_browser_proxy.js'
import {BraveSearchEnginesPageBrowserProxyImpl} from './brave_search_engines_page_browser_proxy.js'

import {getCss} from './private_search_engine_list_dialog.css.js'
import {getHtml} from './private_search_engine_list_dialog.html.js'

export interface SettingsPrivateSearchEngineListDialogElement {
  $: {
    dialog: CrDialogElement,
  }
}

const SettingsPrivateSearchEngineListDialogElementBase =
  WebUiListenerMixinLit(CrLitElement)

export class SettingsPrivateSearchEngineListDialogElement extends
    SettingsPrivateSearchEngineListDialogElementBase {
  static get is() {
    return 'settings-private-search-engine-list-dialog'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      /**
       * List of search engines available.
       */
      searchEngines: {type: Array},

      /**
       * The id of the search engine that is selected by the user.
       */
      selectedEngineId_: {type: String},

      /**
       * Promoted search engine
       */
      promotedEngine_: {type: Object},
    }
  }

  accessor searchEngines: SearchEngine[] = []

  protected accessor promotedEngine_: SearchEngine|undefined
  protected accessor selectedEngineId_: string = ''
  private browserProxy_: BraveSearchEnginesPageBrowserProxy =
      BraveSearchEnginesPageBrowserProxyImpl.getInstance()

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    if (changedProperties.has('searchEngines')) {
      this.promotedEngine_ = this.computePromotedEngine_(this.searchEngines)
      this.searchEnginesChanged_()
    }
  }

  protected onSetAsDefaultClick_() {
    const searchEngine = this.searchEngines.find(
      engine => engine.id === this.selectedEngineId_)
    assert(searchEngine)

    this.browserProxy_.setDefaultPrivateSearchEngine(searchEngine.id)

    this.fire('private-search-engine-changed', {searchEngine: searchEngine})
    this.$.dialog.close()
  }

  protected onCancel_() {
    this.$.dialog.close()
  }

  protected onCancelClick_() {
    this.$.dialog.close()
  }

  protected onRadioGroupSelectedChanged_(e: CustomEvent<{value: string}>) {
    this.selectedEngineId_ = e.detail.value
  }

  private searchEnginesChanged_() {
    if (!this.searchEngines.length) {
      return
    }

    const defaultSearchEngine =
        this.searchEngines.find(searchEngine => searchEngine.default)
    assert(defaultSearchEngine)
    this.selectedEngineId_ = defaultSearchEngine.id
  }

  protected isPromotedEngine_(engine: SearchEngine): boolean {
    return this.promotedEngine_ === engine
  }

  private isBraveSearchEngine_(engine: SearchEngine): boolean {
    return engine.name === loadTimeData.getString('braveSearchEngineName')
        && engine.isPrepopulated === true
  }

  private computePromotedEngine_(
      searchEngines: Array<SearchEngine>): SearchEngine|undefined {
    if (loadTimeData.getBoolean('isLocaleJapan') || !searchEngines?.length) {
      return undefined
    }
    return searchEngines.find(this.isBraveSearchEngine_)
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-private-search-engine-list-dialog':
    SettingsPrivateSearchEngineListDialogElement
  }
}

customElements.define(
    SettingsPrivateSearchEngineListDialogElement.is,
    SettingsPrivateSearchEngineListDialogElement)
