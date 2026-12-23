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

import { style, threeColumnBreakpoint } from './app.style'

// <if expr="enable_ai_chat">
import { useNewTabState } from '../context/new_tab_context'
import { LazyQueryBox } from './query_box/lazy_query_box'
// </if>

const threeColumnQuery = `(width > ${threeColumnBreakpoint})`

export function App() {
  const searchLayoutReady = useSearchLayoutReady()
  const widgetLayoutReady = useWidgetLayoutReady()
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

    if (!main || !caption || !widgets) {
      return
    }

    let alternate = false

    const observer = new ResizeObserver(() => {
      // Changing the fallback name invalidates the cached anchor
      // position while preserving CSS fallback behavior.
      alternate = !alternate
      caption.style.setProperty(
        '--caption-position-fallback',
        alternate ? '--try-captions-above-alternate' : '--try-captions-above',
      )
    })

    observer.observe(main)
    observer.observe(widgets)

    return () => {
      observer.disconnect()
      caption.style.removeProperty('--caption-position-fallback')
    }
  }, [])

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
