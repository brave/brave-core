// Copyright (c) 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at https://mozilla.org/MPL/2.0/.

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {loadTimeData} from '../i18n_setup.js'

import {getCss} from './sidebar.css.js'
import {getHtml} from './sidebar.html.js'

const SettingsBraveAppearanceSidebarElementBase =
    PrefServiceObserverMixinLit(I18nMixinLit(CrLitElement))

const kSidebarShowOptionPrefName = 'brave.sidebar.sidebar_show_option'

/**
 * 'settings-brave-appearance-sidebar' is the settings page area containing
 * brave's sidebar settings in appearance settings.
 * This is separated from 'settings-brave-appearance-toolbar' because sidebar
 * option is located below the home button option.
 */
export class SettingsBraveAppearanceSidebarElement extends SettingsBraveAppearanceSidebarElementBase {
  static get is() {
    return 'settings-brave-appearance-sidebar'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      sidebarShowOptionPref_: {type: Object},
    }
  }

  protected readonly sidebarShowOptions_:
      Array<{value: number, name: string}> = [
    {
      value: 0,
      name: loadTimeData.getString('appearanceSettingsShowOptionAlways')
    },
    {
      value: 1,
      name: loadTimeData.getString('appearanceSettingsShowOptionMouseOver')
    },
    {
      value: 3,
      name: loadTimeData.getString('appearanceSettingsShowOptionNever')
    },
  ]
  private accessor sidebarShowOptionPref_:
      chrome.settingsPrivate.PrefObject<number>|undefined

  override connectedCallback() {
    super.connectedCallback()
    this.mirrorPref(kSidebarShowOptionPrefName, 'sidebarShowOptionPref_')
  }

  protected getSidebarShowEnabledLabel_() {
    return (this.sidebarShowOptionPref_?.value === 3)
        ? this.i18n('appearanceSettingsSidebarDisabledDesc')
        : this.i18n('appearanceSettingsSidebarEnabledDesc')
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-appearance-sidebar':
        SettingsBraveAppearanceSidebarElement
  }
}

customElements.define(SettingsBraveAppearanceSidebarElement.is, SettingsBraveAppearanceSidebarElement)
