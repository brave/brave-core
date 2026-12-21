// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { assert } from '//resources/js/assert.js'
import { CrLitElement } from '//resources/lit/v3_0/lit.rollup.js'

import { AccountState } from '../brave_account.mojom-webui.js'
import {
  BraveAccountRowBrowserProxy,
  BraveAccountRowBrowserProxyImpl,
} from '../brave_account_row_browser_proxy.js'
import { getHtml } from './brave_account_section.html.js'
import { isLoggedOutWithoutVerification } from '../brave_account_compact_row.js'

import { Router } from '../router.js'
import { routes } from '../route.js'
import { SettingsViewMixinLit } from '../settings_page/settings_view_mixin_lit.js'

export class SettingsBraveAccountSectionElement extends SettingsViewMixinLit(
  CrLitElement,
) {
  static get is() {
    return 'settings-brave-account-section'
  }

  override render() {
    return getHtml.bind(this)()
  }

  static override get properties() {
    return {
      accountBrowserProxy_: { type: Object, state: true },
      accountState_: { type: Object, state: true },
    }
  }

  protected accessor accountBrowserProxy_!: BraveAccountRowBrowserProxy
  protected accessor accountState_: AccountState | undefined = undefined

  private accountStateListenerId_: number | null = null

  override connectedCallback() {
    super.connectedCallback()

    this.accountBrowserProxy_ = new BraveAccountRowBrowserProxyImpl()
    this.accountStateListenerId_ =
      this.accountBrowserProxy_.authenticationObserverCallbackRouter.onAccountStateChanged.addListener(
        (state: AccountState) => {
          this.accountState_ = state
          const router = Router.getInstance()
          if (
            isLoggedOutWithoutVerification(state)
            && router.getCurrentRoute() === routes.BRAVE_ACCOUNT
          ) {
            router.navigateToPreviousRoute()
          }
        },
      )
  }

  override disconnectedCallback() {
    super.disconnectedCallback()

    assert(this.accountStateListenerId_)
    this.accountBrowserProxy_.authenticationObserverCallbackRouter.removeListener(
      this.accountStateListenerId_,
    )
    this.accountBrowserProxy_.authenticationObserverCallbackRouter.$.close()
  }

  override getAssociatedControlFor(childViewId: string): HTMLElement {
    switch (childViewId) {
      case 'braveAccount':
        return this.shadowRoot.querySelector<HTMLElement>(
          'brave-account-compact-row, brave-account-logged-out-row',
        )!
      default:
        throw new Error(`Unknown child view id: ${childViewId}`)
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-brave-account-section': SettingsBraveAccountSectionElement
  }
}

customElements.define(
  SettingsBraveAccountSectionElement.is,
  SettingsBraveAccountSectionElement,
)
