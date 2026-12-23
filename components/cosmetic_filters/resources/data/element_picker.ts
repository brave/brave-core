// Copyright (c) 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import type { ElementPickerAPI } from './element_picker_api'
import { ElementPickerOverlay } from '//brave/components/cosmetic_filters/resources/data/element_picker_overlay.js'
import { selectorFromTarget } from '//brave/components/cosmetic_filters/resources/data/element_picker_selector.js'

let pickerDiv: HTMLDivElement | null = null
let styleDiv: HTMLStyleElement | null = null
let shadowRoot: ShadowRoot | null = null
let overlay: ElementPickerOverlay | null = null
let isMobile: boolean | null = null
let btnCreateEnabledText: string
let btnCreateDisabledText: string
let btnShowRulesBoxText: string
let btnHideRulesBoxText: string

// Both set by `showElementPicker()` before any of the picker UI is created.
let api: ElementPickerAPI
let template: string

// When the picker is activated, it eats all pointer events and takes up the
// entire screen. All calls to document.elementFromPoint(..) will return the
// frame. We disable pointer events for the duration of the query to get
// around this.
const elementFromFrameCoords = (x: number, y: number): Element | null => {
  if (!pickerDiv) {
    return null
  }
  pickerDiv.style.setProperty('pointer-events', 'none', 'important')
  const elem = document.elementFromPoint(x, y)
  pickerDiv.style.setProperty('pointer-events', 'auto', 'important')
  return elem
}

const elementPickerOnKeydown = (event: KeyboardEvent): void => {
  if (!event.isTrusted) {
    return
  }
  if (event.key === 'Escape') {
    event.stopPropagation()
    event.preventDefault()
    quitElementPicker()
  }
}

const elementPickerViewportChanged = (event: Event) => {
  if (!event.isTrusted) {
    return
  }
  recalculateAndSendTargets(null)
}

const quitElementPicker = () => {
  if (pickerDiv !== null) {
    document.documentElement.removeChild(pickerDiv)
  }

  // Tear down element picker listeners
  document.removeEventListener('keydown', elementPickerOnKeydown, true)
  document.removeEventListener('resize', elementPickerViewportChanged)
  document.removeEventListener('scroll', elementPickerViewportChanged)
}

const attachElementPicker = () => {
  // "src" is a web accessible resource since the URI is chrome-extension://.
  // This ensures a malicious page cannot modify the iframe contents.
  pickerDiv = document.createElement('div')
  shadowRoot = pickerDiv.attachShadow({ mode: 'closed' })

  // It's a trusted content so it's safe to use innerHTML.
  // eslint-disable-next-line no-unsanitized/property
  shadowRoot.innerHTML = template
  overlay = new ElementPickerOverlay(shadowRoot)

  const pickerCSSStyle: string = [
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
    '--dynamic-color-rgb: rgb(0, 0, 0)',
    '',
  ].join(' !important;')

  pickerDiv.setAttribute('style', pickerCSSStyle)
  document.documentElement.appendChild(pickerDiv)

  // Setup listeners to assist element picker
  document.addEventListener('keydown', elementPickerOnKeydown, true)
  window.addEventListener('resize', elementPickerViewportChanged)
  window.addEventListener('scroll', elementPickerViewportChanged)

  return shadowRoot
}

let lastHoveredElem: HTMLElement | null = null

const recalculateAndSendTargets = (elems: Element[] | null) => {
  overlay?.update(elems)
}

const hideByCssSelector = (selector: string) => {
  if (styleDiv === null) {
    styleDiv = document.createElement('style')
    document.head.appendChild(styleDiv)
  }
  styleDiv.innerText += `${selector} {display: none !important;}`
}

interface SliderOptions {
  onChange?: (value: number) => void
}

interface SliderAPI {
  getValue: () => number
  min: number
  max: number
}

const onTargetSelected = (selected: Element | null, index: number): string => {
  if (lastHoveredElem === null) {
    return ''
  }
  return selectorFromTarget(selected, index)
}

const elementPickerHoverCoordsChanged = (x: number, y: number) => {
  const elem = elementFromFrameCoords(x, y)
  if (elem instanceof HTMLElement && elem !== lastHoveredElem) {
    recalculateAndSendTargets([elem])
    lastHoveredElem = elem
  }
}

const getElementBySelector = (selector: string) => {
  let elements: Element[] | null
  const nodeList = document.querySelectorAll(selector)
  elements = nodeList.length > 0 ? Array.from(nodeList) : null
  return elements
}

const elementPickerUserSelectedTarget = (specificity: number) => {
  if (lastHoveredElem instanceof HTMLElement) {
    const selector = onTargetSelected(lastHoveredElem, specificity)
    if (selector !== '') {
      try {
        recalculateAndSendTargets(getElementBySelector(selector))
      } catch {}
    }
    return {
      isValid: selector !== '',
      selector: selector.trim(),
    }
  }
  return {
    isValid: false,
    selector: '',
  }
}

const elementPickerUserModifiedRule = (selector: string) => {
  if (selector.length > 0) {
    try {
      recalculateAndSendTargets(Array.from(document.querySelectorAll(selector)))
    } catch {}
  }
}

const setShowRulesHiddenBtnState = (
  showRulesButton: HTMLElement | null,
  show: boolean,
) => {
  if (!showRulesButton) return
  showRulesButton.textContent = show ? btnHideRulesBoxText : btnShowRulesBoxText
}

const setMinimizeState = (minimized: boolean) => {
  if (!shadowRoot) {
    return
  }
  const mainSection = shadowRoot.getElementById('main-section')
  if (mainSection) {
    mainSection.classList.toggle('minimized', minimized)
  }
}

function initSlider(
  element: HTMLElement | null,
  options: SliderOptions = {},
): SliderAPI | undefined {
  if (!element) return

  const inputElement = element as HTMLInputElement
  if (!inputElement) return

  const min = parseInt(inputElement.min ?? '1', 10)
  const max = parseInt(inputElement.max ?? '4', 10)
  const initialValue = 4

  inputElement.tabIndex = 0

  let currentValue = initialValue

  const updateSlider = (fireEvent: boolean): number => {
    const value = parseFloat(inputElement.value)
    const currMin = parseFloat(inputElement.min)
    const currMax = parseFloat(inputElement.max)

    const percentage = ((value - currMin) / (currMax - currMin)) * 100

    inputElement.style.setProperty('--value', `${percentage}%`)

    currentValue = value

    if (fireEvent && options.onChange) {
      options.onChange(currentValue)
    }
    return value
  }

  inputElement.addEventListener('input', () => updateSlider(true))

  // Initial update
  updateSlider(false)
  // Return API for external control
  return {
    getValue: () => currentValue,
    min,
    max,
  }
}

const launchElementPicker = (root: ShadowRoot) => {
  let hasSelectedTarget = false

  const btnShowRulesBox = root.getElementById('btn-show-rules-box')
  if (isMobile && btnShowRulesBox) {
    btnShowRulesBox.style.display = 'none'
  }

  if (isMobile) {
    const minimizeButton = root.getElementById('card-header')!
    minimizeButton.addEventListener('click', () => {
      setMinimizeState(true)
    })
  } else {
    const closeButton = root.getElementById('close-btn')!
    closeButton.addEventListener('click', () => {
      quitElementPicker()
    })
    const minimizeButton = root.getElementById('minimize-dlg-btn')!
    minimizeButton.addEventListener('click', () => {
      setMinimizeState(true)
    })
  }
  const maximizeButton = root.getElementById('desktop-min-icon-container')!
  maximizeButton.addEventListener('click', () => {
    setMinimizeState(false)
  })

  const sliderElement = root.getElementById('custom-slider')
  const slider = initSlider(sliderElement, {
    onChange: () => {
      dispatchSelect()
    },
  })

  // ShadowRoot has no typed event map, so the handler needs a cast here.
  root.addEventListener(
    'keydown',
    elementPickerOnKeydown as EventListener,
    true,
  )

  const svg = root.getElementById('picker-ui')!
  if (
    window.matchMedia('(pointer: fine)').matches
    && window.matchMedia('(hover: hover)').matches
  ) {
    svg.addEventListener(
      'mousemove',
      (event) => {
        if (!hasSelectedTarget) {
          elementPickerHoverCoordsChanged(event.clientX, event.clientY)
        }
        event.stopPropagation()
      },
      true,
    )
  }

  const rulesTextArea: HTMLInputElement = root.querySelector(
    '#rules-box > textarea',
  )!
  let textInputTimer: any = null
  rulesTextArea.addEventListener('input', () => {
    clearTimeout(textInputTimer)
    textInputTimer = setTimeout(() => {
      const selector = rulesTextArea.value.trim()
      if (selector.length > 0) {
        elementPickerUserModifiedRule(selector)
      }
    }, 700)
  })
  rulesTextArea.addEventListener('focus', () => {
    hasSelectedTarget = true
    togglePopup(true)
  })

  const section = root.getElementById('main-section')!
  const enableButtons = (isDisabled: boolean) => {
    const elements = root.querySelectorAll('.button')
    elements.forEach((element) => {
      if (isDisabled) {
        element.classList.add('disabled')
      } else {
        element.classList.remove('disabled')
      }
    })
  }

  if (!isMobile) {
    section.classList.add('desktop')
  }

  const togglePopup = (show: boolean) => {
    enableButtons(!show)
    if (show) {
      createButton.textContent = btnCreateEnabledText
    } else {
      createButton.textContent = btnCreateDisabledText
    }
    if (!isMobile) {
      section.style.setProperty('opacity', show ? '1' : '0.2')
    }
  }
  if (overlay) {
    overlay.onTargetsChanged = togglePopup
  }

  if (isMobile) {
    const sc = root.getElementById('slider-container') as HTMLInputElement
    sc.style.display = 'none'
  }
  const setTitleBarColor = (bgcolor: number) => {
    const section = root.host as HTMLElement
    if (section) {
      const r = (bgcolor >> 16) & 0xff
      const g = (bgcolor >> 8) & 0xff
      const b = bgcolor & 0xff
      // Must be `important` to replace the host's `!important` default; WebKit
      // won't override an important declaration with a normal one.
      section.style.setProperty(
        '--dynamic-color-rgb',
        `rgb(${r}, ${g}, ${b})`,
        'important',
      )
    }
  }
  const retrieveTheme = () => {
    api.getElementPickerThemeInfo(
      (_isDarkModeEnabled: boolean, bgcolor: number) => {
        const bgcolorMaskOut = bgcolor & 0xffffff
        const colorHex = `#${bgcolorMaskOut.toString(16).padStart(6, '0')}`
        section.style.setProperty('--theme-background-color', colorHex)
        setTitleBarColor(bgcolor)
        dispatchSelect()
      },
    )
  }
  const prefersDarkScheme = window.matchMedia('(prefers-color-scheme: dark)')
  const handleColorSchemeChange = () => {
    retrieveTheme()
  }
  prefersDarkScheme.addEventListener('change', handleColorSchemeChange)
  retrieveTheme()

  const dispatchSelect = () => {
    const { isValid, selector } = elementPickerUserSelectedTarget(
      slider?.getValue() ?? 4,
    )

    hasSelectedTarget = isValid
    togglePopup(isValid)
    rulesTextArea.value = selector
  }

  const oneClickEventHandler = (event: MouseEvent | TouchEvent) => {
    let elem: Element | null = null

    setMinimizeState(false)

    if (event instanceof MouseEvent) {
      elem = elementFromFrameCoords(event.clientX, event.clientY)
    } else if (event instanceof TouchEvent) {
      const touch = event.touches[0]
      if (touch) {
        elem = elementFromFrameCoords(touch.clientX, touch.clientY)
      }
    }

    if (elem) {
      recalculateAndSendTargets([elem])
      lastHoveredElem = elem as HTMLElement
    }

    dispatchSelect()
  }

  svg.addEventListener('click', oneClickEventHandler)

  const createButton = root.getElementById('btn-create')!
  createButton.addEventListener('click', () => {
    if (createButton.classList.contains('block-button-disabled')) {
      return
    }
    const selector = rulesTextArea.value.trim()
    if (selector.length > 0) {
      api.cosmeticFilterCreate(selector)
      hideByCssSelector(selector)
      quitElementPicker()
    }
  })

  const quitButton = root.getElementById('btn-quit')!
  quitButton.addEventListener('click', () => {
    quitElementPicker()
  })

  const manageButton = root.getElementById('btn-manage')!
  manageButton.addEventListener('click', () => {
    api.cosmeticFilterManage()
  })

  const toggleDisplay = (
    target: HTMLElement | null,
    trigger: HTMLElement | null,
  ) => {
    if (!target || !trigger) {
      return
    }
    trigger.addEventListener('click', () => {
      if (target.style.display !== 'block') {
        target.style.display = 'block'
        setShowRulesHiddenBtnState(trigger, true)
      } else {
        target.style.display = 'none'
        setShowRulesHiddenBtnState(trigger, false)
      }
    })
  }
  const rulesBox = root.getElementById('rules-box')!
  const showRulesButton = root.getElementById('btn-show-rules-box')!
  toggleDisplay(rulesBox, showRulesButton)
}

const localizeTextData = (
  root: ShadowRoot,
  btnCrDisText: string,
  btnCrEnblText: string,
  btnManageText: string,
  btnShowRulesText: string,
  btnHideRulesText: string,
  btnQuitText: string,
) => {
  btnCreateDisabledText = btnCrDisText
  btnCreateEnabledText = btnCrEnblText
  btnShowRulesBoxText = btnShowRulesText
  btnHideRulesBoxText = btnHideRulesText
  const btnCreate = root.getElementById('btn-create')
  if (btnCreate) {
    btnCreate.textContent = btnCreateDisabledText
  }
  const btnManage = root.getElementById('btn-manage')
  if (btnManage) {
    btnManage.textContent = btnManageText
  }
  const btnShowRulesBox = root.getElementById('btn-show-rules-box')
  if (btnShowRulesBox) {
    btnShowRulesBox.textContent = btnShowRulesBoxText
  }
  const btnQuit = root.getElementById('btn-quit')
  if (btnQuit) {
    btnQuit.textContent = btnQuitText
  }
}

// Opens the element picker, or un-minimizes it if it is already open. The
// platform supplies its own `ElementPickerAPI` since the browser-side
// transport differs between Chromium and WebKit.
//
// `pickerTemplate` is passed in rather than imported because this file is
// bundled by webpack for Chromium and by rollup for iOS, and the two disagree
// on how a cross-directory module path may be spelled. Only the per-platform
// entry points can name the template in a way their own bundler accepts.
export const showElementPicker = (
  platformApi: ElementPickerAPI,
  pickerTemplate: string,
) => {
  api = platformApi
  template = pickerTemplate

  if (pickerDiv !== null && document.contains(pickerDiv)) {
    // Re-opening existing picker
    setMinimizeState(false)
    return
  }

  const platform = api.getPlatform()
  isMobile = platform === 'android' || platform === 'ios'
  const root = attachElementPicker()
  api.getLocalizedTexts(
    (
      btnCreateDisabledText: string,
      btnCreateEnabledText: string,
      btnManageText: string,
      btnShowRulesBoxText: string,
      btnHideRulesBoxText: string,
      btnQuitText: string,
    ) => {
      localizeTextData(
        root,
        btnCreateDisabledText,
        btnCreateEnabledText,
        btnManageText,
        btnShowRulesBoxText,
        btnHideRulesBoxText,
        btnQuitText,
      )
      launchElementPicker(root)
    },
  )
}
