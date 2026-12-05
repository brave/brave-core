// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type { SettingsBravePersonalizationOptionsElement } from './brave_personalization_options.js'

export function getHtml(this: SettingsBravePersonalizationOptionsElement) {
  return html`<!--_html_template_start_-->
    <if expr="enable_local_ai">
      ${this.isSemanticHistorySearchAvailable_
        ? html`
            <settings-toggle-button
              id="semanticHistorySearchEnabled"
              class="cr-row"
              icon="history"
              pref-key="brave.history_embeddings_enabled"
              label="$i18n{semanticHistorySearchLabel}"
              sub-label="$i18n{semanticHistorySearchSubLabel}"
              learn-more-url="$i18n{semanticHistorySearchLearnMoreURL}"
            >
              ${this.semanticHistorySearchPref_ &&
              this.shouldShowRestartSemanticHistorySearch_(
                this.semanticHistorySearchPref_.value,
              )
                ? html`
                    <cr-button
                      @click="${this.onRestartClick_}"
                      slot="more-actions"
                    >
                      $i18n{restart}
                    </cr-button>
                  `
                : nothing}
            </settings-toggle-button>
          `
        : nothing}
      ${this.isOnDeviceSpeechModelAvailable_
        ? html`
            <div class="settings-box">
              <span class="icon" aria-hidden="true">
                <cr-icon icon="microphone"></cr-icon>
              </span>
              <div class="start">
                <div class="label">$i18n{onDeviceSpeechModelLabel}</div>
                <div class="secondary label">
                  $i18n{onDeviceSpeechModelSubLabel}
                </div>
              </div>
              <settings-dropdown-menu
                id="onDeviceSpeechModel"
                label="$i18n{onDeviceSpeechModelLabel}"
                pref-key="brave.local_ai.on_device_speech_model"
                .menuOptions="${this.onDeviceSpeechModelOptions_}"
              >
              </settings-dropdown-menu>
            </div>
          `
        : nothing}
    </if>
    <div class="settings-box">
      <span class="icon" aria-hidden="true">
        <cr-icon icon="calendar-time"></cr-icon>
      </span>
      <div class="start" id="historyRetentionLabelWrapper">
        <div class="label">$i18n{historyRetentionLabel}</div>
        <div class="secondary label" id="historyRetentionSubLabel">
          $i18n{historyRetentionSubLabel}
        </div>
      </div>
      <settings-dropdown-menu
        id="historyRetention"
        pref-key="brave.history.retention_days"
        .menuOptions="${this.historyRetentionOptions_}"
      >
      </settings-dropdown-menu>
    </div>
    <div class="settings-box">
      <div class="start" id="labelWrapper">
        <div class="label">$i18n{webRTCPolicyLabel}</div>
        <a id="learnMore" href="$i18n{webRTCLearnMoreURL}" target="_blank">
          $i18n{webRTCPolicySubLabel}
        </a>
      </div>
      <settings-dropdown-menu
        label="$i18n{webRTCLearnMoreURL}"
        pref-key="webrtc.ip_handling_policy"
        .menuOptions="${this.webRTCPolicies_}"
      >
      </settings-dropdown-menu>
    </div>
    <settings-toggle-button
      id="pushMessagingEnabled"
      class="cr-row"
      pref-key="brave.gcm.channel_status"
      label="$i18n{pushMessagingLabel}"
    >
      ${this.pushMessagingPref_ &&
      this.shouldShowRestart_(this.pushMessagingPref_.value)
        ? html`
            <cr-button @click="${this.onRestartClick_}" slot="more-actions">
              $i18n{restart}
            </cr-button>
          `
        : nothing}
    </settings-toggle-button>
    <settings-toggle-button
      class="cr-row"
      pref-key="brave.de_amp.enabled"
      label="$i18n{deAmpSettingLabel}"
      sub-label="$i18n{deAmpSettingSubLabel}"
      learn-more-url="$i18n{deAmpLearnMoreURL}"
    >
    </settings-toggle-button>
    ${this.isDebounceFeatureEnabled_
      ? html`
          <settings-toggle-button
            class="cr-row"
            pref-key="brave.debounce.enabled"
            label="$i18n{debounceSettingLabel}"
            sub-label="$i18n{debounceSettingSubLabel}"
            learn-more-url="$i18n{debounceLearnMoreURL}"
          >
          </settings-toggle-button>
        `
      : nothing}
    <settings-toggle-button
      class="cr-row"
      pref-key="brave.reduce_language"
      label="$i18n{reduceLanguageControlLabel}"
      sub-label="$i18n{reduceLanguageDesc}"
    >
    </settings-toggle-button>
    <div ?hidden="${!this.isRequestOTRFeatureEnabled_}" class="settings-box">
      <div class="start" id="labelWrapper">
        <div class="label">$i18n{requestOTRLabel}</div>
      </div>
      <settings-dropdown-menu
        id="defaultRequestOTR"
        pref-key="brave.request_otr.request_otr_action_option"
        .menuOptions="${this.requestOTRActions_}"
      >
      </settings-dropdown-menu>
    </div>
    <if expr="enable_psst">
      ${this.isPsstFeatureEnabled_
        ? html`
            <settings-toggle-button
              class="cr-row"
              pref-key="brave.psst.settings.enable_psst"
              label="$i18n{psstSettingsToggleLabel}"
              sub-label="$i18n{psstSettingsToggleSubLabel}"
              learn-more-url="$i18n{psstLearnMoreURL}"
            >
            </settings-toggle-button>
          `
        : nothing}
    </if>
    <if expr="is_win">
      ${this.isWindowsRecallAvailable_
        ? html`
            <settings-toggle-button
              id="windowsRecallDisabled"
              class="cr-row"
              .checked="${!!this.windowsRecallDisabled_}"
              @settings-boolean-control-change="${this.onWindowsRecallSettingsBooleanControlChange_}"
              label="$i18n{windowsRecallDisabledLabel}"
              sub-label="$i18n{windowsRecallDisabledSubLabel}"
            >
              ${this.windowsRecallDisabled_ !== undefined &&
              this.shouldShowRestartWindowsRecall_(this.windowsRecallDisabled_)
                ? html`
                    <cr-button
                      @click="${this.onRestartClick_}"
                      slot="more-actions"
                    >
                      $i18n{restart}
                    </cr-button>
                  `
                : nothing}
            </settings-toggle-button>
          `
        : nothing}
    </if>
    <settings-do-not-track-toggle id="doNotTrack">
    </settings-do-not-track-toggle>
    <!--_html_template_end_-->`
}
