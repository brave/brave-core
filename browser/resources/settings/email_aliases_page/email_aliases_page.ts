// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import {loadTimeData} from 'chrome://resources/js/load_time_data.js';
import '../brave_account_compact_row.js';
import '../controls/settings_toggle_button.js';
import '../settings_page/settings_subpage.js';
import '../settings_page/settings_section.js';
import {EmailAliasesStrings} from '../brave_components_webui_strings.js'
import {getHtml} from './email_aliases_page.html.js';

// Unfortunately, our current WebPack build does not support ESModule output and
// it expects loadTimeData to be on the globalThis. The settings page has been
// migrated to use the ESModule version of loadTimeData and strings.m.js. For
// now, this provides a shim between the old and the new system.
window.loadTimeData = loadTimeData

export interface SettingsEmailAliasesPageElement {
  $: {
    signInRoot: HTMLElement,
    manageSection: HTMLElement,
  }
}

export class SettingsEmailAliasesPageElement extends CrLitElement {
  static get is() {
    return 'settings-email-aliases-page';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      showEmailAliasesSettings_: {type: Boolean},
    };
  }

  protected readonly pageTitle_: string = loadTimeData.getString(
      EmailAliasesStrings.SETTINGS_EMAIL_ALIASES_LABEL);
  protected readonly autofillSuggestionToggleLabel_: string =
      loadTimeData.getString(
          EmailAliasesStrings.SETTINGS_EMAIL_ALIASES_AUTOFILL_SUGGESTION_LABEL);
  protected accessor showEmailAliasesSettings_: boolean = false;

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties);

    customElements.whenDefined('brave-account-compact-row').then(() => {
      const bundlePath = '/email_aliases.bundle.js'
      import(bundlePath).then(({mount}) => {
        mount(this.$.signInRoot, this.$.manageSection, {
          onLoggedInChange: (_: boolean) => {
            // Show even if not logged-in.
            this.showEmailAliasesSettings_ = true;
          },
        });
      });
    });

    if (loadTimeData.getBoolean('shouldExposeElementsForTesting')) {
      window.testing = window.testing || {}
      window.testing[`emailAliases`] = this.shadowRoot
    }
  }
}

customElements.define(
    SettingsEmailAliasesPageElement.is, SettingsEmailAliasesPageElement);

declare global {
  interface HTMLElementTagNameMap {
    'settings-email-aliases-page': SettingsEmailAliasesPageElement;
  }
}
