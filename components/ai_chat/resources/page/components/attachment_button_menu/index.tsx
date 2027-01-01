/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import * as React from 'react'
import ButtonMenu from '@brave/nala/react/buttonMenu'
import Button from '@brave/nala/react/button'
import Icon from '@brave/nala/react/icon'
import { ConversationContext } from '../../state/conversation_context'
import { AIChatContext } from '../../state/ai_chat_context'
import { shouldDisableAttachmentsButton } from '../../../common/conversation_history_utils'

// Utils
import { getLocale } from '$web-common/locale'
import { pickFiles } from '$web-common/uploadFile'

// Styles
import styles from './style.module.scss'

type Props = Pick<
  ConversationContext,
  | 'attachFiles'
  | 'getScreenshots'
  | 'conversationHistory'
  | 'associatedContentInfo'
  | 'setAttachmentsDialog'
  | 'associateDefaultContent'
  | 'unassociatedTabs'
  | 'focusInput'
>
  & Pick<AIChatContext, 'isMobile'> & {
    conversationStarted: boolean
    // When provided, shows an entry that opens a local "workspace" folder for
    // Leo's experimental workspace tools. Undefined hides the entry.
    onSelectWorkspaceFolder?: () => void
  }

// Android needs `accept` for `capture` to open the camera.
const cameraAccept =
  // <if expr="is_android">
  'image/*,application/pdf'
// <else>
undefined
// </if>

export default function AttachmentButtonMenu(props: Props) {
  const isMenuDisabled = shouldDisableAttachmentsButton(
    props.conversationHistory,
  )

  const hasAssociatedContent =
    // Screenshots are not supported on iOS.
    // <if expr="is_ios">
    false
  // <else>
  props.associatedContentInfo.length > 0
  // </if>

  return (
    <>
      <ButtonMenu positionStrategy='fixed'>
        <div
          slot='anchor-content'
          className={styles.anchor}
        >
          <Button
            fab
            kind='plain-faint'
            title={getLocale(S.AI_CHAT_LEO_ATTACHMENT_MENU_BUTTON_LABEL)}
            isDisabled={isMenuDisabled}
            data-testid='attachment-button'
          >
            <Icon name='attachment' />
          </Button>
        </div>
        <leo-menu-item
          data-testid='attach-file'
          onClick={async () => {
            const files = await pickFiles({
              multiple: true,
            })
            if (files.length > 0) {
              props.attachFiles(files)
            }
            props.focusInput()
          }}
        >
          <div className={styles.buttonContent}>
            <Icon
              className={styles.buttonIcon}
              name='upload'
            />
            {getLocale(S.AI_CHAT_UPLOAD_FILE_BUTTON_LABEL)}
          </div>
        </leo-menu-item>
        {hasAssociatedContent && (
          <leo-menu-item
            data-testid='screenshot'
            onClick={() => {
              props.getScreenshots()
              props.focusInput()
            }}
          >
            <div className={styles.buttonContent}>
              <Icon
                className={styles.buttonIcon}
                name='screenshot'
              />
              {getLocale(S.AI_CHAT_SCREENSHOT_BUTTON_LABEL)}
            </div>
          </leo-menu-item>
        )}
        {props.isMobile && (
          <leo-menu-item
            onClick={async () => {
              const files = await pickFiles({
                capture: 'environment',
                accept: cameraAccept,
              })
              if (files.length > 0) {
                props.attachFiles(files)
              }
              props.focusInput()
            }}
          >
            <div className={styles.buttonContent}>
              <Icon
                className={styles.buttonIcon}
                name='camera'
              />
              {getLocale(S.AI_CHAT_TAKE_A_PICTURE_BUTTON_LABEL)}
            </div>
          </leo-menu-item>
        )}
        {props.associateDefaultContent && (
          <leo-menu-item
            onClick={() => {
              props.associateDefaultContent?.associate()
              props.focusInput()
            }}
          >
            <div className={styles.buttonContent}>
              <img
                className={styles.favicon}
                src={`//favicon2?size=64&pageUrl=${encodeURIComponent(props.associateDefaultContent.url)}&allowGoogleServerFallback=0`}
                alt=''
              />
              {getLocale(S.AI_CHAT_CURRENT_TAB_CONTENTS_BUTTON_LABEL)}
            </div>
          </leo-menu-item>
        )}
        {props.unassociatedTabs.length > 0 && (
          <leo-menu-item
            data-testid='open-tabs'
            onClick={() => props.setAttachmentsDialog('tabs')}
          >
            <div className={styles.buttonContent}>
              <Icon
                className={styles.buttonIcon}
                name='window-tabs'
              />
              {getLocale(S.AI_CHAT_ATTACH_OPEN_TABS_BUTTON_LABEL)}
            </div>
          </leo-menu-item>
        )}
        <leo-menu-item
          data-testid='open-bookmarks'
          onClick={() => props.setAttachmentsDialog('bookmarks')}
        >
          <div className={styles.buttonContent}>
            <Icon
              className={styles.buttonIcon}
              name='window-bookmark'
            />
            {getLocale(S.AI_CHAT_ATTACH_OPEN_BOOKMARKS_BUTTON_LABEL)}
          </div>
        </leo-menu-item>
        <leo-menu-item
          data-testid='open-history'
          onClick={() => props.setAttachmentsDialog('history')}
        >
          <div className={styles.buttonContent}>
            <Icon
              className={styles.buttonIcon}
              name='history'
            />
            {getLocale(S.AI_CHAT_ATTACH_OPEN_HISTORY_BUTTON_LABEL)}
          </div>
        </leo-menu-item>
        {props.onSelectWorkspaceFolder && (
          <leo-menu-item
            data-testid='workspace-folder'
            onClick={() => {
              props.onSelectWorkspaceFolder?.()
              props.focusInput()
            }}
          >
            <div className={styles.buttonContent}>
              <Icon
                className={styles.buttonIcon}
                name='folder-code'
              />
              {getLocale(S.AI_CHAT_WORKSPACE_FOLDER_BUTTON_LABEL)}
            </div>
          </leo-menu-item>
        )}
      </ButtonMenu>
    </>
  )
}
