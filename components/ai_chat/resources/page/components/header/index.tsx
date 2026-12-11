/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as React from 'react'
import Icon from '@brave/nala/react/icon'
import Button from '@brave/nala/react/button'
import Label, { type Color } from '@brave/nala/react/label'
import classnames from '$web-common/classnames'
import { Conversation } from '../../../common/mojom'
import useCanStartNewConversation from '../../hooks/useCanStartNewConversation'
import FeatureButtonMenu, {
  Props as FeatureButtonMenuProps,
} from '../feature_button_menu'
import styles from './style.module.scss'
import { useAIChat, useIsSmall } from '../../state/ai_chat_context'
import { useConversation } from '../../state/conversation_context'
import { getLocale } from '$web-common/locale'
import { useActiveChat } from '../../state/active_chat_context'

type Props = FeatureButtonMenuProps & {
  startSharingConversation: () => void
}

const Logo = ({ isPremium }: { isPremium: boolean }) => (
  <div className={styles.logo}>
    <div className={styles.logoTitle}>Leo AI</div>
    {isPremium && (
      <Label
        mode='default'
        // TODO(https://github.com/brave/leo/issues/1538): Nala's Label supports
        // any color token at runtime, but its type doesn't list orange yet.
        color={'orange' as Color}
        className={styles.badgePremium}
      >
        Premium
      </Label>
    )}
  </div>
)

const getTitle = (activeConversation?: Conversation) =>
  activeConversation?.title || getLocale(S.AI_CHAT_CONVERSATION_LIST_UNTITLED)

const newChatButtonLabel = getLocale(S.CHAT_UI_NEW_CONVERSATION_BUTTON_LABEL)
const closeButtonLabel = getLocale(S.CHAT_UI_LABEL_CLOSE)
const openFullPageButtonLabel = getLocale(S.CHAT_UI_OPEN_LABEL)
const shareConversationButtonLabel = getLocale(
  S.CHAT_UI_SHARE_CONVERSATION_LABEL,
)
const showSidebarButtonLabel = getLocale(S.CHAT_UI_SHOW_SIDEBAR_BUTTON_LABEL)
const hideSidebarButtonLabel = getLocale(S.CHAT_UI_HIDE_SIDEBAR_BUTTON_LABEL)

export const ConversationHeader = React.forwardRef(function (
  props: Props,
  ref: React.Ref<HTMLDivElement>,
) {
  const aiChatContext = useAIChat()
  const conversationContext = useConversation()
  const { createNewConversation, isMainConversation, openMainConversation } =
    useActiveChat()
  const conversationState = conversationContext.api.useGetStateData()
  const isMobile = useIsSmall() && aiChatContext.isMobile

  const canStartNewConversation = useCanStartNewConversation()

  const shouldDisplayEraseAction =
    (!aiChatContext.isStandalone || isMobile) && canStartNewConversation

  const activeConversation = aiChatContext.conversations.find(
    (c: Conversation) => c.uuid === conversationContext.conversationUuid,
  )

  const conversationHistory = conversationContext.conversationHistory
  const canShareConversation =
    aiChatContext.isConversationShareEnabled
    && conversationHistory.length > 0
    && !conversationState.isRequestInProgress

  const showTitle =
    (!isMainConversation || aiChatContext.isStandalone) && !isMobile
  const canShowFullScreenButton =
    aiChatContext.isHistoryFeatureEnabled
    && !isMobile
    && !aiChatContext.isStandalone
  const isFullPage = aiChatContext.isStandalone && !isMobile
  const sidebarButtonLabel = aiChatContext.showSidebar
    ? hideSidebarButtonLabel
    : showSidebarButtonLabel

  return (
    <div
      className={classnames(styles.header, isFullPage && styles.headerFullPage)}
      ref={ref}
    >
      {isFullPage && (
        <Button
          fab
          kind='plain-faint'
          aria-label={sidebarButtonLabel}
          title={sidebarButtonLabel}
          onClick={aiChatContext.toggleSidebar}
          data-testid='toggle-sidebar-button'
        >
          <Icon
            name={
              aiChatContext.showSidebar
                ? 'browser-sidebar'
                : 'browser-sidebar-off'
            }
          />
        </Button>
      )}
      {showTitle ? (
        <div className={styles.conversationTitle}>
          {!isMainConversation && !aiChatContext.isStandalone && (
            <Button
              kind='plain-faint'
              fab
              onClick={openMainConversation}
              title={getLocale(S.AI_CHAT_GO_BACK_TO_ACTIVE_CONVERSATION_BUTTON)}
            >
              <Icon name='arrow-left' />
            </Button>
          )}
          <div
            className={styles.conversationTitleText}
            title={getTitle(activeConversation)}
          >
            {getTitle(activeConversation)}
          </div>
        </div>
      ) : isMobile && aiChatContext.isStandalone ? (
        <>
          <Button
            fab
            kind='plain-faint'
            onClick={aiChatContext.toggleSidebar}
          >
            <Icon name='hamburger-menu' />
          </Button>
          <div className={styles.logoBody}>
            <div className={styles.divider} />
            <Logo isPremium={aiChatContext.isPremiumUser} />
          </div>
        </>
      ) : (
        <Logo isPremium={aiChatContext.isPremiumUser} />
      )}
      <div className={styles.actions}>
        {aiChatContext.hasAcceptedAgreement && shouldDisplayEraseAction && (
          <Button
            fab
            kind='plain-faint'
            aria-label={newChatButtonLabel}
            title={newChatButtonLabel}
            onClick={createNewConversation}
          >
            <Icon
              name={
                aiChatContext.isHistoryFeatureEnabled ? 'edit-box' : 'erase'
              }
            />
          </Button>
        )}
        {canShowFullScreenButton && (
          <Button
            fab
            kind='plain-faint'
            aria-label={openFullPageButtonLabel}
            title={openFullPageButtonLabel}
            data-testid='open-full-page-button'
            onClick={() =>
              aiChatContext.api.uiHandler.openConversationFullPage(
                conversationContext.conversationUuid ?? '',
              )
            }
          >
            <Icon name='expand' />
          </Button>
        )}
        {aiChatContext.hasAcceptedAgreement && canShareConversation && (
          <Button
            fab
            kind='plain-faint'
            aria-label={shareConversationButtonLabel}
            title={shareConversationButtonLabel}
            onClick={props.startSharingConversation}
          >
            <Icon name='share' />
          </Button>
        )}
        {aiChatContext.hasAcceptedAgreement && (
          <FeatureButtonMenu
            setIsConversationsListOpen={props.setIsConversationsListOpen}
            manageSharedConversations={props.manageSharedConversations}
          />
        )}
        {!aiChatContext.isStandalone && (
          <Button
            fab
            kind='plain-faint'
            aria-label={closeButtonLabel}
            title={closeButtonLabel}
            className={styles.closeButton}
            data-testid='close-button'
            onClick={() => aiChatContext.api.uiHandler.closeUI()}
          >
            <Icon name='close' />
          </Button>
        )}
      </div>
    </div>
  )
})

export function NavigationHeader() {
  const aiChatContext = useAIChat()
  const { createNewConversation } = useActiveChat()

  const canStartNewConversation = useCanStartNewConversation()
  const isSmall = useIsSmall()
  const isMobile = isSmall && aiChatContext.isMobile

  return (
    <div className={classnames(styles.header, !isMobile && styles.navHeader)}>
      {isSmall ? (
        <>
          <Button
            fab
            kind='plain-faint'
            aria-label={hideSidebarButtonLabel}
            title={hideSidebarButtonLabel}
            onClick={aiChatContext.toggleSidebar}
            data-testid='close-sidebar-button'
          >
            <Icon name='close' />
          </Button>
          <div className={styles.logoBody}>
            <div className={styles.divider} />
            <Logo isPremium={aiChatContext.isPremiumUser} />
          </div>
        </>
      ) : (
        <Logo isPremium={aiChatContext.isPremiumUser} />
      )}
      <div className={styles.actions}>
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
  )
}
