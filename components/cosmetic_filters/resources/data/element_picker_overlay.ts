// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Tracks the elements the user is targeting and cuts them out of the overlay's
// dimming mask. Shared by the Chromium page agent and the iOS picker.

const NSSVG = 'http://www.w3.org/2000/svg'

interface TargetRect {
  x: number
  y: number
  width: number
  height: number
}

const targetRectFromElement = (elem: Element): TargetRect => {
  const rect = elem.getBoundingClientRect()
  return {
    x: rect.left,
    y: rect.top,
    width: rect.right - rect.left,
    height: rect.bottom - rect.top,
  }
}

class Target {
  element: Element
  coord: TargetRect

  constructor(elem: Element) {
    this.element = elem
    this.coord = targetRectFromElement(this.element)
  }

  forceRecalcCoords() {
    this.coord = targetRectFromElement(this.element)
  }
}

export class ElementPickerOverlay {
  // Called with `false` once every target has left the DOM.
  onTargetsChanged: ((hasTargets: boolean) => void) | null = null

  private readonly root: ShadowRoot
  private targets: Target[] = []

  constructor(root: ShadowRoot) {
    this.root = root
  }

  // Replaces the targets with `elems`, or recomputes the current targets'
  // positions when `elems` is null, then redraws.
  update(elems: Element[] | null) {
    if (elems) {
      this.targets = elems.map((elem: Element) => new Target(elem))
    } else {
      this.targets.forEach((t) => t.forceRecalcCoords())
      // for case when element no longer in the DOM
      this.targets = this.targets.filter(
        (item) => item.coord.height !== 0 && item.coord.width !== 0,
      )
      if (this.targets.length === 0 && this.onTargetsChanged) {
        this.onTargetsChanged(false)
      }
    }

    this.highlight()
  }

  private highlight() {
    const svg = this.root.getElementById('picker-ui')
    const svgMask = this.root.getElementById('highlight-mask')
    if (!svg || !svgMask) {
      return
    }

    svg.querySelectorAll('.mask').forEach((el) => el.remove())

    const svgMaskFragment = document.createDocumentFragment()
    const svgFragment = document.createDocumentFragment()

    const createMaskElement = (): SVGRectElement => {
      const mask = document.createElementNS(NSSVG, 'rect')
      mask.classList.add('mask')
      mask.rx.baseVal.value = 10
      mask.setAttribute('px', '10px')
      mask.setAttribute('stroke-linejoin', 'round')
      return mask
    }

    for (const target of this.targets) {
      // Add the mask to the SVG definition so the dark background is removed
      const mask = createMaskElement()
      mask.x.baseVal.value = target.coord.x
      mask.y.baseVal.value = target.coord.y
      mask.width.baseVal.value = target.coord.width
      mask.height.baseVal.value = target.coord.height
      mask.rx.baseVal.value = 10
      svgMaskFragment.appendChild(mask)

      // Use the same element, but add the target class which turns the
      // target rectangle orange
      const targetingArea = mask.cloneNode(false) as SVGRectElement
      targetingArea.classList.add('target')

      svgFragment.appendChild(targetingArea)
    }
    svgMask.appendChild(svgMaskFragment)
    svg.appendChild(svgFragment)
  }
}
