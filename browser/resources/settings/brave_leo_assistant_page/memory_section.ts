/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import 'chrome://resources/cr_elements/cr_button/cr_button.js'
import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js'
import 'chrome://resources/cr_elements/cr_input/cr_input.js'
import 'chrome://resources/cr_elements/icons.html.js'

import { I18nMixinLit } from
  'chrome://resources/cr_elements/i18n_mixin_lit.js'
import { CrLitElement } from 'chrome://resources/lit/v3_0/lit.rollup.js'
import type { PropertyValues } from 'chrome://resources/lit/v3_0/lit.rollup.js'

import { PrefServiceObserverMixinLit } from
  '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'
import {
  CustomizationOperationError
} from '../customization_settings.mojom-webui.js'
import {
  MAX_MEMORY_RECORD_LENGTH
} from '../ai_chat.mojom-webui.js'
import {
  BraveLeoAssistantBrowserProxy,
  BraveLeoAssistantBrowserProxyImpl
} from './brave_leo_assistant_browser_proxy.js'
import { getCss } from './memory_section.css.js'
import { getHtml } from './memory_section.html.js'

const MemorySectionBase =
  PrefServiceObserverMixinLit(I18nMixinLit(CrLitElement))

export class MemorySectionElement extends MemorySectionBase {
  static get is() {
    return 'memory-section'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      memoriesList_: {type: Array},
      // Holds the memory string being edited, or null.
      editingMemoryItem_: {type: String},
      showMemoryDialog_: {type: Boolean},
      // Holds the current user input.
      editingMemory_: {type: String},
      showDeleteDialog_: {type: Boolean},
      // Holds the memory string to delete, or null.
      deleteMemoryItem_: {type: String},
      showDeleteAllDialog_: {type: Boolean},
      searchQuery_: {type: String},
      userMemoryEnabledPref_: {type: Object},
    }
  }

  browserProxy_: BraveLeoAssistantBrowserProxy =
    BraveLeoAssistantBrowserProxyImpl.getInstance()
  protected accessor memoriesList_: string[] = []
  protected accessor editingMemoryItem_: string | null = null
  protected accessor showMemoryDialog_: boolean = false
  protected accessor editingMemory_: string = ''
  protected accessor showDeleteDialog_: boolean = false
  private accessor deleteMemoryItem_: string | null = null
  protected accessor showDeleteAllDialog_: boolean = false
  protected accessor searchQuery_: string = ''
  protected accessor userMemoryEnabledPref_:
    chrome.settingsPrivate.PrefObject<boolean> | undefined

  override connectedCallback() {
    super.connectedCallback()
    this.mirrorPref('brave.ai_chat.user_memory_enabled',
                    'userMemoryEnabledPref_')
  }

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties)

    // If no memories exist at all, clear the search instead of showing "no
    // results".
    if (this.memoriesList_.length === 0 && this.searchQuery_.trim()) {
      this.searchQuery_ = ''
    }
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties)
    this.loadMemories_()
    this.setupCallbacks_()
  }

  setupCallbacks_() {
    const callbackRouter =
      this.browserProxy_.getCustomizationSettingsCallbackRouter()
    callbackRouter.onMemoriesChanged.addListener((memories: string[]) => {
      this.memoriesList_ = [...memories]
    })
  }

  loadMemories_() {
    const handler = this.browserProxy_.getCustomizationSettingsHandler()
    handler.getMemories().then((result: { memories: string[] }) => {
      this.memoriesList_ = result.memories
    })
  }

  saveMemory_(memoryItem: string, oldItem: string | null) {
    const handler = this.browserProxy_.getCustomizationSettingsHandler()

    if (!oldItem) {
      // Adding new memory
      handler.addMemory(memoryItem).then(
        (result: { error: CustomizationOperationError | null }) => {
          if (result.error) {
            this.handleMemoryError_(result.error)
          }
        })
    } else {
      // Editing existing memory
      handler.editMemory(oldItem, memoryItem).then(
        (result: { error: CustomizationOperationError | null }) => {
          if (result.error) {
            this.handleMemoryError_(result.error)
          }
        })
    }
  }

  handleMemoryError_(error: CustomizationOperationError) {
    // Handle different error types
    switch (error) {
      // This is unlikely to happen since we have a length limit in frontend
      // too.
      case CustomizationOperationError.kInvalidLength:
        console.error('Memory input exceeds length limit')
        break
      // Should be rare, in theory it might happen if memory changes during
      // edit.
      case CustomizationOperationError.kNotFound:
        console.error('Can\'t find the target memory to edit')
        break
    }
  }

  // Returns the memory shown in the (filtered) list row that owns the button
  // which dispatched `e`.
  private getMemoryForEvent_(e: Event): string {
    // `leo-button` calls its click handler from an inner <button>, so
    // `currentTarget` is not the element that carries the index.
    const row = e.composedPath().find(
      (el): el is HTMLElement =>
        el instanceof HTMLElement && el.dataset['index'] !== undefined)
    const index = Number(row?.dataset['index'])
    return this.getFilteredMemories_(this.memoriesList_, this.searchQuery_)
      .at(index) ?? ''
  }

  protected onDeleteClick_(e: Event) {
    this.deleteMemoryItem_ = this.getMemoryForEvent_(e)
    this.showDeleteDialog_ = true
  }

  protected onDeleteDialogClose_() {
    this.showDeleteDialog_ = false
    this.deleteMemoryItem_ = null
  }

  protected onDeleteDialogCancelClick_() {
    this.onDeleteDialogClose_()
  }

  protected onDeleteDialogConfirmClick_() {
    if (this.deleteMemoryItem_) {
      const handler = this.browserProxy_.getCustomizationSettingsHandler()
      handler.deleteMemory(this.deleteMemoryItem_)
    }
    this.showDeleteDialog_ = false
    this.deleteMemoryItem_ = null
  }

  protected onEditClick_(e: Event) {
    this.editingMemoryItem_ = this.getMemoryForEvent_(e)
    this.editingMemory_ = this.editingMemoryItem_ || ''
    this.showMemoryDialog_ = true
  }

  protected onAddNewMemoryClick_() {
    this.editingMemoryItem_ = null
    this.editingMemory_ = ''
    this.showMemoryDialog_ = true
  }

  protected isTooLong(text: string) : boolean {
    return text.trim().length > MAX_MEMORY_RECORD_LENGTH
  }

  protected onDialogInput_(e: Event & { value: string }) {
    this.editingMemory_ = e.value
  }

  protected isMemoryInputValid_(): boolean {
    const trimmedMemory = this.editingMemory_.trim()
    return trimmedMemory.length > 0 && !this.isTooLong(trimmedMemory)
  }

  protected hasMemories_(memoriesList: string[]): boolean {
    return memoriesList.length > 0
  }

  protected onDialogSaveClick_() {
    const trimmedMemory = this.editingMemory_.trim()
    this.saveMemory_(trimmedMemory, this.editingMemoryItem_)
    this.showMemoryDialog_ = false
    this.editingMemoryItem_ = null
    this.editingMemory_ = ''
  }

  protected onDialogClose_() {
    this.showMemoryDialog_ = false
    this.editingMemoryItem_ = null
    this.editingMemory_ = ''
  }

  protected onDialogCancelClick_() {
    this.onDialogClose_()
  }

  protected getDialogTitle_(editingMemoryItem: string | null) {
    return editingMemoryItem === null
      ? this.i18n('braveLeoAssistantCreateMemoryDialogTitle')
      : this.i18n('braveLeoAssistantEditMemoryDialogTitle')
  }

  protected onDeleteAllMemoriesClick_() {
    this.showDeleteAllDialog_ = true
  }

  protected onDeleteAllDialogClose_() {
    this.showDeleteAllDialog_ = false
  }

  protected onDeleteAllDialogCancelClick_() {
    this.onDeleteAllDialogClose_()
  }

  protected onDeleteAllDialogConfirmClick_() {
    const handler = this.browserProxy_.getCustomizationSettingsHandler()
    handler.deleteAllMemories()
    this.showDeleteAllDialog_ = false
  }

  protected onSearchInput_(e: Event & { value: string }) {
    this.searchQuery_ = e.value
  }

  protected onClearSearchClick_() {
    this.searchQuery_ = ''
  }

  protected getFilteredMemories_(
      memoriesList: string[], searchQuery: string): string[] {
    if (!searchQuery || !searchQuery.trim()) {
      return memoriesList
    }

    const query = searchQuery.trim().toLowerCase()
    return memoriesList.filter(memory =>
      memory.toLowerCase().includes(query)
    )
  }

  protected hasNoSearchResults_(
      memoriesList: string[], searchQuery: string): boolean {
    if (!searchQuery || !searchQuery.trim()) {
      return false // No search query means we're not searching
    }

    const filteredResults = this.getFilteredMemories_(memoriesList, searchQuery)
    return filteredResults.length === 0
  }

  protected shouldShowMemories_(
      memoriesList: string[], searchQuery: string): boolean {
    // Show memories if we have memories AND we're not in the "no results" state
    return this.hasMemories_(memoriesList) &&
           !this.hasNoSearchResults_(memoriesList, searchQuery)
  }

}

declare global {
  interface HTMLElementTagNameMap {
    'memory-section': MemorySectionElement
  }
}

customElements.define(MemorySectionElement.is, MemorySectionElement)
