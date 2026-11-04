/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import Icon from '@brave/nala/react/icon'
import Button from '@brave/nala/react/button'
import Tooltip from '@brave/nala/react/tooltip'
import * as React from 'react'
import classnames from '$web-common/classnames'
import { getLocale, formatLocale } from '$web-common/locale'
import { Url } from 'gen/url/mojom/url.mojom.m.js'
import * as Mojom from '../../../common/mojom'
import { AIChatContext, useAIChat } from '../../state/ai_chat_context'
import {
  ConversationContext,
  useConversation,
  useConversationState,
} from '../../state/conversation_context'
import styles from './style.module.scss'
import AttachmentButtonMenu from '../attachment_button_menu'
import {
  AttachmentUploadItems,
  AttachmentSpinnerItem,
  AttachmentPageItem,
} from '../attachment_item'
import { ModelSelector } from '../model_selector'
import ToolsAttachments from './tools_attachments'
import usePromise from '$web-common/usePromise'
import {
  isFullPageScreenshot,
  isMCPServerContent,
  isWorkspaceContent,
} from '../../../common/conversation_history_utils'
import Editable from './editable'
import {
  appendTranscript,
  Content,
  focusAtEnd,
  stringifyContent,
} from './editable_content'
import { DictationError, useSpeechRecognition } from './use_speech_recognition'
import { useDictationLocales } from './use_dictation_locales'
import DictationRecorder from './dictation_recorder'
import DictationLocaleMenu from './dictation_locale_menu'
import DictationSetupMenu from './dictation_setup_menu'
import { useCanAttachConnectors } from '../../hooks/useAttachableConnectors'

const LEARN_MORE_CONTENT_AGENT_URL =
  'https://support.brave.app/hc/en-us/articles/41240379376909'

/**
 * @deprecated This component is no longer independent of ConversationContext
 * and AIChatContext. Use those instead.
 */
type Props = Pick<
  ConversationContext,
  | 'attachFiles'
  | 'inputText'
  | 'setInputText'
  | 'submitInputTextToAPI'
  | 'isToolsMenuOpen'
  | 'setIsToolsMenuOpen'
  | 'toolUseTaskState'
  | 'shouldDisableUserInput'
  | 'handleVoiceRecognition'
  | 'isGenerating'
  | 'handleStopGenerating'
  | 'getScreenshots'
  | 'pendingMessageFiles'
  | 'removeFile'
  | 'conversationHistory'
  | 'associatedContentInfo'
  | 'isUploadingFiles'
  | 'disassociateContent'
  | 'setToolsAttached'
  | 'associateDefaultContent'
  | 'setAttachmentsDialog'
  | 'pauseTask'
  | 'resumeTask'
  | 'stopTask'
  | 'unassociatedTabs'
  | 'handleSkillClick'
  | 'selectedSkill'
  | 'focusInput'
  | 'setPreviewUploadedFile'
>
  & Pick<
    AIChatContext,
    | 'isMobile'
    | 'isAIChatAgentProfileFeatureEnabled'
    | 'isAIChatAgentProfile'
    | 'getPluralString'
    | 'processImageFile'
    | 'processPdfFile'
    | 'processTextFile'
    | 'openAIChatAgentProfile'
    | 'skills'
  >

export interface InputBoxProps {
  context: Props
  conversationStarted: boolean
  maybeShowSoftKeyboard?: (querySubmitted: boolean) => unknown
  renderInputToggle?: () => React.ReactNode
}

/**
 * Imperative handle for `InputBox` when passed a `ref` (`forwardRef`).
 * Lets parents move focus back to the composer after actions such as picking
 * a tool from the menu.
 */
export type InputBoxHandle = {
  /** Focuses the contenteditable message field. */
  focusInput: () => void
}

function usePlaceholderText(
  attachmentsCount: number,
  conversationStarted: boolean,
  getter: AIChatContext['getPluralString'],
) {
  const { result: attachmentsPlaceholder } = usePromise(
    async () =>
      getter(S.CHAT_UI_PLACEHOLDER_ATTACHED_PAGES_LABEL, attachmentsCount),
    [attachmentsCount, getter],
  )

  if (conversationStarted) return getLocale(S.CHAT_UI_PLACEHOLDER_LABEL)

  if (attachmentsCount > 0) {
    return attachmentsPlaceholder
  }

  return getLocale(S.CHAT_UI_INITIAL_PLACEHOLDER_LABEL)
}

function useChipClassName(totalVisible: number, isStandalone: boolean) {
  return React.useMemo(() => {
    const scrollThreshold = isStandalone ? 4 : 3
    if (totalVisible >= scrollThreshold) {
      return isStandalone
        ? styles.attachmentChipScrollFullPage
        : styles.attachmentChipScrollPanel
    }
    if (totalVisible === 1) return styles.attachmentChipSingle
    if (totalVisible === 2) return styles.attachmentChipHalf
    if (totalVisible === 3 && isStandalone) return styles.attachmentChipThird
    return styles.attachmentChipHalf
  }, [totalVisible, isStandalone])
}

const dictationErrorKey: Record<DictationError, string> = {
  'unavailable': S.AI_CHAT_DICTATION_UNAVAILABLE,
  'mic-unavailable': S.AI_CHAT_DICTATION_MIC_UNAVAILABLE,
  'no-speech': S.AI_CHAT_DICTATION_NO_SPEECH,
  'failed': S.AI_CHAT_DICTATION_ERROR,
}

function getVisibleUploadCount(files: Mojom.UploadedFile[]) {
  const hasFullPage = files.some(isFullPageScreenshot)
  const nonFullPageCount = files.filter((f) => !isFullPageScreenshot(f)).length
  return nonFullPageCount + (hasFullPage ? 1 : 0)
}

function AttachmentChips(props: {
  pendingContent: Mojom.AssociatedContent[]
  pendingMessageFiles: Mojom.UploadedFile[]
  isUploadingFiles: boolean
  isStandalone: boolean
  disassociateContent: (content: Mojom.AssociatedContent) => void
  removeFile: (index: number) => void
  onPreviewFile: (file: Mojom.UploadedFile) => void
}) {
  const visibleUploadCount = getVisibleUploadCount(props.pendingMessageFiles)
  const spinnerCount = props.isUploadingFiles ? 1 : 0
  const totalVisible =
    props.pendingContent.length + visibleUploadCount + spinnerCount
  const scrollThreshold = props.isStandalone ? 4 : 3
  const shouldScroll = totalVisible >= scrollThreshold
  const chipClassName = useChipClassName(totalVisible, props.isStandalone)

  return (
    <div
      className={classnames({
        [styles.attachmentWrapper]: true,
        [styles.attachmentWrapperScroll]: shouldScroll,
      })}
    >
      {props.pendingContent.map((content) => (
        <AttachmentPageItem
          key={content.contentId}
          title={content.title}
          url={content.url.url}
          remove={() => props.disassociateContent(content)}
          className={chipClassName}
        />
      ))}
      {props.isUploadingFiles && (
        <AttachmentSpinnerItem
          title={getLocale(S.AI_CHAT_UPLOADING_FILE_LABEL)}
          className={chipClassName}
        />
      )}
      <AttachmentUploadItems
        uploadedFiles={props.pendingMessageFiles}
        remove={(index) => props.removeFile(index)}
        onPreview={props.onPreviewFile}
        chipClassName={chipClassName}
      />
    </div>
  )
}

const InputBox = React.forwardRef<InputBoxHandle, InputBoxProps>(
  function InputBox(props, ref) {
    const aiChatContext = useAIChat()
    const conversationContext = useConversation()
    const conversationState = useConversationState()
    const querySubmitted = React.useRef(false)
    const editableElementRef = React.useRef<HTMLElement | null>(null)

    const setEditableRef = (node: HTMLElement | null) => {
      editableElementRef.current = node
      if (!node) {
        return
      }
      if (props.maybeShowSoftKeyboard?.(querySubmitted.current)) {
        node.focus()
      }
    }

    React.useImperativeHandle(ref, () => ({
      focusInput: () => {
        editableElementRef.current?.focus()
      },
    }))

    const handleSubmit = () => {
      querySubmitted.current = true
      props.context.submitInputTextToAPI()
    }

    const handleStopGenerating = () => {
      props.context.handleStopGenerating()
    }

    const handleMic = () => {
      props.context.handleVoiceRecognition?.()
    }

    const setInputText = props.context.setInputText
    // The composer text when the microphone started. Each result replaces
    // only the dictated text after it.
    const dictationBaseRef = React.useRef<Content>([])
    const focusAfterDictationRef = React.useRef(false)

    const dictationLocales = useDictationLocales()

    const dictation = useSpeechRecognition(dictationLocales.selectedLocale, {
      onStart: () => {
        dictationBaseRef.current = props.context.inputText
        focusAfterDictationRef.current = true
      },
      onTranscript: (transcript, locale) => {
        setInputText(
          appendTranscript(dictationBaseRef.current, transcript, locale),
        )
      },
      onUnavailable: dictationLocales.refresh,
    })

    const handleDictationCancel = () => {
      dictation.abort()
      setInputText(dictationBaseRef.current)
    }

    // Focuses the editable, with the caret at the end, when the recorder goes
    // away.
    React.useEffect(() => {
      const editable = editableElementRef.current
      if (
        editable
        && !dictation.isRecording
        && focusAfterDictationRef.current
      ) {
        focusAfterDictationRef.current = false
        focusAtEnd(editable)
      }
    }, [dictation.isRecording])

    const handleOnKeyDown = (e: React.KeyboardEvent) => {
      // Enter belongs to the focused recorder button, and elsewhere in the
      // form, such as on a menu item, to what has focus.
      if (
        dictation.isRecording
        || !(e.target as Element).closest('[data-editor]')
      ) {
        return
      }
      if (e.key === 'Enter' && !e.shiftKey && !e.nativeEvent.isComposing) {
        if (!e.repeat) {
          props.context.submitInputTextToAPI()
        }

        e.preventDefault()
      }
    }

    const handleOnPaste = async (
      e: React.ClipboardEvent<HTMLTextAreaElement>,
    ) => {
      const clipboardData = e.clipboardData

      if (!clipboardData || clipboardData.files.length === 0) {
        return
      }

      const files = Array.from(clipboardData.files)

      if (files.length === 0) {
        return
      }

      // Prevent the default paste behavior for files
      e.preventDefault()

      props.context.attachFiles(files)
    }

    const placeholderText = usePlaceholderText(
      props.context.associatedContentInfo.filter(
        (content) => !isMCPServerContent(content),
      ).length,
      props.conversationStarted,
      props.context.getPluralString,
    )

    const { isContentAgentUserSelectable } = aiChatContext.api.useState().data
    const isContentAgentOn = conversationState.capabilitiesEnabled.includes(
      Mojom.ConversationCapability.CONTENT_AGENT,
    )
    // The button is either a per-conversation toggle or the shortcut into the
    // dedicated agent profile, never both: once the user can choose here,
    // sending them to another profile is not what they asked for.
    const showContentAgentButton =
      isContentAgentUserSelectable
      || (props.context.isAIChatAgentProfileFeatureEnabled
        && !props.context.isAIChatAgentProfile)
    const showAgentProfileIndicator =
      !isContentAgentUserSelectable
      && props.context.isAIChatAgentProfileFeatureEnabled
      && props.context.isAIChatAgentProfile

    const handleContentAgentToggle = () => {
      if (isContentAgentUserSelectable) {
        conversationContext.api.conversationHandler.setContentAgentChosen(
          !conversationState.isContentAgentChosen,
        )
        return
      }
      props.context.openAIChatAgentProfile()
    }

    const showUploadedFiles =
      props.context.pendingMessageFiles.length > 0
      || props.context.isUploadingFiles

    // An MCP server is only there for its tools, so it's shown only with them.
    const pendingContent = props.context.associatedContentInfo.filter(
      (c) => !c.conversationTurnUuid && !isMCPServerContent(c),
    )
    // Tools chips are shown for any content with tools attached, even content
    // that has already been committed to a conversation turn. Hide entirely if
    // the current model doesn't support tools. Workspaces are never shown:
    // they're created without a permission prompt, so there's nothing useful
    // for the user to see or remove here.
    const modelSupportsTools =
      conversationContext.currentModel?.supportsTools ?? false
    const canAttachConnectors = useCanAttachConnectors()
    const toolsContent = modelSupportsTools
      ? props.context.associatedContentInfo.filter(
          (c) => c.toolsAttached && !isWorkspaceContent(c),
        )
      : []
    const showTaskStateActions =
      isContentAgentOn
      && props.context.toolUseTaskState !== Mojom.TaskState.kNone
      && props.context.toolUseTaskState !== Mojom.TaskState.kStopped
    const isSendButtonDisabled =
      props.context.shouldDisableUserInput
      || stringifyContent(props.context.inputText) === ''

    const handleLearnMoreClicked = React.useCallback(() => {
      const mojomUrl = new Url()
      mojomUrl.url = LEARN_MORE_CONTENT_AGENT_URL
      aiChatContext.api.uiHandler.openURL(mojomUrl)
    }, [aiChatContext.api.uiHandler])

    return (
      <form
        className={styles.form}
        onKeyDownCapture={handleOnKeyDown}
      >
        {isContentAgentOn && !props.conversationStarted && (
          <div className={styles.contentAgentWarning}>
            <div className={styles.contentAgentWarningIcon}>
              <Icon name='leo-cursor-filled' />
            </div>
            <div className={styles.contentAgentWarningText}>
              {formatLocale(S.CHAT_UI_CONTENT_AGENT_WARNING_TEXT, {
                $1: (content) => (
                  <a
                    // While we preventDefault onClick, we still need to pass
                    // the href here so we can show link preview.
                    href={LEARN_MORE_CONTENT_AGENT_URL}
                    className={styles.learnMoreLink}
                    onClick={(e) => {
                      e.preventDefault()
                      handleLearnMoreClicked()
                    }}
                  >
                    {content}
                  </a>
                ),
              })}
            </div>
          </div>
        )}

        {showTaskStateActions && (
          <div
            className={styles.taskStateActions}
            data-testid='task-state-actions'
          >
            {props.context.toolUseTaskState === Mojom.TaskState.kPaused && (
              <Button
                size='medium'
                kind='outline'
                onClick={props.context.resumeTask}
                title={getLocale(S.CHAT_UI_RESUME_TASK_BUTTON_LABEL)}
              >
                <Icon
                  slot='icon-before'
                  name='play-circle'
                />
                <span data-testid='resume-task-button'>
                  {getLocale(S.CHAT_UI_RESUME_TASK_BUTTON_LABEL)}
                </span>
              </Button>
            )}

            {props.context.toolUseTaskState === Mojom.TaskState.kRunning && (
              <Button
                kind='outline'
                onClick={props.context.pauseTask}
                title={getLocale(S.CHAT_UI_PAUSE_TASK_BUTTON_LABEL)}
              >
                <Icon
                  slot='icon-before'
                  name='pause-circle'
                />
                <span data-testid='pause-task-button'>
                  {getLocale(S.CHAT_UI_PAUSE_TASK_BUTTON_LABEL)}
                </span>
              </Button>
            )}

            <Button
              kind='outline'
              onClick={props.context.stopTask}
              title={getLocale(S.CHAT_UI_STOP_TASK_BUTTON_LABEL)}
              className={styles.taskStateActionButtonStop}
            >
              <Icon
                slot='icon-before'
                name='stop-circle'
              />
              <span data-testid='stop-task-button'>
                {getLocale(S.CHAT_UI_STOP_TASK_BUTTON_LABEL)}
              </span>
            </Button>
          </div>
        )}

        <ToolsAttachments
          toolsContent={toolsContent}
          setToolsAttached={props.context.setToolsAttached}
          disassociateContent={props.context.disassociateContent}
        />
        <div className={styles.inputBody}>
          {(showUploadedFiles || pendingContent.length > 0) && (
            <AttachmentChips
              pendingContent={props.context.isGenerating ? [] : pendingContent}
              pendingMessageFiles={props.context.pendingMessageFiles}
              isUploadingFiles={props.context.isUploadingFiles}
              isStandalone={!!aiChatContext.isStandalone}
              disassociateContent={props.context.disassociateContent}
              removeFile={props.context.removeFile}
              onPreviewFile={props.context.setPreviewUploadedFile}
            />
          )}
          {dictation.isRecording ? (
            <DictationRecorder
              isFinishing={dictation.isFinishing}
              onCancel={handleDictationCancel}
              onDone={dictation.stop}
            />
          ) : (
            <Editable
              ref={setEditableRef}
              placeholder={placeholderText}
              content={props.context.inputText}
              onContentChange={(e) => {
                props.context.setInputText(e)
              }}
              onPaste={handleOnPaste}
            />
          )}
          {dictation.error && (
            <div
              className={styles.dictationError}
              role='alert'
              data-testid='web-speech-dictation-error'
            >
              {getLocale(dictationErrorKey[dictation.error])}
            </div>
          )}
          <div
            className={styles.toolsContainer}
            hidden={dictation.isRecording}
          >
            <div className={styles.tools}>
              <Button
                fab
                kind='plain-faint'
                onClick={(e) => {
                  e.preventDefault()
                  e.stopPropagation()
                  props.context.setIsToolsMenuOpen(
                    !props.context.isToolsMenuOpen,
                  )
                }}
                title={getLocale(S.AI_CHAT_LEO_TOOLS_BUTTON_LABEL)}
                data-testid='quick-action-button'
              >
                <Icon
                  className={classnames({
                    [styles.slashIconActive]: props.context.isToolsMenuOpen,
                  })}
                  name='slash'
                />
              </Button>
              <AttachmentButtonMenu
                attachFiles={props.context.attachFiles}
                getScreenshots={props.context.getScreenshots}
                conversationHistory={props.context.conversationHistory}
                associatedContentInfo={props.context.associatedContentInfo}
                associateDefaultContent={props.context.associateDefaultContent}
                conversationStarted={props.conversationStarted}
                isMobile={props.context.isMobile}
                unassociatedTabs={props.context.unassociatedTabs}
                setAttachmentsDialog={props.context.setAttachmentsDialog}
                focusInput={props.context.focusInput}
                onSelectWorkspaceFolder={
                  aiChatContext.isWorkspaceNativeDirectoriesEnabled
                  && modelSupportsTools
                  && conversationState.conversationUuid
                    ? () => {
                        aiChatContext.api.uiHandler
                          .showWorkspaceFolderPicker(
                            conversationState.conversationUuid!,
                          )
                          .then(({ selectedPath }) => {
                            if (selectedPath) {
                              console.info(
                                'Leo workspace folder set:',
                                selectedPath,
                              )
                            }
                          })
                      }
                    : undefined
                }
                canAttachConnectors={canAttachConnectors}
              />
              {/* Android and iOS send the speech as a message. Desktop
                  dictates into the input box. */}
              {(props.context.isMobile || dictationLocales.selectedLocale) && (
                <div className={styles.dictationButtons}>
                  <Button
                    fab
                    kind='plain-faint'
                    onClick={
                      props.context.isMobile ? handleMic : dictation.start
                    }
                    isDisabled={props.context.shouldDisableUserInput}
                    isLoading={dictation.phase === 'starting'}
                    title={getLocale(S.AI_CHAT_USE_MICROPHONE_BUTTON_LABEL)}
                    data-testid='mic-button'
                  >
                    <Icon name='microphone' />
                  </Button>
                  {(dictationLocales.locales.length > 1
                    || dictationLocales.canDownloadMoreLocales) && (
                    <DictationLocaleMenu
                      locales={dictationLocales.locales}
                      selectedLocale={dictationLocales.selectedLocale}
                      canDownloadMoreLocales={
                        dictationLocales.canDownloadMoreLocales
                      }
                      isDisabled={props.context.shouldDisableUserInput}
                      onSelect={dictationLocales.selectLocale}
                      onOpenSettings={dictationLocales.openSettings}
                    />
                  )}
                </div>
              )}
              {!dictationLocales.selectedLocale
                && dictationLocales.canDownloadMoreLocales && (
                  <DictationSetupMenu
                    isDisabled={props.context.shouldDisableUserInput}
                    onOpenSettings={dictationLocales.openSettings}
                  />
                )}
              {showContentAgentButton && (
                <Button
                  fab
                  kind='plain-faint'
                  onClick={handleContentAgentToggle}
                  title={getLocale(S.CHAT_UI_AI_BROWSING_TOGGLE_BUTTON_LABEL)}
                  data-testid='content-agent-button'
                >
                  <Icon
                    className={classnames({
                      [styles.contentAgentButtonEnabled]:
                        conversationState.isContentAgentChosen,
                    })}
                    name='leo-cursor'
                  />
                </Button>
              )}
              {showAgentProfileIndicator && (
                <div data-testid='agent-profile-tooltip'>
                  <Tooltip
                    text={getLocale(
                      S.CHAT_UI_CONTENT_AGENT_PROFILE_BUTTON_LABEL,
                    )}
                  >
                    <Icon
                      className={styles.contentAgentButtonEnabled}
                      name='leo-cursor'
                    />
                  </Tooltip>
                </div>
              )}
            </div>
            <div className={styles.modelSelectorAndSendButton}>
              <ModelSelector />
              {props.renderInputToggle?.()}
              {props.context.isGenerating ? (
                <Button
                  fab
                  kind='filled'
                  className={classnames({
                    [styles.button]: true,
                    [styles.streamingButton]: true,
                  })}
                  onClick={handleStopGenerating}
                  title={getLocale(S.CHAT_UI_STOP_GENERATION_BUTTON_LABEL)}
                  data-testid='stop-generation-button'
                >
                  <Icon
                    name='stop-circle'
                    className={styles.streamingIcon}
                  />
                </Button>
              ) : (
                <Button
                  fab
                  kind='filled'
                  className={classnames({
                    [styles.button]: true,
                    [styles.sendButtonDisabled]: isSendButtonDisabled,
                  })}
                  onClick={handleSubmit}
                  disabled={isSendButtonDisabled}
                  title={getLocale(S.CHAT_UI_SEND_CHAT_BUTTON_LABEL)}
                  data-testid='leo-submit-button'
                >
                  <Icon
                    className={classnames({
                      [styles.sendIconDisabled]: isSendButtonDisabled,
                    })}
                    name='arrow-up'
                  />
                </Button>
              )}
            </div>
          </div>
        </div>
      </form>
    )
  },
)

export default InputBox
