// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsBraveTorSubpageElement } from './brave_tor_subpage.js'

export function getHtml(this: SettingsBraveTorSubpageElement) {
  return html`<!--_html_template_start_-->
    <settings-section page-title="$i18n{braveTor}">
      ${!this.isTorManaged_
        ? html`
            <settings-toggle-button
              id="torEnabled"
              class="cr-row"
              .checked="${this.torEnabled_}"
              label="$i18n{torEnabledLabel}"
              sub-label="$i18n{torEnabledDesc}"
              learn-more-url="https://support.brave.app/hc/en-us/articles/360018121491-What-is-a-Private-Window-with-Tor-Connectivity-"
              @settings-boolean-control-change="${this.onTorEnabledSettingsBooleanControlChange_}"
            >
            </settings-toggle-button>
          `
        : nothing}
      <if expr="enable_extensions">
        <settings-toggle-button
          id="torSnowflake"
          .checked="${this.torSnowflakeExtensionEnabled_}"
          label="$i18n{torSnowflakeExtensionLabel}"
          sub-label="$i18n{torSnowflakeExtensionDesc}"
          ?disabled="${!this.torSnowflakeExtensionAllowed_}"
          @settings-boolean-control-change="${this.onTorSnowflakeExtensionSettingsBooleanControlChange_}"
          learn-more-url="https://support.brave.app/hc/en-us/articles/9059440641421"
          class="cr-row"
        >
        </settings-toggle-button>
      </if>
      <settings-toggle-button
        id="useBridges"
        class="cr-row"
        label="$i18n{torUseBridgesTitle}"
        sub-label="$i18n{torUseBridgesDesc}"
        learn-more-url="https://support.brave.app/hc/en-us/articles/7816553516045"
        .checked="${this.isUsingBridges_}"
        ?disabled="${!this.torEnabled_}"
        @settings-boolean-control-change="${this.onUseBridgesSettingsBooleanControlChange_}"
      >
        ${this.isConfigChanged_()
          ? html`
              <cr-button
                id="apply"
                @click="${this.onSetBridgesConfigClick_}"
                slot="more-actions"
              >
                $i18n{torApplyChangesButton}
              </cr-button>
            `
          : nothing}
      </settings-toggle-button>
      <cr-radio-group
        id="bridgesGroup"
        selectable-elements="settings-collapse-radio-button"
        .selected="${this.useBridgesValue_()}"
        @selected-changed="${this.onUseBridgesSelectedChanged_}"
        ?hidden="${!this.shouldShowBridgesGroup_()}"
      >
        <settings-collapse-radio-button
          id="useBuiltIn"
          name="useBuiltIn"
          label="$i18n{torSelectBuiltInRadio}"
          no-collapse
          no-automatic-collapse
          expanded
        >
          <div slot="collapse" @click="${this.onSlotClick_}">
            <select
              id="builtInBridgesType"
              class="md-select"
              @change="${this.onBuiltInBridgesChange_}"
              ?disabled="${!this.usageEqual_('useBuiltIn', this.useBridgesValue_())}"
            >
              ${this.builtInBridgesTypes_.map(
                (item) => html`
                  <option
                    value="${item.value}"
                    .selected="${this.builtInTypeEqual_(item.value, this.builtinBridges_)}"
                  >
                    ${item.name}
                  </option>
                `
              )}
            </select>
          </div>
        </settings-collapse-radio-button>
        <settings-collapse-radio-button
          id="useRequested"
          name="useRequested"
          label="$i18n{torRequestBridgesRadio}"
          no-collapse
          no-automatic-collapse
          expanded
        >
          <div slot="collapse" @click="${this.onSlotClick_}">
            <textarea
              id="requestedBridges"
              multiline="true"
              rows="3"
              readonly
              .value="${this.requestedBridges_}"
              placeholder="${this.requestedBridgesPlaceholder_()}"
              ?disabled="${!this.usageEqual_('useRequested', this.useBridgesValue_())}"
            ></textarea>
            <cr-button
              @click="${this.onRequestBridgesClick_}"
              ?disabled="${!this.usageEqual_('useRequested', this.useBridgesValue_())}"
            >
              $i18n{torRequestNewBridgeButton}
            </cr-button>
          </div>
        </settings-collapse-radio-button>
        <settings-collapse-radio-button
          id="useProvided"
          name="useProvided"
          label="$i18n{torProvideBridgesRadio}"
          no-collapse
          no-automatic-collapse
          expanded
        >
          <div slot="collapse" @click="${this.onSlotClick_}">
            <div>$i18n{torEnterBridgeInfoLabel}</div>
            <textarea
              id="providedBridges"
              multiline="true"
              rows="3"
              .value="${this.providedBridges_}"
              @input="${this.onProvidedBridgesInput_}"
              placeholder="${this.providedBridgesPlaceholder_()}"
              ?disabled="${!this.usageEqual_('useProvided', this.useBridgesValue_())}"
            ></textarea>
          </div>
        </settings-collapse-radio-button>
        ${this.invalidBridge_
          ? html`
              <leo-alert id="invalidBridge" hideIcon="true" type="error">
                <div>$i18n{torInvalidBridgeError}</div>
                <div class="bridge-line">${this.invalidBridge_}</div>
              </leo-alert>
            `
          : nothing}
      </cr-radio-group>

      ${this.showRequestBridgesDialog_
        ? html`
            <brave-tor-bridges-dialog
              id="requestBridgesDialog"
              @close="${this.onRequestBridgesDialogClose_}"
            >
            </brave-tor-bridges-dialog>
          `
        : nothing}

      <if expr="enable_extensions">
        ${this.showTorSnowflakeInstallFailed_
          ? html`
              <tor-snowflake-install-failed-dialog
                id="torSnowflakeInstallFailedDialog"
                @close="${this.onTorSnowflakeInstallFailedDialogClose_}"
              >
              </tor-snowflake-install-failed-dialog>
            `
          : nothing}
      </if>
    </settings-section>
    <!--_html_template_end_-->`
}
