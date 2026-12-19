// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '$test-utils/disable_custom_elements'

import * as React from 'react'
import {
  render,
  screen,
  act,
  fireEvent,
  waitFor,
  within,
} from '@testing-library/react'
import { MockContext } from '../../state/mock_context'
import { ActiveChatContext } from '../../state/active_chat_context'
import { useAIChat } from '../../state/ai_chat_context'
import { clearAllDataForTesting } from '$web-common/api'
import ConversationsList from './index'
import FeatureMenu from '../feature_button_menu'
import * as Mojom from '../../../common/mojom'
import { ConversationGenerationState as CG } from '../../../common/mojom'

const mockConversations: Mojom.Conversation[] = [
  {
    uuid: 'uuid-1',
    title: 'How to use TypeScript',
    updatedTime: { internalValue: BigInt(0) },
    hasContent: true,
    modelKey: undefined,
    totalTokens: BigInt(0),
    trimmedTokens: BigInt(0),
    temporary: false,
    pinnedTime: undefined,
    associatedContent: [],
  },
  {
    uuid: 'uuid-2',
    title: 'Brave browser features',
    updatedTime: { internalValue: BigInt(0) },
    hasContent: true,
    modelKey: undefined,
    totalTokens: BigInt(0),
    trimmedTokens: BigInt(0),
    temporary: false,
    pinnedTime: undefined,
    associatedContent: [],
  },
  {
    uuid: 'uuid-3',
    title: 'React performance tips',
    updatedTime: { internalValue: BigInt(0) },
    hasContent: true,
    modelKey: undefined,
    totalTokens: BigInt(0),
    trimmedTokens: BigInt(0),
    temporary: false,
    pinnedTime: undefined,
    associatedContent: [],
  },
]

async function renderConversationsList(
  ...args: Parameters<typeof render>
): Promise<ReturnType<typeof render>> {
  let result: ReturnType<typeof render>
  await act(async () => {
    result = render(...args)
  })
  return result!
}

function makeConversation(
  uuid: string,
  title: string,
  workspaceUuids: string[] = [],
  pinnedTime?: number,
): Mojom.Conversation {
  return {
    uuid,
    title,
    updatedTime: { internalValue: BigInt(0) },
    hasContent: true,
    modelKey: undefined,
    totalTokens: BigInt(0),
    trimmedTokens: BigInt(0),
    temporary: false,
    pinnedTime:
      pinnedTime === undefined
        ? undefined
        : { internalValue: BigInt(pinnedTime) },
    associatedContent: workspaceUuids.map((workspaceUuid) => ({
      uuid: `${uuid}-${workspaceUuid}`,
      contentType: Mojom.ContentType.Workspace,
      title: 'Workspace',
      contentId: 0,
      url: { url: `workspace://${workspaceUuid}` },
      contentUsedPercentage: 100,
      conversationTurnUuid: 'turn-uuid',
      toolsAttached: true,
    })),
  }
}

function renderWithConversations(
  conversations: Mojom.Conversation[],
  isWorkspaceToolsEnabled = true,
  {
    service = {},
    generationStates = {},
    list = <ConversationsList />,
  }: {
    service?: Partial<Mojom.ServiceInterface>
    generationStates?: { [uuid: string]: Mojom.ConversationGenerationState }
    list?: React.ReactNode
  } = {},
) {
  return renderConversationsList(
    <MockContext
      service={{
        getConversations: () => Promise.resolve({ conversations }),
        ...service,
      }}
      initialState={{
        serviceState: { isStoragePrefEnabled: true },
        conversationGenerationState: generationStates,
      }}
      aiChatOverrides={{ isWorkspaceToolsEnabled }}
    >
      {list}
    </MockContext>,
  )
}

interface ApiRef {
  current?: ReturnType<typeof useAIChat>['api']
}

// Gives a test the api, to update the list as the service would.
function CaptureApi({ apiRef }: { apiRef: ApiRef }) {
  const { api } = useAIChat()
  React.useEffect(() => {
    apiRef.current = api
  }, [api])
  return null
}

function getIconNames(container: HTMLElement) {
  return [...container.querySelectorAll('leo-icon')].map(
    (icon) => 'name' in icon && icon.name,
  )
}

function getTitles(container: HTMLElement) {
  return within(container)
    .getAllByTestId('conversation-title')
    .map((el) => el.textContent)
}

// Renders |list| with |activeUuid| bound and the given generation states, and
// waits for the conversations to show.
async function renderWithGeneration(
  activeUuid: string,
  generationStates: { [uuid: string]: Mojom.ConversationGenerationState },
  list: React.ReactNode = <ConversationsList />,
) {
  await renderConversationsList(
    <MockContext
      service={{
        getConversations: () =>
          Promise.resolve({ conversations: mockConversations }),
      }}
      initialState={{
        serviceState: { isStoragePrefEnabled: true },
        conversationState: { conversationUuid: activeUuid },
        conversationGenerationState: generationStates,
      }}
    >
      {list}
    </MockContext>,
  )
  await waitFor(() => {
    expect(screen.getByText('How to use TypeScript')).toBeInTheDocument()
  })
}

async function expectIndicators(
  generating: number,
  completed: number,
  awaitingUserInput = 0,
) {
  await waitFor(() => {
    expect(document.querySelectorAll('.generatingIndicator').length).toBe(
      generating,
    )
    expect(document.querySelectorAll('.completedIndicator').length).toBe(
      completed,
    )
    expect(
      document.querySelectorAll('.awaitingUserInputIndicator').length,
    ).toBe(awaitingUserInput)
  })
}

describe('ConversationsList', () => {
  beforeEach(() => {
    clearAllDataForTesting()
    jest.clearAllMocks()
  })

  describe('Rendering', () => {
    it('renders all conversations when storage pref is enabled', async () => {
      await renderConversationsList(
        <MockContext
          service={{
            getConversations: () =>
              Promise.resolve({ conversations: mockConversations }),
          }}
          initialState={{
            serviceState: { isStoragePrefEnabled: true },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(screen.getByText('How to use TypeScript')).toBeInTheDocument()
        expect(screen.getByText('Brave browser features')).toBeInTheDocument()
        expect(screen.getByText('React performance tips')).toBeInTheDocument()
      })
    })

    it('shows empty history notice when storage pref is enabled but no conversations', async () => {
      await renderConversationsList(
        <MockContext
          initialState={{
            serviceState: { isStoragePrefEnabled: true },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(
          screen.getByText('CHAT_UI_NOTICE_CONVERSATION_HISTORY_EMPTY'),
        ).toBeInTheDocument()
      })
    })

    it('shows disabled storage pref notice when storage pref is disabled', async () => {
      await renderConversationsList(
        <MockContext
          initialState={{
            serviceState: { isStoragePrefEnabled: false },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(
          screen.getByText(
            'CHAT_UI_NOTICE_CONVERSATION_HISTORY_TITLE_DISABLED_PREF',
          ),
        ).toBeInTheDocument()
      })
    })

    it('does not render the filter input when there are no conversations', async () => {
      const { container } = await renderConversationsList(
        <MockContext
          initialState={{
            serviceState: { isStoragePrefEnabled: true },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(container.querySelector('leo-input')).not.toBeInTheDocument()
      })
    })

    it('renders the filter input when there are conversations', async () => {
      const { container } = await renderConversationsList(
        <MockContext
          service={{
            getConversations: () =>
              Promise.resolve({ conversations: mockConversations }),
          }}
          initialState={{
            serviceState: { isStoragePrefEnabled: true },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(container.querySelector('leo-input')).toBeInTheDocument()
      })
    })
  })

  describe('Filter', () => {
    it('filters conversations by title', async () => {
      const { container } = await renderConversationsList(
        <MockContext
          service={{
            getConversations: () =>
              Promise.resolve({ conversations: mockConversations }),
          }}
          initialState={{
            serviceState: { isStoragePrefEnabled: true },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(screen.getByText('How to use TypeScript')).toBeInTheDocument()
      })

      // Simulate the Leo input's custom 'input' event with a value property
      const leoInput = container.querySelector('leo-input')!
      act(() => {
        leoInput.dispatchEvent(
          Object.assign(new Event('input', { bubbles: true }), {
            value: 'brave',
          }),
        )
      })

      await waitFor(() => {
        expect(screen.getByText('Brave browser features')).toBeInTheDocument()
        expect(
          screen.queryByText('How to use TypeScript'),
        ).not.toBeInTheDocument()
        expect(
          screen.queryByText('React performance tips'),
        ).not.toBeInTheDocument()
      })
    })

    it('filter is case-insensitive', async () => {
      const { container } = await renderConversationsList(
        <MockContext
          service={{
            getConversations: () =>
              Promise.resolve({ conversations: mockConversations }),
          }}
          initialState={{
            serviceState: { isStoragePrefEnabled: true },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(screen.getByText('How to use TypeScript')).toBeInTheDocument()
      })

      const leoInput = container.querySelector('leo-input')!
      act(() => {
        leoInput.dispatchEvent(
          Object.assign(new Event('input', { bubbles: true }), {
            value: 'TYPESCRIPT',
          }),
        )
      })

      await waitFor(() => {
        expect(screen.getByText('How to use TypeScript')).toBeInTheDocument()
        expect(
          screen.queryByText('Brave browser features'),
        ).not.toBeInTheDocument()
      })
    })

    it('shows all conversations when filter is cleared', async () => {
      const { container } = await renderConversationsList(
        <MockContext
          service={{
            getConversations: () =>
              Promise.resolve({ conversations: mockConversations }),
          }}
          initialState={{
            serviceState: { isStoragePrefEnabled: true },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(screen.getByText('How to use TypeScript')).toBeInTheDocument()
      })

      const leoInput = container.querySelector('leo-input')!

      act(() => {
        leoInput.dispatchEvent(
          Object.assign(new Event('input', { bubbles: true }), {
            value: 'brave',
          }),
        )
      })

      await waitFor(() => {
        expect(
          screen.queryByText('How to use TypeScript'),
        ).not.toBeInTheDocument()
      })

      act(() => {
        leoInput.dispatchEvent(
          Object.assign(new Event('input', { bubbles: true }), { value: '' }),
        )
      })

      await waitFor(() => {
        expect(screen.getByText('How to use TypeScript')).toBeInTheDocument()
        expect(screen.getByText('Brave browser features')).toBeInTheDocument()
        expect(screen.getByText('React performance tips')).toBeInTheDocument()
      })
    })

    it('shows no-results state when filter matches nothing', async () => {
      const { container } = await renderConversationsList(
        <MockContext
          service={{
            getConversations: () =>
              Promise.resolve({ conversations: mockConversations }),
          }}
          initialState={{
            serviceState: { isStoragePrefEnabled: true },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(screen.getByText('How to use TypeScript')).toBeInTheDocument()
      })

      const leoInput = container.querySelector('leo-input')!
      act(() => {
        leoInput.dispatchEvent(
          Object.assign(new Event('input', { bubbles: true }), {
            value: 'xyzzy',
          }),
        )
      })

      await waitFor(() => {
        expect(
          screen.getByText('AI_CHAT_CONVERSATION_LIST_FILTER_NO_RESULTS'),
        ).toBeInTheDocument()
        expect(
          screen.getByText(
            'AI_CHAT_CONVERSATION_LIST_FILTER_NO_RESULTS_SUBTITLE',
          ),
        ).toBeInTheDocument()
      })
    })

    it('does not show no-results state when filter is empty', async () => {
      await renderConversationsList(
        <MockContext
          service={{
            getConversations: () =>
              Promise.resolve({ conversations: mockConversations }),
          }}
          initialState={{
            serviceState: { isStoragePrefEnabled: true },
          }}
        >
          <ConversationsList />
        </MockContext>,
      )

      await waitFor(() => {
        expect(
          screen.queryByText('AI_CHAT_CONVERSATION_LIST_FILTER_NO_RESULTS'),
        ).not.toBeInTheDocument()
      })
    })
  })

  describe('Recent workspaces', () => {
    // Sorted most recently updated first, as provided by the service.
    const workspaceConversations = [
      makeConversation('c-1', 'Latest in workspace A', ['ws-a']),
      makeConversation('c-2', 'No workspace'),
      makeConversation('c-3', 'Only in workspace B', ['ws-b']),
      makeConversation('c-4', 'Created workspace A', ['ws-a']),
    ]

    it.each([
      ['workspace tools are disabled', workspaceConversations, false],
      ['no conversations have a workspace', mockConversations, true],
    ])('is not shown when %s', async (_, conversations, isEnabled) => {
      await renderWithConversations(conversations, isEnabled)

      await waitFor(() => {
        expect(screen.getAllByTestId('conversation-title').length).toBe(
          conversations.length,
        )
      })
      expect(screen.queryByTestId('recent-workspaces')).not.toBeInTheDocument()
    })

    it('lists the 5 most recent workspaces, labelled by their first conversation', async () => {
      const conversations = [
        ...Array.from({ length: 6 }, (_, i) =>
          makeConversation(`c-${i}`, `Conversation ${i}`, [`ws-${i}`]),
        ),
        makeConversation('c-6', 'Created workspace 0', ['ws-0']),
      ]
      await renderWithConversations(conversations)

      await waitFor(() => {
        expect(screen.getAllByTestId('workspace-item')).toHaveLength(5)
      })
      expect(
        screen.getAllByTestId('workspace-title').map((el) => el.textContent),
      ).toEqual([
        'Created workspace 0',
        'Conversation 1',
        'Conversation 2',
        'Conversation 3',
        'Conversation 4',
      ])
    })

    it('collapses the section and each workspace', async () => {
      await renderWithConversations(workspaceConversations)

      // The section starts expanded.
      const sectionToggle = await screen.findByTestId(
        'recent-workspaces-toggle',
      )
      expect(sectionToggle).toHaveAttribute('aria-expanded', 'true')
      expect(getIconNames(sectionToggle)).toEqual(['carat-up'])
      const workspaceA = screen.getAllByTestId('workspace-item')[0]
      const workspaceToggle = within(workspaceA).getByTestId('workspace-toggle')

      // Workspaces start collapsed, and expand to show their conversations.
      expect(workspaceToggle).toHaveAttribute('aria-expanded', 'false')
      expect(getIconNames(workspaceToggle)).toEqual(['carat-right', 'folder'])
      expect(
        within(workspaceA).queryAllByTestId('conversation-title'),
      ).toHaveLength(0)
      act(() => workspaceToggle.click())
      expect(workspaceToggle).toHaveAttribute('aria-expanded', 'true')
      expect(getIconNames(workspaceToggle)).toEqual([
        'carat-down',
        'folder-open',
      ])
      expect(
        within(workspaceA)
          .getAllByTestId('conversation-title')
          .map((el) => el.textContent),
      ).toEqual(['Latest in workspace A', 'Created workspace A'])

      act(() => sectionToggle.click())
      expect(sectionToggle).toHaveAttribute('aria-expanded', 'false')
      expect(getIconNames(sectionToggle)).toEqual(['carat-down'])
      expect(screen.queryByTestId('workspace-item')).not.toBeInTheDocument()
    })

    it('renaming from the workspace section only shows one rename input', async () => {
      const { container } = await renderWithConversations(
        workspaceConversations,
      )

      const workspaceB = (await screen.findAllByTestId('workspace-item'))[1]
      act(() => within(workspaceB).getByTestId('workspace-toggle').click())
      const link = within(workspaceB)
        .getByTestId('conversation-title')
        .closest('a')!
      act(() => {
        link.dispatchEvent(new MouseEvent('dblclick', { bubbles: true }))
      })

      await waitFor(() => {
        expect(container.querySelectorAll('input[type=text]')).toHaveLength(1)
      })
      expect(workspaceB.querySelector('input[type=text]')).toBeInTheDocument()
    })

    it('new button creates a conversation with the workspace', async () => {
      const createNewConversationWithWorkspace = jest.fn()
      const setIsConversationsListOpen = jest.fn()
      await renderConversationsList(
        <MockContext
          service={{
            getConversations: () =>
              Promise.resolve({ conversations: workspaceConversations }),
          }}
          aiChatOverrides={{ isWorkspaceToolsEnabled: true }}
        >
          <ActiveChatContext.Provider
            value={{
              api: undefined!,
              selectedConversationId: undefined,
              updateSelectedConversationId: () => {},
              createNewConversation: () => {},
              createNewConversationWithWorkspace,
              isMainConversation: false,
              openMainConversation: () => {},
            }}
          >
            <ConversationsList
              setIsConversationsListOpen={setIsConversationsListOpen}
            />
          </ActiveChatContext.Provider>
        </MockContext>,
      )

      const workspaceB = (await screen.findAllByTestId('workspace-item'))[1]
      act(() =>
        within(workspaceB).getByTestId('workspace-new-conversation').click(),
      )

      expect(createNewConversationWithWorkspace).toHaveBeenCalledWith({
        url: 'workspace://ws-b',
      })
      expect(setIsConversationsListOpen).toHaveBeenCalledWith(false)
    })

    it('is hidden while filtering', async () => {
      const { container } = await renderWithConversations(
        workspaceConversations,
      )
      await screen.findByTestId('recent-workspaces')

      act(() => {
        container.querySelector('leo-input')!.dispatchEvent(
          Object.assign(new Event('input', { bubbles: true }), {
            value: 'workspace',
          }),
        )
      })

      await waitFor(() => {
        expect(
          screen.queryByTestId('recent-workspaces'),
        ).not.toBeInTheDocument()
      })
    })
  })

  describe('Pinning', () => {
    // Sorted most recently updated first, as provided by the service.
    const pinningConversations = [
      makeConversation('c-1', 'Pinned first', [], 1),
      makeConversation('c-2', 'Recent one'),
      makeConversation('c-3', 'Pinned last', [], 2),
      makeConversation('c-4', 'Recent two'),
    ]

    it('shows no section headings when nothing is pinned', async () => {
      await renderWithConversations(mockConversations)

      await waitFor(() => {
        expect(screen.getAllByTestId('conversation-title')).toHaveLength(3)
      })
      expect(
        screen.queryByTestId('pinned-conversations'),
      ).not.toBeInTheDocument()
      expect(
        screen.queryByTestId('recent-conversations'),
      ).not.toBeInTheDocument()
    })

    it('lists pinned conversations, most recently pinned first, above the rest', async () => {
      await renderWithConversations(pinningConversations)

      const pinned = await screen.findByTestId('pinned-conversations')
      const recents = screen.getByTestId('recent-conversations')
      expect(getTitles(pinned)).toEqual(['Pinned last', 'Pinned first'])
      expect(getTitles(recents)).toEqual(['Recent one', 'Recent two'])
      expect(
        pinned.compareDocumentPosition(recents)
          & Node.DOCUMENT_POSITION_FOLLOWING,
      ).toBeTruthy()
    })

    it('collapses Pinned and Recents independently', async () => {
      await renderWithConversations(pinningConversations)

      const pinnedToggle = await screen.findByTestId(
        'pinned-conversations-toggle',
      )
      const recentsToggle = screen.getByTestId('recent-conversations-toggle')
      expect(pinnedToggle.tagName).toBe('BUTTON')
      expect(pinnedToggle).toHaveAttribute('aria-expanded', 'true')
      expect(recentsToggle).toHaveAttribute('aria-expanded', 'true')
      expect(
        document.getElementById(pinnedToggle.getAttribute('aria-controls')!),
      ).toBeInTheDocument()

      act(() => pinnedToggle.click())
      expect(pinnedToggle).toHaveAttribute('aria-expanded', 'false')
      expect(screen.queryByText('Pinned last')).not.toBeInTheDocument()
      expect(getTitles(screen.getByTestId('recent-conversations'))).toEqual([
        'Recent one',
        'Recent two',
      ])

      act(() => recentsToggle.click())
      expect(recentsToggle).toHaveAttribute('aria-expanded', 'false')
      expect(screen.queryAllByTestId('conversation-title')).toHaveLength(0)

      act(() => pinnedToggle.click())
      expect(getTitles(screen.getByTestId('pinned-conversations'))).toEqual([
        'Pinned last',
        'Pinned first',
      ])
    })

    it('shows no Recents section when every conversation is pinned', async () => {
      await renderWithConversations([
        makeConversation('c-1', 'Pinned first', [], 1),
      ])

      await screen.findByTestId('pinned-conversations')
      expect(
        screen.queryByTestId('recent-conversations'),
      ).not.toBeInTheDocument()
    })

    it('lists matches together while filtering', async () => {
      const { container } = await renderWithConversations(pinningConversations)
      await screen.findByTestId('pinned-conversations')

      act(() => {
        container.querySelector('leo-input')!.dispatchEvent(
          Object.assign(new Event('input', { bubbles: true }), {
            value: 'last',
          }),
        )
      })

      await waitFor(() => {
        expect(
          screen.queryByTestId('pinned-conversations'),
        ).not.toBeInTheDocument()
      })
      expect(getTitles(container)).toEqual(['Pinned last'])
    })

    it.each([
      ['pins an unpinned', 'c-2', 'CHAT_UI_MENU_PIN_CONVERSATION', 'pin', true],
      [
        'unpins a pinned',
        'c-1',
        'CHAT_UI_MENU_UNPIN_CONVERSATION',
        'pin-disable',
        false,
      ],
    ])(
      'menu item %s conversation',
      async (_, uuid, label, iconName, pinned) => {
        const setConversationPinned = jest.fn()
        await renderWithConversations(pinningConversations, true, {
          service: { setConversationPinned },
        })

        const row = await screen.findByTestId(`conversation-item-${uuid}`)
        const menuItem = within(row).getByText(label).closest('leo-menu-item')!
        const icon = menuItem.querySelector('leo-icon')!
        expect('name' in icon && icon.name).toBe(iconName)
        act(() => (menuItem as HTMLElement).click())

        expect(setConversationPinned).toHaveBeenCalledWith(uuid, pinned)
      },
    )

    // Pinning needs the history feature; turning off only the storage pref
    // still allows it for the session.
    it.each([
      ['hides', 'off', 'on'],
      ['hides', 'off', 'off'],
      ['shows', 'on', 'off'],
    ])(
      '%s the pin item when the history feature is %s and storage is %s',
      async (action, feature, storage) => {
        const isHistoryFeatureEnabled = feature === 'on'
        const isStoragePrefEnabled = storage === 'on'
        await renderConversationsList(
          <MockContext
            service={{
              getConversations: () =>
                Promise.resolve({ conversations: pinningConversations }),
            }}
            initialState={{ serviceState: { isStoragePrefEnabled } }}
            aiChatOverrides={{ isHistoryFeatureEnabled }}
          >
            <ConversationsList />
          </MockContext>,
        )

        for (const uuid of ['c-1', 'c-2']) {
          const row = await screen.findByTestId(`conversation-item-${uuid}`)
          const items = [...row.querySelectorAll('leo-menu-item')].map(
            (item) => item.textContent,
          )
          const pinLabel =
            uuid === 'c-1'
              ? 'CHAT_UI_MENU_UNPIN_CONVERSATION'
              : 'CHAT_UI_MENU_PIN_CONVERSATION'
          expect(items).toEqual([
            ...(action === 'shows' ? [pinLabel] : []),
            'CHAT_UI_MENU_RENAME_CONVERSATION',
            'CHAT_UI_MENU_DELETE_CONVERSATION',
          ])
        }
      },
    )

    it.each([
      ['Pinned', 'pinned-conversations', 'recent-conversations', 'c-1'],
      ['Recents', 'recent-conversations', 'pinned-conversations', 'c-2'],
    ])(
      'expands collapsed %s to rename its conversation from the conversation menu',
      async (_, sectionId, otherSectionId, uuid) => {
        await renderConversationsList(
          <MockContext
            service={{
              getConversations: () =>
                Promise.resolve({ conversations: pinningConversations }),
            }}
            initialState={{
              serviceState: { isStoragePrefEnabled: true },
              conversationState: { conversationUuid: uuid },
            }}
            aiChatOverrides={{ isStandalone: true }}
          >
            <FeatureMenu manageSharedConversations={() => {}} />
            <ConversationsList />
          </MockContext>,
        )
        await screen.findByTestId('pinned-conversations')
        for (const id of [sectionId, otherSectionId]) {
          act(() => screen.getByTestId(`${id}-toggle`).click())
        }

        const rename = screen
          .getByText('CHAT_UI_MENU_RENAME_CONVERSATION')
          .closest('leo-menu-item') as HTMLElement
        act(() => rename.click())

        await waitFor(() => {
          expect(screen.getByTestId(`${sectionId}-toggle`)).toHaveAttribute(
            'aria-expanded',
            'true',
          )
        })
        expect(
          within(screen.getByTestId(`conversation-item-${uuid}`)).getByRole(
            'textbox',
          ),
        ).toHaveFocus()
        expect(screen.getByTestId(`${otherSectionId}-toggle`)).toHaveAttribute(
          'aria-expanded',
          'false',
        )
      },
    )

    it('moves a row between sections when the list changes, keeping its indicator', async () => {
      const apiRef: ApiRef = {}
      await renderWithConversations(pinningConversations, true, {
        generationStates: { 'c-2': CG.kGenerating },
        list: (
          <>
            <CaptureApi apiRef={apiRef} />
            <ConversationsList />
          </>
        ),
      })

      const recents = await screen.findByTestId('recent-conversations')
      expect(
        within(recents).getByTestId('generating-indicator'),
      ).toBeInTheDocument()

      // As another Leo instance pinning the conversation would update it.
      act(() => {
        apiRef.current!.getConversations.update(
          pinningConversations.map((c) =>
            c.uuid === 'c-2'
              ? { ...c, pinnedTime: { internalValue: BigInt(3) } }
              : c,
          ),
        )
      })

      const pinned = screen.getByTestId('pinned-conversations')
      await waitFor(() => {
        expect(getTitles(pinned)).toEqual([
          'Recent one',
          'Pinned last',
          'Pinned first',
        ])
      })
      expect(
        within(pinned).getByTestId('generating-indicator'),
      ).toBeInTheDocument()
      expect(screen.getAllByTestId('generating-indicator')).toHaveLength(1)
    })

    // With history storage off, a conversation leaves the list when it unloads.
    it.each([
      ['the only pinned', 1],
      ['an unpinned', undefined],
    ])(
      'keeps a title being edited when %s conversation leaves the list',
      async (_, pinnedTime) => {
        const edited = makeConversation('edited', 'Saved title')
        const apiRef: ApiRef = {}
        await renderWithConversations(
          [makeConversation('gone', 'Gone', [], pinnedTime), edited],
          true,
          {
            list: (
              <>
                <CaptureApi apiRef={apiRef} />
                <ConversationsList />
              </>
            ),
          },
        )
        const row = () => screen.getByTestId('conversation-item-edited')
        const rename = () => {
          const item = within(row())
            .getByText('CHAT_UI_MENU_RENAME_CONVERSATION')
            .closest('leo-menu-item') as HTMLElement
          act(() => item.click())
          return within(row()).getByRole('textbox')
        }
        await screen.findByTestId('conversation-item-gone')
        expect(screen.queryAllByTestId('pinned-conversations')).toHaveLength(
          pinnedTime ? 1 : 0,
        )

        fireEvent.change(rename(), { target: { value: 'Draft' } })
        act(() => apiRef.current!.getConversations.update([edited]))
        await waitFor(() => {
          expect(
            screen.queryByTestId('conversation-item-gone'),
          ).not.toBeInTheDocument()
        })

        const editor = within(row()).getByRole('textbox')
        expect(editor).toHaveValue('Draft')
        expect(editor).toHaveFocus()

        fireEvent.keyDown(editor, { key: 'Escape' })
        expect(within(row()).queryByRole('textbox')).not.toBeInTheDocument()
        const reopened = rename()
        expect(reopened).toHaveValue('Saved title')
        fireEvent.blur(reopened)
        expect(within(row()).queryByRole('textbox')).not.toBeInTheDocument()
      },
    )

    it('shows every row when the last pin goes while Recents is collapsed', async () => {
      const apiRef: ApiRef = {}
      const pinned = makeConversation('c-1', 'Pinned', [], 1)
      const recent = makeConversation('c-2', 'Recent')
      const { container } = await renderWithConversations(
        [pinned, recent],
        true,
        {
          list: (
            <>
              <CaptureApi apiRef={apiRef} />
              <ConversationsList />
            </>
          ),
        },
      )
      await screen.findByTestId('pinned-conversations')
      act(() => screen.getByTestId('recent-conversations-toggle').click())
      expect(getTitles(container)).toEqual(['Pinned'])

      act(() =>
        apiRef.current!.getConversations.update([
          { ...pinned, pinnedTime: undefined },
          recent,
        ]),
      )
      await waitFor(() => {
        expect(getTitles(container)).toEqual(['Pinned', 'Recent'])
      })
      expect(
        screen.queryByTestId('recent-conversations-toggle'),
      ).not.toBeInTheDocument()

      act(() => apiRef.current!.getConversations.update([pinned, recent]))
      expect(
        await screen.findByTestId('recent-conversations-toggle'),
      ).toHaveAttribute('aria-expanded', 'true')
    })
  })

  describe('Generation indicators', () => {
    it('shows ProgressRing when generating and not active', async () => {
      await renderWithGeneration('uuid-2', { 'uuid-1': CG.kGenerating })
      await expectIndicators(1, 0)
    })

    it('hides ProgressRing when generating but active', async () => {
      await renderWithGeneration('uuid-1', { 'uuid-1': CG.kGenerating })
      await expectIndicators(0, 0)
    })

    it('shows completed dot when completedNotViewed and not active', async () => {
      await renderWithGeneration('uuid-2', {
        'uuid-1': CG.kCompletedNotViewed,
      })
      await expectIndicators(0, 1)
    })

    it('hides completed dot when completedNotViewed but active', async () => {
      await renderWithGeneration('uuid-1', {
        'uuid-1': CG.kCompletedNotViewed,
      })
      await expectIndicators(0, 0)
    })

    it('shows approval warning when awaitingUserInput and not active', async () => {
      await renderWithGeneration('uuid-2', { 'uuid-1': CG.kAwaitingUserInput })
      await expectIndicators(0, 0, 1)
    })

    it('hides approval warning when awaitingUserInput but active', async () => {
      await renderWithGeneration('uuid-1', { 'uuid-1': CG.kAwaitingUserInput })
      await expectIndicators(0, 0, 0)
    })

    it('shows nothing when idle (no entry)', async () => {
      await renderWithGeneration('uuid-99', {})
      await expectIndicators(0, 0)
    })

    it('shows each conversation its own indicator', async () => {
      await renderWithGeneration('other', {
        'uuid-1': CG.kGenerating,
        'uuid-3': CG.kCompletedNotViewed,
      })
      await expectIndicators(1, 1)
    })

    it('keeps the states it was sent while the list is closed', async () => {
      jest.useFakeTimers()
      try {
        function OpenLater() {
          const [isOpen, setIsOpen] = React.useState(false)
          return isOpen ? (
            <ConversationsList />
          ) : (
            <button onClick={() => setIsOpen(true)}>open list</button>
          )
        }
        await renderConversationsList(
          <MockContext
            service={{
              getConversations: () =>
                Promise.resolve({ conversations: mockConversations }),
            }}
            initialState={{
              serviceState: { isStoragePrefEnabled: true },
              conversationState: { conversationUuid: 'uuid-2' },
              conversationGenerationState: { 'uuid-1': CG.kCompletedNotViewed },
            }}
          >
            <OpenLater />
          </MockContext>,
        )
        // Long past the query cache's default garbage collection time.
        await act(async () => {
          jest.advanceTimersByTime(60 * 60 * 1000)
        })
        await act(async () => {
          screen.getByText('open list').click()
        })
        await expectIndicators(0, 1)
      } finally {
        jest.useRealTimers()
      }
    })

    it('treats the bound conversation as active on the tab route', async () => {
      await renderWithGeneration(
        'uuid-1',
        { 'uuid-1': CG.kGenerating },
        <ActiveChatContext.Provider
          value={{
            api: undefined!,
            selectedConversationId: 'tab',
            updateSelectedConversationId: () => {},
            createNewConversation: () => {},
            createNewConversationWithWorkspace: () => {},
            isMainConversation: false,
            openMainConversation: () => {},
          }}
        >
          <ConversationsList />
        </ActiveChatContext.Provider>,
      )
      await waitFor(() => {
        expect(document.querySelectorAll('.navItemActive').length).toBe(1)
      })
      await expectIndicators(0, 0)
    })

    it.each([
      ['ProgressRing', CG.kGenerating, '.generatingIndicator'],
      ['completed dot', CG.kCompletedNotViewed, '.completedIndicator'],
      [
        'approval warning',
        CG.kAwaitingUserInput,
        '.awaitingUserInputIndicator',
      ],
    ])(
      'shows the active row its %s while the list covers the conversation',
      async (_name, state, selector) => {
        await renderWithGeneration(
          'uuid-1',
          { 'uuid-1': state },
          <ConversationsList coversConversation />,
        )
        await waitFor(() => {
          expect(document.querySelectorAll('.navItemActive').length).toBe(1)
          expect(document.querySelectorAll(selector).length).toBe(1)
        })
      },
    )
  })
})
