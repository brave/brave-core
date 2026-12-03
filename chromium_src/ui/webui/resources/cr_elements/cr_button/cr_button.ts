// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '//resources/brave/leo.bundle.js';

import {CrLitElement, css} from '//resources/lit/v3_0/lit.rollup.js';
import type {
  CSSResultGroup,
  PropertyValues}
from '//resources/lit/v3_0/lit.rollup.js';
import type {CrRippleElement} from '../cr_ripple/cr_ripple.js';

import {getHtml} from './cr_button.html.js';

export class CrButtonElement extends CrLitElement {
  static get is() {
    return 'cr-button';
  }

  // Upstream's host is focusable; ours forwards focus() to the leo-button, so
  // that focus can be restored to it (e.g. by a cr-action-menu on close).
  static override shadowRootOptions = {
    ...CrLitElement.shadowRootOptions,
    delegatesFocus: true,
  };

  declare $: {
    button: HTMLElement
    prefixIcon: HTMLSlotElement
    suffixIcon: HTMLSlotElement
  }

  static override get styles(): CSSResultGroup {
    return css`
      :host {
        display: inline-block;
        height: min-content;
      }

      :host(.cancel-button) {
        margin-inline-end: var(--leo-spacing-m);
      }

      leo-button {
        display: flex;
        width: 100%;
        height: 100%;
        align-items: center;
      }
    `;
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      disabled: {
        type: Boolean,
        reflect: true,
      },
      class: {
        type: String,
        reflect: true,
      },
      size: {
        type: String,
        reflect: true,
      },
      noink: { type: Boolean },
    };
  }

  accessor disabled: boolean = false;
  accessor class: string = '';
  accessor size = 'small';
  // Upstream's CrRippleMixin API; there is no ripple to disable here.
  accessor noink: boolean = false;

  private onClick_(e: Event) {
    if (this.disabled) {
      e.stopImmediatePropagation();
    }
  }

  override connectedCallback() {
    super.connectedCallback()
    this.addEventListener('click', this.onClick_)
  }

  override disconnectedCallback() {
    super.disconnectedCallback()
    this.removeEventListener('click', this.onClick_)
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);

    if (changedProperties.has('class')) {
      this.classChanged()
    }

    if (changedProperties.has('disabled')) {
      // TODO(petemill): This should be a $= binding but the leo-button
      // has a bug with treating it as a boolean attribute
      // https://github.com/brave/leo/issues/690.
      if (this.disabled) {
        this.$.button.setAttribute('isDisabled', '_')
      } else {
        this.$.button.removeAttribute('isDisabled')
      }
    }

    if (changedProperties.has('size')) {
      this.$.button.setAttribute('size', this.size)
    }
  }

  private classChanged() {
    let kind = 'outline'
    if (this.classList.contains('action-button')) {
      kind = 'filled'
    }

    // Avatar buttons should not have a border
    const avatar = this.classList.contains('avatar')
    if (avatar || this.classList.contains('plain')) {
      kind = 'plain'
    }

    // Avatar buttons should be round.
    if (avatar) {
      this.$.button.setAttribute('fab', '')
    }

    this.$.button.setAttribute('kind', kind)
  }

  // Shim for Chromium
  getRipple(): CrRippleElement { return null as unknown as CrRippleElement }
  hasRipple() { return false }
}

declare global {
  interface HTMLElementTagNameMap {
    'cr-button': CrButtonElement;
  }
}

customElements.define(CrButtonElement.is, CrButtonElement);
