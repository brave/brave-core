// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

/* eslint-disable jest/no-conditional-expect */

// Leave the Leo custom elements unupgraded, otherwise a click on a
// <leo-button> host never reaches the React onClick handler.
import '$test-utils/disable_custom_elements'

import * as React from 'react'
import { render, screen, fireEvent, waitFor, act } from '@testing-library/react'
import { clearAllDataForTesting } from '$web-common/api'
import {
  AssociatedContent,
  ContentType,
  UploadedFileType,
  TaskState,
  ConversationCapability,
  MCPServerStatus,
  Model,
  ModelAccess,
  ModelCategory,
} from '../../../common/mojom'
import { MockContext } from '../../state/mock_context'
import InputBox, { InputBoxProps, type InputBoxHandle } from '.'

// Mock URL.createObjectURL for tests that include image files
// This is needed because AttachmentUploadItems calls URL.createObjectURL to create blob URLs for images
Object.defineProperty(URL, 'createObjectURL', {
  writable: true,
  value: jest.fn(() => 'mock-object-url'),
})

Object.defineProperty(URL, 'revokeObjectURL', {
  writable: true,
  value: jest.fn(),
})

const testContext: InputBoxProps['context'] = {
  isMobile: false,
  getPluralString: () => Promise.resolve(''),
  attachFiles: jest.fn(),
  isAIChatAgentProfileFeatureEnabled: false,
  isAIChatAgentProfile: false,
  openAIChatAgentProfile: () => {},
  associatedContentInfo: [],
  inputText: [''],
  isGenerating: false,
  pendingMessageFiles: [],
  conversationHistory: [],
  unassociatedTabs: [],
  setAttachmentsDialog: () => {},
  getScreenshots: jest.fn(),
  setInputText: () => {},
  submitInputTextToAPI: jest.fn(),
  isToolsMenuOpen: false,
  setIsToolsMenuOpen: () => {},
  toolUseTaskState: TaskState.kNone,
  shouldDisableUserInput: false,
  handleVoiceRecognition: () => {},
  handleStopGenerating: () => Promise.resolve(),
  removeFile: () => {},
  isUploadingFiles: false,
  disassociateContent: () => {},
  setToolsAttached: () => {},
  associateDefaultContent: undefined,
  pauseTask: () => {},
  resumeTask: () => {},
  stopTask: () => {},
  handleSkillClick: () => {},
  selectedSkill: undefined,
  focusInput: jest.fn(),
  setPreviewUploadedFile: jest.fn(),
  processImageFile: jest.fn(),
  processPdfFile: jest.fn(),
  processTextFile: jest.fn(),
  skills: [],
}

// Render InputBox and flush async state updates from usePromise.
async function renderInputBox(
  ...args: Parameters<typeof render>
): Promise<ReturnType<typeof render>> {
  let result: ReturnType<typeof render>
  await act(async () => {
    result = render(...args)
  })
  return result!
}

describe('input box', () => {
  beforeEach(() => {
    clearAllDataForTesting()
  })

  it('associated content is rendered in input box when not associated with a turn', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={{
            ...testContext,
            associatedContentInfo: [
              {
                contentId: 1,
                contentType: ContentType.PageContent,
                contentUsedPercentage: 0.5,
                title: 'Associated Content',
                url: { url: 'https://example.com' },
                uuid: '1234',
                conversationTurnUuid: undefined,
                toolsAttached: false,
                mcpServer: undefined,
              },
            ],
          }}
          conversationStarted={false}
        />
      </MockContext>,
    )

    expect(
      screen.getByText('Associated Content', { selector: '.title' }),
    ).toBeInTheDocument()
    expect(
      container.querySelector('img[src*="//favicon2"]'),
    ).toBeInTheDocument()
  })

  it('associated content is not rendered in input box when there is no associated content', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={{
            ...testContext,
            associatedContentInfo: [],
          }}
          conversationStarted={false}
        />
      </MockContext>,
    )

    expect(screen.queryByText('Associated Content')).not.toBeInTheDocument()
    expect(
      container.querySelector('img[src*="//favicon2"]'),
    ).not.toBeInTheDocument()
  })

  it('associated content is not rendered in input box after being associated with a turn', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={{
            ...testContext,
            associatedContentInfo: [
              {
                contentId: 1,
                contentType: ContentType.PageContent,
                contentUsedPercentage: 0.5,
                title: 'Associated Content',
                url: { url: 'https://example.com' },
                uuid: '1234',
                conversationTurnUuid: 'turn-1',
                toolsAttached: false,
                mcpServer: undefined,
              },
            ],
          }}
          conversationStarted
        />
      </MockContext>,
    )

    expect(screen.queryByText('Associated Content')).not.toBeInTheDocument()
    expect(
      container.querySelector('img[src*="//favicon2"]'),
    ).not.toBeInTheDocument()
  })

  describe('tools attachments', () => {
    const websiteWithTools = {
      contentId: 1,
      contentType: ContentType.PageContent,
      contentUsedPercentage: 100,
      title: 'Website With Tools',
      url: { url: 'https://example.com' },
      uuid: 'website-uuid',
      conversationTurnUuid: 'turn-1',
      toolsAttached: true,
    }
    const workspaceWithTools = {
      contentId: 2,
      contentType: ContentType.Workspace,
      contentUsedPercentage: 100,
      title: 'Workspace Title',
      url: { url: 'workspace://abc' },
      uuid: 'workspace-uuid',
      conversationTurnUuid: 'turn-1',
      toolsAttached: true,
    }

    const renderWithTools = (
      associatedContentInfo: InputBoxProps['context']['associatedContentInfo'],
    ) =>
      renderInputBox(
        <MockContext
          conversationOverrides={{
            currentModel: { supportsTools: true } as Model,
          }}
        >
          <InputBox
            context={{ ...testContext, associatedContentInfo }}
            conversationStarted
          />
        </MockContext>,
      )

    it('shows website tools but not workspace tools', async () => {
      await renderWithTools([websiteWithTools, workspaceWithTools])

      expect(screen.getByText('CHAT_UI_TOOLS_ATTACHMENT_LABEL')).toBeVisible()
      expect(screen.getAllByText('Website With Tools').length).toBeGreaterThan(
        0,
      )
      expect(screen.queryByText('Workspace Title')).not.toBeInTheDocument()
    })

    it('hides the tools section when only a workspace has tools', async () => {
      await renderWithTools([workspaceWithTools])

      expect(
        screen.queryByText('CHAT_UI_TOOLS_ATTACHMENT_LABEL'),
      ).not.toBeInTheDocument()
      expect(screen.queryByText('Workspace Title')).not.toBeInTheDocument()
    })
  })

  it('send button is disabled when the input text is empty', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={{
            ...testContext,
            inputText: [''],
          }}
          conversationStarted={false}
        />
      </MockContext>,
    )

    const sendButton = container.querySelector('.sendButtonDisabled')
    expect(sendButton).toBeInTheDocument()
    expect(sendButton).toHaveClass('sendButtonDisabled')
  })

  it('send button is enabled when the input text is not empty', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={{
            ...testContext,
            inputText: ['test'],
          }}
          conversationStarted={false}
        />
      </MockContext>,
    )

    const sendButton = container.querySelector('.button')
    expect(sendButton).toBeInTheDocument()
    expect(sendButton).not.toHaveClass('sendButtonDisabled')
  })

  it('streaming button is shown while generating', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={{ ...testContext, isGenerating: true }}
          conversationStarted={false}
        />
      </MockContext>,
    )

    const streamingButton = container.querySelector('.streamingButton')
    expect(streamingButton).toBeInTheDocument()
    expect(streamingButton).toHaveClass('streamingButton')
  })

  type ContentAgentParams = {
    isAgentProfileFeatureEnabled: boolean
    isAgentProfile: boolean
    isConversationStarted: boolean
  }

  const contentAgentParams: ContentAgentParams[] = [
    {
      isAgentProfileFeatureEnabled: false,
      isAgentProfile: false,
      isConversationStarted: false,
    },
    {
      isAgentProfileFeatureEnabled: false,
      isAgentProfile: false,
      isConversationStarted: true,
    },
    {
      isAgentProfileFeatureEnabled: false,
      isAgentProfile: true,
      isConversationStarted: false,
    },
    {
      isAgentProfileFeatureEnabled: false,
      isAgentProfile: true,
      isConversationStarted: true,
    },
    {
      isAgentProfileFeatureEnabled: true,
      isAgentProfile: false,
      isConversationStarted: false,
    },
    {
      isAgentProfileFeatureEnabled: true,
      isAgentProfile: false,
      isConversationStarted: true,
    },
    {
      isAgentProfileFeatureEnabled: true,
      isAgentProfile: true,
      isConversationStarted: false,
    },
    {
      isAgentProfileFeatureEnabled: true,
      isAgentProfile: true,
      isConversationStarted: true,
    },
  ]

  it.each(contentAgentParams)(
    'Content Agent button is shown only if the feature is enabled',
    async (params: ContentAgentParams) => {
      await renderInputBox(
        <MockContext>
          <InputBox
            context={{
              ...testContext,
              isAIChatAgentProfileFeatureEnabled:
                params.isAgentProfileFeatureEnabled,
              isAIChatAgentProfile: params.isAgentProfile,
            }}
            conversationStarted={params.isConversationStarted}
          />
        </MockContext>,
      )

      const contentAgentLaunchButton = screen.queryByTitle(
        S.CHAT_UI_AI_BROWSING_TOGGLE_BUTTON_LABEL,
      )
      const contentAgentTooltip = screen.queryByTestId('agent-profile-tooltip')

      if (params.isAgentProfileFeatureEnabled && params.isAgentProfile) {
        expect(contentAgentLaunchButton).not.toBeInTheDocument()
        expect(contentAgentTooltip).toBeInTheDocument()
      } else if (
        params.isAgentProfileFeatureEnabled
        && !params.isAgentProfile
      ) {
        expect(contentAgentLaunchButton).toBeInTheDocument()
        expect(contentAgentTooltip).not.toBeInTheDocument()
      } else {
        expect(contentAgentLaunchButton).not.toBeInTheDocument()
        expect(contentAgentTooltip).not.toBeInTheDocument()
      }
    },
  )

  it('documents show up in attachment wrapper', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={{
            ...testContext,
            pendingMessageFiles: [
              {
                filename: 'test.pdf',
                data: [],
                type: UploadedFileType.kPdf,
                filesize: 1024,
              },
            ],
          }}
          conversationStarted={false}
        />
      </MockContext>,
    )

    expect(screen.getByText('test.pdf')).toBeInTheDocument()
    const attachmentWrapper = container.querySelector('.attachmentWrapper')
    expect(attachmentWrapper).toBeInTheDocument()
  })

  const pendingPdf = {
    filename: 'test.pdf',
    data: [],
    extractedText: '',
    type: UploadedFileType.kPdf,
    filesize: 1024,
  }

  it.each([
    ['isUploadingFiles=true, no pending files', true, [], true, false],
    ['isUploadingFiles=true, pending files', true, [pendingPdf], true, true],
    ['isUploadingFiles=false, no pending files', false, [], false, false],
    ['isUploadingFiles=false, pending files', false, [pendingPdf], false, true],
  ])(
    'upload spinner visibility (%s)',
    async (
      _label,
      isUploadingFiles,
      pendingMessageFiles,
      expectSpinner,
      expectFileChip,
    ) => {
      const { container } = await renderInputBox(
        <MockContext>
          <InputBox
            context={{
              ...testContext,
              pendingMessageFiles,
              isUploadingFiles,
            }}
            conversationStarted={false}
          />
        </MockContext>,
      )

      const attachmentWrapper = container.querySelector('.attachmentWrapper')
      if (expectSpinner || expectFileChip) {
        expect(attachmentWrapper).toBeInTheDocument()
      } else {
        expect(attachmentWrapper).not.toBeInTheDocument()
      }

      if (expectSpinner) {
        expect(
          attachmentWrapper!.querySelector('leo-progressring'),
        ).toBeInTheDocument()
      } else {
        expect(
          container.querySelector('leo-progressring'),
        ).not.toBeInTheDocument()
      }

      if (expectFileChip) {
        expect(screen.getByText('test.pdf')).toBeInTheDocument()
      } else {
        expect(screen.queryByText('test.pdf')).not.toBeInTheDocument()
      }
    },
  )

  it('attachments are shown if only documents are available', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={{
            ...testContext,
            pendingMessageFiles: [
              {
                filename: 'document1.pdf',
                data: [],
                type: UploadedFileType.kPdf,
                filesize: 2048,
              },
              {
                filename: 'document2.pdf',
                data: [],
                type: UploadedFileType.kPdf,
                filesize: 1536,
              },
            ],
          }}
          conversationStarted={false}
        />
      </MockContext>,
    )

    const attachmentWrapper = container.querySelector('.attachmentWrapper')
    expect(attachmentWrapper).toBeInTheDocument()
    expect(screen.getByText('document1.pdf')).toBeInTheDocument()
    expect(screen.getByText('document2.pdf')).toBeInTheDocument()
    // Check that both documents are rendered as attachment items
    const attachmentItems = container.querySelectorAll('.itemWrapper')
    expect(attachmentItems.length).toBeGreaterThanOrEqual(2)
  })

  it('combinations of associated content, images and documents show up', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={{
            ...testContext,
            associatedContentInfo: [
              {
                conversationTurnUuid: undefined,
                contentId: 1,
                contentType: ContentType.PageContent,
                contentUsedPercentage: 0.5,
                title: 'Page Content',
                url: { url: 'https://example.com' },
                uuid: '1234',
                toolsAttached: false,
                mcpServer: undefined,
              },
            ],
            pendingMessageFiles: [
              {
                filename: 'image.jpg',
                data: [],
                type: UploadedFileType.kImage,
                filesize: 1024,
              },
              {
                filename: 'document.pdf',
                data: [],
                type: UploadedFileType.kPdf,
                filesize: 2048,
              },
            ],
          }}
          conversationStarted={false}
        />
      </MockContext>,
    )

    const attachmentWrapper = container.querySelector('.attachmentWrapper')
    expect(attachmentWrapper).toBeInTheDocument()

    // Associated content
    expect(screen.getByText('Page Content')).toBeInTheDocument()
    expect(
      container.querySelector('img[src*="//favicon2"]'),
    ).toBeInTheDocument()

    // Image file
    expect(screen.getByText('image.jpg')).toBeInTheDocument()
    expect(container.querySelector('img.image')).toBeInTheDocument()

    // Document file
    expect(screen.getByText('document.pdf')).toBeInTheDocument()

    // Check that we have multiple attachment items (page content + files)
    const attachmentItems = container.querySelectorAll('.itemWrapper')
    expect(attachmentItems.length).toBeGreaterThanOrEqual(3)
  })

  describe('paste event handling', () => {
    const createMockFile = (name: string, type: string, size = 1024) => {
      const file = new File(['mock content'], name, { type })
      Object.defineProperty(file, 'size', { value: size })
      return file
    }

    it('accepts all file types on paste', async () => {
      const mockAttachFiles = jest.fn()
      const { container } = await renderInputBox(
        <MockContext>
          <InputBox
            context={{
              ...testContext,
              attachFiles: mockAttachFiles,
            }}
            conversationStarted={false}
          />
        </MockContext>,
      )

      const textarea = container.querySelector('[data-editor]')!
      const imageFile = createMockFile('test.png', 'image/png')
      const textFile = createMockFile('test.txt', 'text/plain')

      await act(async () => {
        fireEvent.paste(textarea, {
          clipboardData: {
            files: [imageFile, textFile],
            items: [imageFile, textFile].map((file) => ({
              kind: 'file' as const,
              type: file.type,
              getAsFile: () => file,
            })),
            types: ['Files'],
            getData: jest.fn(),
            setData: jest.fn(),
          },
          preventDefault: jest.fn(),
        })
      })

      await waitFor(() => {
        expect(mockAttachFiles).toHaveBeenCalledWith([imageFile, textFile])
      })
    })
  })

  // The warning follows the capability rather than the profile, so a
  // main-profile conversation that has the content agent in force gets it too.
  const contentAgentEnabledState = {
    conversationState: {
      capabilitiesEnabled: [ConversationCapability.CONTENT_AGENT],
    },
  }

  it(
    'Content Agent warning is shown if the conversation has not started'
      + ' and the Content Agent capability is enabled',
    async () => {
      const { container } = await renderInputBox(
        <MockContext initialState={contentAgentEnabledState}>
          <InputBox
            context={testContext}
            conversationStarted={false}
          />
        </MockContext>,
      )
      expect(
        container.querySelector('.contentAgentWarning'),
      ).toBeInTheDocument()
    },
  )

  it(
    'Content Agent warning is not shown after the conversation has started'
      + ' and the Content Agent capability is enabled',
    async () => {
      const { container } = await renderInputBox(
        <MockContext initialState={contentAgentEnabledState}>
          <InputBox
            context={testContext}
            conversationStarted={true}
          />
        </MockContext>,
      )
      expect(
        container.querySelector('.contentAgentWarning'),
      ).not.toBeInTheDocument()
    },
  )

  it('Content Agent warning is not shown without the Content Agent capability', async () => {
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          context={testContext}
          conversationStarted={false}
        />
      </MockContext>,
    )
    expect(
      container.querySelector('.contentAgentWarning'),
    ).not.toBeInTheDocument()
  })

  it.each([false, true])(
    'Content Agent button toggles the conversation choice when the user'
      + ' chooses (already chosen: %s)',
    async (isContentAgentChosen: boolean) => {
      const setContentAgentChosen = jest.fn()
      const openAIChatAgentProfile = jest.fn()
      await renderInputBox(
        <MockContext
          conversationHandler={{ setContentAgentChosen }}
          initialState={{
            serviceState: { isContentAgentUserSelectable: true },
            conversationState: { isContentAgentChosen },
          }}
        >
          <InputBox
            context={{
              ...testContext,
              // Both affordances are eligible; the per-conversation choice
              // must win, otherwise the user is sent to another profile
              // instead of getting what they asked for.
              isAIChatAgentProfileFeatureEnabled: true,
              openAIChatAgentProfile,
            }}
            conversationStarted={false}
          />
        </MockContext>,
      )

      fireEvent.click(screen.getByTestId('content-agent-button'))

      expect(setContentAgentChosen).toHaveBeenCalledWith(!isContentAgentChosen)
      expect(openAIChatAgentProfile).not.toHaveBeenCalled()
    },
  )

  it(
    'Content Agent button opens the agent profile when the user does not'
      + ' choose per conversation',
    async () => {
      const setContentAgentChosen = jest.fn()
      const openAIChatAgentProfile = jest.fn()
      await renderInputBox(
        <MockContext conversationHandler={{ setContentAgentChosen }}>
          <InputBox
            context={{
              ...testContext,
              isAIChatAgentProfileFeatureEnabled: true,
              openAIChatAgentProfile,
            }}
            conversationStarted={false}
          />
        </MockContext>,
      )

      fireEvent.click(screen.getByTestId('content-agent-button'))

      expect(openAIChatAgentProfile).toHaveBeenCalled()
      expect(setContentAgentChosen).not.toHaveBeenCalled()
    },
  )

  it('focusInput ref focuses the editable', async () => {
    const inputBoxRef = React.createRef<InputBoxHandle>()
    const { container } = await renderInputBox(
      <MockContext>
        <InputBox
          ref={inputBoxRef}
          context={testContext}
          conversationStarted
        />
      </MockContext>,
    )

    const editable = container.querySelector(
      '[data-testid="leo-input"]',
    ) as HTMLElement | null
    expect(editable).not.toBeNull()
    const focusSpy = jest.spyOn(editable!, 'focus')

    await act(async () => {
      inputBoxRef.current!.focusInput()
    })

    expect(focusSpy).toHaveBeenCalled()
    focusSpy.mockRestore()
  })

  describe('Enter', () => {
    async function renderWithEditor() {
      const result = await renderInputBox(
        <MockContext>
          <InputBox
            context={{ ...testContext, inputText: ['Hello'] }}
            conversationStarted={false}
          />
        </MockContext>,
      )
      return result.container
    }

    it('submits from the editor', async () => {
      const container = await renderWithEditor()

      fireEvent.keyDown(container.querySelector('[data-editor]')!, {
        key: 'Enter',
      })

      expect(testContext.submitInputTextToAPI).toHaveBeenCalledTimes(1)
    })

    it('is left to a menu item that has focus', async () => {
      const container = await renderWithEditor()
      const item = container.querySelector('leo-menu-item')!

      // Not cancelled, so that the menu can select the item.
      expect(fireEvent.keyDown(item, { key: 'Enter' })).toBe(true)
      expect(testContext.submitInputTextToAPI).not.toHaveBeenCalled()
    })
  })

  describe('MCP servers', () => {
    const MCP_SERVER: AssociatedContent = {
      uuid: 'server-uuid',
      contentType: ContentType.MCPServer,
      title: 'My Server',
      contentId: -1,
      url: { url: 'https://mcp.example.com/mcp' },
      contentUsedPercentage: 100,
      conversationTurnUuid: undefined,
      toolsAttached: true,
      mcpServer: undefined,
    }

    function createModel(supportsTools: boolean): Model {
      return {
        key: 'model',
        displayName: 'Model',
        isSuggestedModel: true,
        isNearModel: false,
        visionSupport: false,
        supportsTools,
        supportedCapabilities: [],
        options: {
          customModelOptions: undefined,
          leoModelOptions: {
            name: 'model',
            displayMaker: 'Brave',
            category: ModelCategory.CHAT,
            longConversationWarningCharacterLimit: 1,
            maxAssociatedContentLength: 2,
            access: ModelAccess.BASIC_AND_PREMIUM,
          },
        },
      } as Model
    }

    it('shows an attached server only with its tools', async () => {
      const disassociateContent = jest.fn()
      const { container } = await renderInputBox(
        <MockContext
          conversationOverrides={{ currentModel: createModel(true) }}
        >
          <InputBox
            context={{
              ...testContext,
              associatedContentInfo: [MCP_SERVER],
              disassociateContent,
            }}
            conversationStarted={false}
          />
        </MockContext>,
      )

      expect(
        screen.getByRole('button', { name: /My Server/ }),
      ).toBeInTheDocument()
      expect(container.querySelector('.toolPillIcon')).toBeInTheDocument()
      expect(container.querySelector('img[src*="//favicon2"]')).toBeNull()
      // Not as an attachment too.
      expect(container.querySelector('.attachmentWrapper')).toBeNull()

      // Removing its tools detaches it, as it has nothing else to offer.
      fireEvent.click(container.querySelector('leo-button.toolPillRemove')!)
      expect(disassociateContent).toHaveBeenCalledWith(MCP_SERVER)
    })

    it("reconnects to a server that isn't responding", async () => {
      const reconnectServer = jest.fn()
      await renderInputBox(
        <MockContext
          conversationOverrides={{ currentModel: createModel(true) }}
          mcpHost={{ reconnectServer }}
        >
          <InputBox
            context={{
              ...testContext,
              associatedContentInfo: [
                {
                  ...MCP_SERVER,
                  mcpServer: {
                    serverId: 'server-id',
                    status: MCPServerStatus.kNotResponding,
                    missedLatestAnswer: false,
                  },
                },
              ],
            }}
            conversationStarted={false}
          />
        </MockContext>,
      )

      expect(
        screen.getByText('CHAT_UI_CONNECTOR_STATUS_NOT_RESPONDING'),
      ).toBeInTheDocument()
      await act(async () => {
        fireEvent.click(screen.getByTestId('connector-reconnect'))
      })
      expect(reconnectServer).toHaveBeenCalledWith('server-id')
    })

    it('hides servers when the model cannot use tools', async () => {
      await renderInputBox(
        <MockContext
          conversationOverrides={{ currentModel: createModel(false) }}
        >
          <InputBox
            context={{ ...testContext, associatedContentInfo: [MCP_SERVER] }}
            conversationStarted={false}
          />
        </MockContext>,
      )

      expect(screen.queryByText('My Server')).not.toBeInTheDocument()
    })

    it.each([
      [
        'with the flag, a tools model and a conversation',
        true,
        true,
        'c',
        true,
      ],
      ['not without the flag', false, true, 'c', false],
      ["not to a model that can't use tools", true, false, 'c', false],
      ['not without a conversation', true, true, '', false],
    ])(
      'offers connectors to attach %s',
      async (_, isMCPEnabled, supportsTools, conversationUuid, expected) => {
        await renderInputBox(
          <MockContext
            aiChatOverrides={{ isMCPEnabled }}
            conversationOverrides={{
              currentModel: createModel(supportsTools),
            }}
            initialState={{ conversationState: { conversationUuid } }}
          >
            <InputBox
              context={testContext}
              conversationStarted={false}
            />
          </MockContext>,
        )

        expect(!!screen.queryByTestId('connectors')).toBe(expected)
      },
    )
  })
})
