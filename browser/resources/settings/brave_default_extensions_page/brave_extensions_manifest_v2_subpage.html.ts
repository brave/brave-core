// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {BraveExtensionsManifestV2SubpageElement} from './brave_extensions_manifest_v2_subpage.js'

export function getHtml(this: BraveExtensionsManifestV2SubpageElement) {
  return html`<!--_html_template_start_-->
<settings-subpage
  page-title="$i18n{manageExtensionsV2Label}">
  <div class="settings-box header">
    <div class="flex">
      <div class="label secondary">
        <p>$i18nRaw{extensionsV2Warn}</p>
      </div>
    </div>
  </div>

  ${this.braveV2Extensions_.map(item => html`
    <settings-toggle-button id="${item.id}" class="cr-row"
      label="${item.name}" sub-label="${item.description}" learn-more-url="${item.sources}"
      @settings-boolean-control-change="${this.onExtensionV2EnabledSettingsBooleanControlChange_}" .checked="${item.enabled}"
      ?disabled="${this.installInProgress_}">
      ${this.showRemoveButton_(item) ? html`
        <cr-button @click="${this.onRemoveExtensionClick_}" id="${item.id}" slot="more-actions">
          $i18n{extensionsV2RemoveButtonLabel}
        </cr-button>
      ` : nothing}
    </settings-toggle-button>
  `)}
  ${this.showErrorToast_ ? html`
    <div id="errorMessage">
      <div class="exclamation-icon"></div>
      <div class="toast">${this.toastMessage_}</div>
      <div class="close" @click="${this.onCloseToastClick_}">$i18n{extensionsV2ToastConfirmButtonLabel}</div>
    </div>
  ` : nothing}
</settings-subpage>
<!--_html_template_end_-->`
}
