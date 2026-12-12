// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '//resources/cr_elements/cr_icon_button/cr_icon_button.js'
import '//resources/mojo/skia/public/mojom/skcolor.mojom-webui.js'
import '//resources/brave/leo.bundle.js'
import '../controls/settings_dropdown_menu.js'
import '../controls/settings_toggle_button.js'

import { I18nMixinLit } from '//resources/cr_elements/i18n_mixin_lit.js'
import { assert, assertNotReachedCase } from '//resources/js/assert.js'
import { CrInputElement } from 'chrome://resources/cr_elements/cr_input/cr_input.js'
import {
  CrLitElement,
  PropertyValues,
} from 'chrome://resources/lit/v3_0/lit.rollup.js'
import { PrefServiceObserverMixinLit } from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js'

import { ContainersStrings } from '../brave_generated_resources_webui_strings.js'
import {
  Container,
  ContainerOperationError,
  Icon,
  NewTabTarget,
} from '../containers.mojom-webui.js'
import type {
  DropdownMenuOptionList,
  SettingsDropdownMenuElement,
} from '../controls/settings_dropdown_menu.js'

import backgroundColors from './background_colors.js'
import { getCss } from './containers.css.js'
import { getHtml } from './containers.html.js'
import type { ColorSelectedEvent } from './containers_background_chip.js'
import { ContainersSettingsHandlerBrowserProxy } from './containers_browser_proxy.js'
import type { IconSelectedEvent } from './containers_icon.js'
import { DragReorderMixin, getDragReorderCss } from './drag_reorder_mixin.js'

// Dropdown value for "new temporary container"; distinct from '' (no
// container) and from any container id. Same sentinel traffic control uses.
const kTemporaryContainerDropdownValue = '__temporary_container__'
// Dropdown value for "ask every time" (the new-tab button shows the menu).
const kAskEachTimeDropdownValue = '__ask_each_time__'

const SettingsBraveContentContainersElementBase = DragReorderMixin(
  PrefServiceObserverMixinLit(I18nMixinLit(CrLitElement)),
)

/**
 * 'settings-brave-content-containers' is the settings page containing settings for Containers
 */
export class SettingsBraveContentContainersElement extends SettingsBraveContentContainersElementBase {
  static get is() {
    return 'settings-brave-content-containers'
  }

  static override get styles() {
    return [getCss(), getDragReorderCss()]
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      containersEnabledPref_: {
        type: Object,
      },
      containersList_: {
        type: Array,
      },
      newTabTarget_: {
        type: Object,
      },
      editingContainer_: {
        type: Object,
      },
      deletingContainer_: {
        type: Object,
      },
      isEditDialogNameInvalid_: {
        type: Boolean,
      },
      editDialogError_: {
        type: String,
      },
      deleteDialogError_: {
        type: String,
      },
    }
  }

  private browserProxy = ContainersSettingsHandlerBrowserProxy.getInstance()
  accessor containersEnabledPref_:
    | chrome.settingsPrivate.PrefObject<boolean>
    | undefined
  accessor containersList_: Container[] = []
  // null means no container.
  accessor newTabTarget_: NewTabTarget | null = null
  accessor editingContainer_: Container | undefined
  accessor deletingContainer_: Container | undefined
  accessor isEditDialogNameInvalid_ = false
  accessor editDialogError_: string | undefined
  accessor deleteDialogError_: string | undefined

  override connectedCallback() {
    super.connectedCallback()
    this.browserProxy.handler.getContainers().then(({ containers }) => {
      this.onContainersListUpdated_(containers)
    })
    this.mirrorPref('brave.containers.enabled', 'containersEnabledPref_')
    this.browserProxy.callbackRouter.onContainersChanged.addListener(
      this.onContainersListUpdated_.bind(this),
    )
    this.browserProxy.handler.getNewTabTarget().then(({ target }) => {
      this.newTabTarget_ = target
    })
    this.browserProxy.callbackRouter.onNewTabTargetChanged.addListener(
      (target: NewTabTarget | null) => {
        this.newTabTarget_ = target
      },
    )
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties)
    if (
      changedProperties.has('containersEnabledPref_')
      && !this.containersEnabledPref_?.value
    ) {
      this.editingContainer_ = undefined
      this.deletingContainer_ = undefined
    }
  }

  onContainersListUpdated_(containers: Container[]) {
    this.containersList_ = containers
    this.onReorderableItemsUpdated_()
  }

  override getReorderableIds_(): string[] {
    return this.containersList_.map((c) => c.id)
  }

  override onItemsReordered_(orderedIds: string[]) {
    this.browserProxy.handler
      .reorderContainers(orderedIds)
      .then(({ error }) => {
        if (!error) {
          this.onReorderableItemsUpdated_()
        }
      })
      .catch(() => this.onReorderableItemsUpdated_())
  }

  newTabTargetMenuOptions_(): DropdownMenuOptionList {
    return [
      {
        name: this.i18n(ContainersStrings.CXMENU_NO_CONTAINER),
        value: '',
      },
      ...this.containersList_.map((c) => ({ name: c.name, value: c.id })),
      {
        name: this.i18n(ContainersStrings.CXMENU_NEW_TEMPORARY_CONTAINER),
        value: kTemporaryContainerDropdownValue,
      },
      {
        name: this.i18n(
          ContainersStrings.SETTINGS_CONTAINERS_NEW_TAB_TARGET_ASK_LABEL,
        ),
        value: kAskEachTimeDropdownValue,
      },
    ]
  }

  newTabTargetDropdownValue_(): string {
    if (this.newTabTarget_?.temporaryContainer !== undefined) {
      return kTemporaryContainerDropdownValue
    }
    if (this.newTabTarget_?.askEachTime !== undefined) {
      return kAskEachTimeDropdownValue
    }
    return this.newTabTarget_?.containerId ?? ''
  }

  async onNewTabTargetSettingsControlChange_(e: Event) {
    const selected =
      (e.target as SettingsDropdownMenuElement).getSelectedValue() ?? ''
    let target: NewTabTarget | null = null
    if (selected === kTemporaryContainerDropdownValue) {
      target = { temporaryContainer: true }
    } else if (selected === kAskEachTimeDropdownValue) {
      target = { askEachTime: true }
    } else if (selected) {
      target = { containerId: selected }
    }
    const { error } = await this.browserProxy.handler.setNewTabTarget(target)
    if (!error) {
      this.newTabTarget_ = target
    }
  }

  onAddContainerClick_() {
    this.editingContainer_ = {
      id: '',
      name: '',
      icon: Icon.kDefault,
      backgroundColor: backgroundColors[0]!,
    }
    this.editDialogError_ = undefined
  }

  onEditContainerClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['id']
    assert(id)
    this.editingContainer_ = this.containersList_.find((c) => c.id === id)
    this.editDialogError_ = undefined
  }

  onDeleteContainerClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['id']
    assert(id)
    this.deletingContainer_ = this.containersList_.find((c) => c.id === id)
    this.deleteDialogError_ = undefined
  }

  onDialogClose_() {
    this.editingContainer_ = undefined
    this.deletingContainer_ = undefined
  }

  onCancelDialogClick_() {
    this.onDialogClose_()
  }

  onContainerNameInput_(e: InputEvent) {
    assert(this.editingContainer_)
    const input = e.target as CrInputElement
    this.editingContainer_ = {
      ...this.editingContainer_,
      name: input.value,
    }
    this.isEditDialogNameInvalid_ = input.invalid
  }

  onContainersIconSelected_(event: IconSelectedEvent) {
    assert(this.editingContainer_)
    this.editingContainer_ = {
      ...this.editingContainer_,
      icon: event.detail.icon,
    }
  }

  onContainersBackgroundSelected_(event: ColorSelectedEvent) {
    assert(this.editingContainer_)
    this.editingContainer_ = {
      ...this.editingContainer_,
      backgroundColor: event.detail.color,
    }
  }

  async onSaveContainerFromDialogClick_() {
    assert(this.editingContainer_)
    if (!this.editingContainer_.id) {
      const { error } = await this.browserProxy.handler.addContainer(
        this.editingContainer_,
      )
      if (!error) {
        this.editingContainer_ = undefined
      } else {
        this.editDialogError_ = this.formatError_(error)
      }
    } else {
      const { error } = await this.browserProxy.handler.updateContainer(
        this.editingContainer_,
      )
      if (!error) {
        this.editingContainer_ = undefined
      } else {
        this.editDialogError_ = this.formatError_(error)
      }
    }
  }

  async onDeleteContainerFromDialogClick_() {
    assert(this.deletingContainer_)
    const { error } = await this.browserProxy.handler.removeContainer(
      this.deletingContainer_.id,
    )
    if (!error) {
      this.deletingContainer_ = undefined
    } else {
      this.deleteDialogError_ = this.formatError_(error)
    }
  }

  getEditDialogTitle_(): string {
    return this.editingContainer_?.id
      ? this.i18n(ContainersStrings.SETTINGS_CONTAINERS_EDIT_CONTAINER_LABEL)
      : this.i18n(ContainersStrings.SETTINGS_CONTAINERS_ADD_CONTAINER_LABEL)
  }

  private formatError_(error: ContainerOperationError): string {
    let errorMessage = ''
    switch (error) {
      case ContainerOperationError.kNotFound:
        // This is the only error we expect in normal operation.
        errorMessage = this.i18n(
          ContainersStrings.SETTINGS_CONTAINERS_ERROR_NOT_FOUND,
        )
        break
      case ContainerOperationError.kIdShouldBeEmpty:
      case ContainerOperationError.kIdShouldBeSet:
      case ContainerOperationError.kInvalidName:
      case ContainerOperationError.kInvalidIcon:
      case ContainerOperationError.kInvalidBackgroundColor:
        // These errors are not expected and should be fixed. Just display the
        // error code for debugging.
        errorMessage = ContainerOperationError[error]
        break
      default:
        assertNotReachedCase(error)
    }
    return this.i18n(
      ContainersStrings.SETTINGS_CONTAINERS_ERROR_TEMPLATE,
      errorMessage,
    )
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-content-containers': SettingsBraveContentContainersElement
  }
}

customElements.define(
  SettingsBraveContentContainersElement.is,
  SettingsBraveContentContainersElement,
)
