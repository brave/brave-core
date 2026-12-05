// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {PrefService} from '/shared/settings/prefs2/pref_service.js';
import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js'
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import {DropdownMenuOptionList, SettingsDropdownMenuElement} from '../controls/settings_dropdown_menu.js';

import {loadTimeData} from '../i18n_setup.js'
import {routes} from '../route.js';
import {Router} from '../router.js';
import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js';

import {AppearanceBrowserProxy, AppearanceBrowserProxyImpl} from '../appearance_page/appearance_browser_proxy.js';
import {getCss} from './content.css.js'
import {getHtml} from './content.html.js'

/**
 * This is the absolute difference maintained between standard and
 * fixed-width font sizes. http://crbug.com/91922.
 */
const SIZE_DIFFERENCE_FIXED_STANDARD: number = 3;

export interface SettingsBraveContentContentElement {
  $: {
    defaultFontSize: SettingsDropdownMenuElement,
    zoomLevel: HTMLSelectElement,
  };
}

const SettingsBraveAppearanceContentElementBase =
    I18nMixinLit(PrefServiceObserverMixinLit(SettingsViewMixinLit(CrLitElement)));

export class SettingsBraveContentContentElement extends SettingsBraveAppearanceContentElementBase {
  static get is() {
    return 'settings-brave-content-content'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      defaultZoom_: {type: Number},
      // <if expr="enable_brave_wayback_machine">
      waybackMachineEnabledPref_: {type: Object},
      // </if>
      pageZoomLevels_: {type: Array},
    }
  }

  /**
   * List of options for the font size drop-down menu.
   */
  protected readonly fontSizeOptions_: DropdownMenuOptionList = [
    {value: 9, name: loadTimeData.getString('verySmall')},
    {value: 12, name: loadTimeData.getString('small')},
    {value: 16, name: loadTimeData.getString('medium')},
    {value: 20, name: loadTimeData.getString('large')},
    {value: 24, name: loadTimeData.getString('veryLarge')},
  ]

  /**
   * Predefined zoom factors to be used when zooming in/out. These are in
   * ascending order. Values are displayed in the page zoom drop-down menu
   * as percentages.
   */
  protected accessor pageZoomLevels_: number[] =
      JSON.parse(loadTimeData.getString('presetZoomFactors'))
  protected accessor defaultZoom_: number = 1.0
  // <if expr="enable_brave_wayback_machine">
  protected accessor waybackMachineEnabledPref_:
      chrome.settingsPrivate.PrefObject<boolean>|undefined
  protected readonly isWaybackMachineAutoCheckFeatureEnabled_: boolean =
      loadTimeData.getBoolean('isWaybackMachineAutoCheckFeatureEnabled')
  // </if>
  private appearanceBrowserProxy_: AppearanceBrowserProxy =
      AppearanceBrowserProxyImpl.getInstance();

  override connectedCallback() {
    super.connectedCallback();
    this.appearanceBrowserProxy_.getDefaultZoom().then(zoom => {
      this.defaultZoom_ = zoom;
    });
    this.addPrefObserver<number>(
        'webkit.webprefs.default_font_size',
        pref => this.defaultFontSizeChanged_(pref.value));
    // <if expr="enable_brave_wayback_machine">
    this.mirrorPref(
        'brave.wayback_machine_enabled', 'waybackMachineEnabledPref_');
    // </if>
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'fonts':
        return this.shadowRoot.querySelector('#customize-fonts-subpage-trigger')!;
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }

  protected onCustomizeFontsClick_() {
    Router.getInstance().navigateTo(routes.FONTS);
  }

  // <if expr="enable_brave_wayback_machine">
  protected isWaybackMachineManaged_(
      pref: chrome.settingsPrivate.PrefObject|undefined): boolean {
    return !!pref &&
        pref.enforcement === chrome.settingsPrivate.Enforcement.ENFORCED;
  }

  protected shouldShowWaybackMachineAutoCheck_(
      featureEnabled: boolean, waybackEnabled: boolean|undefined): boolean {
    return featureEnabled && !!waybackEnabled;
  }
  // </if>

  /**
   * @param value The changed font size slider value.
   */
  private defaultFontSizeChanged_(value: number) {
    // This pref is handled separately in some extensions, but here it is tied
    // to default_font_size (to simplify the UI).
    PrefService.getInstance().setPrefValue(
        'webkit.webprefs.default_fixed_font_size',
        value - SIZE_DIFFERENCE_FIXED_STANDARD);
  }

  protected onZoomLevelChange_() {
    this.defaultZoom_ = parseFloat(this.$.zoomLevel.value);
    chrome.settingsPrivate.setDefaultZoom(this.defaultZoom_);
  }

  /** @see blink::PageZoomValuesEqual(). */
  protected zoomValuesEqual_(zoom1: number, zoom2: number): boolean {
    return Math.abs(zoom1 - zoom2) <= 0.001;
  }

  /** @return A zoom easier read by users. */
  protected formatZoom_(zoom: number): number {
    return Math.round(zoom * 100);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-content-content': SettingsBraveContentContentElement
  }
}

customElements.define(SettingsBraveContentContentElement.is, SettingsBraveContentContentElement)
