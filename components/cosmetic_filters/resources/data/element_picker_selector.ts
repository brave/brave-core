// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Builds a CSS selector for the element the user picked. Shared by the
// Chromium page agent and the iOS picker, both of which run in the page.

export enum SpecificityFlags {
  Id = 1 << 0,
  Hierarchy = 1 << 1,
  Attributes = 1 << 2,
  Class = 1 << 3,
  NthOfType = 1 << 4,
}

const mostSpecificMask = 0b11111

enum Selector {
  Id,
  Class,
  Attributes,
  NthOfType,
}

interface Rule {
  type: Selector
  value: any
}

export class ElementSelectorBuilder {
  public hasId: boolean
  private readonly elem: Element
  private readonly rules: Rule[]
  private tag: string

  constructor(elem: Element) {
    this.rules = []
    this.tag = ''
    this.elem = elem
    this.hasId = false
  }

  addRule(rule: Rule): void {
    if (rule.type < Selector.Id || rule.type > Selector.NthOfType) {
      console.log(`Unexpected selector: ${rule.type}`)
      return
    }
    if (Array.isArray(rule.value) && rule.value.length === 0) {
      return
    }
    if (rule.type === Selector.Id) {
      this.hasId = true
    }
    this.rules.push(rule)
  }

  addTag(tag: string): void {
    this.tag = tag
  }

  size(): number {
    return this.rules.length
  }

  toString(mask: number = mostSpecificMask): string {
    let selector = this.tag + ''
    for (const rule of this.rules) {
      if (!(mask & SpecificityFlags.Id) && rule.type === Selector.Id) {
        continue
      }
      if (!(mask & SpecificityFlags.Class) && rule.type === Selector.Class) {
        continue
      }
      if (
        !(mask & SpecificityFlags.Attributes)
        && rule.type === Selector.Attributes
      ) {
        continue
      }
      if (
        !(mask & SpecificityFlags.NthOfType)
        && rule.type === Selector.NthOfType
      ) {
        continue
      }
      if (
        this.hasId
        && mask & SpecificityFlags.Id
        && rule.type === Selector.Class
      ) {
        continue
      }

      switch (rule.type) {
        case Selector.Id: {
          selector += '#' + rule.value
          break
        }
        case Selector.Class: {
          selector += '.' + rule.value.join('.')
          break
        }
        case Selector.Attributes: {
          for (const attribute of rule.value) {
            const sourceAttr = this.elem.getAttribute(attribute.attr)
            let op = '*='
            if (attribute.attr === sourceAttr) {
              op = '='
            } else if (attribute.attr.startsWith(sourceAttr)) {
              op = '^='
            }
            // Escape attribute and its values for CSS selector
            selector +=
              `[${CSS.escape(attribute.attr)}${op}`
              + `"${CSS.escape(attribute.value)}"]`
          }
          break
        }
        case Selector.NthOfType: {
          // NOTE: this selector is not valid without calling addTag(..)
          selector += `:nth-of-type(${rule.value})`
          break
        }
        default: {
          /* Unreachable */
        }
      }
    }
    return selector
  }
}

// We search for a CSS selector for the target element. We want the most
// specific identifiers.
export const cssSelectorFromElement = (
  elem: Element,
): ElementSelectorBuilder => {
  const builder = new ElementSelectorBuilder(elem)

  // ID
  if (
    elem.id.length > 0
    // Ensure the escaped ID is unique in the document
    // to avoid ambiguous selectors
    && document.querySelectorAll(`#${CSS.escape(elem.id)}`).length === 1
  ) {
    builder.addRule({
      type: Selector.Id,
      value: CSS.escape(elem.id),
    })
  }

  // Class names
  if (elem.classList.length > 0) {
    builder.addRule({
      type: Selector.Class,
      value: Array.from(elem.classList).map((c: string) => CSS.escape(c)),
    })
  }

  const tag = CSS.escape(elem.localName)

  // Attributes. Only try these if we have no matches.
  if (builder.size() === 0) {
    const attributes = []
    switch (tag) {
      case 'a': {
        // Get URL, removing query parameters and hash
        const url = elem.getAttribute('href')?.trim().split(/[?#]/)[0]
        if (url !== undefined && url.length > 0) {
          attributes.push({
            attr: 'href',
            value: url,
          })
        }
        break
      }
      case 'iframe': {
        const url = elem.getAttribute('src')?.trim()
        if (url !== undefined && url.length > 0) {
          attributes.push({
            attr: 'src',
            value: url.slice(0, 256),
          })
        }
        break
      }
      case 'img': {
        let data = elem.getAttribute('src')?.trim()
        if (data !== undefined && data.length > 0) {
          // https://developer.mozilla.org/en-US/docs/Web/HTTP/Basics_of_HTTP/Data_URIs
          if (data.startsWith('data:')) {
            data = data.split(',')[1]?.slice(0, 256)
          }
        }
        if (data === undefined || data.length === 0) {
          const alttext = elem.getAttribute('alt')?.trim()
          if (alttext !== undefined && alttext.length > 0) {
            attributes.push({
              attr: 'alt',
              value: alttext,
            })
          }
        } else {
          attributes.push({
            attr: 'src',
            value: data,
          })
        }
        break
      }
      default: {
        break
      }
    }
    if (attributes.length > 0) {
      builder.addRule({
        type: Selector.Attributes,
        value: attributes,
      })
    }
  }

  const querySelectorNoExcept = (
    node: Element | null,
    selector: string,
  ): Element[] => {
    if (node !== null) {
      try {
        const r = node.querySelectorAll(selector)
        return Array.from(r)
      } catch {
        /* Deliberately left empty */
      }
    }
    return []
  }

  if (
    builder.size() === 0
    || querySelectorNoExcept(elem.parentElement, builder.toString()).length > 1
  ) {
    builder.addTag(tag)
    if (
      querySelectorNoExcept(elem.parentElement, builder.toString()).length > 1
    ) {
      let index = 1
      let sibling: Element | null = elem.previousElementSibling
      while (sibling !== null) {
        if (sibling.localName === tag) {
          index++
        }
        sibling = sibling.previousElementSibling
      }
      builder.addRule({
        type: Selector.NthOfType,
        value: index,
      })
    }
  }
  return builder
}

// Returns a selector for `selected` at the given specificity slider `index`,
// or an empty string if none could be built.
export const selectorFromTarget = (
  selected: Element | null,
  index: number,
): string => {
  if (selected === null) {
    return ''
  }

  let elem: Element | null = selected
  const selectorBuilders = []
  const specificityMasks = [
    0b01101, // No DOM hierarchy, no nth-of-type
    0b11101, // No DOM hierarchy
    0b01011, // No nth-of-type, no attributes
    0b10011, // No attributes, no class names
    0b11111, // All selector rules (default)
  ]
  // Fall back to the default (all selector rules) for an out-of-range index.
  const mask: number = specificityMasks[index] ?? 0b11111

  if (mask & SpecificityFlags.Hierarchy) {
    while (elem !== null && elem !== document.body) {
      selectorBuilders.push(cssSelectorFromElement(elem))
      elem = elem.parentElement
    }
  } else {
    selectorBuilders.push(cssSelectorFromElement(selected))
  }
  // TODO: insert the body if using nth-type-of

  let i = 0
  for (; i < selectorBuilders.length; i++) {
    const b = selectorBuilders[i]
    if (!b) {
      continue
    }
    try {
      if (
        (mask & SpecificityFlags.Id && b.hasId)
        || document.querySelectorAll(b.toString(mask)).length === 1
      ) {
        break
      }
    } catch {
      continue
    }
  }
  return selectorBuilders
    .slice(0, i + 1)
    .reverse()
    .map((b) => b.toString(mask))
    .join(' > ')
}
