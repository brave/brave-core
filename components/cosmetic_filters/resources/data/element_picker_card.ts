// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Entry point for `chrome-untrusted://element-picker`, the picker card. It is
// framed by the page the user launched the picker on, but runs in its own
// process: everything it needs goes through `ElementPickerCardHandler`, and the
// page it is embedded in is never reachable from here.

import {
  ElementPickerCardHandler,
  ElementPickerCardReceiver,
  type ElementPickerCardHandlerRemote,
  type ElementPickerCardInterface,
  type ElementPickerLocalization,
} from 'gen/brave/components/cosmetic_filters/common/element_picker_card.mojom-webui.js'

import {
  elementPickerCardFrameLayoutStyle,
  elementPickerCardMarkup,
  elementPickerCardStyle,
} from './element_picker_card_template'

const handler: ElementPickerCardHandlerRemote =
  ElementPickerCardHandler.getRemote()

// Parses markup bundled with the card into nodes. WebUI enforces trusted
// types, so the markup goes through a policy of our own (allow-listed in this
// WebUI's trusted-types CSP) that performs no sanitization: it is only ever
// given constants from `element_picker_card_template.ts`.
const markupPolicy = (window as any).trustedTypes.createPolicy(
  'element-picker-card',
  { createHTML: (input: string) => input },
)

const parseMarkup = (markup: string): DocumentFragment => {
  const parsed = new DOMParser().parseFromString(
    markupPolicy.createHTML(markup),
    'text/html',
  )
  const fragment = document.createDocumentFragment()
  fragment.append(...Array.from(parsed.body.childNodes))
  return fragment
}

class ElementPickerCardImpl implements ElementPickerCardInterface {
  onTargetSelected(isValid: boolean, selector: string) {
    card?.onTargetSelected(isValid, selector)
  }

  setMinimized(minimized: boolean) {
    card?.setMinimized(minimized)
  }

  setPortraitOrientation(portrait: boolean) {
    card?.setPortraitOrientation(portrait)
  }
}

class Card {
  private readonly root: ShadowRoot
  private readonly section: HTMLElement
  private readonly rulesTextArea: HTMLTextAreaElement
  private readonly createButton: HTMLElement
  private readonly showRulesButton: HTMLElement
  private readonly slider: HTMLInputElement
  private readonly localization: ElementPickerLocalization
  private readonly isMobile: boolean
  // The card's actions stay disabled until something is targeted.
  private hasTarget = false
  private previewTimer: ReturnType<typeof setTimeout> | undefined
  private revealTimer: ReturnType<typeof setTimeout> | undefined

  constructor(
    host: HTMLElement,
    isMobile: boolean,
    isPortrait: boolean,
    localization: ElementPickerLocalization,
  ) {
    this.isMobile = isMobile
    this.localization = localization

    this.root = host.attachShadow({ mode: 'closed' })
    const style = document.createElement('style')
    style.textContent =
      elementPickerCardStyle + elementPickerCardFrameLayoutStyle
    this.root.append(style, parseMarkup(elementPickerCardMarkup))

    this.section = this.root.getElementById('main-section')!
    this.rulesTextArea = this.root.querySelector('#rules-box > textarea')!
    this.createButton = this.root.getElementById('btn-create')!
    this.showRulesButton = this.root.getElementById('btn-show-rules-box')!
    this.slider = this.root.getElementById('custom-slider') as HTMLInputElement

    if (!isMobile) {
      this.section.classList.add('desktop')
    }
    this.setPortraitOrientation(isPortrait)
    this.localize()
    this.bindControls()
    this.setTargetState(false)

    // The frame is sized to the card, so the embedder has to be told whenever
    // the layout changes.
    new ResizeObserver(() => this.reportSize()).observe(this.section)

    const prefersDarkScheme = window.matchMedia('(prefers-color-scheme: dark)')
    prefersDarkScheme.addEventListener('change', () => this.retrieveTheme())
    this.retrieveTheme()
  }

  onTargetSelected(isValid: boolean, selector: string) {
    this.rulesTextArea.value = selector
    this.setTargetState(isValid)
  }

  setMinimized(minimized: boolean) {
    clearTimeout(this.revealTimer)
    this.section.style.setProperty('visibility', 'hidden')
    this.section.classList.toggle('minimized', minimized)
    this.reportSize()
    this.revealTimer = setTimeout(() => {
      this.section.style.removeProperty('visibility')
    }, 120)
  }

  setPortraitOrientation(portrait: boolean) {
    this.section.classList.toggle('portrait', portrait)
    this.section.classList.toggle('landscape', !portrait)
  }

  private localize() {
    this.createButton.textContent = this.localization.createDisabledText
    this.root.getElementById('btn-manage')!.textContent =
      this.localization.manageText
    this.showRulesButton.textContent = this.localization.showRulesText
    this.root.getElementById('btn-quit')!.textContent =
      this.localization.quitText
  }

  private bindControls() {
    if (this.isMobile) {
      this.showRulesButton.style.display = 'none'
      ;(
        this.root.getElementById('slider-container') as HTMLElement
      ).style.display = 'none'
      this.root.getElementById('card-header')!.addEventListener('click', () => {
        this.setMinimized(true)
      })
    } else {
      this.root.getElementById('close-btn')!.addEventListener('click', () => {
        handler.quit()
      })
      this.root
        .getElementById('minimize-dlg-btn')!
        .addEventListener('click', () => {
          this.setMinimized(true)
        })
    }

    this.root
      .getElementById('desktop-min-icon-container')!
      .addEventListener('click', () => {
        this.setMinimized(false)
      })

    this.slider.addEventListener('input', () => {
      this.updateSliderFill()
      handler.setSelectorSpecificity(parseInt(this.slider.value, 10))
    })
    this.updateSliderFill()

    this.rulesTextArea.addEventListener('input', () => {
      clearTimeout(this.previewTimer)
      this.previewTimer = setTimeout(() => {
        const selector = this.rulesTextArea.value.trim()
        if (selector.length > 0) {
          handler.previewSelector(selector)
        }
      }, 700)
    })
    this.rulesTextArea.addEventListener('focus', () => {
      this.setTargetState(true)
    })

    this.createButton.addEventListener('click', () => {
      if (!this.hasTarget) {
        return
      }
      const selector = this.rulesTextArea.value.trim()
      if (selector.length > 0) {
        handler.createFilter(selector)
      }
    })

    this.root.getElementById('btn-quit')!.addEventListener('click', () => {
      handler.quit()
    })

    this.root.getElementById('btn-manage')!.addEventListener('click', () => {
      handler.manageCustomFilters()
    })

    const rulesBox = this.root.getElementById('rules-box')!
    this.showRulesButton.addEventListener('click', () => {
      const show = rulesBox.style.display !== 'block'
      rulesBox.style.display = show ? 'block' : 'none'
      this.showRulesButton.textContent = show
        ? this.localization.hideRulesText
        : this.localization.showRulesText
    })

    document.addEventListener(
      'keydown',
      (event: KeyboardEvent) => {
        if (event.isTrusted && event.key === 'Escape') {
          event.stopPropagation()
          event.preventDefault()
          handler.quit()
        }
      },
      true,
    )
  }

  private updateSliderFill() {
    const value = parseFloat(this.slider.value)
    const min = parseFloat(this.slider.min)
    const max = parseFloat(this.slider.max)
    const percentage = ((value - min) / (max - min)) * 100
    this.slider.style.setProperty('--value', `${percentage}%`)
  }

  private setTargetState(hasTarget: boolean) {
    this.hasTarget = hasTarget
    this.root.querySelectorAll('.button').forEach((element) => {
      element.classList.toggle('disabled', !hasTarget)
    })
    this.createButton.textContent = hasTarget
      ? this.localization.createEnabledText
      : this.localization.createDisabledText
    if (!this.isMobile) {
      this.section.style.setProperty('opacity', hasTarget ? '1' : '0.2')
    }
  }

  private async retrieveTheme() {
    const info = await handler.getThemeInfo().catch(() => null)
    if (info === null) {
      return
    }
    const { backgroundColor } = info
    const colorHex = `#${(backgroundColor & 0xffffff).toString(16).padStart(6, '0')}`
    this.section.style.setProperty('--theme-background-color', colorHex)
    const r = (backgroundColor >> 16) & 0xff
    const g = (backgroundColor >> 8) & 0xff
    const b = backgroundColor & 0xff
    // On the host, not the document: the document's fallback is declared on
    // `body`, which would otherwise win over anything set further up.
    ;(this.root.host as HTMLElement).style.setProperty(
      '--dynamic-color-rgb',
      `rgb(${r}, ${g}, ${b})`,
    )
  }

  private reportSize() {
    const minimized = this.section.classList.contains('minimized')
    const rect = this.section.getBoundingClientRect()
    // Only a minimized card knows its own width; otherwise the embedder picks
    // the width for the page's layout and the card just fills it. The height is
    // taken from the card's bottom edge so that whatever
    // `elementPickerCardFrameLayoutStyle` reserves above the card is included.
    handler.setCardSize(
      minimized,
      minimized ? Math.ceil(rect.width) : 0,
      Math.ceil(rect.bottom),
    )
  }
}

let card: Card | null = null

const receiver = new ElementPickerCardReceiver(new ElementPickerCardImpl())

handler
  .init(receiver.$.bindNewPipeAndPassRemote())
  .then(({ isMobile, isPortrait, localizationData }) => {
    card = new Card(
      document.getElementById('element-picker-card')!,
      isMobile,
      isPortrait,
      localizationData,
    )
  })
  // Only a card the browser itself put in a page gets its handler bound;
  // anything else that loads this document is left with a closed pipe.
  .catch(() => {})
