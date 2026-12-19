/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as React from 'react'
import Icon from '@brave/nala/react/icon'

import { SearchBox } from './search/search_box'
import { Background } from './background/background'
import { BackgroundClickRegion } from './background/background_click_region'
import { BackgroundCaption } from './background/background_caption'
import { SettingsModal, SettingsView } from './settings/settings_modal'
import { TopSites } from './top_sites/top_sites'
import { Clock } from './common/clock'
import { LazyNewsFeed } from './news/lazy_news_feed'
import { WidgetStack } from './widgets/widget_stack'
import { useSearchLayoutReady, useWidgetLayoutReady } from './app_layout_ready'
import useMediaQuery from '$web-common/useMediaQuery'

import { style, threeColumnBreakpoint, captionInlineMargin } from './app.style'
import { useCurrentBackground } from '../context/background_context'

// <if expr="enable_ai_chat">
import { useNewTabState } from '../context/new_tab_context'
import { LazyQueryBox } from './query_box/lazy_query_box'
// </if>

const threeColumnQuery = `(width > ${threeColumnBreakpoint})`

export function App() {
  const searchLayoutReady = useSearchLayoutReady()
  const widgetLayoutReady = useWidgetLayoutReady()
  const currentBackground = useCurrentBackground()

  const mainRef = React.useRef<HTMLElement>(null)
  const captionRef = React.useRef<HTMLDivElement>(null)
  const widgetsRef = React.useRef<HTMLDivElement>(null)
  const [settingsView, setSettingsView] = React.useState<SettingsView | null>(
    null,
  )

  const threeColumnWidth = useMediaQuery(threeColumnQuery)
  React.useLayoutEffect(() => {
    const main = mainRef.current
    const caption = captionRef.current
    const widgets = widgetsRef.current

    if (
      !main
      || !caption
      || !widgets
      || currentBackground?.type !== 'sponsored-image'
    ) {
      return
    }

    const logo = caption.querySelector<HTMLElement>('.sponsored-logo')
    const disclosure = caption.querySelector<HTMLElement>(
      '.new-tab-takeover-disclosure',
    )

    if (!logo) {
      return
    }

    const updatePosition = () => {
      const isRTL = getComputedStyle(main).direction === 'rtl'

      const availableSpace = isRTL
        ? main.clientWidth - widgets.offsetLeft - widgets.offsetWidth
        : widgets.offsetLeft

      const requiredSpace =
        Math.max(logo.offsetWidth, disclosure?.offsetWidth ?? 0)
        + 2 * captionInlineMargin
      // CSS anchor positioning can retain the last successful fallback after
      // resizing. Disable the fallback when the preferred position fits.
      if (
        getComputedStyle(caption).position === 'absolute'
        && availableSpace >= requiredSpace
      ) {
        caption.style.setProperty('position-try-fallbacks', 'none')
      } else {
        caption.style.removeProperty('position-try-fallbacks')
      }
    }

    const observer = new ResizeObserver(updatePosition)

    observer.observe(main)
    observer.observe(widgets)
    observer.observe(logo)

    const disclosureContainer = disclosure?.closest('div')
    if (disclosureContainer) {
      observer.observe(disclosureContainer)
    }

    updatePosition()

    return () => {
      observer.disconnect()
      caption.style.removeProperty('position-try-fallbacks')
    }
  }, [currentBackground, threeColumnWidth, widgetLayoutReady])

  React.useEffect(() => {
    const params = new URLSearchParams(location.search)
    const settingsArg = params.get('openSettings')
    if (settingsArg === null) {
      return
    }
    setSettingsView(settingsArg === 'BraveNews' ? 'news' : 'background')
    history.pushState(null, '', '/')
  }, [])

  return (
    <div data-css-scope={style.scope}>
      <Background />
      <div className='background-filter allow-background-pointer-events' />
      <main
        ref={mainRef}
        className='allow-background-pointer-events'
      >
        <button
          className='clock'
          onClick={() => setSettingsView('clock')}
        >
          <Clock />
        </button>
        <button
          className='settings'
          onClick={() => setSettingsView('background')}
        >
          <Icon name='settings' />
        </button>
        <div className='topsites-container allow-background-pointer-events'>
          <TopSites />
        </div>
        <div className='searchbox-container allow-background-pointer-events'>
          {searchLayoutReady && (
            <Search showSearchSettings={() => setSettingsView('search')} />
          )}
        </div>
        <div
          className='
          spacer
          sponsored-background-safe-area
          allow-background-pointer-events'
        >
          <BackgroundClickRegion />
        </div>
        <div
          ref={captionRef}
          className='caption-container allow-background-pointer-events'
        >
          <BackgroundCaption />
        </div>
        <div
          ref={widgetsRef}
          className='widget-container allow-background-pointer-events'
        >
          {widgetLayoutReady && (
            <>
              {threeColumnWidth ? (
                <>
                  <WidgetStack
                    name='left'
                    tabs={['stats']}
                  />
                  <WidgetStack
                    name='center'
                    tabs={['news']}
                  />
                </>
              ) : (
                <WidgetStack
                  name='left'
                  tabs={['stats', 'news']}
                />
              )}
              <WidgetStack
                name='right'
                tabs={['vpn', 'rewards', 'talk']}
              />
            </>
          )}
        </div>
      </main>
      <div className='news-container'>
        <LazyNewsFeed />
      </div>
      <SettingsModal
        isOpen={settingsView !== null}
        initialView={settingsView}
        onClose={() => setSettingsView(null)}
      />
    </div>
  )
}

function Search(props: { showSearchSettings: () => void }) {
  // <if expr="enable_ai_chat">
  const aiChatInputEnabled = useNewTabState((s) => s.aiChatInputEnabled)
  if (aiChatInputEnabled) {
    return <LazyQueryBox showSearchSettings={props.showSearchSettings} />
  }
  // </if>
  return <SearchBox showSearchSettings={props.showSearchSettings} />
}
