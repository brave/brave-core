// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import { Bookmark, MCPServer, TabData } from '../../../common/mojom'
import FilterMenu, { MatchedEntry, MatchedText } from './filter_menu'
import styles from './style.module.scss'
import * as React from 'react'
import { useExtractedQuery, matches, compareMentions } from './query'
import { useAIChat } from '../../state/ai_chat_context'
import { useConversation } from '../../state/conversation_context'
import { getLocale } from '$web-common/locale'
import { FuzzyFinder } from './fuzzy_finder'
import { makeEdit, stringifyContent } from '../input_box/editable_content'
import Icon from '@brave/nala/react/icon'
import { isMCPServerContent } from '../../../common/conversation_history_utils'
import { getConnectorOrigin } from '../connectors_modal/connector_utils'
import useAttachableConnectors, {
  useCanAttachConnectors,
} from '../../hooks/useAttachableConnectors'

type Attachment = TabData | Bookmark
// What can be mentioned: content, or one of the user's connectors.
type Mention = Attachment | MCPServer

const isConnector = (entry: Mention): entry is MCPServer => 'endpoint' in entry

function matchesQuery(query: FuzzyFinder, entry: Mention) {
  return matches(query, isConnector(entry) ? entry.name : entry.title)
}

const compareMatches = (a: MatchedEntry<Mention>, b: MatchedEntry<Mention>) =>
  compareMentions(
    { isConnector: isConnector(a.entry), match: a.match },
    { isConnector: isConnector(b.entry), match: b.match },
  )

const getType = (entry: Attachment) => {
  if ('contentId' in entry) {
    return 'tab'
  }
  if (entry instanceof Bookmark) {
    return 'bookmark'
  }
  return 'history'
}

const icon: Record<ReturnType<typeof getType>, string> = {
  tab: 'window-tab',
  history: 'history',
  bookmark: 'browser-bookmark-normal',
}

export default function TabsMenu() {
  return useCanAttachConnectors() ? <MenuWithConnectors /> : <Menu />
}

function MenuWithConnectors() {
  const connectors = useAttachableConnectors()
  return (
    <Menu
      connectors={connectors.servers}
      attachConnector={connectors.attach}
    />
  )
}

function Menu(props: {
  connectors?: MCPServer[]
  attachConnector?: (server: MCPServer) => void
}) {
  const aiChat = useAIChat()
  const conversation = useConversation()

  const query = useExtractedQuery(stringifyContent(conversation.inputText), {
    onlyAtStart: false,
    triggerCharacter: '@',
  })

  const [isOpen, setIsOpen] = React.useState(false)
  React.useEffect(() => {
    if (query !== null) {
      setIsOpen(true)
    }
  }, [query !== null])

  const handleClose = React.useCallback((isOpen: boolean) => {
    if (isOpen) return

    // Focusing the conversation frame also lands here; don't take focus back.
    if (document.activeElement instanceof HTMLIFrameElement) return

    const editor = document.querySelector<HTMLElement>('[data-editor]')
    if (!editor) return

    // If we have a trigger character, but the menu is closed make sure we remove it.
    makeEdit(editor)
      .selectRangeToTriggerChar('@')
      .ifHasSelection()
      ?.replaceSelectedRange('')

    editor?.focus()
  }, [])

  // The attached content that tabs, bookmarks and history are matched against.
  // Connectors are left out, as a connector's URL is its server's origin,
  // which a page can share.
  const pageContent = React.useMemo(
    () =>
      conversation.associatedContentInfo.filter((c) => !isMCPServerContent(c)),
    [conversation.associatedContentInfo],
  )

  const selectAttachment = React.useCallback(
    (attachment: Mention) => {
      if (isConnector(attachment)) {
        props.attachConnector?.(attachment)
      } else {
        const alreadyAttached = pageContent.find((c) =>
          'contentId' in attachment
            ? c.contentId === attachment.contentId
            : c.url.url === attachment.url.url,
        )

        if (alreadyAttached) {
          // Re-mentioning content that's already attached re-attaches its tools
          // (the browser only attaches them when the content exposes any).
          conversation.setToolsAttached(alreadyAttached, true)
        } else if ('contentId' in attachment) {
          aiChat.api.uiHandler.associateTab(
            attachment,
            conversation.conversationUuid!,
          )
        } else {
          aiChat.api.uiHandler.associateUrlContent(
            attachment.url,
            attachment.title,
            conversation.conversationUuid!,
          )
        }
      }

      const editor = document.querySelector<HTMLElement>('[data-editor]')
      if (editor) {
        makeEdit(editor)
          .selectRangeToTriggerChar('@')
          .ifHasSelection()
          ?.replaceSelectedRange(
            isConnector(attachment)
              ? {
                  id: attachment.id,
                  text: attachment.name,
                  // Only the origin, as a connector's path can hold secrets.
                  url: getConnectorOrigin(attachment.endpoint.url),
                  type: 'attachment',
                }
              : {
                  id: attachment.id.toString(),
                  text: attachment.title,
                  url: attachment.url.url,
                  type: 'attachment',
                },
          )
      }

      setIsOpen(false)
    },
    [
      aiChat,
      conversation.conversationUuid,
      pageContent,
      conversation.setToolsAttached,
      props.attachConnector,
      setIsOpen,
    ],
  )

  // Show all open tabs, including ones already associated with the
  // conversation. Re-mentioning an attached tab re-runs tool detection on the
  // browser side, re-attaching its tools when it exposes any. Bookmarks and
  // history are still de-duplicated below because re-attaching those creates
  // duplicate content instead of reusing a live tab.
  //
  // This is an owned copy of the tabs list: `distinctEntries` appends bookmarks
  // and history into it, so it must not be the shared `aiChat.tabs` array.
  const tabs = React.useMemo(() => [...aiChat.tabs], [aiChat.tabs])

  const bookmarks = aiChat.api.useGetBookmarksData()

  // Filter out content that is already associated with the conversation.
  const unselectedBookmarks = React.useMemo(
    () =>
      bookmarks.filter(
        (b) => !pageContent.some((c) => c.url.url === b.url.url),
      ),
    [bookmarks, pageContent],
  )

  const history = aiChat.api.useGetHistoryData(query ?? '', null)

  // Filter out content that is already associated with the conversation.
  const unselectedHistory = React.useMemo(
    () =>
      history.filter((h) => !pageContent.some((c) => c.url.url === h.url.url)),
    [history, pageContent],
  )

  const distinctEntries = React.useMemo(() => {
    // Note: We include all tabs, even if they're duplicated.
    const result: Attachment[] = tabs
    const seen = new Set<string>(tabs.map((t) => t.url.url))
    for (const item of unselectedBookmarks.concat(unselectedHistory)) {
      if (seen.has(item.url.url)) continue

      result.push(item)
      seen.add(item.url.url)
    }
    return result
  }, [tabs, unselectedBookmarks, unselectedHistory])

  return (
    <FilterMenu
      categories={[
        {
          category: '',
          // Connectors come first, including attached ones, as mentioning one
          // turns its tools back on.
          entries: [...(props.connectors ?? []), ...distinctEntries],
        },
      ]}
      isOpen={isOpen}
      setIsOpen={handleClose}
      query={query}
      matchesQuery={matchesQuery}
      compareMatches={compareMatches}
      header={
        <div className={styles.tabsMenuHeader}>
          {getLocale(S.CHAT_UI_ATTACHMENTS_MENU_TITLE)}
        </div>
      }
      onResultsChanged={(results) => {
        const hasMatches = results.some((result) => result.entries.length > 0)
        setIsOpen(query !== null && hasMatches)
      }}
      isFullWidth
    >
      {(item, category, match) =>
        isConnector(item) ? (
          <leo-menu-item
            class={styles.tabMenuItem}
            key={`connector-${item.id}`}
            data-testid='connector-mention'
            onClick={() => selectAttachment(item)}
          >
            <Icon name='cloud-hosting' />
            <div className={styles.tabItemInfo}>
              <MatchedText
                text={item.name}
                match={match}
              />
            </div>
          </leo-menu-item>
        ) : (
          <leo-menu-item
            class={styles.tabMenuItem}
            key={item.id.toString()}
            onClick={() => selectAttachment(item)}
          >
            <img
              src={`//favicon2?pageUrl=${encodeURIComponent(item.url.url)}`}
            />
            <div className={styles.tabItemInfo}>
              <MatchedText
                text={item.title}
                match={match}
              />
            </div>
            <Icon name={icon[getType(item)]} />
          </leo-menu-item>
        )
      }
    </FilterMenu>
  )
}
