// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

/**
 * Mock Mojo interfaces for Storybook stories and unit tests.
 *
 * These mocks provide configurable default implementations for all interface
 * methods.
 *
 * @example
 * // Basic usage with defaults
 * const mockService = createMockService()
 *
 * // With overrides for specific behavior
 * const mockService = createMockService({
 *   getHistory: (query, maxResults) => Promise.resolve({
 *     history: query ? filteredHistory : allHistory
 *   }),
 *   getPremiumStatus: () => Promise.resolve({
 *     status: Mojom.PremiumStatus.Active,
 *     info: null,
 *   }),
 * })
 */

import { Closable, makeCloseable } from '$web-common/api'
import * as Mojom from '../../common/mojom'
import type { MCPHostInterface } from './ai_chat_api'

export const defaultServiceState: Mojom.ServiceState = {
  hasAcceptedAgreement: false,
  isStoragePrefEnabled: false,
  isStorageNoticeDismissed: false,
  canShowPremiumPrompt: false,
  isContentAgentUserSelectable: false,
}

export const defaultConversationState: Mojom.ConversationState & {
  /**
   * @deprecated This property only exists to replace conditionally compiled
   * properties which should be stripped from Typescript
   * TODO(https://github.com/brave/brave-browser/issues/53817): have
   * typescript ignore the conditional code.
   */
  suggestedQuestions?: undefined[]

  /**
   * @deprecated This property only exists to replace conditionally compiled
   * properties which should be stripped from Typescript
   * TODO(https://github.com/brave/brave-browser/issues/53817): have
   * typescript ignore the conditional code.
   */
  suggestionStatus?: number
} = {
  conversationUuid: 'test-conversation',
  isRequestInProgress: false,
  currentModelKey: 'test-model',
  defaultModelKey: 'test-model',
  allModels: [],
  // <if expr="is_ios">
  suggestedQuestions: [],
  suggestionStatus: Mojom.SuggestionGenerationStatus.None,
  // </if>
  associatedContent: [],
  error: Mojom.APIError.None,
  errorDetails: undefined,
  temporary: false,
  toolUseTaskState: Mojom.TaskState.kNone,
  capabilitiesEnabled: [],
  visionModelSwitchKey: undefined,
  isContentAgentChosen: false,
}

const emptyTurn: Mojom.ConversationTurn = {
  uuid: '',
  threadUuid: undefined,
  text: '',
  characterType: Mojom.CharacterType.HUMAN,
  actionType: Mojom.ActionType.UNSPECIFIED,
  prompt: undefined,
  selectedText: undefined,
  edits: [],
  createdTime: { internalValue: BigInt(0) },
  events: [],
  uploadedFiles: [],
  fromBraveSearchSERP: false,
  skill: undefined,
  modelKey: '',
  nearVerificationStatus: undefined,
  childThreadUuids: [],
}

/**
 * Creates a mock ConversationHandlerInterface for Storybook/tests.
 * All methods have sensible defaults that can be overridden.
 *
 * @param overrides - Partial implementation to override default behavior
 */
export function createMockConversationHandler(
  overrides: Partial<Mojom.ConversationHandlerInterface> = {},
  initialState: Partial<Mojom.ConversationState> = {},
): Closable<Mojom.ConversationHandlerInterface> {
  return makeCloseable({
    // Query methods - return empty/default results
    getState: () =>
      Promise.resolve({
        conversationState: {
          ...defaultConversationState,
          ...initialState,
        },
      }),
    getConversationHistory: () => Promise.resolve({ conversationHistory: [] }),
    getConversationUuid: () => Promise.resolve({ conversationUuid: '' }),
    getModels: () =>
      Promise.resolve({
        models: [] as Mojom.Model[],
        currentModelKey: '',
      }),
    getIsRequestInProgress: () =>
      Promise.resolve({ isRequestInProgress: false }),
    getAssociatedContentInfo: () => Promise.resolve({ associatedContent: [] }),
    getContentTools: () => Promise.resolve({ tools: [] }),

    // Mutation methods - return empty/default results
    getScreenshots: () => Promise.resolve({ screenshots: [] }),
    clearErrorAndGetFailedMessage: () => Promise.resolve({ turn: emptyTurn }),
    setTemporary: () => Promise.resolve({}),
    stopGenerationAndMaybeGetHumanEntry: () =>
      Promise.resolve({ humanEntry: null }),
    rateMessage: () => Promise.resolve({ ratingId: null }),
    sendFeedback: () => Promise.resolve({ isSuccess: true }),

    // Action methods - fire and forget stubs
    changeModel: () => {},
    submitHumanConversationEntryWithAction: () => {},
    submitHumanConversationEntryWithSkill: () => {},
    submitHumanConversationEntry: () => {},
    pauseTask: () => {},
    resumeTask: () => {},
    stopTask: () => {},
    setToolsAttached: () => {},
    setContentToolPermission: () => {},
    dismissMCPServerNotice: () => {},
    respondToVisionModelSwitch: () => {},
    setContentAgentChosen: () => {},
    reportConversationIsVisible: () => {},

    // Apply overrides - these will replace defaults
    ...overrides,
  })
}

/**
 * Creates a mock ServiceInterface for Storybook/tests.
 * All methods have sensible defaults that can be overridden.
 *
 * @param overrides - Partial implementation to override default behavior
 */
export function createMockService(
  overrides: Partial<Mojom.ServiceInterface> = {},
  initialState: Partial<Mojom.ServiceState> = {},
): Closable<Mojom.ServiceInterface> {
  return makeCloseable({
    // Query methods - return empty/default results
    getConversations: () => Promise.resolve({ conversations: [] }),
    getActionMenuList: () => Promise.resolve({ actionList: [] }),
    getSkills: () => Promise.resolve({ skills: [] }),
    getPremiumStatus: () =>
      Promise.resolve({ status: Mojom.PremiumStatus.Inactive, info: null }),

    // Action methods - fire and forget stubs
    markAgreementAccepted: () => {},
    enableStoragePref: () => {},
    dismissStorageNotice: () => {},
    dismissPremiumPrompt: () => {},
    bindConversation: () => {},
    deleteConversation: () => {},
    renameConversation: () => {},
    conversationExists: () => Promise.resolve({ exists: true }),
    shareConversation: () =>
      Promise.resolve({
        sharedConversationUrl: {
          url: 'https://leo-ai.brave.app/sharing/mock-share-id#mock-key',
        },
      }),
    getConversationShares: () => Promise.resolve({ shares: [] }),
    deleteConversationShare: () => Promise.resolve({ success: true }),
    copyConversationShareLink: () => {},
    createSkill: () => {},
    updateSkill: () => {},
    deleteSkill: () => {},
    bindObserver: () =>
      Promise.resolve({
        state: {
          ...defaultServiceState,
          ...initialState,
        },
        generationStates: {},
      }),
    bindMetrics: () => {},
    bindMCPHost: () => {},

    // Apply overrides
    ...overrides,
  })
}

/**
 * Creates a mock AIChatUIHandlerInterface for Storybook/tests.
 * All methods have sensible defaults that can be overridden.
 *
 * @param overrides - Partial implementation to override default behavior
 */
export function createMockUIHandler(
  overrides: Partial<Mojom.AIChatUIHandlerInterface> = {},
): Closable<Mojom.AIChatUIHandlerInterface> {
  return makeCloseable({
    // Mutation methods - return empty/default results
    uploadFile: () => Promise.resolve({ uploadedFiles: [] }),
    processImageFile: () =>
      Promise.resolve({
        processedFile: {
          filename: '',
          filesize: 0,
          data: [],
          type: Mojom.UploadedFileType.kImage,
          extractedText: undefined,
        },
      }),
    processPdfFile: () =>
      Promise.resolve({
        processedFile: {
          filename: '',
          filesize: 0,
          data: [],
          type: Mojom.UploadedFileType.kPdf,
          extractedText: undefined,
        },
      }),
    processTextFile: () =>
      Promise.resolve({
        processedFile: {
          filename: '',
          filesize: 0,
          data: [],
          type: Mojom.UploadedFileType.kText,
          extractedText: undefined,
        },
      }),
    getPluralString: () => Promise.resolve({ pluralString: '' }),
    getFaviconDataURL: () => Promise.resolve({ dataUrl: null }),
    setChatUI: () => Promise.resolve({ isStandalone: false }),
    showWorkspaceFolderPicker: () => Promise.resolve({ selectedPath: null }),
    openWorkspaceFile: () => {},

    // Action methods - fire and forget stubs
    newConversation: () => {},
    bindRelatedConversation: () => {},
    openURL: () => {},
    closeUI: () => {},
    openModelSupportUrl: () => {},
    openStorageSupportUrl: () => {},
    goPremium: () => {},
    managePremium: () => {},
    refreshPremiumSession: () => {},
    handleVoiceRecognition: () => {},
    openAIChatSettings: () => {},
    openMemorySettings: () => {},
    openConversationFullPage: () => {},
    associateTab: () => {},
    associateUrlContent: () => {},
    disassociateContent: () => {},
    associateMCPServer: () => {},
    openAIChatAgentProfile: () => {},
    showSoftKeyboard: () => {},

    // Apply overrides
    ...overrides,
  })
}

/**
 * Creates a mock BookmarksPageHandlerInterface for Storybook/tests.
 * All methods have sensible defaults that can be overridden.
 *
 * @param overrides - Partial implementation to override default behavior
 */
export function createMockBookmarksService(
  overrides: Partial<Mojom.BookmarksPageHandlerInterface> = {},
): Closable<Mojom.BookmarksPageHandlerInterface> {
  return makeCloseable({
    getBookmarks: () => Promise.resolve({ bookmarks: [] }),

    // Apply overrides
    ...overrides,
  })
}

/**
 * Creates a mock HistoryUIHandlerInterface for Storybook/tests.
 * All methods have sensible defaults that can be overridden.
 *
 * @param overrides - Partial implementation to override default behavior
 */
export function createMockHistoryService(
  overrides: Partial<Mojom.HistoryUIHandlerInterface> = {},
): Closable<Mojom.HistoryUIHandlerInterface> {
  return makeCloseable({
    getHistory: () => Promise.resolve({ history: [] }),

    // Apply overrides
    ...overrides,
  })
}

/**
 * Creates a mock DictationHandlerInterface for Storybook/tests. By default no
 * locale is available.
 *
 * @param overrides - Partial implementation to override default behavior
 */
export function createMockDictationHandler(
  overrides: Partial<Mojom.DictationHandlerInterface> = {},
): Closable<Mojom.DictationHandlerInterface> {
  return makeCloseable({
    getDictationLocales: () =>
      Promise.resolve({
        locales: [],
        selectedLocale: '',
        canDownloadMoreLocales: false,
      }),
    setDictationLocale: () => {},
    openDictationSettings: () => {},

    // Apply overrides
    ...overrides,
  })
}

/**
 * Creates a mock MCPHostInterface for Storybook/tests. It keeps no servers:
 * override `getServers`, and push changes through the observer that the API
 * returns, to simulate them.
 *
 * @param overrides - Partial implementation to override default behavior
 */
export function createMockMCPHost(
  overrides: Partial<MCPHostInterface> = {},
): Closable<MCPHostInterface> {
  const toServer = (
    id: string,
    params: Mojom.MCPServerParams,
    token: string | null,
  ): Mojom.MCPServer => ({
    ...params,
    id,
    slug: id,
    hasToken: !!token,
    tokenUnreadable: false,
  })

  return makeCloseable({
    getServers: () => Promise.resolve({ servers: [] }),
    addServer: (params, token) =>
      Promise.resolve(toServer('mock-server-id', params, token)),
    updateServer: (id, params, token) =>
      Promise.resolve(toServer(id, params, token)),
    clearServerToken: () => Promise.reject(Mojom.MCPServerError.kNotFound),
    removeServer: () => Promise.resolve({ error: null }),
    getServerTools: () => Promise.resolve([]),
    getServerStatuses: () => Promise.resolve({ statuses: {} }),
    reconnectServer: () => {},
    bindObserver: () => {},

    // Apply overrides
    ...overrides,
  })
}

/**
 * Creates a mock MetricsInterface for Storybook/tests.
 * All methods have sensible defaults that can be overridden.
 *
 * @param overrides - Partial implementation to override default behavior
 */
export function createMockMetrics(
  overrides: Partial<Mojom.MetricsInterface> = {},
): Closable<Mojom.MetricsInterface> {
  return makeCloseable({
    onSendingPromptWithNTP: () => {},
    onQuickActionStatusChange: () => {},
    onSendingPromptWithFullPage: () => {},
    recordSkillClick: () => {},

    // Apply overrides
    ...overrides,
  })
}
