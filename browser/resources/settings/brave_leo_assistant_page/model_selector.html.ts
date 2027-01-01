// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from '//resources/lit/v3_0/lit.rollup.js'

import { getModelIcon } from './model_icons.js'
import type { LeoModelSelectorElement } from './model_selector.js'

export function getHtml(this: LeoModelSelectorElement) {
  return html`<!--_html_template_start_-->
    <leo-dropdown
      value="${this.selectedKey}"
      @change="${this.onSelectionChange_}"
      widthIsMaxWidth="true"
    >
      <div
        slot="value"
        class="value-with-icon"
      >
        ${this.getSelectedEntry()
          ? html`
              <leo-icon name="${getModelIcon(this.getSelectedEntry()!.model)}">
              </leo-icon>
            `
          : nothing}
        <span>${this.getSelectedEntry()?.model.displayName ?? ''}</span>
      </div>
      <div class="menu-section-title">
        <span>$i18n{braveLeoModelSectionTitle}</span>
      </div>
      ${this.models.map(
        (item) => html`
          <leo-option value="${item.model.key}">
            <div class="menu-item-with-icon">
              <leo-icon
                class="model-icon"
                name="${getModelIcon(item.model)}"
              >
              </leo-icon>
              <div class="model-info">
                <div>${item.model.displayName}</div>
                ${item.model.options.leoModelOptions !== undefined
                  ? html` <p class="model-subtitle">${item.subtitle}</p> `
                  : html`
                      <p class="model-subtitle">
                        ${item.model.options.customModelOptions
                          ?.modelRequestName}
                      </p>
                    `}
              </div>
              ${this.shouldShowPremiumLabel_(item)
                ? html`
                    <leo-label
                      mode="outline"
                      color="blue"
                    >
                      $i18n{braveLeoPremiumLabelNonPremium}
                    </leo-label>
                  `
                : nothing}
            </div>
          </leo-option>
        `,
      )}
    </leo-dropdown>
    <!--_html_template_end_-->`
}
