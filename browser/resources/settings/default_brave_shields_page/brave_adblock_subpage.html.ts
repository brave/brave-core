// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { html, nothing } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { AdblockSubpageElement } from './brave_adblock_subpage.js'

export function getHtml(this: AdblockSubpageElement) {
  return html`<!--_html_template_start_-->
    <settings-subpage page-title="$i18n{adblockContentFiltersLabel}">
      <div id="adblock-section">
        <div class="settings-box">
          <div class="flex">
            <div class="label shields-primary-title">
              $i18n{adblockTrackingFiltersLabel}
            </div>
            <div class="label secondary shields-secondary-title">
              $i18n{adblockTrackingFiltersDesc}
            </div>
            <cr-input
              type="text"
              placeholder="$i18n{adblockFilterListsInputPlaceHolder}"
              min="1"
              max="100"
              .value="${this.filterListTitle_}"
              @value-changed="${this.onFilterListTitleValueChanged_}"
            >
              <span id="search-box" slot="inline-suffix">
                <iron-icon icon="search"></iron-icon>
              </span>
            </cr-input>
            <div class="filter-list-box expanded-${this.hasListExpanded_}">
              ${this.getMatchingFilterLists_().map(({item, index}) => html`
                <div class="filter-list-item selected-${item.enabled}">
                  <cr-checkbox
                    .checked="${item.enabled}"
                    data-index="${index}"
                    @change="${this.onFilterListItemChange_}"
                  >
                    <div>
                      <div>${item.title}</div>
                      <div class="filter-list-description">
                        ${item.desc}
                      </div>
                    </div>
                  </cr-checkbox>
                </div>
              `)}
            </div>
            <div class="list-actions-box">
              ${!this.hasListExpanded_
                ? html`
                    <div>
                      <cr-button @click="${this.onShowListClick_}"
                        >$i18n{adblockShowFullListsButtonLabel}</cr-button
                      >
                    </div>
                  `
                : nothing}
              <div class="update-lists-${this.listsUpdatingState_}">
                ${!this.listsUpdatingState_
                  ? html`
                      <cr-button @click="${this.onUpdateListsClick_}">
                        <span>$i18n{adblockUpdateListsButtonLabel}</span>
                      </cr-button>
                    `
                  : nothing}
                ${this.isEqual_(this.listsUpdatingState_, 'updating')
                  ? html`
                      <cr-button @click="${this.onUpdateListsClick_}">
                        <leo-progressring slot="prefix-icon"></leo-progressring>
                        <span>$i18n{adblockUpdateListsUpdatingButtonLabel}</span>
                      </cr-button>
                    `
                  : nothing}
                ${this.isEqual_(this.listsUpdatingState_, 'updated')
                  ? html`
                      <cr-button @click="${this.onUpdateListsClick_}">
                        <leo-icon
                          name="check-circle-outline"
                          slot="prefix-icon"
                        ></leo-icon>
                        <span>$i18n{adblockUpdateListsUpdatedButtonLabel}</span>
                      </cr-button>
                    `
                  : nothing}
                ${this.isEqual_(this.listsUpdatingState_, 'failed')
                  ? html`
                      <cr-button @click="${this.onUpdateListsClick_}">
                        <leo-icon
                          name="warning-circle-outline"
                          slot="prefix-icon"
                        ></leo-icon>
                        <span>$i18n{adblockUpdateListsRetryButtonLabel}</span>
                      </cr-button>
                    `
                  : nothing}
              </div>
            </div>
          </div>
        </div>
        <div class="settings-box">
          <div class="flex">
            <div class="label shields-primary-title">
              $i18n{adblockAddCustomFiltersListsLabel}
            </div>
            <div class="label secondary shields-secondary-title bold">
              $i18n{adblockAddCustomFiltersListsDesc}
            </div>
            <div class="label secondary shields-secondary-title">
              $i18n{adblockAddCustomFiltersListsNote}
            </div>
            <div class="subscribe-url-form">
              <cr-input
                type="url"
                spellcheck="false"
                placeholder="$i18n{adblockFilterListsInputURLPlaceholder}"
                min="1"
                max="500"
                .value="${this.subscribeUrl_}"
                @value-changed="${this.onSubscribeUrlValueChanged_}"
                @keyup="${this.onSubscribeUrlKeyup_}"
              >
              </cr-input>
              <cr-button type="submit" @click="${this.onSubmitUrlClick_}">
                $i18n{adblockAddListsButtonLabel}
              </cr-button>
            </div>
            ${this.subscriptionList_.length
              ? html`
                  <div class="label shields-primary-title-sm">
                    $i18n{adblockCustomListsLabel}
                  </div>
                  <div class="subscribe-url-list">
                    <div class="subscribe-url-item header">
                      <span class="subscribe-url-list-th-name">
                        $i18n{adblockFilterListsTableTitleHeader}
                      </span>
                      <span class="subscribe-url-list-th-updated">
                        $i18n{adblockFilterListsTableUpdatedHeader}
                      </span>
                    </div>
                    ${this.subscriptionList_.map(
                      (item, index) => html`
                        <div
                          class="subscribe-url-item selected-${item.enabled}"
                        >
                          <cr-checkbox
                            .checked="${item.enabled}"
                            data-index="${index}"
                            @change="${this.onSubscribeUrlItemChange_}"
                          ></cr-checkbox>
                          <span
                            title="${item.subscription_url}"
                            class="subscribe-url-item-name selected-${item.enabled}"
                          >
                            ${item.title}
                          </span>
                          <!--
                          /* "Last updated" column can have four distinct states:
                          * No update ever attempted: fine to show blank
                          * Update attempted and failed, and never succeeded previously: show
                          * "Download failure"
                          * Update attempted and failed, but succeeded previously: show
                          * "Download failure since + last updated time"
                          * Update attempted and succeeded: show the last updated time
                          */
                        -->
                          <span>
                            ${this.isEqual_(item.last_update_attempt, 0)
                              ? html`<span>—</span>`
                              : nothing}
                            ${this.isEqual_(
                              item.last_successful_update_attempt,
                              0,
                            )
                              ? html`<mark
                                  >${this.i18n(
                                    'adblockSubscribeUrlDownloadFailed',
                                  )}</mark
                                >`
                              : nothing}
                            ${this.isFailedUpdate_(item)
                              ? html`<span
                                  >${item.last_updated_pretty_text}
                                  <mark
                                    >${this.i18n(
                                      'adblockSubscribeUrlUpdateFailed',
                                    )}</mark
                                  ></span
                                >`
                              : nothing}
                            ${this.isLastAttemptFailed_(item)
                              ? html`<span>${item.last_updated_pretty_text}</span>`
                              : nothing}
                          </span>
                          <adblock-subscribe-dropdown
                            data-index="${index}"
                            @update-subscription="${this.onUpdateSubscription_}"
                            @view-subscription="${this.onViewSubscription_}"
                            @delete-subscription="${this.onDeleteSubscription_}"
                          ></adblock-subscribe-dropdown>
                        </div>
                      `,
                    )}
                  </div>
                `
              : nothing}
          </div>
        </div>

        <settings-toggle-button
          class="cr-row"
          pref-key="brave.ad_block.developer_mode"
          label="$i18n{adblockDeveloperModeLabel}"
          sub-label="$i18n{adblockDeveloperModeDesc}"
        >
        </settings-toggle-button>

        ${this.shouldShowCustomFilters_
          ? html`
              <div class="settings-box">
                <div class="flex">
                  <div class="label shields-primary-title">
                    $i18n{adblockCustomFiltersLabel}
                  </div>
                  <div
                    class="label secondary shields-secondary-title"
                    .innerHTML="${this.getStringHtml_(
                      'adblockCustomFiltersDesc',
                      'https://support.brave.app/hc/en-us/articles/6449369961741',
                    )}"
                  ></div>
                  <adblock-editor
                    .value="${this.customFilters_ ?? ''}"
                    @value-changed="${this.onCustomFiltersValueChanged_}"
                    @save="${this.onCustomFiltersSave_}"
                  ></adblock-editor>
                </div>
              </div>
            `
          : nothing}
        ${this.shouldShowCustomScriptlets_
          ? html`
              <div class="settings-box">
                <div class="flex">
                  <div class="label shields-primary-title">
                    $i18n{adblockCustomSciptletsListLabel}
                  </div>
                  <adblock-scriptlet-list> </adblock-scriptlet-list>
                </div>
              </div>
            `
          : nothing}
      </div>
    </settings-subpage>
    <!--_html_template_end_-->`
}
