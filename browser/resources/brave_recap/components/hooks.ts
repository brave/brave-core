// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'

export function prefersReducedMotion() {
  return window.matchMedia('(prefers-reduced-motion: reduce)').matches
}

export function useMediaQuery(query: string) {
  const [matches, setMatches] = React.useState(
    () => window.matchMedia(query).matches,
  )
  React.useEffect(() => {
    const list = window.matchMedia(query)
    const onChange = () => setMatches(list.matches)
    onChange()
    list.addEventListener('change', onChange)
    return () => list.removeEventListener('change', onChange)
  }, [query])
  return matches
}

// While `query` matches, zooms an element of the given size down to fit inside
// the viewport, less its parent's padding, so it keeps its layout where display
// scaling or page zoom leaves little room.
export function useFitZoom(query: string, width: number, height: number) {
  const enabled = useMediaQuery(query)
  const [element, setElement] = React.useState<HTMLElement | null>(null)
  const [zoom, setZoom] = React.useState(1)
  React.useEffect(() => {
    const parent = element?.parentElement
    if (!enabled || !parent) {
      setZoom(1)
      return
    }
    const update = () => {
      const padding = getComputedStyle(parent)
      const px = (value: string) => parseFloat(value) || 0
      const availableWidth =
        document.documentElement.clientWidth
        - px(padding.paddingLeft)
        - px(padding.paddingRight)
      const availableHeight =
        document.documentElement.clientHeight
        - px(padding.paddingTop)
        - px(padding.paddingBottom)
      setZoom(Math.min(1, availableWidth / width, availableHeight / height))
    }
    update()
    window.addEventListener('resize', update)
    return () => window.removeEventListener('resize', update)
  }, [enabled, element, width, height])
  return {
    ref: setElement,
    style: zoom < 1 ? { zoom } : undefined,
  }
}

export function usePageHidden() {
  const [hidden, setHidden] = React.useState(document.hidden)
  React.useEffect(() => {
    const onChange = () => setHidden(document.hidden)
    document.addEventListener('visibilitychange', onChange)
    return () => document.removeEventListener('visibilitychange', onChange)
  }, [])
  return hidden
}
