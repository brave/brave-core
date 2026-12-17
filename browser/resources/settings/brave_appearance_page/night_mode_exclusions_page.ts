// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '//resources/cr_elements/cr_button/cr_button.js'
import '//resources/cr_elements/cr_dialog/cr_dialog.js'
import '//resources/cr_elements/cr_icon_button/cr_icon_button.js'
import '//resources/cr_elements/cr_input/cr_input.js'
import '../settings_page/settings_subpage.js'
import '../site_favicon.js'

import { I18nMixinLit } from '//resources/cr_elements/i18n_mixin_lit.js'
import { CrLitElement } from '//resources/lit/v3_0/lit.rollup.js'

import { NightModeStrings } from '../brave_generated_resources_webui_strings.js'
import { SettingsViewMixinLit } from '../settings_page/settings_view_mixin_lit.js'

import { NightModeBrowserProxy } from './night_mode_browser_proxy.js'
import { getCss } from './night_mode_exclusions_page.css.js'
import { getHtml } from './night_mode_exclusions_page.html.js'

const SettingsBraveNightModeExclusionsPageElementBase = SettingsViewMixinLit(
  I18nMixinLit(CrLitElement),
)

/**
 * 'settings-brave-night-mode-exclusions-page' lists the sites that Night Mode
 * doesn't darken, and lets the user add and remove them. Each entry is a host,
 * so it applies to every page on that host.
 */
export class SettingsBraveNightModeExclusionsPageElement extends SettingsBraveNightModeExclusionsPageElementBase {
  static get is() {
    return 'settings-brave-night-mode-exclusions-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      sites_: { type: Array },
      showAddDialog_: { type: Boolean },
      input_: { type: String },
      inputHost_: { type: String },
      inputInvalid_: { type: Boolean },
    }
  }

  accessor sites_: string[] = []
  accessor showAddDialog_: boolean = false
  accessor input_: string = ''
  // The host the typed site would exclude, or null if it can't be excluded or
  // hasn't been validated yet.
  accessor inputHost_: string | null = null
  // Whether the typed site was validated and can't be excluded.
  accessor inputInvalid_: boolean = false

  private browserProxy_ = NightModeBrowserProxy.getInstance()
  private excludedSitesChangedListenerId_: number | null = null

  override connectedCallback() {
    super.connectedCallback()
    this.excludedSitesChangedListenerId_ =
      this.browserProxy_.callbackRouter.onExcludedSitesChanged.addListener(
        (hosts: string[]) => {
          this.sites_ = hosts
        },
      )
    this.browserProxy_.handler.getExcludedSites().then(({ hosts }) => {
      this.sites_ = hosts
    })
  }

  override disconnectedCallback() {
    super.disconnectedCallback()
    if (this.excludedSitesChangedListenerId_ !== null) {
      this.browserProxy_.callbackRouter.removeListener(
        this.excludedSitesChangedListenerId_,
      )
      this.excludedSitesChangedListenerId_ = null
    }
  }

  protected getRemoveLabel_(site: string): string {
    return this.i18n(
      NightModeStrings.SETTINGS_BRAVE_NIGHT_MODE_EXCLUSIONS_REMOVE,
      site,
    )
  }

  override focusBackButton() {
    this.shadowRoot.querySelector('settings-subpage')?.focusBackButton()
  }

  protected onAddClick_() {
    this.input_ = ''
    this.inputHost_ = null
    this.inputInvalid_ = false
    this.showAddDialog_ = true
  }

  protected onRemoveClick_(e: Event) {
    const site = (e.currentTarget as HTMLElement).dataset['site']
    if (site) {
      this.browserProxy_.handler.removeExcludedSite(site)
    }
  }

  protected onInputValueChanged_(e: CustomEvent<{ value: string }>) {
    const input = e.detail.value
    this.input_ = input
    // Add stays disabled until the new text is validated. The invalid state is
    // kept until then, so it doesn't flicker while typing.
    this.inputHost_ = null
    if (!input.trim()) {
      this.inputInvalid_ = false
      return
    }
    this.browserProxy_.handler.validateSite(input).then(({ host }) => {
      // Ignore results for text the user has since changed.
      if (this.input_ === input) {
        this.inputHost_ = host
        this.inputInvalid_ = !host
      }
    })
  }

  protected getInputPreview_(): string {
    return this.inputHost_
      ? this.i18n(
          NightModeStrings.SETTINGS_BRAVE_NIGHT_MODE_EXCLUSIONS_DIALOG_PREVIEW,
          this.inputHost_,
        )
      : ''
  }

  protected onAddDialogClose_() {
    this.showAddDialog_ = false
  }

  protected onAddDialogCancelClick_() {
    this.showAddDialog_ = false
  }

  protected onAddDialogSubmitClick_() {
    if (!this.inputHost_) {
      return
    }
    this.browserProxy_.handler.addExcludedSite(this.input_)
    this.showAddDialog_ = false
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-night-mode-exclusions-page': SettingsBraveNightModeExclusionsPageElement
  }
}

customElements.define(
  SettingsBraveNightModeExclusionsPageElement.is,
  SettingsBraveNightModeExclusionsPageElement,
)
