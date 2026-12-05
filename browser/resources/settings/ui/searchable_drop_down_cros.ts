// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Copyright 2018 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/**
 * @fileoverview 'cr-searchable-drop-down' implements a search box with a
 * suggestions drop down.
 *
 * If the update-value-on-input flag is set, value will be set to whatever is
 * in the input box. Otherwise, value will only be set when an element in items
 * is clicked.
 *
 * The |invalid| property tracks whether the user's current text input in the
 * dropdown matches the previously saved dropdown value. This property can be
 * used to disable certain user actions when the dropdown is invalid.
 *
 * Note: Since this element uses iron-dropdown, it is not permitted on
 * non-CrOS platforms. DO NOT add new uses of this element in non-CrOS Print
 * Preview.
 */
import '//resources/cr_elements/cr_input/cr_input.js';
import '//resources/cr_elements/icons.html.js';
import '//resources/cr_elements/cr_shared_vars.css.js';
import '//resources/polymer/v3_0/iron-dropdown/iron-dropdown.js';
import '//resources/polymer/v3_0/iron-icon/iron-icon.js';
import '//resources/polymer/v3_0/paper-spinner/paper-spinner-lite.js';

import type {CrInputElement} from '//resources/cr_elements/cr_input/cr_input.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';
import type {IronDropdownElement} from '//resources/polymer/v3_0/iron-dropdown/iron-dropdown.js';

import {getCss} from './searchable_drop_down_cros.css.js';
import {getHtml} from './searchable_drop_down_cros.html.js';

export interface SearchableDropDownCrosElement {
  $: {
    search: CrInputElement,
    dropdown: IronDropdownElement,
  };
}

export class SearchableDropDownCrosElement extends CrLitElement {
  static get is() {
    return 'searchable-drop-down-cros';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      autofocus: {
        type: Boolean,
        reflect: true,
      },

      readonly: {
        type: Boolean,
        reflect: true,
      },

      /**
       * Whether space should be left below the text field to display an error
       * message. Must be true for |errorMessage| to be displayed.
       */
      errorMessageAllowed: {
        type: Boolean,
        reflect: true,
      },

      /**
       * When |errorMessage| is set, the text field is highlighted red and
       * |errorMessage| is displayed beneath it.
       */
      errorMessage: {type: String},

      /**
       * Message to display next to the loading spinner.
       */
      loadingMessage: {type: String},

      placeholder: {type: String},

      /**
       * Used to track in real time if the |value| in cr-searchable-drop-down
       * matches the value in the underlying cr-input. These values will differ
       * after a user types in input that does not match a valid dropdown
       * option. |invalid| is always false when |updateValueOnInput| is set to
       * true. This is because when |updateValueOnInput| is set to true, we are
       * not setting a restrictive set of valid options.
       */
      invalid: {
        type: Boolean,
        notify: true,
      },

      items: {type: Array},

      value: {
        type: String,
        notify: true,
      },

      label: {type: String},
      updateValueOnInput: {type: Boolean},
      showLoading: {type: Boolean},
      searchTerm_: {type: String},

      /**
       * Whether the dropdown is currently open. Should only be used by CSS
       * privately.
       */
      opened_: {
        type: Boolean,
        reflect: true,
      },
    };
  }

  override accessor autofocus: boolean = false;
  accessor readonly: boolean = false;
  accessor errorMessageAllowed: boolean = false;
  accessor errorMessage: string = '';
  accessor loadingMessage: string = '';
  accessor placeholder: string = '';
  accessor invalid: boolean = false;
  accessor items: string[] = [];
  accessor value: string = '';
  accessor label: string = '';
  accessor updateValueOnInput: boolean = false;
  accessor showLoading: boolean = false;

  private accessor searchTerm_: string = '';
  private accessor opened_: boolean = false;
  private dropdownRefitPending_: boolean = false;
  private openDropdownTimeoutId_: number = 0;
  private resizeObserver_: ResizeObserver = new ResizeObserver(() => {
    this.resizeDropdown_();
  });
  private pointerDownListener_: (e: Event) => void =
      this.onPointerDown_.bind(this);

  override connectedCallback() {
    super.connectedCallback();

    document.addEventListener('pointerdown', this.pointerDownListener_);
    if (this.hasUpdated) {
      this.resizeObserver_.observe(this.$.search);
    }
  }

  override disconnectedCallback() {
    super.disconnectedCallback();

    document.removeEventListener('pointerdown', this.pointerDownListener_);
    this.resizeObserver_.unobserve(this.$.search);
  }

  override firstUpdated(changedProperties: PropertyValues<this>) {
    super.firstUpdated(changedProperties);
    this.addEventListener('mousemove', this.onMouseMove_.bind(this));
    this.resizeObserver_.observe(this.$.search);
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);

    if (changedProperties.has('value')) {
      this.updateInvalid_();
    }

    if (changedProperties.has('items')) {
      // Refit the iron-dropdown so that it can expand as neccessary to
      // accommodate new items. Refitting is done on a new task because the
      // change notification might not yet have propagated to the iron-dropdown.
      this.enqueueDropdownRefit_();
    }
  }

  /**
   * Enqueues a task to refit the iron-dropdown if it is open.
   */
  private enqueueDropdownRefit_() {
    const dropdown = this.$.dropdown;
    if (!this.dropdownRefitPending_ && dropdown.opened) {
      this.dropdownRefitPending_ = true;
      setTimeout(() => {
        dropdown.refit();
        this.dropdownRefitPending_ = false;
      }, 0);
    }
  }

  /**
   * Keeps the dropdown from expanding beyond the width of the search input when
   * its width is specified as a percentage.
   */
  private resizeDropdown_() {
    const dropdown = this.$.dropdown.containedElement;
    const dropdownWidth =
        Math.max(dropdown.offsetWidth, this.$.search.offsetWidth);
    dropdown.style.width = `${dropdownWidth}px`;
    this.enqueueDropdownRefit_();
  }

  private openDropdown_() {
    this.$.dropdown.open();
    this.opened_ = true;
  }

  private closeDropdown_() {
    if (this.openDropdownTimeoutId_) {
      clearTimeout(this.openDropdownTimeoutId_);
    }

    this.$.dropdown.close();
    this.opened_ = false;
  }

  /**
   * Enqueues a task to open the iron-dropdown. Any pending task is canceled and
   * a new task is enqueued.
   */
  private enqueueOpenDropdown_() {
    if (this.opened_) {
      return;
    }
    if (this.openDropdownTimeoutId_) {
      clearTimeout(this.openDropdownTimeoutId_);
    }
    this.openDropdownTimeoutId_ = setTimeout(this.openDropdown_.bind(this));
  }

  protected onFocus_() {
    if (this.readonly) {
      return;
    }
    this.openDropdown_();
  }

  private onMouseMove_(event: Event) {
    const item = event.composedPath().find(elm => {
      const element = elm as HTMLElement;
      return element.classList && element.classList.contains('list-item');
    }) as HTMLElement |
        undefined;

    if (!item) {
      return;
    }

    // Select the item the mouse is hovering over. If the user uses the
    // keyboard, the selection will shift. But once the user moves the mouse,
    // selection should be updated based on the location of the mouse cursor.
    const selectedItem = this.findSelectedItem_();
    if (item === selectedItem) {
      return;
    }

    if (selectedItem) {
      selectedItem.removeAttribute('selected_');
    }
    item.setAttribute('selected_', '');
  }

  private onPointerDown_(event: Event) {
    if (this.readonly) {
      return;
    }

    const paths = event.composedPath();
    const searchInput = this.$.search.inputElement;
    if (paths.includes(this.$.dropdown)) {
      // At this point, the search input field has lost focus. Since the user
      // is still interacting with this element, give the search field focus.
      searchInput.focus();
      // Prevent any other field from gaining focus due to this event.
      event.preventDefault();
    } else if (paths.includes(searchInput)) {
      // A click on the search input should open the dropdown. Opening the
      // dropdown is done on a new task because when the IronDropdown element is
      // opened, it may capture and cancel the touch event, preventing the
      // searchInput field from receiving focus. Replacing iron-dropdown
      // (crbug.com/1013408) will eliminate the need for this work around.
      this.enqueueOpenDropdown_();
    } else {
      // A click outside either the search input or dropdown should close the
      // dropdown. Implicitly, the search input has lost focus at this point.
      this.closeDropdown_();
    }
  }

  protected onKeydown_(event: KeyboardEvent) {
    const dropdown = this.$.dropdown;
    if (!dropdown.opened) {
      if (this.readonly) {
        return;
      }
      if (event.key === 'Enter') {
        this.openDropdown_();
        // Stop the default submit action.
        event.preventDefault();
      }
      return;
    }

    event.stopPropagation();
    switch (event.key) {
      case 'Tab':
        // Pressing tab will cause the input field to lose focus. Since the
        // dropdown visibility is tied to focus, close the dropdown.
        this.closeDropdown_();
        break;
      case 'ArrowUp':
      case 'ArrowDown': {
        const selected = this.findSelectedItemIndex_();
        const items = dropdown.querySelectorAll<HTMLElement>('.list-item');
        if (items.length === 0) {
          break;
        }
        this.updateSelected_(items, selected, event.key === 'ArrowDown');
        break;
      }
      case 'Enter': {
        const selected = this.findSelectedItem_();
        if (!selected) {
          break;
        }
        selected.removeAttribute('selected_');
        const index = Number(selected.dataset['index']);
        this.value = this.getFilteredItems_()[index];
        this.searchTerm_ = '';
        this.closeDropdown_();
        // Stop the default submit action.
        event.preventDefault();
        break;
      }
    }
  }

  /**
   * Finds the currently selected dropdown item.
   * @return Currently selected dropdown item, or undefined if no item is
   *     selected.
   */
  private findSelectedItem_(): HTMLElement|undefined {
    const items =
        Array.from(this.$.dropdown.querySelectorAll<HTMLElement>('.list-item'));
    return items.find(item => item.hasAttribute('selected_'));
  }

  /**
   * Finds the index of currently selected dropdown item.
   * @return Index of the currently selected dropdown item, or -1 if no item is
   *     selected.
   */
  private findSelectedItemIndex_(): number {
    const items =
        Array.from(this.$.dropdown.querySelectorAll<HTMLElement>('.list-item'));
    return items.findIndex(item => item.hasAttribute('selected_'));
  }

  /**
   * Updates the currently selected element based on keyboard up/down movement.
   */
  private updateSelected_(
      items: NodeListOf<HTMLElement>, currentIndex: number, moveDown: boolean) {
    const numItems = items.length;
    let nextIndex = 0;
    if (currentIndex === -1) {
      nextIndex = moveDown ? 0 : numItems - 1;
    } else {
      const delta = moveDown ? 1 : -1;
      nextIndex = (numItems + currentIndex + delta) % numItems;
      items[currentIndex].removeAttribute('selected_');
    }
    items[nextIndex].setAttribute('selected_', '');
    // The newly selected item might not be visible because the dropdown needs
    // to be scrolled. So scroll the dropdown if necessary.
    items[nextIndex].scrollIntoViewIfNeeded();
  }

  protected onInput_() {
    this.searchTerm_ = this.$.search.value;

    if (this.updateValueOnInput) {
      this.value = this.$.search.value;
    }

    // If the user makes a change, ensure the dropdown is open. The dropdown is
    // closed when the user makes a selection using the mouse or keyboard.
    // However, focus remains on the input field. If the user makes a further
    // change, then the dropdown should be shown.
    this.openDropdown_();

    // iron-dropdown sets its max-height when it is opened. If the current value
    // results in no filtered items in the drop down list, the iron-dropdown
    // will have a max-height for 0 items. If the user then clears the input
    // field, a non-zero number of items might be displayed in the drop-down,
    // but the height is still limited based on 0 items. This results in a tiny,
    // but scollable dropdown. Refitting the dropdown allows it to expand to
    // accommodate the new items.
    this.enqueueDropdownRefit_();

    // Need check to if the input is valid when the user types.
    this.updateInvalid_();
  }

  protected onClick_(event: Event) {
    this.closeDropdown_();

    const index = Number((event.currentTarget as HTMLElement).dataset['index']);
    this.value = this.getFilteredItems_()[index];
    this.searchTerm_ = '';

    const selected = this.findSelectedItem_();
    if (selected) {
      // Reset the selection state.
      selected.removeAttribute('selected_');
    }
  }

  protected getFilteredItems_(): string[] {
    if (!this.searchTerm_) {
      return this.items;
    }
    const searchTerm = this.searchTerm_.toLowerCase();
    return this.items.filter(item => item.toLowerCase().includes(searchTerm));
  }

  protected shouldShowErrorMessage_(): boolean {
    return !!this.getErrorMessage_();
  }

  protected getErrorMessage_(): string {
    if (!this.errorMessageAllowed) {
      return '';
    }
    return this.errorMessage;
  }

  /**
   * This makes sure to reset the text displayed in the dropdown to the actual
   * value in the cr-input for the use case where a user types in an invalid
   * option then changes focus from the dropdown. This behavior is only for when
   * updateValueOnInput is false. When updateValueOnInput is true, it is ok to
   * leave the user's text in the dropdown search bar when focus is changed.
   */
  protected onBlur_() {
    if (!this.updateValueOnInput) {
      this.$.search.value = this.value;
    }

    // Need check to if the input is valid when the dropdown loses focus.
    this.updateInvalid_();
  }

  /**
   * If |updateValueOnInput| is true then any value is allowable so always set
   * |invalid| to false.
   */
  private updateInvalid_() {
    this.invalid =
        !this.updateValueOnInput && (this.value !== this.$.search.value);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'searchable-drop-down-cros': SearchableDropDownCrosElement;
  }
}

customElements.define(
    SearchableDropDownCrosElement.is, SearchableDropDownCrosElement);
