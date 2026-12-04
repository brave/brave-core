// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Chromium's former Polymer settings/site_settings/cr_lazy_render.ts, kept for
// Brave's Polymer settings pages.

import {assert} from 'chrome://resources/js/assert.js';
import type {TemplateInstanceBase} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js';
import {html, PolymerElement, templatize} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js';

export class CrLazyRenderElement<T extends HTMLElement> extends PolymerElement {
  static get is() {
    return 'cr-lazy-render';
  }

  static get template() {
    return html`<slot></slot>`;
  }

  private child_: T|null = null;
  private instance_: TemplateInstanceBase|null = null;

  override get(): T {
    if (!this.child_) {
      this.render_();
    }
    assert(this.child_);
    return this.child_;
  }

  getIfExists(): (T|null) {
    return this.child_;
  }

  private render_() {
    const template =
        (this.shadowRoot!.querySelector('slot')!.assignedNodes({flatten: true})
             .filter(n => n.nodeType === Node.ELEMENT_NODE)[0]) as
        HTMLTemplateElement;

    const TemplateClass = templatize(template, this, {
      mutableData: false,
      forwardHostProp: this._forwardHostPropV2,
    });
    const parentNode = this.parentNode;
    if (parentNode && !this.child_) {
      this.instance_ = new TemplateClass();
      this.child_ = this.instance_.root.firstElementChild as T;
      parentNode.insertBefore(this.instance_.root, this);
    }
  }

  /* eslint-disable-next-line @typescript-eslint/naming-convention */
  _forwardHostPropV2(prop: string, value: object) {
    if (this.instance_) {
      this.instance_.forwardHostProp(prop, value);
    }
  }
}

customElements.define(CrLazyRenderElement.is, CrLazyRenderElement);
