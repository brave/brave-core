/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as React from 'react'
import Button from '@brave/nala/react/button'
import Icon from '@brave/nala/react/icon'
import classNames from '$web-common/classnames'
import { getLocale } from '$web-common/locale'
import useCanStartNewConversation from '../../hooks/useCanStartNewConversation'
import { useAIChat, useIsSmall } from '../../state/ai_chat_context'
import ConversationsList from '../conversations_list'
import { NavigationHeader } from '../header'
import Main from '../main'
import styles from './style.module.scss'
import { useActiveChat } from '../../state/active_chat_context'

export default function FullScreen() {
  const aiChatContext = useAIChat()
  const { createNewConversation } = useActiveChat()

  const asideRef = React.useRef<HTMLElement | null>(null)
  const isSmall = useIsSmall()
  const canStartNewConversation = useCanStartNewConversation()

  // Enable CSS transitions after the first paint to avoid animating on mount
  const [isAnimated, setIsAnimated] = React.useState(false)
  React.useEffect(() => {
    const frame = requestAnimationFrame(() => setIsAnimated(true))
    return () => cancelAnimationFrame(frame)
  }, [])

  // When editing a conversation title, ensure the sidebar is open
  React.useEffect(() => {
    if (aiChatContext.editingConversationId && !aiChatContext.showSidebar) {
      aiChatContext.toggleSidebar()
    }
  }, [aiChatContext.editingConversationId])

  // On iOS, close the sidebar when the delete-conversation dialog opens.
  // The sidebar overlaps the dialog and intercepts touch events, requiring
  // a double-tap to reach buttons inside a dialog. Uses toggleSidebar()
  // so showSidebar stays in sync with the visual state.
  // <if expr="is_ios">
  React.useEffect(() => {
    if (aiChatContext.deletingConversationId && aiChatContext.showSidebar) {
      aiChatContext.toggleSidebar()
    }
  }, [aiChatContext.deletingConversationId])
  // </if>

  React.useEffect(() => {
    // We've just changed to small and the sidebar was open, so close it
    if (isSmall && aiChatContext.showSidebar) {
      aiChatContext.toggleSidebar()
    }

    // We've just changed to big and the sidebar was closed, so open it
    if (!isSmall && !aiChatContext.showSidebar) {
      aiChatContext.toggleSidebar()
    }
  }, [isSmall])

  // Add handlers for closing the sidebar overlay on outside click, blur, or
  // Escape.
  React.useEffect(() => {
    if (!aiChatContext.showSidebar || !isSmall) return
    const handleClick = (e: MouseEvent) => {
      const path = e.composedPath()
      // On iOS, the one-tap fix dispatches synthetic clicks at (0,0).
      // Without this guard, those clicks land outside the sidebar and
      // this handler calls stopPropagation, preventing the click from
      // reaching buttons inside a dialog (e.g. delete confirmation).
      // <if expr="is_ios">
      if (
        path.some((n) => n instanceof Element && n.tagName === 'LEO-DIALOG')
      ) {
        return
      }
      // </if>
      if (!path.includes(asideRef.current!)) {
        aiChatContext.toggleSidebar()
        e.stopPropagation()
      }
    }

    // When the window loses focus (i.e. from iframe click) we should close the side bar.
    const handleBlur = () => {
      aiChatContext.toggleSidebar()
    }

    const handleKeyDown = (e: KeyboardEvent) => {
      if (e.key !== 'Escape' || e.defaultPrevented) return
      if (
        aiChatContext.editingConversationId
        || aiChatContext.deletingConversationId
      ) {
        return
      }
      const hasOpenMenu = Array.from(
        asideRef.current?.querySelectorAll<HTMLElement & { isOpen?: boolean }>(
          'leo-buttonmenu',
        ) ?? [],
      ).some((menu) => menu.isOpen)
      if (hasOpenMenu) return
      aiChatContext.toggleSidebar()
    }

    document.addEventListener('click', handleClick, { capture: true })
    document.addEventListener('keydown', handleKeyDown)
    window.addEventListener('blur', handleBlur)
    return () => {
      document.removeEventListener('click', handleClick, { capture: true })
      document.removeEventListener('keydown', handleKeyDown)
      window.removeEventListener('blur', handleBlur)
    }
  }, [
    aiChatContext.showSidebar,
    isSmall,
    aiChatContext.editingConversationId,
    aiChatContext.deletingConversationId,
  ])

  // Focus the conversation filter once the sidebar has opened from the
  // collapsed rail's search button.
  const [shouldFocusFilter, setShouldFocusFilter] = React.useState(false)
  React.useEffect(() => {
    if (!shouldFocusFilter || !aiChatContext.showSidebar) return
    const frame = requestAnimationFrame(() => {
      asideRef.current?.querySelector<HTMLElement>('leo-input')?.focus()
      setShouldFocusFilter(false)
    })
    return () => cancelAnimationFrame(frame)
  }, [shouldFocusFilter, aiChatContext.showSidebar])

  const openSidebarAndFocusFilter = () => {
    setShouldFocusFilter(true)
    if (!aiChatContext.showSidebar) {
      aiChatContext.toggleSidebar()
    }
  }

  const newChatButtonLabel = getLocale(S.CHAT_UI_NEW_CONVERSATION_BUTTON_LABEL)
  const searchButtonLabel = getLocale(
    S.AI_CHAT_CONVERSATION_LIST_FILTER_PLACEHOLDER,
  )
  const hasConversationHistory = aiChatContext.conversations.some(
    (c) => !c.temporary && c.hasContent,
  )
  const showCollapsedRail =
    !aiChatContext.showSidebar && (!aiChatContext.isMobile || !isSmall)

  return (
    <div
      className={classNames(
        styles.fullscreen,
        aiChatContext.isMobile && isSmall && styles.mobile,
      )}
      data-testid='full-page'
    >
      {isSmall && (
        <div
          className={classNames(
            styles.scrim,
            aiChatContext.showSidebar && styles.open,
            isAnimated && styles.animated,
          )}
          data-testid='sidebar-scrim'
        />
      )}
      <div className={styles.left}>
        {showCollapsedRail && (
          <div
            className={styles.rail}
            data-testid='collapsed-sidebar'
          >
            <Icon
              className={styles.railLogo}
              name='social-leo-favicon-fullheight-color'
            />
            <div className={styles.railActions}>
              {hasConversationHistory && (
                <Button
                  fab
                  kind='plain-faint'
                  aria-label={searchButtonLabel}
                  title={searchButtonLabel}
                  onClick={openSidebarAndFocusFilter}
                  data-testid='collapsed-sidebar-search-button'
                >
                  <Icon name='search' />
                </Button>
              )}
              {canStartNewConversation && (
                <Button
                  fab
                  kind='plain-faint'
                  aria-label={newChatButtonLabel}
                  title={newChatButtonLabel}
                  onClick={createNewConversation}
                  data-testid='new-chat-button'
                >
                  <Icon name='edit-box' />
                </Button>
              )}
            </div>
          </div>
        )}
        <aside
          ref={asideRef}
          className={classNames(
            styles.aside,
            aiChatContext.showSidebar && styles.open,
            isAnimated && styles.animated,
          )}
        >
          <div className={styles.nav}>
            <NavigationHeader />
            <ConversationsList
              setIsConversationsListOpen={(open) => {
                if (!open && aiChatContext.showSidebar && isSmall) {
                  aiChatContext.toggleSidebar()
                }
              }}
            />
          </div>
        </aside>
      </div>
      <div className={styles.content}>
        <Main />
      </div>
    </div>
  )
}
