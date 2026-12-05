// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import 'chrome://resources/cr_elements/cr_toggle/cr_toggle.js';
import 'chrome://resources/cr_elements/cr_icon/cr_icon.js';
import 'chrome://resources/brave/leo.bundle.js';

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import * as BraveOriginMojom from '../brave_origin_settings.mojom-webui.js';
import {getCss} from './origin_toggle_button.css.js';
import {getHtml} from './origin_toggle_button.html.js';

export class OriginToggleButtonElement extends CrLitElement {
  static get is() {
    return 'origin-toggle-button';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      policyKey: {
        type: String,
        reflect: true,
      },
      inverted: {type: Boolean},
      label: {type: String},
      subLabel: {type: String},
      icon: {type: String},
      checked_: {type: Boolean},
    };
  }

  accessor policyKey: string = '';
  accessor inverted: boolean = false;
  accessor label: string = '';
  accessor subLabel: string = '';
  accessor icon: string = '';
  protected accessor checked_: boolean = false;
  private braveOriginHandler_:
      BraveOriginMojom.BraveOriginSettingsHandlerRemote =
          BraveOriginMojom.BraveOriginSettingsHandler.getRemote();

  get checked(): boolean {
    return this.checked_;
  }

  override connectedCallback() {
    super.connectedCallback();
    this.loadPolicyValue_();
  }

  async loadPolicyValue_() {
    if (!this.policyKey) {
      return;
    }

    try {
      const {value} =
          await this.braveOriginHandler_.getPolicyValue(this.policyKey);

      if (value !== null) {
        // Apply inversion if needed
        this.checked_ = this.inverted ? !value : value;
      }
    } catch (e) {
      console.error('origin-toggle-button: Error loading policy value', e);
    }
  }

  protected onRowClick_() {
    this.checked_ = !this.checked_;
    this.handleToggleChange_();
  }

  protected onToggleChange_(e: CustomEvent<boolean>) {
    this.checked_ = e.detail;
    this.handleToggleChange_();
  }

  private async handleToggleChange_() {
    if (!this.policyKey) {
      return;
    }

    // Apply inversion when setting the value
    const valueToSet = this.inverted ? !this.checked_ : this.checked_;

    try {
      const {success} = await this.braveOriginHandler_.setPolicyValue(
          this.policyKey, valueToSet);

      if (!success) {
        this.checked_ = !this.checked_;
      } else {
        this.fire('policy-value-changed');
      }
    } catch (error) {
      console.error(
          'origin-toggle-button: Error setting policy value', error);
      this.checked_ = !this.checked_;
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'origin-toggle-button': OriginToggleButtonElement;
  }
}

customElements.define(OriginToggleButtonElement.is, OriginToggleButtonElement);
