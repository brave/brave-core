// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import * as React from 'react'
import { showAlert } from '@brave/nala/react/alertCenter'
import generateReactContext from '$web-common/api/react_api'
import { getLocale } from '$web-common/locale'
import {
  isFullPageScreenshot,
  isMCPServerContent,
  isWorkspaceContent,
  attachUploadedFilesWithLimits,
} from '../../common/conversation_history_utils'
import * as Mojom from '../../common/mojom'
import type { WorkspaceFileInfo } from '../components/workspace_file_lightbox'
import { useIsDragging } from '../hooks/useIsDragging'
import { isLeoModel } from '../model_utils'
import { SelectedChatDetails } from './active_chat_context'
import useSendFeedback, { SendFeedbackState } from './useSendFeedback'
import { useAIChat } from './ai_chat_context'
import {
  Content,
  makeEdit,
  stringifyContent,
} from '../components/input_box/editable_content'

export type UploadedImageData = Mojom.UploadedFile

// Each instance of ConversationContext should be provided with an API interface
// connected to the relevant API endpoints.
export type ConversationContextProps = SelectedChatDetails & {
  isNTPWidget?: boolean
  // When non-null, entries submitted from this context are added to the given
  // thread rather than the root conversation.
  threadUuid: string | null
}

//
// Given the provided conversation API connection, provides neccessary
// react state so a conversation's UI can render.
//
export function useProvideConversationContext(props: ConversationContextProps) {
  const [inputText, setInputText] = React.useState<Content>([])
  const [attachmentsDialog, setAttachmentsDialog] = React.useState<
    'tabs' | 'bookmarks' | 'history' | null
  >(null)
  const [selectedActionType, setSelectedActionType] =
    React.useState<Mojom.ActionType>()
  const [selectedSkill, setSelectedSkill] = React.useState<Mojom.Skill>()
  const [isToolsMenuOpen, setIsToolsMenuOpen] = React.useState(false)
  const [pendingMessageFiles, setPendingMessageFiles] = React.useState<
    Mojom.UploadedFile[]
  >([])

  // Returns focus to the message composer after interactions elsewhere
  // (removing attachments, selecting a model or tab, etc.) that would otherwise
  // drop focus to the document, forcing the user to click the input again
  // before typing.
  const focusInput = React.useCallback(() => {
    // Defer until the interaction that triggered this (e.g. a closing Leo menu
    // or dialog relinquishing focus) has settled, otherwise focus bounces back
    // to <body>.
    requestAnimationFrame(() =>
      document.querySelector<HTMLElement>('[data-editor]')?.focus(),
    )
  }, [])

  // Drag state handlers
  const [isDragActive, setDragActive] = React.useState(false)
  const [isDragOver, setDragOver] = React.useState(false)
  const clearDragState = () => {
    setDragActive(false)
    setDragOver(false)
  }
  // Document-level and iframe drag handling
  useIsDragging({
    setDragActive,
    setDragOver,
    clearDragState,
    threadUuid: props.threadUuid,
  })

  const aiChat = useAIChat()

  const { api } = props
  const conversationHistory = api.useGetConversationHistoryData()
  const { getStateData: conversationState } = api.useGetState()

  const sendFeedbackState = useSendFeedback(api, !!props.threadUuid)
  const { tabsData } = aiChat.api.useTabs()

  const unassociatedTabs = React.useMemo(() => {
    return (
      tabsData?.filter(
        (t) =>
          !conversationState.associatedContent.find(
            (c) => c.contentId === t.contentId,
          )?.conversationTurnUuid,
      ) ?? []
    )
  }, [tabsData, conversationState.associatedContent])

  // If there are no unassociated tabs, hide the attachments picker. This
  // happens when the last available tab is attached from the picker, so return
  // focus to the composer just as closing it manually would.
  React.useEffect(() => {
    if (unassociatedTabs.length === 0 && attachmentsDialog === 'tabs') {
      setAttachmentsDialog(null)
      focusInput()
    }
  }, [unassociatedTabs, attachmentsDialog, focusInput])

  const [
    hasDismissedLongConversationInfo,
    setHasDismissedLongConversationInfo,
  ] = React.useState<boolean>(false)

  // Some conversation (or profile) types might have different model
  // availability.
  const availableModels = React.useMemo(() => {
    return aiChat.isAIChatAgentProfileFeatureEnabled
      && aiChat.isAIChatAgentProfile
      ? conversationState.allModels.filter((m) =>
          m.supportedCapabilities.includes(
            Mojom.ConversationCapability.CONTENT_AGENT,
          ),
        )
      : conversationState.allModels
  }, [
    conversationState.allModels,
    aiChat.isAIChatAgentProfileFeatureEnabled,
    aiChat.isAIChatAgentProfile,
  ])

  const currentModel = React.useMemo(() => {
    if (
      conversationState.currentModelKey
      && conversationState.allModels.length
    ) {
      return conversationState.allModels.find(
        (m) => m.key === conversationState.currentModelKey,
      )
    }
    return undefined
  }, [conversationState.currentModelKey, conversationState.allModels])

  const userDefaultModel = React.useMemo(() => {
    return conversationState.allModels.find(
      (m) => m.key === conversationState.defaultModelKey,
    )
  }, [conversationState.allModels, conversationState.defaultModelKey])

  // The vision model offered while a submission waits for the user to decide
  // whether to switch to it.
  const visionModelSwitchModel = React.useMemo(() => {
    if (!conversationState.visionModelSwitchKey) {
      return undefined
    }
    return conversationState.allModels.find(
      (m) => m.key === conversationState.visionModelSwitchKey,
    )
  }, [conversationState.allModels, conversationState.visionModelSwitchKey])

  const shouldShowLongConversationInfo = React.useMemo<boolean>(() => {
    if (!conversationHistory || !currentModel) {
      return false
    }

    const chatHistoryCharTotal = conversationHistory.reduce(
      (charCount, curr) => charCount + curr.text.length,
      0,
    )

    const options =
      currentModel.options.leoModelOptions
      || currentModel.options.customModelOptions

    if (!options) {
      // We know this can't happen because options is a union, but someone might
      // have added an additional type to the union that we haven't accounted for.
      console.warn(
        'No options found for current model - was a new variant added to the union?',
        { currentModel },
      )
      return false
    }

    let totalCharLimit = 0

    totalCharLimit += options.longConversationWarningCharacterLimit ?? 0
    if (
      conversationState.associatedContent.some((c) => !isMCPServerContent(c))
    ) {
      totalCharLimit += options.maxAssociatedContentLength ?? 0
    }

    return (
      !hasDismissedLongConversationInfo
      && chatHistoryCharTotal >= totalCharLimit
    )
  }, [
    conversationHistory,
    currentModel,
    hasDismissedLongConversationInfo,
    conversationState.associatedContent,
  ])

  const apiHasError = conversationState.error !== Mojom.APIError.None
  const shouldDisableUserInput = !!(
    apiHasError
    || conversationState.isRequestInProgress
    || (!aiChat.isPremiumUser
      && currentModel?.options.leoModelOptions?.access
        === Mojom.ModelAccess.PREMIUM)
  )
  const isCurrentModelLeo =
    currentModel !== undefined && isLeoModel(currentModel)

  const resetSelectedActionType = () => {
    setSelectedActionType(undefined)
    focusInput()
  }

  React.useEffect(() => {
    try {
      aiChat.api.metrics.onQuickActionStatusChange(!!selectedActionType)
    } catch (e) {}
  }, [selectedActionType, aiChat.api])

  const handleActionTypeClick = (
    actionType: Mojom.ActionType,
    label: string,
  ) => {
    // Render the action as an inline chip in the input, the same way skills are
    // rendered. Call makeEdit first before setting the selected action to
    // prevent a race condition where the input text is not updated before the
    // action is set.
    makeEdit(document.querySelector('[data-editor="true"]')!)
      .selectRangeToTriggerChar('/')
      .replaceSelectedRange({
        type: 'action',
        id: String(actionType),
        text: `/${label.toLowerCase()}`,
      })

    setSelectedActionType(actionType)
    setSelectedSkill(undefined)
    setIsToolsMenuOpen(false)
  }

  const handleSkillClick = (skill: Mojom.Skill) => {
    // Call makeEdit first before setting the selected skill to prevent
    // race condition where the input text is not updated before the skill is set.
    makeEdit(document.querySelector('[data-editor="true"]')!)
      .selectRangeToTriggerChar('/')
      .replaceSelectedRange({
        type: 'skill',
        id: skill.shortcut,
        text: `/${skill.shortcut}`,
      })

    setSelectedActionType(undefined)
    setSelectedSkill(skill)
    setIsToolsMenuOpen(false)
  }

  const handleSkillEdit = (skill: Mojom.Skill) => {
    // Close tools menu and open skill dialog in edit mode
    setIsToolsMenuOpen(false)

    // Open dialog with existing skill data for editing
    aiChat.setSkillDialog(skill)
  }

  const submitInputTextToAPI = () => {
    if (stringifyContent(inputText) === '') return
    if (shouldDisableUserInput) return

    if (!aiChat.isStorageNoticeDismissed && aiChat.hasAcceptedAgreement) {
      // Submitting a conversation entry manually, after opt-in,
      // means the storage notice can be dismissed.
      aiChat.dismissStorageNotice()
    }

    if (props.isNTPWidget) {
      aiChat.api.metrics.onSendingPromptWithNTP()
    } else if (aiChat.isStandalone) {
      aiChat.api.metrics.onSendingPromptWithFullPage()
    }

    if (selectedSkill) {
      api.conversationHandler.submitHumanConversationEntryWithSkill(
        stringifyContent(inputText),
        selectedSkill.id,
        pendingMessageFiles,
        null,
      )
    } else if (selectedActionType) {
      // The action's inline chip is a UI affordance only - the prompt is
      // resolved from the action type on the browser side, so exclude the chip
      // from the submitted text.
      const actionInput = inputText.filter(
        (content) => typeof content === 'string' || content.type !== 'action',
      )
      api.conversationHandler.submitHumanConversationEntryWithAction(
        stringifyContent(actionInput),
        selectedActionType,
        null,
      )
    } else {
      api.conversationHandler.submitHumanConversationEntry(
        stringifyContent(inputText),
        pendingMessageFiles,
        null,
      )
    }

    setInputText([])
    setPendingMessageFiles([])
    setSelectedSkill(undefined)

    resetSelectedActionType()
  }

  const disassociateContent = (
    content: Mojom.AssociatedContent,
    options: { keepFocus?: boolean } = {},
  ) => {
    aiChat.api.uiHandler.disassociateContent(
      content,
      conversationState.conversationUuid,
    )

    // If the attachment was removed then remove any references to it in the
    // input text. Connectors can share an origin, so are found by their id.
    const matchingRef = inputText.findIndex(
      (c) =>
        typeof c !== 'string'
        && c.type === 'attachment'
        && (content.mcpServer
          ? c.id === content.mcpServer.serverId
          : c.url === content.url.url),
    )
    if (matchingRef !== -1) {
      setInputText(inputText.filter((c, i) => i !== matchingRef))
    }

    // Removing an attachment chip shouldn't steal focus from the composer.
    // Callers that keep focus elsewhere, such as an open menu, opt out.
    if (!options.keepFocus) {
      focusInput()
    }
  }

  const setToolsAttached = (
    content: Mojom.AssociatedContent,
    toolsAttached: boolean,
  ) => {
    api.conversationHandler.setToolsAttached(content, toolsAttached)
  }

  // In global panel always mode (not standalone, not tab-associated), the
  // page handler no longer manages content associations directly. When the
  // active tab or page changes, clear staged content and attach the new tab.
  const prevDefaultTabContentIdRef = React.useRef<number | undefined>(undefined)
  React.useEffect(() => {
    if (!conversationState.conversationUuid) return
    if (!props.isMainConversation || !aiChat.isGlobalPanel) {
      return
    }

    const prevContentId = prevDefaultTabContentIdRef.current
    const newContentId = aiChat.defaultTabContentId
    if (prevContentId === newContentId) return

    // Clear all staged content (not yet committed to a conversation turn).
    // Workspaces and MCP servers belong to the conversation, not the tab.
    for (const content of conversationState.associatedContent.filter(
      (c) =>
        !c.conversationTurnUuid
        && !isWorkspaceContent(c)
        && !isMCPServerContent(c),
    )) {
      aiChat.api.uiHandler.disassociateContent(
        content,
        conversationState.conversationUuid,
      )
    }

    const newTab = tabsData?.find((t) => t.contentId === newContentId)

    // If there's no new tab to attach, but the tabsData doesn't have it yet wait for the effect to re-run.
    if (!newTab && newContentId) {
      return
    }

    // We have up to date tabsData, so we can set the previousDefaultTabContentId to the new content id.
    prevDefaultTabContentIdRef.current = newContentId

    if (newTab) {
      aiChat.api.uiHandler.associateTab(
        newTab,
        conversationState.conversationUuid,
      )
    }
  }, [
    aiChat.defaultTabContentId,
    aiChat.isStandalone,
    props.isMainConversation,
    conversationState.conversationUuid,
    tabsData,
  ])

  const associateDefaultContent = React.useMemo(() => {
    const existingAttachedContent = conversationState.associatedContent.find(
      (c) => c.contentId === aiChat.defaultTabContentId,
    )
    const tab = tabsData?.find(
      (t) => t.contentId === aiChat.defaultTabContentId,
    )

    return aiChat.defaultTabContentId && !existingAttachedContent && tab
      ? {
          url: tab.url.url,
          associate: () => {
            aiChat.api.uiHandler.associateTab(
              tab,
              conversationState.conversationUuid,
            )
          },
        }
      : undefined
  }, [
    aiChat.defaultTabContentId,
    aiChat.api.uiHandler,
    tabsData,
    conversationState.associatedContent,
    conversationState.conversationUuid,
  ])

  const handleResetError = async () => {
    const turn = await api.clearErrorAndGetFailedMessage([props.threadUuid])
    if (!turn) {
      return
    }
    setInputText([turn.text])
  }

  const handleStopGenerating = async () => {
    const { humanEntry } =
      await api.conversationHandler.stopGenerationAndMaybeGetHumanEntry()
    if (humanEntry) {
      setInputText([humanEntry.text])
    }
  }

  const respondToVisionModelSwitch = (
    decision: Mojom.VisionModelSwitchDecision,
  ) => {
    api.conversationHandler.respondToVisionModelSwitch(decision)
  }

  // Returns the waiting submission, files included, to the composer.
  const cancelVisionModelSwitch = async () => {
    const { humanEntry } =
      await api.conversationHandler.stopGenerationAndMaybeGetHumanEntry()
    if (humanEntry) {
      setInputText([humanEntry.text])
      setPendingMessageFiles(humanEntry.uploadedFiles ?? [])
    }
    focusInput()
  }

  const handleVoiceRecognition = () => {
    if (!conversationState.conversationUuid) {
      console.error('No conversationUuid found')
      return
    }
    aiChat.api.uiHandler.handleVoiceRecognition(
      conversationState.conversationUuid,
    )
  }

  const attachUploadedFiles = async (
    uploadedFiles: (Mojom.UploadedFile | null)[],
  ) => {
    // Filter out text files where extraction failed (no extracted text).
    const validFiles = uploadedFiles
      .filter((f) => f)
      .map((f) => f!)
      .filter(
        (f) =>
          f.type !== Mojom.UploadedFileType.kText
          || (f.extractedText !== undefined && f.extractedText !== null),
      )

    // Show error when some files were dropped: either text extraction
    // failed, or unsupported files were included (the backend returns
    // empty stubs for unsupported types like zip so they are filtered
    // out here, while cancellation returns null and skips this path).
    if (validFiles.length < uploadedFiles.length) {
      showAlert({
        type: 'error',
        content: getLocale(S.CHAT_UI_FILE_UPLOAD_ERROR),
        actions: [],
      })
    }

    // After mutation, any returned promise will be awaited before settling.
    // This won't re-fetch the conversation history, just get the latest
    // version if it's not invalidated.
    const conversationHistory = await api.getConversationHistory.fetch()
    // Since we're in an async callback, we need to get the latest version of
    // data.
    setPendingMessageFiles((pendingMessageFiles) => {
      const newFiles = attachUploadedFilesWithLimits(
        validFiles,
        conversationHistory,
        pendingMessageFiles,
      )
      if (newFiles.length > 0) {
        return [...pendingMessageFiles, ...newFiles]
      }
      // Do nothing
      return pendingMessageFiles
    })
  }

  const processTextFileMutation = aiChat.api.useProcessTextFile()
  const processImageFileMutation = aiChat.api.useProcessImageFile()
  const processPdfFileMutation = aiChat.api.useProcessPdfFile()

  // This function converts files into uploaded files by processing them with the C++ sanitizers.
  const processUploadedFiles = async (files: File[]) => {
    // Determine the mojom file type from the file.
    const fileTypeToUploadedFileType = (
      file: File,
    ): Mojom.UploadedFileType | undefined => {
      const mimeType = file.type.toLowerCase()
      if (mimeType === 'application/pdf') {
        return Mojom.UploadedFileType.kPdf
      } else if (mimeType.startsWith('image/')) {
        return Mojom.UploadedFileType.kImage
      } else {
        // Note: We attempt to parse any unknown files as text.
        return Mojom.UploadedFileType.kText
      }
    }

    // Processes the file using the C++ sanitizers
    const processFile = async (
      file: File,
    ): Promise<Mojom.UploadedFile | null> => {
      try {
        const type = fileTypeToUploadedFileType(file)

        const data = Array.from(new Uint8Array(await file.arrayBuffer()))
        let promise: Promise<Mojom.UploadedFile | null>

        // TODO(https://github.com/brave/brave-browser/issues/54918): We should just expose a `ProcessFile` function on the mojo API and do the file type detection on the C++ side.
        if (type === Mojom.UploadedFileType.kText) {
          promise = processTextFileMutation.mutateAsync([data, file.name])
        } else if (type === Mojom.UploadedFileType.kImage) {
          promise = processImageFileMutation.mutateAsync([data, file.name])
        } else {
          promise = processPdfFileMutation.mutateAsync([data, file.name])
        }

        return await promise
      } catch (error) {
        // Note: Error notifications will happen when attaching the files.
        return null
      }
    }

    const processedFiles = await Promise.all(files.map(processFile))
    return attachUploadedFiles(processedFiles)
  }

  // Register handler for when getScreenshots is called from
  // somewhere in the UI, and also keep track of whether it's in progress.
  const screenshotsMutation = api.useGetScreenshots()

  const getScreenshots = () => {
    screenshotsMutation.mutate([], {
      onSuccess: async (screenshots) => {
        if (screenshots) {
          return attachUploadedFiles(screenshots)
        }
      },
    })
  }

  // Is uploading is a combination of if files are being retrieved
  // or if chosen files are being processed.
  const isUploadingFiles =
    screenshotsMutation.isPending
    || processTextFileMutation.isPending
    || processImageFileMutation.isPending
    || processPdfFileMutation.isPending

  const removeFile = (index: number) => {
    const fileToRemove = pendingMessageFiles[index]
    if (fileToRemove && isFullPageScreenshot(fileToRemove)) {
      // If removing a full page screenshot, remove all full page screenshots
      const updatedImages = pendingMessageFiles.filter(
        (file) => !isFullPageScreenshot(file),
      )
      setPendingMessageFiles(updatedImages)
    } else {
      // Normal case: remove single file by index
      const updatedImages = [...pendingMessageFiles]
      updatedImages.splice(index, 1)
      setPendingMessageFiles(updatedImages)
    }

    // Removing a file chip shouldn't steal focus from the composer.
    focusInput()
  }

  // Since we only allow one skill or action to be selected at a time, if the
  // user clears the input text (e.g. by deleting the inline chip) we need to
  // clear the selection too.
  React.useEffect(() => {
    if (stringifyContent(inputText) !== '') {
      return
    }
    if (selectedSkill) {
      setSelectedSkill(undefined)
    }
    if (selectedActionType) {
      setSelectedActionType(undefined)
    }
  }, [inputText, selectedSkill, selectedActionType])

  const [previewUploadedFile, setPreviewUploadedFile] =
    React.useState<Mojom.UploadedFile | null>(null)

  const [previewWorkspaceFile, setPreviewWorkspaceFile] =
    React.useState<WorkspaceFileInfo | null>(null)

  // Listen for showSkillDialog requests from the child frame
  aiChat.api.useShowSkillDialog((prompt) => {
    // Already handled by the parent context, which renders the skill dialog.
    if (props.threadUuid) {
      return
    }
    aiChat.setSkillDialog({
      id: '',
      shortcut: '',
      prompt,
      model: '',
      createdTime: { internalValue: BigInt(0) },
      lastUsed: { internalValue: BigInt(0) },
    })
  })

  // Listen for showImageLightbox requests from the child frame
  aiChat.api.useShowImageLightbox((file) => {
    // Already handled by the parent context, which renders the lightbox.
    if (props.threadUuid) {
      return
    }
    setPreviewUploadedFile(file)
  })

  // Listen for showWorkspaceFileLightbox requests from the child frame
  aiChat.api.useShowWorkspaceFileLightbox((filePath) => {
    // Already handled by the parent context, which renders the lightbox.
    if (props.threadUuid) {
      return
    }
    // Find the workspace URL from the associated content
    const workspaceContent =
      conversationState.associatedContent?.find(isWorkspaceContent)
    if (workspaceContent?.url?.url) {
      setPreviewWorkspaceFile({
        workspaceUrl: workspaceContent.url.url,
        filePath,
      })
    }
  })

  // Listen for handleResetError requests from the child frame displaying this
  // conversation or thread.
  aiChat.api.useHandleResetError((threadUuid) => {
    if (threadUuid !== props.threadUuid) {
      return
    }
    handleResetError()
  })

  return {
    ...sendFeedbackState,
    api: props.api,

    /**
     * @deprecated
     * Use `api.useGetState().data.conversationUuid` instead.
     */
    conversationUuid: conversationState.conversationUuid,

    /**
     * @deprecated
     * Use `api.useGetState().data.isRequestInProgress` instead.
     */
    isGenerating: conversationState.isRequestInProgress,

    allModels: availableModels,

    /**
     * @deprecated
     * Use `api.useGetState().data.associatedContent` instead.
     */
    associatedContentInfo: conversationState.associatedContent,

    /**
     * @deprecated
     * Use `api.useGetState().data.error` instead.
     */
    currentError: conversationState.error,

    /**
     * @deprecated
     * This is not derived from here anymore
     */
    shouldShowLongPageWarning: false,

    /**
     * @deprecated
     * Use `api.useGetConversationHistory().data` instead.
     */
    conversationHistory,

    currentModel,
    userDefaultModel,
    visionModelSwitchModel,

    attachmentsDialog,
    setAttachmentsDialog: (dialog: 'tabs' | 'bookmarks' | 'history' | null) => {
      setAttachmentsDialog(dialog)
      // When the picker closes (including after selecting a tab) return focus
      // to the composer so the user can keep typing without an extra click.
      if (dialog === null) {
        focusInput()
      }
    },

    focusInput,

    inputText,

    setInputText: (content: Content) => setInputText(content),

    isToolsMenuOpen,
    setIsToolsMenuOpen,

    previewUploadedFile,
    setPreviewUploadedFile,
    previewWorkspaceFile,
    setPreviewWorkspaceFile,
    disassociateContent,
    setToolsAttached,
    associateDefaultContent,
    attachFiles: processUploadedFiles,

    isDragActive,
    isDragOver,
    clearDragState,

    pendingMessageFiles,

    /**
     * @deprecated
     * Use custom hook instead.
     */
    getScreenshots,

    removeFile,
    isUploadingFiles,

    selectedSkill,
    handleSkillClick,
    handleSkillEdit,

    selectedActionType,
    apiHasError,
    shouldDisableUserInput,
    isCurrentModelLeo,
    shouldShowLongConversationInfo,
    unassociatedTabs,

    dismissLongConversationInfo: () =>
      setHasDismissedLongConversationInfo(true),

    handleResetError,
    handleStopGenerating,
    respondToVisionModelSwitch,
    cancelVisionModelSwitch,
    // Experimentally don't cache model key locally, browser should notify of model change quickly
    setCurrentModel: (model: Mojom.Model) => {
      api.conversationHandler.changeModel(model.key)
      // Selecting a model from the menu shouldn't leave the composer unfocused.
      focusInput()
    },

    resetSelectedActionType,
    handleActionTypeClick,
    submitInputTextToAPI,
    handleVoiceRecognition,
    setTemporary: (isTemporary: boolean) => {
      // Backend would check if the conversation has not yet started
      // (conversation.hasContent is false), the UI switch is only available
      // before conversation starts.
      api.setTemporary([isTemporary])
    },
    pauseTask: () => api.conversationHandler.pauseTask(),
    resumeTask: () => api.conversationHandler.resumeTask(),
    stopTask: () => api.conversationHandler.stopTask(),

    /**
     * @deprecated
     * Use `api.useGetState().data.toolUseTaskState` instead.
     */
    toolUseTaskState: conversationState.toolUseTaskState,
  }
}

export const { useAPI: useConversation, Provider: ConversationProvider } =
  generateReactContext(useProvideConversationContext)

export type ConversationContext = SendFeedbackState
  & ReturnType<typeof useProvideConversationContext>

export function useConversationState() {
  const conversation = useConversation()
  return conversation.api.useGetState().getStateData
}

export function useIsNewConversation() {
  const uuid = useConversationState().conversationUuid
  const aiChatContext = useAIChat()

  // A conversation is new if it isn't in the list of conversations or doesn't have content
  return !aiChatContext.conversations.find(
    (c) => c.uuid === uuid && c.hasContent,
  )
}
