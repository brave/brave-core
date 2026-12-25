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
  waitFor,
  within,
  fireEvent,
} from '@testing-library/react'
import { MockContext } from '../../state/mock_context'
import { ActiveChatContext } from '../../state/active_chat_context'
import { clearAllDataForTesting } from '$web-common/api'
import ConversationsList from './index'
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
) {
  return renderConversationsList(
    <MockContext
      service={{
        getConversations: () => Promise.resolve({ conversations }),
      }}
      initialState={{
        serviceState: { isStoragePrefEnabled: true },
      }}
      aiChatOverrides={{ isWorkspaceToolsEnabled }}
    >
      <ConversationsList />
    </MockContext>,
  )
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

interface BloomListProps {
  activeUuid?: string
  generationStates?: { [uuid: string]: Mojom.ConversationGenerationState }
  coversConversation?: boolean
}

// The list as the page shows it once |generationStates| arrives; leave it
// unset for the moment before the first states reach the page.
function BloomList(props: BloomListProps) {
  return (
    <MockContext
      service={{
        getConversations: () =>
          Promise.resolve({ conversations: mockConversations }),
      }}
      initialState={{
        serviceState: { isStoragePrefEnabled: true },
        conversationState: { conversationUuid: props.activeUuid ?? 'uuid-2' },
        conversationGenerationState: props.generationStates,
      }}
    >
      <ConversationsList coversConversation={props.coversConversation} />
    </MockContext>
  )
}

// Renders |first|, then returns a function that rerenders with new props, as
// a change from the service does.
async function renderBloomList(first: BloomListProps) {
  const result = await renderConversationsList(<BloomList {...first} />)
  await waitFor(() => {
    expect(screen.getByText('How to use TypeScript')).toBeInTheDocument()
  })
  return async (next: BloomListProps) => {
    await act(async () => {
      result.rerender(<BloomList {...next} />)
    })
  }
}

function getRowTitle(uuid: string) {
  return screen
    .getByTestId(`conversation-item-${uuid}`)
    .querySelector<HTMLElement>('.displayTitle')!
}

// The bloom class on |uuid|'s row, if it is blooming.
function getBloom(uuid: string) {
  const { classList } = getRowTitle(uuid)
  return ['bloomA', 'bloomB'].find((name) => classList.contains(name))
}

// The icon name of a row state indicator. Nala's Icon sets `name` as a
// property, so jsdom has no attribute to query.
function getIconName(indicator: HTMLElement) {
  const icon = indicator.querySelector('leo-icon')
  return icon && 'name' in icon ? icon.name : undefined
}

async function expectIndicators(
  generating: number,
  completed: number,
  awaitingPermission = 0,
) {
  await waitFor(() => {
    expect(document.querySelectorAll('.generatingIndicator').length).toBe(
      generating,
    )
    expect(document.querySelectorAll('.completedIndicator').length).toBe(
      completed,
    )
    expect(
      screen
        .queryAllByTestId('row-state-indicator')
        .filter((el) => getIconName(el) === 'warning-triangle-filled').length,
    ).toBe(awaitingPermission)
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
      const workspaceA = screen.getAllByTestId('workspace-item')[0]
      const workspaceToggle = within(workspaceA).getByTestId('workspace-toggle')

      // Workspaces start collapsed, and expand to show their conversations.
      expect(workspaceToggle).toHaveAttribute('aria-expanded', 'false')
      expect(
        within(workspaceA).queryAllByTestId('conversation-title'),
      ).toHaveLength(0)
      act(() => workspaceToggle.click())
      expect(workspaceToggle).toHaveAttribute('aria-expanded', 'true')
      expect(
        within(workspaceA)
          .getAllByTestId('conversation-title')
          .map((el) => el.textContent),
      ).toEqual(['Latest in workspace A', 'Created workspace A'])

      act(() => sectionToggle.click())
      expect(sectionToggle).toHaveAttribute('aria-expanded', 'false')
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

    it('shows approval warning when awaitingPermission and not active', async () => {
      await renderWithGeneration('uuid-2', { 'uuid-1': CG.kAwaitingPermission })
      await expectIndicators(0, 0, 1)
    })

    it('hides approval warning when awaitingPermission but active', async () => {
      await renderWithGeneration('uuid-1', { 'uuid-1': CG.kAwaitingPermission })
      await expectIndicators(0, 0, 0)
    })

    it.each([
      [
        CG.kAwaitingPermission,
        'isAwaitingPermission',
        'warning-triangle-filled',
      ],
      [CG.kAwaitingUserReply, 'isAwaitingUserReply', 'help-filled'],
      [CG.kFailed, 'isFailed', 'warning-octagon-filled'],
    ])(
      'tints the row and shows the icon for state %s',
      async (state, rowClass, icon) => {
        await renderWithGeneration('uuid-2', { 'uuid-1': state })
        const row = screen.getByTestId('conversation-item-uuid-1')
        await waitFor(() => {
          expect(row).toHaveClass(rowClass)
          expect(
            getIconName(within(row).getByTestId('row-state-indicator')),
          ).toBe(icon)
        })
        expect(within(row).queryByTestId('generating-indicator')).toBeNull()
        expect(screen.getByTestId('conversation-item-uuid-2')).not.toHaveClass(
          rowClass,
        )
      },
    )

    it.each([CG.kAwaitingUserReply, CG.kFailed])(
      'shows no state %s on the active row',
      async (state) => {
        await renderWithGeneration('uuid-1', { 'uuid-1': state })
        const row = screen.getByTestId('conversation-item-uuid-1')
        expect(row.className).not.toMatch(/is(AwaitingUser|Failed)/)
        expect(within(row).queryByRole('img')).not.toBeInTheDocument()
      },
    )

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
        CG.kAwaitingPermission,
        '[data-testid="row-state-indicator"]',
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

    it('tints the active row that needs permission while the list covers the conversation', async () => {
      await renderWithGeneration(
        'uuid-1',
        { 'uuid-1': CG.kAwaitingPermission },
        <ConversationsList coversConversation />,
      )
      const row = screen.getByTestId('conversation-item-uuid-1')
      await waitFor(() => {
        expect(row).toHaveClass('navItemActive')
        expect(row).toHaveClass('isAwaitingPermission')
        expect(
          getIconName(within(row).getByTestId('row-state-indicator')),
        ).toBe('warning-triangle-filled')
      })
    })
  })

  describe('Row state bloom', () => {
    it('blooms when a shown row enters a tinted state', async () => {
      const update = await renderBloomList({ generationStates: {} })
      await update({ generationStates: { 'uuid-1': CG.kFailed } })
      expect(getBloom('uuid-1')).toBe('bloomA')
      expect(getBloom('uuid-3')).toBeUndefined()
    })

    it('restarts the bloom on the next tinted state', async () => {
      const update = await renderBloomList({ generationStates: {} })
      await update({ generationStates: { 'uuid-1': CG.kAwaitingUserReply } })
      await update({ generationStates: { 'uuid-1': CG.kAwaitingPermission } })
      expect(getBloom('uuid-1')).toBe('bloomB')
    })

    it('settles once the bloom ends and stays settled on rerender', async () => {
      const update = await renderBloomList({ generationStates: {} })
      await update({ generationStates: { 'uuid-1': CG.kFailed } })
      fireEvent.animationEnd(getRowTitle('uuid-1'))
      expect(getBloom('uuid-1')).toBeUndefined()

      await update({ generationStates: { 'uuid-1': CG.kFailed } })
      expect(getBloom('uuid-1')).toBeUndefined()
      expect(screen.getByTestId('conversation-item-uuid-1')).toHaveClass(
        'isFailed',
      )
    })

    it('ignores the end of an animation inside the row', async () => {
      const update = await renderBloomList({ generationStates: {} })
      await update({ generationStates: { 'uuid-1': CG.kFailed } })
      fireEvent.animationEnd(
        within(getRowTitle('uuid-1')).getByTestId('row-state-indicator'),
      )
      expect(getBloom('uuid-1')).toBe('bloomA')
    })

    it('does not bloom rows that mount tinted', async () => {
      await renderBloomList({ generationStates: { 'uuid-1': CG.kFailed } })
      expect(getBloom('uuid-1')).toBeUndefined()
    })

    it('does not bloom the first states the page receives', async () => {
      const update = await renderBloomList({})
      await update({ generationStates: { 'uuid-1': CG.kAwaitingPermission } })
      expect(getBloom('uuid-1')).toBeUndefined()
    })

    it.each([CG.kGenerating, CG.kCompletedNotViewed])(
      'does not bloom for untinted state %s',
      async (state) => {
        const update = await renderBloomList({ generationStates: {} })
        await update({ generationStates: { 'uuid-1': state } })
        expect(getBloom('uuid-1')).toBeUndefined()
      },
    )

    it('does not bloom on selection', async () => {
      const update = await renderBloomList({
        activeUuid: 'uuid-1',
        generationStates: {},
      })
      await update({
        activeUuid: 'uuid-1',
        generationStates: { 'uuid-1': CG.kAwaitingPermission },
      })
      expect(getBloom('uuid-1')).toBeUndefined()

      await update({
        activeUuid: 'uuid-2',
        generationStates: { 'uuid-1': CG.kAwaitingPermission },
      })
      expect(screen.getByTestId('conversation-item-uuid-1')).toHaveClass(
        'isAwaitingPermission',
      )
      expect(getBloom('uuid-1')).toBeUndefined()
    })

    it('blooms the active row while the list covers the conversation', async () => {
      const update = await renderBloomList({
        activeUuid: 'uuid-1',
        generationStates: {},
        coversConversation: true,
      })
      await update({
        activeUuid: 'uuid-1',
        generationStates: { 'uuid-1': CG.kAwaitingPermission },
        coversConversation: true,
      })
      expect(getBloom('uuid-1')).toBe('bloomA')
    })

    it('does not bloom when the user prefers reduced motion', async () => {
      const matchMedia = window.matchMedia
      const spy = jest
        .spyOn(window, 'matchMedia')
        .mockImplementation((query: string) => ({
          ...matchMedia(query),
          matches: query === '(prefers-reduced-motion: reduce)',
        }))
      try {
        const update = await renderBloomList({ generationStates: {} })
        await update({ generationStates: { 'uuid-1': CG.kFailed } })
        expect(screen.getByTestId('conversation-item-uuid-1')).toHaveClass(
          'isFailed',
        )
        expect(getBloom('uuid-1')).toBeUndefined()
      } finally {
        spy.mockRestore()
      }
    })
  })
})
