// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The page half of the element picker, injected into the cosmetic filters
// isolated world. It owns the dimming overlay and the hit testing, because both
// need the page's DOM, and it hosts the card in a subframe that the browser
// navigates to `chrome-untrusted://element-picker`. The card runs in its own
// process, so everything between the two halves is relayed by the browser.

import { ElementPickerOverlay } from './element_picker_overlay'
import {
  elementPickerOverlayMarkup,
  elementPickerOverlayStyle,
} from './element_picker_overlay_template'
import { selectorFromTarget } from './element_picker_selector'

// Keep in sync with the card's slider and
// `elementPickerCardShadowLayoutStyle`'s minimized sizes.
const defaultSpecificity = 4
const minimizedFallbackSize = 56

const isMobile = (): boolean => {
  const platform = cf_worker.getPlatform()
  return platform === 'android' || platform === 'ios'
}

const isPortrait = (): boolean =>
  window.matchMedia('(orientation: portrait)').matches

let pickerDiv: HTMLDivElement | null = null
let shadowRoot: ShadowRoot | null = null
let cardFrame: HTMLIFrameElement | null = null
let overlay: ElementPickerOverlay | null = null
let styleElem: HTMLStyleElement | null = null

let lastHoveredElem: HTMLElement | null = null
let specificity = defaultSpecificity

// Hovering only retargets until something has been picked: afterwards the
// selection has to survive the pointer travelling to the card.
let hasTarget = false

// The card reports the size it rendered at; the frame is sized to match, since
// the page has to stay clickable around it.
let cardMinimized = false
let cardWidth = 0
let cardHeight = 0

// The overlay eats all pointer events and covers the viewport, so
// `elementFromPoint()` would only ever return the picker itself.
const elementFromFrameCoords = (x: number, y: number): Element | null => {
  if (!pickerDiv) {
    return null
  }
  pickerDiv.style.setProperty('pointer-events', 'none', 'important')
  const elem = document.elementFromPoint(x, y)
  pickerDiv.style.setProperty('pointer-events', 'auto', 'important')
  return elem
}

const querySelectorAllSafe = (selector: string): Element[] => {
  try {
    return Array.from(document.querySelectorAll(selector))
  } catch {
    return []
  }
}

const hideByCssSelector = (selector: string) => {
  if (styleElem === null) {
    styleElem = document.createElement('style')
    document.head.appendChild(styleElem)
  }
  styleElem.innerText += `${selector} {display: none !important;}`
}

// Recomputes the selector for the current target and pushes it to the card,
// highlighting everything it matches.
const reportTarget = () => {
  const selector =
    lastHoveredElem === null
      ? ''
      : selectorFromTarget(lastHoveredElem, specificity)
  if (selector !== '') {
    overlay?.update(querySelectorAllSafe(selector))
  }
  hasTarget = selector !== ''
  cf_worker.onTargetSelected(hasTarget, selector.trim())
}

const setTarget = (elem: Element | null) => {
  if (!(elem instanceof HTMLElement) || elem === lastHoveredElem) {
    return
  }
  lastHoveredElem = elem
  overlay?.update([elem])
}

const layoutCardFrame = () => {
  if (!cardFrame) {
    return
  }
  const set = (property: string, value: string) =>
    cardFrame!.style.setProperty(property, value, 'important')

  set('top', 'auto')
  if (cardMinimized) {
    const inset = isMobile() ? '24px' : '4px'
    set('left', 'auto')
    set('right', inset)
    set('bottom', inset)
    set('width', `${cardWidth || minimizedFallbackSize}px`)
  } else if (isMobile() && isPortrait()) {
    // A portrait phone gets the card as a full width sheet.
    set('left', '0')
    set('right', '0')
    set('bottom', '0')
    set('width', '100%')
  } else {
    set('left', 'auto')
    set('right', '4px')
    set('bottom', '4px')
    set('width', 'min(360px, calc(100vw - 32px))')
  }
  set('height', `${cardHeight}px`)
}

const attachCardFrame = (root: ShadowRoot) => {
  cardFrame = document.createElement('iframe')
  cardFrame.setAttribute(
    'style',
    [
      'background: transparent',
      'border: 0',
      'box-shadow: none',
      'color-scheme: light dark',
      'display: block',
      'margin: 0',
      'max-height: none',
      'max-width: none',
      'opacity: 1',
      'outline: 0',
      'padding: 0',
      'pointer-events: auto',
      'position: fixed',
      'visibility: visible',
      '',
    ].join(' !important;'),
  )
  layoutCardFrame()
  root.appendChild(cardFrame)

  // The frame is still `about:blank` at this point. Only the browser is allowed
  // to navigate it to the card, so hand it over and let it do that.
  cf_worker.attachElementPickerCard(cardFrame)
}

const onKeydown = (event: KeyboardEvent) => {
  if (!event.isTrusted) {
    return
  }
  if (event.key === 'Escape') {
    event.stopPropagation()
    event.preventDefault()
    quitElementPicker()
  }
}

const onViewportChanged = (event: Event) => {
  if (!event.isTrusted) {
    return
  }
  overlay?.update(null)
  cf_worker.setCardPortraitOrientation(isPortrait())
  layoutCardFrame()
}

const quitElementPicker = () => {
  if (pickerDiv !== null) {
    pickerDiv.remove()
  }
  pickerDiv = null
  shadowRoot = null
  cardFrame = null
  overlay = null
  lastHoveredElem = null
  hasTarget = false

  document.removeEventListener('keydown', onKeydown, true)
  window.removeEventListener('resize', onViewportChanged)
  window.removeEventListener('scroll', onViewportChanged)

  cf_worker.onElementPickerCommand = undefined
  cf_worker.closeElementPicker()
}

const attachElementPicker = (): ShadowRoot => {
  pickerDiv = document.createElement('div')
  shadowRoot = pickerDiv.attachShadow({ mode: 'closed' })

  // Trusted content from our own resource bundle.
  // eslint-disable-next-line no-unsanitized/property
  shadowRoot.innerHTML = `<style>${elementPickerOverlayStyle}</style>${elementPickerOverlayMarkup}`

  pickerDiv.setAttribute(
    'style',
    [
      'background: transparent',
      'border: 0',
      'border-radius: 0',
      'box-shadow: none',
      'color-scheme: light dark',
      'display: block',
      'height: 100lvh',
      'left: 0',
      'margin: 0',
      'max-height: none',
      'max-width: none',
      'opacity: 1',
      'outline: 0',
      'padding: 0',
      'pointer-events: auto',
      'position: fixed',
      'top: 0',
      'visibility: visible',
      'width: 100%',
      'z-index: 2147483647',
      '',
    ].join(' !important;'),
  )
  document.documentElement.appendChild(pickerDiv)

  document.addEventListener('keydown', onKeydown, true)
  window.addEventListener('resize', onViewportChanged)
  window.addEventListener('scroll', onViewportChanged)

  return shadowRoot
}

interface ElementPickerCommand {
  command: string
  specificity?: number
  selector?: string
  minimized?: boolean
  width?: number
  height?: number
}

// Commands the card sent, relayed by the browser.
const onElementPickerCommand = (raw: Record<string, any>) => {
  const command = raw as ElementPickerCommand
  switch (command.command) {
    case 'setSelectorSpecificity':
      specificity = command.specificity ?? defaultSpecificity
      reportTarget()
      break
    case 'previewSelector':
      if (command.selector) {
        // The rule was typed by hand: hovering must not overwrite it either.
        hasTarget = true
        overlay?.update(querySelectorAllSafe(command.selector))
      }
      break
    case 'hideSelectorAndQuit':
      if (command.selector) {
        hideByCssSelector(command.selector)
      }
      quitElementPicker()
      break
    case 'quit':
      quitElementPicker()
      break
    case 'setCardFrameSize':
      cardMinimized = command.minimized ?? false
      cardWidth = command.width ?? 0
      cardHeight = command.height ?? 0
      layoutCardFrame()
      break
  }
}

const launchElementPicker = (root: ShadowRoot) => {
  const svg = root.getElementById('picker-ui')!

  if (
    window.matchMedia('(pointer: fine)').matches
    && window.matchMedia('(hover: hover)').matches
  ) {
    svg.addEventListener(
      'mousemove',
      (event) => {
        if (!hasTarget) {
          setTarget(elementFromFrameCoords(event.clientX, event.clientY))
        }
        event.stopPropagation()
      },
      true,
    )
  }

  svg.addEventListener('click', (event: MouseEvent) => {
    // Picking again brings a minimized card back.
    cf_worker.setCardMinimized(false)
    setTarget(elementFromFrameCoords(event.clientX, event.clientY))
    reportTarget()
  })

  if (overlay) {
    overlay.onTargetsChanged = (hasTargets: boolean) => {
      if (!hasTargets) {
        // Everything that was picked is gone from the DOM, so let hovering pick
        // something else again.
        lastHoveredElem = null
        hasTarget = false
        cf_worker.onTargetSelected(false, '')
      }
    }
  }
}

// This bundle is injected afresh every time the user launches the picker, so
// the only state that survives a relaunch is what lives on `cf_worker`, the
// isolated world's bridge object.
if (cf_worker.onElementPickerCommand) {
  // Already running: bring the card back instead of starting a second picker.
  cf_worker.setCardMinimized(false)
} else {
  cf_worker.onElementPickerCommand = onElementPickerCommand
  const root = attachElementPicker()
  overlay = new ElementPickerOverlay(root)
  launchElementPicker(root)
  attachCardFrame(root)
  cf_worker.setCardPortraitOrientation(isPortrait())
}
