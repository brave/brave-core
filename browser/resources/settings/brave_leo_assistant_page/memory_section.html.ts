// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {html, nothing} from 'chrome://resources/lit/v3_0/lit.rollup.js'

import type {MemorySectionElement} from './memory_section.js'

export function getHtml(this: MemorySectionElement) {
  return html`<!--_html_template_start_-->
<div class="settings-box header">
  <div class="flex">
    <div class="main-header">$i18n{braveLeoAssistantYourMemoriesTitle}</div>
    <div class="label secondary">
      <span>$i18nRaw{braveLeoAssistantYourMemoriesDesc}</span>
    </div>
  </div>
</div>

<settings-toggle-button id="userMemoryEnabled"
    icon="database"
    pref-key="brave.ai_chat.user_memory_enabled"
    label="$i18n{braveLeoAssistantUserMemoryEnabledLabel}">
</settings-toggle-button>

${this.userMemoryEnabledPref_?.value ? html`
  <div class="list-container">
    <div class="search-container">
      <leo-input
        type="text"
        placeholder="$i18n{braveLeoAssistantSearchMemoriesPlaceholder}"
        value="${this.searchQuery_}"
        ?disabled="${!this.hasMemories_(this.memoriesList_)}"
        @input="${this.onSearchInput_}">
        <leo-icon name="search" slot="left-icon"></leo-icon>
        ${this.searchQuery_ ? html`
          <leo-button
            kind="plain-faint"
            fab
            size="small"
            slot="right-icon"
            @click="${this.onClearSearchClick_}">
            <leo-icon name="close"></leo-icon>
          </leo-button>
        ` : nothing}
      </leo-input>
    </div>
    ${!this.hasMemories_(this.memoriesList_) ? html`
      <div class="empty-memories-table">
        <div class="empty-memories-title">$i18n{braveLeoAssistantMemoryListEmptyTitle}</div>
        <div class="empty-memories-desc">
          $i18n{braveLeoAssistantMemoryListEmptyDescription}
        </div>
      </div>
    ` : nothing}

    ${this.hasNoSearchResults_(this.memoriesList_, this.searchQuery_) ? html`
      <div class="empty-memories-table">
        <div class="no-results-title">$i18n{braveLeoAssistantNoSearchResultsFound}</div>
        <div class="clear-search-link" @click="${this.onClearSearchClick_}">$i18n{braveLeoAssistantClearSearch}</div>
      </div>
    ` : nothing}

    ${this.shouldShowMemories_(this.memoriesList_, this.searchQuery_) ? html`
      <div class="list">
        ${this.getFilteredMemories_(this.memoriesList_, this.searchQuery_)
            .map((item, index) => html`
          <div class="memory">
            <div class="memory-info">
              <div class="label">${item}</div>
            </div>
            <div class="memory-actions">
              <leo-button
                kind="plain-faint"
                fab size="medium"
                data-index="${index}"
                @click="${this.onEditClick_}">
                <leo-icon name="edit-pencil"></leo-icon>
              </leo-button>
              <leo-button
                kind="plain-faint"
                fab size="medium"
                data-index="${index}"
                @click="${this.onDeleteClick_}">
                <leo-icon name="trash"></leo-icon>
              </leo-button>
            </div>
          </div>
        `)}
      </div>
    ` : nothing}
  </div>

  <div class="action-box">
    <leo-button
      @click="${this.onAddNewMemoryClick_}"
      kind="outline"
      class="action-button">
      $i18n{braveLeoAssistantAddNewMemoryButtonLabel}
    </leo-button>
    <leo-button
      @click="${this.onDeleteAllMemoriesClick_}"
      kind="plain"
      class="delete-button"
      ?isDisabled="${!this.hasMemories_(this.memoriesList_)}">
      $i18n{braveLeoAssistantDeleteAllMemoriesConfirmationTitle}
    </leo-button>
  </div>
` : nothing}

${this.showMemoryDialog_ ? html`
  <cr-dialog id="memoryDialog" show-on-attach show-close-button
      @close="${this.onDialogClose_}">
    <div slot="title">${this.getDialogTitle_(this.editingMemoryItem_)}</div>
    <div slot="body">
      <leo-input required type="text"
        value="${this.editingMemory_}" @input="${this.onDialogInput_}"
        ?showErrors="${this.isTooLong(this.editingMemory_)}"
        placeholder="$i18n{braveLeoAssistantMemoryInputPlaceholder}"
        class="memory-input">
        <div slot="errors" class="error-message"
            ?hidden="${!this.isTooLong(this.editingMemory_)}">
          <leo-icon name="warning-triangle-filled"></leo-icon>
          <span>$i18n{braveLeoAssistantInputLengthError}</span>
        </div>
      </leo-input>
    </div>
    <div slot="button-container">
      <leo-button kind="plain-faint" @click="${this.onDialogCancelClick_}">$i18n{cancel}</leo-button>
      <leo-button class="action-button" @click="${this.onDialogSaveClick_}"
          ?isDisabled="${!this.isMemoryInputValid_()}">$i18n{save}</leo-button>
    </div>
  </cr-dialog>
` : nothing}

${this.showDeleteDialog_ ? html`
  <cr-dialog show-on-attach show-close-button
      @close="${this.onDeleteDialogClose_}">
    <div slot="title">$i18n{braveLeoAssistantDeleteMemoryConfirmationTitle}</div>
    <div slot="body">
      $i18n{braveLeoAssistantDeleteMemoryConfirmation}
    </div>
    <div slot="button-container">
      <leo-button kind="plain-faint" @click="${this.onDeleteDialogCancelClick_}">$i18n{cancel}</leo-button>
      <leo-button class="delete-button" @click="${this.onDeleteDialogConfirmClick_}">
        $i18n{delete}
      </leo-button>
    </div>
  </cr-dialog>
` : nothing}

${this.showDeleteAllDialog_ ? html`
  <cr-dialog id="deleteAllDialog" show-on-attach show-close-button
      @close="${this.onDeleteAllDialogClose_}">
    <div slot="title">$i18n{braveLeoAssistantDeleteAllMemoriesConfirmationTitle}</div>
    <div slot="body">
      $i18n{braveLeoAssistantDeleteAllMemoriesConfirmation}
    </div>
    <div slot="button-container">
      <leo-button kind="plain-faint" @click="${this.onDeleteAllDialogCancelClick_}">$i18n{cancel}</leo-button>
      <leo-button class="delete-button" @click="${this.onDeleteAllDialogConfirmClick_}">
        $i18n{delete}
      </leo-button>
    </div>
  </cr-dialog>
` : nothing}
<!--_html_template_end_-->`
}
