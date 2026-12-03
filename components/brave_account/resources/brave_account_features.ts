/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { assert, assertNotReachedCase } from '//resources/js/assert.js'
import { loadTimeData } from '//resources/js/load_time_data.js'
import {
  CrLitElement,
  PropertyValues,
} from '//resources/lit/v3_0/lit.rollup.js'

import { BraveAccountSettingsStrings } from './brave_components_webui_strings.js'
import {
  DependentServices,
  DependentServicesObserverCallbackRouter,
} from './dependent_services.mojom-webui.js'
import { getCss } from './brave_account_features.css.js'
import { getHtml } from './brave_account_features.html.js'
import { Service, SettingsPage } from './brave_account.mojom-webui.js'

export interface FeatureRow {
  icon: string
  label: string
  page: SettingsPage
}

function getFeatureRow(service: Service): FeatureRow | undefined {
  switch (service) {
    case Service.kEmailAliases:
      return {
        icon: 'email-shield',
        label: loadTimeData.getString(
          BraveAccountSettingsStrings.SETTINGS_BRAVE_ACCOUNT_FEATURES_EMAIL_ALIASES_LABEL,
        ),
        page: SettingsPage.kEmailAliases,
      }
    case Service.kAccounts:
    case Service.kPremium:
    case Service.kSync:
      return undefined
    default:
      assertNotReachedCase(service)
  }
}

export class BraveAccountFeaturesElement extends CrLitElement {
  static get is() {
    return 'brave-account-features'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      rows: { type: Array, state: true },
    }
  }

  protected accessor rows: FeatureRow[] = []

  private observer!: DependentServicesObserverCallbackRouter
  private listenerId: number | null = null

  override connectedCallback() {
    super.connectedCallback()

    this.observer = new DependentServicesObserverCallbackRouter()
    this.listenerId = this.observer.onDependentServicesChanged.addListener(
      (services: Service[]) => {
        this.rows = services.flatMap((service) => getFeatureRow(service) ?? [])
      },
    )
    DependentServices.getRemote().addObserver(
      this.observer.$.bindNewPipeAndPassRemote(),
    )
  }

  override disconnectedCallback() {
    super.disconnectedCallback()

    assert(this.listenerId)
    this.observer.removeListener(this.listenerId)
    this.observer.$.close()
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties)

    this.toggleAttribute('hidden', !this.rows.length)
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'brave-account-features': BraveAccountFeaturesElement
  }
}

customElements.define(
  BraveAccountFeaturesElement.is,
  BraveAccountFeaturesElement,
)
