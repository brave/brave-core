/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import '../../common/strings'

import * as React from 'react'
import { useArgs } from '@storybook/preview-api'
import { Meta, StoryObj } from '@storybook/react'
import '@brave/nala/tokens/css/variables.css'
import { getKeysForMojomEnum, jsDateToMojoTime } from '$web-common/mojomUtils'
import { InferControlsFromArgs } from '$storybook/utils'
import {
  ConversationDataJson,
  parseConversationData,
} from '../../common/conversation_serialization'
import * as Mojom from '../../common/mojom'
import FullPage from '../components/full_page'
import Loading from '../components/loading'
import Main from '../components/main'
import ACTIONS_LIST from './story_utils/actions'
import {
  FAKE_DICTATION_OUTCOMES,
  FakeDictationOutcome,
  useFakeSpeechRecognition,
} from './story_utils/fake_speech_recognition'
import styles from './style.module.scss'
import StorybookConversationEntries from './story_utils/ConversationEntries'
import UntrustedMockContext from '../../untrusted_conversation_frame/mock_untrusted_conversation_context'
import { Content } from '../components/input_box/editable_content'
import { MockContext } from '../state/mock_context'
import { ConnectorsDialog } from '../state/ai_chat_context'
import { getConnectorOrigin } from '../components/connectors_modal/connector_utils'
import {
  ActiveChatContext,
  SelectedChatDetails,
} from '../state/active_chat_context'

const makeWorkspaceContent = (uuid: string): Mojom.AssociatedContent => ({
  uuid,
  contentType: Mojom.ContentType.Workspace,
  title: 'Workspace',
  contentId: 0,
  url: { url: `workspace://${uuid}` },
  contentUsedPercentage: 100,
  conversationTurnUuid: 'turn-uuid',
  toolsAttached: true,
  mcpServer: undefined,
})

const CONVERSATIONS: Mojom.Conversation[] = [
  {
    title: 'Star Trek Poem',
    uuid: '1',
    hasContent: true,
    updatedTime: { internalValue: BigInt('13278618001000000') },
    associatedContent: [makeWorkspaceContent('workspace-1')],
    modelKey: undefined,
    totalTokens: BigInt(0),
    trimmedTokens: BigInt(0),
    temporary: false,
  },
  {
    title:
      'Sorting C++ vectors is hard especially when you have to have a very long title for your conversation to test text clipping or wrapping',
    uuid: '2',
    hasContent: true,
    updatedTime: { internalValue: BigInt('13278618001000001') },
    associatedContent: [makeWorkspaceContent('workspace-2')],
    modelKey: undefined,
    totalTokens: BigInt(0),
    trimmedTokens: BigInt(0),
    temporary: false,
  },
  {
    title: '',
    uuid: '3',
    hasContent: true,
    updatedTime: { internalValue: BigInt('13278618001000002') },
    associatedContent: [],
    modelKey: undefined,
    totalTokens: BigInt(0),
    trimmedTokens: BigInt(0),
    temporary: false,
  },
]

const MODELS: Mojom.Model[] = [
  {
    key: '1',
    displayName: 'Model One',
    visionSupport: false,
    audioSupport: false,
    videoSupport: false,
    supportsTools: false,
    supportedCapabilities: [],
    isSuggestedModel: true,
    isNearModel: false,
    supportsPrivateInference: false,
    options: {
      leoModelOptions: {
        name: 'model-one',
        displayMaker: 'Company',
        description: '',
        category: Mojom.ModelCategory.CHAT,
        access: Mojom.ModelAccess.BASIC,
        maxAssociatedContentLength: 10000,
        longConversationWarningCharacterLimit: 9700,
      },
      customModelOptions: undefined,
    },
  },
  {
    key: '2',
    displayName: 'Model Two',
    visionSupport: true,
    audioSupport: false,
    videoSupport: false,
    supportsTools: true,
    supportedCapabilities: [Mojom.ConversationCapability.CONTENT_AGENT],
    isSuggestedModel: true,
    isNearModel: false,
    supportsPrivateInference: false,
    options: {
      leoModelOptions: {
        name: 'model-two-premium',
        displayMaker: 'Company',
        description: '',
        category: Mojom.ModelCategory.CHAT,
        access: Mojom.ModelAccess.PREMIUM,
        maxAssociatedContentLength: 10000,
        longConversationWarningCharacterLimit: 9700,
      },
      customModelOptions: undefined,
    },
  },
  {
    key: '3',
    displayName: 'Model Three',
    visionSupport: false,
    audioSupport: false,
    videoSupport: false,
    supportsTools: false,
    supportedCapabilities: [],
    isSuggestedModel: false,
    isNearModel: false,
    supportsPrivateInference: false,
    options: {
      leoModelOptions: {
        name: 'model-three-freemium',
        displayMaker: 'Company',
        description: '',
        category: Mojom.ModelCategory.CHAT,
        access: Mojom.ModelAccess.BASIC_AND_PREMIUM,
        maxAssociatedContentLength: 10000,
        longConversationWarningCharacterLimit: 9700,
      },
      customModelOptions: undefined,
    },
  },
  {
    key: '4',
    displayName: 'Microsoft Phi-3',
    visionSupport: false,
    audioSupport: false,
    videoSupport: false,
    supportsTools: true,
    supportedCapabilities: [],
    isSuggestedModel: false,
    isNearModel: false,
    supportsPrivateInference: false,
    options: {
      leoModelOptions: undefined,
      customModelOptions: {
        modelRequestName: 'phi3',
        contextSize: 131072,
        // The maxAssociatedContentLength (131072 tokens * 4 chars per token)
        // and longConversationWarningCharacterLimit (60% of
        // maxAssociatedContentLength) are both here only to satisfy the
        // type checker.
        maxAssociatedContentLength: 131072 * 4,
        longConversationWarningCharacterLimit: 131072 * 4 * 0.6,
        modelSystemPrompt:
          'You are a helpful AI assistant who wishes not to be '
          + 'associated with a character named Clippy.',
        endpoint: { url: 'https://example.com' },
        apiKey: '123456',
      },
    },
  },
]

const SAMPLE_QUESTIONS = [
  'Summarize this article',
  'What was the score?',
  'Any injuries?',
  'Why did google executives disregard this character in the company?',
]

const ASSOCIATED_CONTENT: Mojom.AssociatedContent = {
  uuid: 'uuid',
  contentType: Mojom.ContentType.PageContent,
  title: 'Tiny Tweaks to Neurons Can Rewire Animal Motion',
  contentUsedPercentage: 40,
  url: {
    url: 'https://www.example.com/areallylongurlthatwillbetruncatedintheinputbox',
  },
  contentId: 1,
  conversationTurnUuid: 'turn-uuid',
  toolsAttached: false,
  mcpServer: undefined,
}

// A staged (not yet committed) page attachment whose site provides tools, so it
// shows both a page attachment chip and a "Tools" pill in the input box.
const ASSOCIATED_CONTENT_WITH_TOOLS: Mojom.AssociatedContent = {
  ...ASSOCIATED_CONTENT,
  uuid: 'uuid-tools',
  title: 'Invoicing',
  url: { url: 'https://localhost:3000/' },
  contentId: 2,
  conversationTurnUuid: undefined,
  toolsAttached: true,
}

// One of the user's MCP servers, attached to the conversation. It's never
// associated with a turn, so it stays beside the input box.
const getAssociatedMCPServer = (
  server: Mojom.MCPServer,
  status: Mojom.MCPServerStatus,
  missedLatestAnswer: boolean,
): Mojom.AssociatedContent => ({
  ...ASSOCIATED_CONTENT,
  uuid: `uuid-${server.id}`,
  contentType: Mojom.ContentType.MCPServer,
  title: server.name,
  url: { url: `${getConnectorOrigin(server.endpoint.url)}/` },
  contentId: -1,
  contentUsedPercentage: 100,
  conversationTurnUuid: undefined,
  toolsAttached: true,
  mcpServer: { serverId: server.id, status, missedLatestAnswer },
})

// Shown in the dialog opened from the "Tools" pill. The first description is
// long enough to be clamped, so expand/collapse is exercised.
const SAMPLE_CONTENT_TOOLS: Mojom.ToolInfo[] = [
  {
    name: 'browse_invoices',
    description:
      'Browse OR navigate to invoices. Set navigate=true whenever the user'
      + ' wants to be taken to an invoice page in the browser (triggers:'
      + ' "browse to", "go to", "show me", "open", "take me to", "navigate to"'
      + ' an invoice). With navigate=false (default), returns invoice data'
      + ' without changing the page — use this only when the user is asking a'
      + ' question about their invoices, not asking to view one.',
    permission: Mojom.ToolPermission.kAsk,
  },
  {
    name: 'create_invoice',
    description: 'Create a new draft invoice for a given customer and amount.',
    permission: Mojom.ToolPermission.kAllowSession,
  },
  {
    name: 'send_invoice',
    description:
      'Email an existing draft invoice to its customer. Verifies the invoice'
      + ' has a customer and at least one line item first.',
    permission: Mojom.ToolPermission.kNeverAllow,
  },
]

const SAMPLE_SKILLS: Mojom.Skill[] = [
  {
    id: 'translate-mode',
    shortcut: 'translate',
    prompt: 'Translate the following text to English',
    model: 'automatic',
    createdTime: { internalValue: BigInt(Date.now() * 1000) },
    lastUsed: { internalValue: BigInt(Date.now() * 1000) },
  },
  {
    id: 'simplify-mode',
    shortcut: 'simplify',
    prompt: 'Simplify the following concept in simple terms',
    model: undefined,
    createdTime: { internalValue: BigInt(Date.now() * 1000) },
    lastUsed: { internalValue: BigInt((Date.now() - 86400000) * 1000) },
  },
  {
    id: 'summarize-mode',
    shortcut: 'summarize',
    prompt: 'Summarize the following content in bullet points',
    model: undefined,
    createdTime: { internalValue: BigInt(Date.now() * 1000) },
    lastUsed: { internalValue: BigInt((Date.now() - 3600000) * 1000) },
  },
]

const SAMPLE_CONVERSATION_SHARES: Mojom.ConversationShare[] = [
  {
    shareId: 'a1b2c3d4e5f6',
    conversationUuid: '1',
    conversationTitle: 'What is the best way to make a cup of tea?',
    createdTime: jsDateToMojoTime(new Date(Date.now() - 3600000)),
  },
  {
    shareId: 'f6e5d4c3b2a1',
    conversationUuid: '2',
    conversationTitle: 'Summarize the latest news about space exploration',
    createdTime: jsDateToMojoTime(new Date(Date.now() - 3 * 86400000)),
  },
]

// A connector that works, one that can't be reached, one whose token can't be
// decrypted, and one that's turned off.
const SAMPLE_MCP_SERVERS: Mojom.MCPServer[] = [
  {
    id: 'mcp-server-issues',
    name: 'Issue tracker',
    endpoint: { url: 'https://mcp.example.com/mcp' },
    enabled: true,
    autoAttach: true,
    slug: 'issuetracker',
    hasToken: true,
    tokenUnreadable: false,
  },
  {
    id: 'mcp-server-docs',
    name: 'Documentation search for a very long product name that wraps',
    endpoint: { url: 'https://docs.example.org/api/mcp' },
    enabled: true,
    autoAttach: false,
    slug: 'documentation',
    hasToken: false,
    tokenUnreadable: false,
  },
  {
    id: 'mcp-server-calendar',
    name: 'Calendar',
    endpoint: { url: 'https://calendar.example.net/mcp' },
    enabled: true,
    autoAttach: false,
    slug: 'calendar',
    hasToken: true,
    tokenUnreadable: true,
  },
  {
    id: 'mcp-server-local',
    name: 'Local notes',
    endpoint: { url: 'http://localhost:8080/mcp' },
    enabled: false,
    autoAttach: false,
    slug: 'localnotes',
    hasToken: false,
    tokenUnreadable: false,
  },
]

const SAMPLE_MCP_SERVER_TOOLS: Mojom.MCPServerTool[] = [
  { name: 'search_issues', title: 'Search issues', description: undefined },
  { name: 'create_issue', title: undefined, description: 'Files an issue' },
  { name: 'get_issue', title: undefined, description: undefined },
]

const SAMPLE_TABS: Mojom.TabData[] = [
  {
    id: 1,
    contentId: 1,
    url: { url: 'https://www.example.com' },
    title: 'Example',
  },
  {
    id: 2,
    contentId: 2,
    url: { url: 'https://topos.nz' },
    title: 'NZ Topo',
  },
  {
    id: 3,
    contentId: 3,
    url: { url: 'https://brave.com' },
    title: 'Brave',
  },
  {
    id: 4,
    contentId: 4,
    url: { url: 'https://search.brave.com' },
    title: 'Brave Search',
  },
]

const SAMPLE_BOOKMARKS: Mojom.Bookmark[] = [
  {
    id: BigInt(1),
    url: { url: 'https://www.example.com' },
    title: 'Example',
  },
  {
    id: BigInt(2),
    url: { url: 'https://topos.nz' },
    title: 'NZ Topo',
  },
]

const SAMPLE_HISTORY_ENTRIES: Mojom.HistoryEntry[] = [
  {
    id: BigInt(1),
    url: { url: 'https://w3.org' },
    title: 'W3',
  },
  {
    id: BigInt(2),
    url: { url: 'https://readr.nz' },
    title: 'RSS Reader',
  },
]

const CONVERSATION_TYPES = [
  'ALL',
  'MEMORY',
  'SEARCH',
  'SEARCHING',
  'WEATHER',
  'CODE_EXECUTION',
  'MULTI_TOOL_MULTI_TURN',
  'MULTI_TOOL_MULTI_TURN_IN_PROGRESS',
  'THREADS',
  'NONE',
] as const

type CustomArgs = {
  conversation_content: (typeof CONVERSATION_TYPES)[number]
  initialized: boolean
  currentErrorState: keyof typeof Mojom.APIError
  toolUseTaskState: keyof typeof Mojom.TaskState
  capabilitiesEnabled: Array<keyof typeof Mojom.ConversationCapability>
  isContentAgentUserSelectable: boolean
  isContentAgentChosen: boolean
  model: string
  inputText: Content
  editingConversationId: string | null
  deletingConversationId: string | null
  generatingConversationId: string | null
  completedNotViewedConversationId: string | null
  awaitingUserInputConversationId: string | null
  conversationListCount: number
  hasSuggestedQuestions: boolean
  hasAssociatedContent: boolean
  hasAttachedTools: boolean
  hasAttachedMCPServer: boolean
  mcpServerStatus: keyof typeof Mojom.MCPServerStatus
  mcpServerMissedLatestAnswer: boolean
  isFeedbackFormVisible: boolean
  isStorageNoticeDismissed: boolean
  canShowPremiumPrompt: boolean
  hasAcceptedAgreement: boolean
  isStoragePrefEnabled: boolean
  isPremiumModel: boolean
  isPremiumUser: boolean
  isPremiumUserDisconnected: boolean
  suggestionStatus: keyof typeof Mojom.SuggestionGenerationStatus
  isMobile: boolean
  isHistoryEnabled: boolean
  isWorkspaceToolsEnabled: boolean
  isAIChatAgentProfileFeatureEnabled: boolean
  isAIChatAgentProfile: boolean
  isStandalone: boolean
  isDefaultConversation: boolean
  shouldShowLongConversationInfo: boolean
  shouldShowLongPageWarning: boolean
  shouldShowLongVisualContentWarning: boolean
  totalTokens: number
  trimmedTokens: number
  isGenerating: boolean
  isToolExecuting: boolean
  isUploadingFiles: boolean
  attachmentsDialog: 'tabs' | 'bookmarks' | 'history' | null
  isNewConversation: boolean
  ratingTurnUuid: { isLiked: boolean; turnUuid: string } | undefined
  isTemporaryChat: boolean
  isWaitingForVisionModelSwitch: boolean
  isDragActive: boolean
  isDragOver: boolean
  skillDialog: Mojom.Skill | null
  isMCPEnabled: boolean
  connectorsDialog: 'list' | 'add' | 'edit' | null
  selectedActionType: Mojom.ActionType | undefined
  selectedSkill: Mojom.Skill | undefined
  // 'off' is no speech model, so the desktop mic does not show. The other
  // values say what happens after the mic starts.
  dictation: 'off' | FakeDictationOutcome
}

const args: CustomArgs = {
  conversation_content: 'ALL',
  initialized: true,
  inputText: [
    `Write a Star Trek poem about Data's life on board the Enterprise`,
  ],
  capabilitiesEnabled: [],
  isContentAgentUserSelectable: false,
  isContentAgentChosen: false,
  conversationListCount: CONVERSATIONS.length,
  hasSuggestedQuestions: true,
  hasAssociatedContent: true,
  hasAttachedTools: false,
  hasAttachedMCPServer: false,
  mcpServerStatus: 'kAvailable',
  mcpServerMissedLatestAnswer: false,
  editingConversationId: null,
  deletingConversationId: null,
  generatingConversationId: null,
  completedNotViewedConversationId: null,
  awaitingUserInputConversationId: null,
  isFeedbackFormVisible: false,
  isStorageNoticeDismissed: false,
  canShowPremiumPrompt: false,
  isStoragePrefEnabled: true,
  hasAcceptedAgreement: true,
  isPremiumModel: false,
  isPremiumUser: true,
  isPremiumUserDisconnected: false,
  currentErrorState: 'ConnectionIssue' satisfies keyof typeof Mojom.APIError,
  toolUseTaskState: 'kNone' satisfies keyof typeof Mojom.TaskState,
  suggestionStatus:
    'None' satisfies keyof typeof Mojom.SuggestionGenerationStatus,
  model: MODELS[0].key,
  isMobile: false,
  isHistoryEnabled: true,
  isWorkspaceToolsEnabled: true,
  isAIChatAgentProfileFeatureEnabled: false,
  isAIChatAgentProfile: false,
  isStandalone: false,
  isDefaultConversation: true,
  shouldShowLongConversationInfo: false,
  shouldShowLongPageWarning: false,
  shouldShowLongVisualContentWarning: false,
  totalTokens: 0,
  trimmedTokens: 0,
  isGenerating: false,
  isToolExecuting: false,
  isUploadingFiles: false,
  attachmentsDialog: null,
  isNewConversation: false,
  ratingTurnUuid: undefined,
  isTemporaryChat: false,
  isWaitingForVisionModelSwitch: false,
  isDragActive: false,
  isDragOver: false,
  skillDialog: null,
  isMCPEnabled: true,
  connectorsDialog: null,
  selectedActionType: undefined,
  selectedSkill: undefined,
  dictation: 'off',
}

const CONVERSATION_ID_CONTROL = {
  options: CONVERSATIONS.map((conversation) => conversation.uuid),
  control: { type: 'select' as const },
}

const meta: Meta<CustomArgs> = {
  title: 'AI Chat/Conversation',
  parameters: {
    layout: 'fullscreen',
  },
  argTypes: {
    ...InferControlsFromArgs(args),
    conversation_content: {
      options: CONVERSATION_TYPES,
      control: { type: 'select' },
    },
    currentErrorState: {
      options: getKeysForMojomEnum(Mojom.APIError),
      control: { type: 'select' },
    },
    toolUseTaskState: {
      options: getKeysForMojomEnum(Mojom.TaskState),
      control: { type: 'select' },
    },
    mcpServerStatus: {
      options: getKeysForMojomEnum(Mojom.MCPServerStatus),
      control: { type: 'select' },
    },
    capabilitiesEnabled: {
      options: getKeysForMojomEnum(Mojom.ConversationCapability),
      control: { type: 'multi-select' },
    },
    suggestionStatus: {
      options: getKeysForMojomEnum(Mojom.SuggestionGenerationStatus),
      control: { type: 'select' },
    },
    model: {
      options: MODELS.map((model) => model.displayName),
      control: { type: 'select' },
    },
    conversationListCount: {
      control: { type: 'number' },
    },
    deletingConversationId: CONVERSATION_ID_CONTROL,
    generatingConversationId: CONVERSATION_ID_CONTROL,
    completedNotViewedConversationId: CONVERSATION_ID_CONTROL,
    awaitingUserInputConversationId: CONVERSATION_ID_CONTROL,
    dictation: {
      options: ['off', ...FAKE_DICTATION_OUTCOMES],
      control: { type: 'select' },
    },
    ratingTurnUuid: {
      options: [{ isLiked: true, turnUuid: 'turn-uuid' }],
      control: { type: 'select' },
    },
    connectorsDialog: {
      options: [null, 'list', 'add', 'edit'],
      control: { type: 'select' },
    },
  },
  args,
  decorators: [
    (Story, options) => {
      const [args, setArgs] = useArgs<CustomArgs>()
      return (
        <StoryContext
          args={args}
          setArgs={setArgs}
        >
          <Story />
        </StoryContext>
      )
    },
  ],
}

async function getConversationContent(
  conversationType: (typeof CONVERSATION_TYPES)[number],
): Promise<Mojom.ConversationTurn[]> {
  // When adding new varieties of conversation content, add it to one of these
  // cases or create a new case for any sub-variations of the content's rendering.
  // These files are created from real data by enabling the
  // brave://flags/#brave-ai-chat-export-json feature flag and clicking the
  // "Copy entire conversation" menu item with alt+meta keys pressed.
  // Then get the content in devtools with `copy(JSON.parse(_your_pasted_content_.data))`
  // and paste it as the ConversationDataJson literal of a new file in
  // ./conversations, so that the type checker validates the shape.
  let serializedContent: ConversationDataJson | undefined
  switch (conversationType) {
    case 'ALL':
      serializedContent = (await import('./conversations/all')).default
      break
    case 'MEMORY':
      serializedContent = (await import('./conversations/memory')).default
      break
    case 'SEARCH':
      serializedContent = (await import('./conversations/search')).default
      break
    case 'SEARCHING':
      serializedContent = (await import('./conversations/searching')).default
      break
    case 'WEATHER':
      serializedContent = (await import('./conversations/weather')).default
      break
    case 'CODE_EXECUTION':
      serializedContent = (await import('./conversations/code_execution'))
        .default
      break
    case 'MULTI_TOOL_MULTI_TURN':
      serializedContent = (
        await import('./conversations/multi_tool_multi_turn')
      ).default
      break
    case 'MULTI_TOOL_MULTI_TURN_IN_PROGRESS':
      serializedContent = (
        await import('./conversations/multi_tool_multi_turn_in_progress')
      ).default
      break
    case 'THREADS':
      serializedContent = (await import('./conversations/threads')).default
      break
  }

  if (serializedContent) {
    return parseConversationData(JSON.stringify(serializedContent)).messages
  }

  return []
}

function getGenerationStates(args: CustomArgs) {
  const states: { [uuid: string]: Mojom.ConversationGenerationState } = {}
  if (args.generatingConversationId) {
    states[args.generatingConversationId] =
      Mojom.ConversationGenerationState.kGenerating
  }
  if (args.completedNotViewedConversationId) {
    states[args.completedNotViewedConversationId] =
      Mojom.ConversationGenerationState.kCompletedNotViewed
  }
  if (args.awaitingUserInputConversationId) {
    states[args.awaitingUserInputConversationId] =
      Mojom.ConversationGenerationState.kAwaitingUserInput
  }
  return states
}

function getPluralStringForStory(key: string, count: number) {
  if (key !== S.CHAT_UI_THREAD_REPLIES_LABEL) {
    return ''
  }
  return count === 1 ? 'Thread (1 reply)' : `Thread (${count} replies)`
}

function StoryContext(
  props: React.PropsWithChildren<{
    args: CustomArgs
    setArgs: (newArgs: Partial<CustomArgs>) => void
  }>,
) {
  const { args } = props
  // Ref holds current args - for inside function lookup
  const argsRef = React.useRef(args)
  argsRef.current = args

  // An in-memory host, so that changes made in the connectors dialog show.
  const mcpServers = React.useRef(SAMPLE_MCP_SERVERS)

  // The connectors attached to the conversation, which the attachments menu
  // attaches and detaches.
  const attachedMCPServerIds = React.useRef<string[]>([])
  const hasAttachedMCPServer = React.useRef<boolean>(undefined)
  if (hasAttachedMCPServer.current !== args.hasAttachedMCPServer) {
    hasAttachedMCPServer.current = args.hasAttachedMCPServer
    attachedMCPServerIds.current = args.hasAttachedMCPServer
      ? [SAMPLE_MCP_SERVERS[0].id]
      : []
  }
  const conversationUIObserver = React.useRef<
    Mojom.ConversationUIInterface | undefined
  >(undefined)
  const setAttachedMCPServerIds = (ids: string[]) => {
    attachedMCPServerIds.current = ids
    conversationUIObserver.current?.onAssociatedContentInfoChanged(
      getAssociatedContent(),
    )
  }

  // Whether Leo can use each connector. The issue tracker's comes from the
  // controls, and the documentation search isn't responding.
  const mcpServerStatuses = React.useRef<Record<string, Mojom.MCPServerStatus>>(
    {},
  )
  const mcpServerStatusArg = React.useRef<string>(undefined)
  if (mcpServerStatusArg.current !== args.mcpServerStatus) {
    mcpServerStatusArg.current = args.mcpServerStatus
    mcpServerStatuses.current = {
      [SAMPLE_MCP_SERVERS[0].id]: Mojom.MCPServerStatus[args.mcpServerStatus],
      'mcp-server-docs': Mojom.MCPServerStatus.kNotResponding,
    }
  }
  const getMCPServerStatus = (id: string) =>
    mcpServerStatuses.current[id] ?? Mojom.MCPServerStatus.kAvailable
  const setMCPServerStatus = (id: string, status: Mojom.MCPServerStatus) => {
    mcpServerStatuses.current = { ...mcpServerStatuses.current, [id]: status }
    mcpHostObserver.current?.onServerStatusesChanged(mcpServerStatuses.current)
    conversationUIObserver.current?.onAssociatedContentInfoChanged(
      getAssociatedContent(),
    )
  }
  // The documentation search still doesn't respond, and the rest come back.
  const reconnectMCPServer = (id: string) => {
    setMCPServerStatus(id, Mojom.MCPServerStatus.kChecking)
    setTimeout(
      () =>
        setMCPServerStatus(
          id,
          id === 'mcp-server-docs'
            ? Mojom.MCPServerStatus.kNotResponding
            : Mojom.MCPServerStatus.kAvailable,
        ),
      2000,
    )
  }

  // Compute derived values from args for UntrustedConversationContext
  const getAssociatedContent = (): Mojom.AssociatedContent[] => {
    const content: Mojom.AssociatedContent[] = []
    if (argsRef.current.hasAssociatedContent) {
      content.push(ASSOCIATED_CONTENT)
    }
    if (argsRef.current.hasAttachedTools) {
      content.push(ASSOCIATED_CONTENT_WITH_TOOLS)
    }
    for (const server of mcpServers.current) {
      if (attachedMCPServerIds.current.includes(server.id)) {
        content.push(
          getAssociatedMCPServer(
            server,
            getMCPServerStatus(server.id),
            server.id === SAMPLE_MCP_SERVERS[0].id
              && argsRef.current.mcpServerMissedLatestAnswer,
          ),
        )
      }
    }
    if (content.length === 0) {
      content.push(new Mojom.AssociatedContent())
    }
    return content
  }

  const activeChatContext: SelectedChatDetails = {
    // api instance not needed when we're providing ConversationContext directly
    api: undefined!,
    selectedConversationId: CONVERSATIONS[0].uuid,
    updateSelectedConversationId: () => {},
    createNewConversation: () => {},
    createNewConversationWithWorkspace: () => {},
    isMainConversation: argsRef.current.isDefaultConversation,
    openMainConversation: () => {},
    openThread: () => {},
  }

  const currentError = Mojom.APIError[args.currentErrorState]
  const currentModel =
    MODELS.find((m) => m.displayName === argsRef.current.model) ?? MODELS[0]

  const getConversationHistory = () =>
    getConversationContent(argsRef.current.conversation_content)

  const getConversationThreads = async (): Promise<Mojom.Thread[]> => {
    const history = await getConversationHistory()
    return history
      .flatMap((turn) =>
        turn.childThreadUuids.map((threadUuid) => ({ turn, threadUuid })),
      )
      .map(({ turn, threadUuid }, index) => ({
        uuid: threadUuid,
        conversationUuid: CONVERSATIONS[1].uuid,
        originConversationEntryUuid: turn.uuid ?? '',
        totalTokens: BigInt(0),
        trimmedTokens: BigInt(0),
        // Vary the reply count so each indicator label variant is shown.
        entryCount: [0, 1, 4][index % 3],
      }))
  }

  const isFakeSpeechRecognitionInstalled = useFakeSpeechRecognition(() =>
    argsRef.current.dictation === 'off' ? 'speech' : argsRef.current.dictation,
  )

  // The composer text, so that dictation can change it. The inputText arg
  // sets it again.
  const [inputText, setInputText] = React.useState(args.inputText)
  React.useEffect(() => setInputText(args.inputText), [args.inputText])

  const mcpHostObserver = React.useRef<
    Mojom.MCPHostObserverInterface | undefined
  >(undefined)
  const setMCPServers = (servers: Mojom.MCPServer[]) => {
    mcpServers.current = servers
    // Like the browser's, it arrives as its own message.
    setTimeout(() => mcpHostObserver.current?.onServersChanged(servers))
  }
  const saveMCPServer = (
    id: string,
    params: Mojom.MCPServerParams,
    token: string | null,
  ) => {
    const old = mcpServers.current.find((server) => server.id === id)
    const server: Mojom.MCPServer = {
      ...params,
      id,
      slug: old?.slug ?? id,
      hasToken: !!token || !!old?.hasToken,
      tokenUnreadable: !token && !!old?.tokenUnreadable,
    }
    setMCPServers(
      old
        ? mcpServers.current.map((s) => (s.id === id ? server : s))
        : [...mcpServers.current, server],
    )
    return Promise.resolve(server)
  }

  const [connectorsDialog, setConnectorsDialog] =
    React.useState<ConnectorsDialog | null>(null)
  React.useEffect(() => {
    setConnectorsDialog(
      args.connectorsDialog === 'list'
        ? { view: 'list' }
        : args.connectorsDialog === 'add'
          ? { view: 'editor' }
          : args.connectorsDialog === 'edit'
            ? { view: 'editor', serverId: SAMPLE_MCP_SERVERS[0].id }
            : null,
    )
  }, [args.connectorsDialog])

  return (
    <MockContext
      service={{
        getConversations: () => {
          const count = argsRef.current.conversationListCount
          const conversations =
            CONVERSATIONS.length <= count
              ? CONVERSATIONS
              : CONVERSATIONS.slice(0, count)
          return Promise.resolve({ conversations })
        },
        getActionMenuList: () => Promise.resolve({ actionList: ACTIONS_LIST }),
        getSkills: () => Promise.resolve({ skills: SAMPLE_SKILLS }),
        getPremiumStatus: () =>
          Promise.resolve({
            status: argsRef.current.isPremiumUser
              ? argsRef.current.isPremiumUserDisconnected
                ? Mojom.PremiumStatus.ActiveDisconnected
                : Mojom.PremiumStatus.Active
              : Mojom.PremiumStatus.Inactive,
            info: null,
          }),
        getConversationShares: () =>
          Promise.resolve({ shares: SAMPLE_CONVERSATION_SHARES }),
      }}
      bookmarksService={{
        getBookmarks: () => Promise.resolve({ bookmarks: SAMPLE_BOOKMARKS }),
      }}
      historyService={{
        getHistory: () =>
          Promise.resolve({
            history: argsRef.current.isHistoryEnabled
              ? SAMPLE_HISTORY_ENTRIES
              : [],
          }),
      }}
      dictationHandler={{
        getDictationLocales: () =>
          Promise.resolve({
            locales: argsRef.current.dictation === 'off' ? [] : ['en-US'],
            selectedLocale: argsRef.current.dictation === 'off' ? '' : 'en-US',
            canDownloadMoreLocales: false,
          }),
      }}
      uiHandler={{
        associateMCPServer: (serverId: string) => {
          if (!attachedMCPServerIds.current.includes(serverId)) {
            setAttachedMCPServerIds([...attachedMCPServerIds.current, serverId])
          }
        },
        disassociateContent: (content: Mojom.AssociatedContent) => {
          setAttachedMCPServerIds(
            attachedMCPServerIds.current.filter(
              (id) => id !== content.mcpServer?.serverId,
            ),
          )
        },
        getPluralString: (key: string, count: number) =>
          Promise.resolve({
            pluralString:
              key === S.CHAT_UI_CONNECTOR_TEST_SUCCESS
                ? `Connected, and found ${count} tools`
                : key === S.CHAT_UI_CONNECTOR_TOOL_COUNT
                  ? `${count} tools`
                  : '',
          }),
      }}
      mcpHost={{
        getServers: () => Promise.resolve({ servers: mcpServers.current }),
        getServerStatuses: () =>
          Promise.resolve({ statuses: mcpServerStatuses.current }),
        reconnectServer: reconnectMCPServer,
        addServer: (params, token) =>
          saveMCPServer(`mcp-server-${Date.now()}`, params, token),
        updateServer: saveMCPServer,
        clearServerToken: (id) => {
          const server = mcpServers.current.find((s) => s.id === id)
          if (!server) {
            return Promise.reject(Mojom.MCPServerError.kNotFound)
          }
          const updated = { ...server, hasToken: false, tokenUnreadable: false }
          setMCPServers(
            mcpServers.current.map((s) => (s.id === id ? updated : s)),
          )
          return Promise.resolve(updated)
        },
        removeServer: (id) => {
          setMCPServers(mcpServers.current.filter((s) => s.id !== id))
          return Promise.resolve({ error: null })
        },
        getServerTools: (id) =>
          id === 'mcp-server-docs'
            ? new Promise((resolve, reject) =>
                setTimeout(
                  () => reject(Mojom.MCPServerError.kConnectionFailed),
                  2000,
                ),
              )
            : Promise.resolve(SAMPLE_MCP_SERVER_TOOLS),
      }}
      mcpHostObserverRef={mcpHostObserver}
      conversationUIObserverRef={conversationUIObserver}
      initialState={React.useMemo(
        () => ({
          tabs: SAMPLE_TABS,
          conversationGenerationState: getGenerationStates(args),
          isStandalone: args.isStandalone,
          serviceState: {
            hasAcceptedAgreement: args.hasAcceptedAgreement,
            isStoragePrefEnabled: args.isStoragePrefEnabled,
            isStorageNoticeDismissed: args.isStorageNoticeDismissed,
            canShowPremiumPrompt: args.canShowPremiumPrompt,
            isContentAgentUserSelectable: args.isContentAgentUserSelectable,
          },
        }),
        [args],
      )}
      conversationHandler={{
        getState: () => {
          return Promise.resolve({
            conversationState: {
              conversationUuid: argsRef.current.isNewConversation
                ? 'new-conversation'
                : CONVERSATIONS[1].uuid,
              isRequestInProgress: argsRef.current.isGenerating,
              currentModelKey: currentModel.key,
              defaultModelKey: MODELS[0].key,
              allModels: MODELS,
              associatedContent: getAssociatedContent(),
              error: currentError,
              errorDetails: undefined,
              temporary: argsRef.current.isTemporaryChat,
              toolUseTaskState:
                Mojom.TaskState[argsRef.current.toolUseTaskState],
              capabilitiesEnabled: argsRef.current.capabilitiesEnabled.map(
                (value) => Mojom.ConversationCapability[value],
              ),
              isContentAgentChosen: argsRef.current.isContentAgentChosen,
              visionModelSwitchKey: argsRef.current
                .isWaitingForVisionModelSwitch
                ? MODELS.find((model) => model.visionSupport)?.key
                : undefined,
            },
          })
        },
        getConversationHistory: async () => ({
          conversationHistory: await getConversationHistory(),
        }),
        getContentTools: () => Promise.resolve({ tools: SAMPLE_CONTENT_TOOLS }),
        dismissMCPServerNotice: () =>
          props.setArgs({ mcpServerMissedLatestAnswer: false }),
      }}
      conversationProps={{
        selectedConversationId: activeChatContext.selectedConversationId,
        isMainConversation: activeChatContext.isMainConversation,
      }}
      // Overrides for values that come from internal hooks (useState, etc.)
      // and can't be controlled via API mocks

      aiChatOverrides={{
        conversationEntriesComponent: StorybookConversationEntries,
        editingConversationId: args.editingConversationId,
        deletingConversationId: args.deletingConversationId,
        initialized: args.initialized,
        isAIChatAgentProfileFeatureEnabled:
          args.isAIChatAgentProfileFeatureEnabled,
        isAIChatAgentProfile: args.isAIChatAgentProfile,
        isMobile: args.isMobile,
        isHistoryFeatureEnabled: args.isHistoryEnabled,
        isThreadsFeatureEnabled: true,
        isWorkspaceToolsEnabled: args.isWorkspaceToolsEnabled,
        isConversationShareEnabled: true,
        isAIChatExportJSONEnabled: true,
        skillDialog: args.skillDialog,
        isMCPEnabled: args.isMCPEnabled,
        connectorsDialog,
        setConnectorsDialog,
      }}
      conversationOverrides={{
        isFeedbackFormVisible: args.isFeedbackFormVisible,
        ratingTurnUuid: args.ratingTurnUuid,
        inputText,
        setInputText,
        selectedActionType: args.selectedActionType,
        selectedSkill: args.selectedSkill,
        attachmentsDialog: args.attachmentsDialog,
        isDragActive: args.isDragActive,
        isDragOver: args.isDragOver,
        isUploadingFiles: args.isUploadingFiles,
      }}
      deps={[...Object.values(args)]}
    >
      <ActiveChatContext.Provider value={activeChatContext}>
        <UntrustedMockContext
          conversationHandler={{
            getConversationHistory: async (_threadUuid: string | null) => ({
              conversationHistory: await getConversationHistory(),
            }),
            getConversationThreads: async () => ({
              threads: await getConversationThreads(),
            }),
          }}
          uiHandler={{
            getPluralString: (key: string, count: number) =>
              Promise.resolve({
                pluralString: getPluralStringForStory(key, count),
              }),
            hasMemory: (memory: string) => {
              // Return false for the "undone" example to show undone state
              if (memory === 'Likes cats') {
                return Promise.resolve({ exists: false })
              }
              // Return true for others to show success state
              return Promise.resolve({ exists: true })
            },
          }}
          initialState={{
            conversationEntriesState: {
              isGenerating: args.isGenerating,
              isToolExecuting: args.isToolExecuting,
              toolUseTaskState: Mojom.TaskState[args.toolUseTaskState],
              isLeoModel: true,
              contentUsedPercentage: args.shouldShowLongPageWarning ? 48 : 100,
              visualContentUsedPercentage:
                args.shouldShowLongVisualContentWarning ? 75 : undefined,
              totalTokens: BigInt(args.totalTokens),
              trimmedTokens: BigInt(args.trimmedTokens),
              canSubmitUserEntries: currentError === Mojom.APIError.None,
              suggestedQuestions: argsRef.current.hasSuggestedQuestions
                ? SAMPLE_QUESTIONS
                : argsRef.current.hasAssociatedContent
                  ? [SAMPLE_QUESTIONS[0]]
                  : [],
              suggestionStatus:
                Mojom.SuggestionGenerationStatus[
                  argsRef.current.suggestionStatus
                ],
              allModels: MODELS,
              currentModelKey: currentModel?.key ?? '',
              conversationCapabilities: args.capabilitiesEnabled.map(
                (value) => Mojom.ConversationCapability[value],
              ),
            },
            serviceState: {
              hasAcceptedAgreement: args.hasAcceptedAgreement,
              isStoragePrefEnabled: args.isStoragePrefEnabled,
              isStorageNoticeDismissed: args.isStorageNoticeDismissed,
              canShowPremiumPrompt: args.canShowPremiumPrompt,
              isContentAgentUserSelectable: args.isContentAgentUserSelectable,
            },
          }}
          overrides={{
            isMobile: args.isMobile,
            isHistoryFeatureEnabled: args.isHistoryEnabled,
            isThreadsFeatureEnabled: true,
            associatedContent: getAssociatedContent(),
          }}
          deps={[...Object.values(args)]}
        >
          {/* The composer looks for the Web Speech API when it renders. */}
          {isFakeSpeechRecognitionInstalled && props.children}
        </UntrustedMockContext>
      </ActiveChatContext.Provider>
    </MockContext>
  )
}

export default meta

type Story = StoryObj<CustomArgs>

function GetPanelStory(withArgs: Partial<CustomArgs> = args): Story {
  return {
    args: withArgs,
    render: () => {
      return (
        <div className={styles.container}>
          <Main />
        </div>
      )
    },
  }
}

export const _Panel = GetPanelStory({
  conversation_content: 'ALL',
})

export const _WithAttachedTools = GetPanelStory({
  conversation_content: 'ALL',
  hasAttachedTools: true,
})

export const _WithAttachedMCPServer = GetPanelStory({
  conversation_content: 'ALL',
  hasAttachedMCPServer: true,
})

// An attached connector that Leo can't use is shown as a warning, before and
// after a message is sent.
export const _WithConnectorNotResponding = GetPanelStory({
  conversation_content: 'ALL',
  model: MODELS[1].displayName,
  hasAttachedMCPServer: true,
  mcpServerStatus: 'kNotResponding',
})

export const _WithConnectorNeedingToken = GetPanelStory({
  conversation_content: 'ALL',
  model: MODELS[1].displayName,
  hasAttachedMCPServer: true,
  mcpServerStatus: 'kAuthRequired',
})

export const _WithConnectorUnavailable = GetPanelStory({
  conversation_content: 'ALL',
  model: MODELS[1].displayName,
  hasAttachedMCPServer: true,
  mcpServerStatus: 'kUnavailable',
})

// The latest answer was written without a connector, so the page says so.
export const _WithConnectorNotice = GetPanelStory({
  conversation_content: 'ALL',
  model: MODELS[1].displayName,
  hasAttachedMCPServer: true,
  mcpServerStatus: 'kNotResponding',
  mcpServerMissedLatestAnswer: true,
})

export const _WithConnectorNoticeNeedingToken = GetPanelStory({
  conversation_content: 'ALL',
  model: MODELS[1].displayName,
  hasAttachedMCPServer: true,
  mcpServerStatus: 'kAuthRequired',
  mcpServerMissedLatestAnswer: true,
})

// Connectors are offered to a model that can use tools, in the attachments
// menu and as mentions.
export const _WithConnectorMentions = GetPanelStory({
  conversation_content: 'ALL',
  model: MODELS[1].displayName,
  hasAttachedMCPServer: true,
  inputText: ['@'],
})

export const _WithConnectors = GetPanelStory({
  conversation_content: 'ALL',
  connectorsDialog: 'list',
})

export const _WithConnectorEditor = GetPanelStory({
  conversation_content: 'ALL',
  connectorsDialog: 'edit',
})

export const _WithVisionModelSwitch = GetPanelStory({
  conversation_content: 'ALL',
  isWaitingForVisionModelSwitch: true,
})

export const _WithSearch = GetPanelStory({
  conversation_content: 'SEARCH',
})

export const _WithSearching = GetPanelStory({
  conversation_content: 'SEARCHING',
  isGenerating: true,
})

export const _WithDictation = GetPanelStory({
  conversation_content: 'ALL',
  // An API error disables the mic.
  currentErrorState: 'None',
  dictation: 'speech',
})

export const _WithMemory = GetPanelStory({
  conversation_content: 'MEMORY',
})

export const _WithCodeExecution = GetPanelStory({
  conversation_content: 'CODE_EXECUTION',
})

export const _WithMultipleToolsMultipleTurns = GetPanelStory({
  conversation_content: 'MULTI_TOOL_MULTI_TURN',
})

export const _WithMultipleToolsMultipleTurnsInProgress = GetPanelStory({
  conversation_content: 'MULTI_TOOL_MULTI_TURN_IN_PROGRESS',
  isGenerating: true,
  isToolExecuting: true,
})

export const _WithWeather = GetPanelStory({
  conversation_content: 'WEATHER',
})

export const _WithThreads = GetPanelStory({
  conversation_content: 'THREADS',
})

export const _FullPage = {
  args: {
    isStandalone: true,
    isDefaultConversation: false,
  },
  render: () => {
    return (
      <div className={styles.containerFull}>
        <FullPage />
      </div>
    )
  },
}

export const _FullPageWithGenerationStatus = {
  ..._FullPage,
  args: {
    ..._FullPage.args,
    generatingConversationId: CONVERSATIONS[0].uuid,
    completedNotViewedConversationId: CONVERSATIONS[2].uuid,
    awaitingUserInputConversationId: CONVERSATIONS[1].uuid,
  },
}

// Simulates the Android full page. The viewport is narrowed so that
// `useIsSmall` (max-width: 1024px) is true alongside `isMobile`.
export const _FullPageMobile = {
  ..._FullPage,
  args: {
    ..._FullPage.args,
    isMobile: true,
  },
  parameters: {
    viewport: {
      defaultViewport: 'mobile2',
    },
  },
}

export const _NewFullpageConversation = {
  args: {
    isNewConversation: true,
    isStandalone: true,
    conversationUuid: undefined,
    conversation_content: 'NONE',
    hasSiteInfo: false,
  },
  render: () => {
    return (
      <div className={styles.container}>
        <FullPage />
      </div>
    )
  },
}

export const _Loading = {
  args: {
    initialized: false,
  },
  render: () => {
    return (
      <div className={styles.container}>
        <Loading />
      </div>
    )
  },
}
