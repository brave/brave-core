/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { injectStyle } from '//resources/brave/lit_overriding.js'
import { css } from '//resources/lit/v3_0/lit.rollup.js'
// Registers <leo-alertcenter>.
import 'chrome://resources/brave/leo.bundle.js'

import { SettingsUiElement } from '../settings_ui/settings_ui.js'
import {
  setGlobalScrollTarget,
  resetGlobalScrollTargetForTesting,
} from '../global_scroll_target_mixin.js'
import * as BraveOriginMojom from '../brave_origin_settings.mojom-webui.js'

// Expose BraveOriginHandler to window object for devtools console access
function initializeBraveOriginHandler() {
  const handler = BraveOriginMojom.BraveOriginSettingsHandler.getRemote()
  ;(
    window as unknown as {
      BraveOriginHandler: BraveOriginMojom.BraveOriginSettingsHandlerRemote
    }
  ).BraveOriginHandler = handler
}

// Initialize when DOM is ready
if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', initializeBraveOriginHandler)
} else {
  initializeBraveOriginHandler()
}

// TODO: move throttle utility to a chrome://resources module
function throttle(callback: () => void, maxWaitTime: number = 30) {
  // Call on first invocation
  let shouldWait = false
  return function (this: unknown, ...args: []) {
    if (!shouldWait) {
      callback.apply(this, args)
      shouldWait = true
      setTimeout(function () {
        shouldWait = false
      }, maxWaitTime)
    }
  }
}

injectStyle(
  SettingsUiElement,
  css`
    :host {
      /* we will enforce sizing at the container level and let children fill 100% of parent
      top-down, rather than chromium's strategy of children setting their max width
      bottom-up, which can be confusing, especially when our layout is different. */
      --cr-centered-card-container_-_max-width: 100% !important; /* was 680px */
      --brave-settings-content-max-width: 708px;
      --brave-settings-menu-width: var(--settings-menu-width);
      --brave-settings-menu-margin: 12px;
      background-color: var(--leo-color-container-background);
    }

    /** Styling tweaks for the settings-menu when we display it inside the
    * drawer. */
    cr-drawer settings-menu {
      --brave-settings-menu-margin-v: 0;
      --brave-settings-menu-padding: 24px;
      --brave-settings-menu-margin: 0;
    }

    cr-drawer settings-menu::part(header) {
      display: none;
    }
    .cr-scrollable-top-shadow {
      display: none !important;
    }
    #container {
      /* menu and content next to each other in the horizontal center */
    }
    #left {
      flex: 0 !important;
    }
    #main {
      margin: 0 var(--leo-spacing-m) var(--leo-spacing-m) 0;
      background: var(--leo-color-page-background);
      border-radius: var(--leo-radius-xl) var(--leo-radius-m)
        var(--leo-radius-m) var(--leo-radius-xl);
      overflow: auto;
    }
    #right {
      /* this element is only a space filler in chromium */
      display: none;
    }
    @media (prefers-color-scheme: dark) {
      #container {
      }
    }
    @media (max-width: 980px) {
      #main {
        margin: 0;
        border-radius: 0;
        min-height: 100%;
      }
    }
  `,
)

function clearSettingsMenuHighlight(this: SettingsUiElement) {
  // Clear menu selection after scrolling away.
  // Chromium's menu is not persistant, so does not have
  // this issue.
  const container = this.shadowRoot.getElementById('container')
  if (!container) {
    console.error('Could not find #container in settings-ui module')
    return
  }
  const menu = this.shadowRoot.querySelector('settings-menu')
  if (!menu) {
    console.error('Could not find settings-menu in settings-ui module')
    return
  }
  let onScroll: ((event: Event) => void) | null = null
  function stopObservingScroll() {
    if (onScroll) {
      if (container) {
        container.removeEventListener('scroll', onScroll)
      }
      onScroll = null
    }
  }
  // @ts-expect-error
  window.addEventListener('showing-section', ({ detail: section }) => {
    // Currently showing or about to scroll to `section`. If we're getting
    // further away from section top then section is no longer 'selected'.
    // TODO(petemill): If this wasn't a chromium module, we'd simply add a
    // handler for scrolling away, or have the menu change selection as we
    // scroll.
    stopObservingScroll()
    function calcDistance() {
      const sectionScrollTop = section.offsetTop
      const currentScrollTop = container?.scrollTop || 0
      return Math.abs(sectionScrollTop - currentScrollTop)
    }
    let distance = calcDistance()
    onScroll = throttle(() => {
      const latestDistance = calcDistance()
      if (latestDistance > distance) {
        if (menu) {
          ;(
            menu as unknown as {
              setSelectedPath_(path: string): void
            }
          ).setSelectedPath_('')
        }
        stopObservingScroll()
      } else {
        distance = latestDistance
      }
    }, 100)
    container.addEventListener('scroll', onScroll)
  })
}

// In Brave we scroll the settings-main element, not the container.
function useMainAsScrollTarget(this: SettingsUiElement) {
  // Note: We abuse resetGlobalScrollTargetForTesting() to clear the global
  // scroll target, as the promise it uses can only be resolved once.
  resetGlobalScrollTargetForTesting()
  setGlobalScrollTarget(this.$.main)
}

function addAlertCenter(this: SettingsUiElement) {
  // Not a lit_mangler, as upstream's template holds a nested template in an
  // attribute value, which can't be round-tripped. Lit only manages the nodes
  // between its own markers, so this one is left alone by renders.
  const alertCenter = document.createElement('leo-alertcenter')
  alertCenter.style.position = 'fixed'
  alertCenter.style.zIndex = '1'
  this.shadowRoot.prepend(alertCenter)
}

const connectedCallback = SettingsUiElement.prototype.connectedCallback
SettingsUiElement.prototype.connectedCallback = function () {
  connectedCallback.call(this)
  useMainAsScrollTarget.call(this)
}

const firstUpdated = SettingsUiElement.prototype.firstUpdated
SettingsUiElement.prototype.firstUpdated = function () {
  firstUpdated.call(this)
  addAlertCenter.call(this)
  clearSettingsMenuHighlight.call(this)
}

// <settings-ui> is in settings.html, so upstream's define() upgrades and
// renders it before the overrides above are installed. Apply them to it.
const settingsUi = document.querySelector('settings-ui')
if (settingsUi instanceof SettingsUiElement) {
  settingsUi.shadowRoot.adoptedStyleSheets =
    SettingsUiElement.elementStyles.map((s) =>
      s instanceof CSSStyleSheet ? s : s.styleSheet!,
    )
  addAlertCenter.call(settingsUi)
  clearSettingsMenuHighlight.call(settingsUi)
  useMainAsScrollTarget.call(settingsUi)
}
