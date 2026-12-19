/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/cr_checkbox/cr_checkbox.js'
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

import type {SearchEngine, SearchEnginesBrowserProxy} from '../search_page/search_engines_browser_proxy.js'
import {ChoiceMadeLocation, SearchEnginesBrowserProxyImpl} from '../search_page/search_engines_browser_proxy.js'

import {getCss} from './normal_search_engine_list_dialog.css.js'
import {getHtml} from './normal_search_engine_list_dialog.html.js'

export interface SettingsNormalSearchEngineListDialogElement {
  $: {
    dialog: CrDialogElement,
  }
}

const SettingsNormalSearchEngineListDialogElementBase =
  WebUiListenerMixinLit(CrLitElement)

export class SettingsNormalSearchEngineListDialogElement extends
    SettingsNormalSearchEngineListDialogElementBase {
  static get is() {
    return 'settings-normal-search-engine-list-dialog'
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
       * State of the checkbox to save the search engine in guest mode. Null if
       * checkbox is not displayed.
       */
      saveGuestChoice_: {type: Boolean},

      /**
       * Promoted search engine
       */
      promotedEngine_: {type: Object},
    }
  }

  accessor searchEngines: SearchEngine[] = []

  protected accessor promotedEngine_: SearchEngine|undefined
  protected accessor selectedEngineId_: string = ''
  protected accessor saveGuestChoice_: boolean|null = null
  private browserProxy_: SearchEnginesBrowserProxy =
      SearchEnginesBrowserProxyImpl.getInstance();

  override connectedCallback() {
    super.connectedCallback()

    this.browserProxy_.getSaveGuestChoice().then(
      (saveGuestChoice: boolean|null) => {
        this.saveGuestChoice_ = saveGuestChoice
      })
  }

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

    this.browserProxy_.setDefaultSearchEngine(
      searchEngine.id, ChoiceMadeLocation.SEARCH_SETTINGS,
      this.saveGuestChoice_)

    this.fire('search-engine-changed', {searchEngine: searchEngine})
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

  protected onSaveGuestChoiceCheckedChanged_(
      e: CustomEvent<{value: boolean}>) {
    this.saveGuestChoice_ = e.detail.value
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
    'settings-normal-search-engine-list-dialog':
     SettingsNormalSearchEngineListDialogElement;
  }
}

customElements.define(
    SettingsNormalSearchEngineListDialogElement.is,
    SettingsNormalSearchEngineListDialogElement);
