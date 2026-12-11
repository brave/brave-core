// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import {
  parseConversationData,
  stringifyConversationData,
} from '../../../common/conversation_serialization'
import * as Mojom from '../../../common/mojom'
import {
  getCompletionEvent,
  getToolUseEvent,
  getWebSourcesEvent,
} from '../../../common/test_data_utils'
import sampleConversationJson from '../../stories/conversations/multi_tool_multi_turn'
import {
  createSharedConversationPayload,
  type FaviconContext,
  type ShareableConversationContext,
} from './create_shared_conversation_payload'

// The story fixture is stored in its serialized form, so revive it to get the
// mojom types a conversation actually holds.
const SampleConversation = parseConversationData(
  JSON.stringify(sampleConversationJson),
).messages

function createAssociatedContent(
  contentId: number,
  url: string,
  conversationTurnUuid: string | null = SampleConversation[0].uuid,
): Mojom.AssociatedContent {
  return {
    uuid: `associated-content-${contentId}`,
    contentType: Mojom.ContentType.PageContent,
    contentId,
    title: `Page ${contentId}`,
    url: { url },
    contentUsedPercentage: 100,
    conversationTurnUuid,
    toolsAttached: false,
  }
}

function createConversationContext(
  associatedContent: Mojom.AssociatedContent[],
  conversationHistory: Mojom.ConversationTurn[] = SampleConversation,
): ShareableConversationContext {
  return {
    api: {
      getConversationHistory: { current: () => conversationHistory },
      getState: { current: () => ({ associatedContent }) },
    },
  }
}

const faviconDataUrl = 'data:image/png;base64,AQID'

const webSource: Mojom.WebSource = {
  title: 'Example page',
  url: { url: 'https://example.com/page' },
  faviconUrl: { url: 'https://example.com/favicon.ico' },
  pageContent: 'The text of the page',
  extraSnippets: ['A snippet of the page'],
}

const sharedWebSource: Mojom.WebSource = {
  ...webSource,
  pageContent: undefined,
  extraSnippets: undefined,
}

const richResult = '{"type":"weather"}'

function createSearchEvents(
  source: Mojom.WebSource,
  toolRichResults: string[],
): Mojom.ConversationEntryEvent[] {
  // The generated mojom union type wants every member, but only one may be
  // present.
  const output = {
    webSourcesContentBlock: {
      sources: [source],
      queries: ['example'],
      richResults: toolRichResults,
    },
  } as Mojom.ContentBlock
  return [
    getToolUseEvent({
      toolName: 'brave_web_search',
      id: 'search-tool-use',
      argumentsJson: '{"query":["example"]}',
      output: [output],
      isServerResult: true,
    }),
    getWebSourcesEvent([source], [richResult]),
    getCompletionEvent('An answer'),
  ]
}

// The events of an assistant turn that searched the web. The browser copies
// the sources and rich results of the search tool's output to a sources event.
const searchEvents = createSearchEvents(webSource, [richResult])

// The rich results stay in the sources event, which the viewer displays them
// from.
const sharedSearchEvents = createSearchEvents(sharedWebSource, [])

// Like the browser's, each edit is a new version of the turn with new text,
// and without the turn's uploaded files, child threads or verification status.
function createEdits(
  turn: Mojom.ConversationTurn,
  texts: string[],
): Mojom.ConversationTurn[] {
  return texts.map((text, i) => ({
    ...turn,
    uuid: `edit-${i}`,
    text,
    prompt: undefined,
    selectedText: undefined,
    events: undefined,
    createdTime: { internalValue: BigInt(i + 1) },
    edits: undefined,
    uploadedFiles: undefined,
    nearVerificationStatus: undefined,
    childThreadUuids: [],
  }))
}

function createUploadedFile(
  type: Mojom.UploadedFileType,
  filename: string,
  extractedText?: string,
): Mojom.UploadedFile {
  return { filename, filesize: 3, type, data: [1, 2, 3], extractedText }
}

describe('createSharedConversationPayload', () => {
  let getFaviconDataURL: jest.Mock
  let faviconContext: FaviconContext

  beforeEach(() => {
    getFaviconDataURL = jest.fn()
    faviconContext = {
      api: { getFaviconDataURL: { fetch: getFaviconDataURL } },
    }
  })

  it('includes the conversation messages, title and associated content', async () => {
    getFaviconDataURL.mockResolvedValue(faviconDataUrl)
    const content = createAssociatedContent(1, 'https://example.com/1')

    const payload = await createSharedConversationPayload(
      createConversationContext([content]),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.messages.map((turn) => turn.uuid)).toEqual(
      SampleConversation.map((turn) => turn.uuid),
    )
    // The first turn has none of the data that sharing leaves out.
    expect(payload.messages[0]).toEqual(SampleConversation[0])
    expect(payload.title).toBe('A shared conversation')
    expect(payload.associatedContent).toEqual([
      { ...content, faviconUrl: faviconDataUrl },
    ])
  })

  it('inlines the favicon of each associated content item', async () => {
    getFaviconDataURL.mockResolvedValue(faviconDataUrl)
    const contents = [
      createAssociatedContent(1, 'https://example.com/1'),
      createAssociatedContent(2, 'https://example.com/2'),
    ]

    const payload = await createSharedConversationPayload(
      createConversationContext(contents),
      faviconContext,
      'A shared conversation',
    )

    // The browser is asked for the favicon of every attached page.
    expect(getFaviconDataURL.mock.calls.map(([pageUrl]) => pageUrl)).toEqual([
      { url: 'https://example.com/1' },
      { url: 'https://example.com/2' },
    ])
    expect(payload.associatedContent.map((c) => c.faviconUrl)).toEqual([
      faviconDataUrl,
      faviconDataUrl,
    ])
  })

  it('shares the conversation without the favicons it cannot retrieve', async () => {
    // No favicon stored for the page, and a failed call, should both leave the
    // content without a favicon rather than fail the share.
    getFaviconDataURL.mockResolvedValueOnce(null)
    getFaviconDataURL.mockRejectedValueOnce(new Error('Disconnected'))
    getFaviconDataURL.mockResolvedValueOnce(faviconDataUrl)
    const contents = [
      createAssociatedContent(1, 'https://example.com/1'),
      createAssociatedContent(2, 'https://example.com/2'),
      createAssociatedContent(3, 'https://example.com/3'),
    ]
    jest.spyOn(console, 'error').mockImplementation(() => {})

    const payload = await createSharedConversationPayload(
      createConversationContext(contents),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.associatedContent).toEqual([
      { ...contents[0], faviconUrl: undefined },
      { ...contents[1], faviconUrl: undefined },
      { ...contents[2], faviconUrl: faviconDataUrl },
    ])
  })

  it('omits content staged for a message that has not been sent', async () => {
    getFaviconDataURL.mockResolvedValue(faviconDataUrl)
    const sentContent = createAssociatedContent(1, 'https://example.com/1')
    // Content in the input box is not attached to a turn yet.
    const stagedContent = createAssociatedContent(
      2,
      'https://example.com/staged',
      null,
    )

    const payload = await createSharedConversationPayload(
      createConversationContext([sentContent, stagedContent]),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.associatedContent).toEqual([
      { ...sentContent, faviconUrl: faviconDataUrl },
    ])
    expect(getFaviconDataURL.mock.calls.map(([pageUrl]) => pageUrl)).toEqual([
      { url: 'https://example.com/1' },
    ])
  })

  it('includes content attached to the most recent edit of a shared turn', async () => {
    getFaviconDataURL.mockResolvedValue(faviconDataUrl)
    const [firstTurn, ...otherTurns] = SampleConversation
    const edits = createEdits(firstTurn, ['An earlier edit', 'The last edit'])
    const history = [{ ...firstTurn, edits }, ...otherTurns]
    const content = createAssociatedContent(
      1,
      'https://example.com/1',
      edits[1].uuid,
    )

    const payload = await createSharedConversationPayload(
      createConversationContext([content], history),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.associatedContent).toEqual([
      { ...content, faviconUrl: faviconDataUrl },
    ])
  })

  it('omits content attached to an earlier edit of a shared turn', async () => {
    // The earlier edit isn't shared, so the viewer couldn't display it.
    const [firstTurn, ...otherTurns] = SampleConversation
    const edits = createEdits(firstTurn, ['An earlier edit', 'The last edit'])
    const history = [{ ...firstTurn, edits }, ...otherTurns]
    const content = createAssociatedContent(
      1,
      'https://example.com/1',
      edits[0].uuid,
    )

    const payload = await createSharedConversationPayload(
      createConversationContext([content], history),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.associatedContent).toEqual([])
    expect(getFaviconDataURL).not.toHaveBeenCalled()
  })

  it('shares an edited turn as its most recent edit, without the versions it replaced', async () => {
    const [firstTurn, ...otherTurns] = SampleConversation
    const originalTurn: Mojom.ConversationTurn = {
      ...firstTurn,
      text: 'The original text',
      uploadedFiles: [
        createUploadedFile(Mojom.UploadedFileType.kImage, 'original.png'),
      ],
    }
    const edits = createEdits(originalTurn, [
      'An earlier edit',
      'Another earlier edit',
      'The last edit',
    ])
    const history = [{ ...originalTurn, edits }, ...otherTurns]

    const payload = await createSharedConversationPayload(
      createConversationContext([], history),
      faviconContext,
      'A shared conversation',
    )

    // The turn keeps its uuid, which its attached content refers to. The
    // viewer displays the edit from `edits`, and labels the turn as edited
    // because it has one.
    expect(payload.messages[0]).toEqual({
      ...edits[2],
      uuid: originalTurn.uuid,
      edits: [edits[2]],
    })
    const sharedData = stringifyConversationData(payload)
    for (const replaced of [
      'The original text',
      'original.png',
      'An earlier edit',
      'Another earlier edit',
    ]) {
      expect(sharedData).not.toContain(replaced)
    }
    // The conversation on display keeps all its versions.
    expect(history[0]).toEqual({ ...originalTurn, edits })
  })

  it('shares an edited answer with the verification status of the turn', async () => {
    const assistantTurn: Mojom.ConversationTurn = {
      ...SampleConversation[1],
      events: [getCompletionEvent('The original answer')],
      nearVerificationStatus: { verified: true },
    }
    const [edit] = createEdits(assistantTurn, ['The edited answer'])
    // An edited answer is a copy of the turn's events with a new completion.
    const editedAnswer = {
      ...edit,
      events: [getCompletionEvent('The edited answer')],
    }
    const history = [{ ...assistantTurn, edits: [editedAnswer] }]

    const payload = await createSharedConversationPayload(
      createConversationContext([], history),
      faviconContext,
      'A shared conversation',
    )

    // The viewer displays the verification status of the turn, as an edit
    // doesn't have one.
    expect(payload.messages[0]).toEqual({
      ...editedAnswer,
      uuid: assistantTurn.uuid,
      nearVerificationStatus: { verified: true },
      edits: [editedAnswer],
    })
    expect(stringifyConversationData(payload)).not.toContain(
      'The original answer',
    )
  })

  it('leaves out the threads that branch from a turn', async () => {
    // The threads aren't shared, so their ids would refer to nothing.
    const assistantTurn = { ...SampleConversation[1], childThreadUuids: ['a'] }
    const [edit] = createEdits(assistantTurn, ['The edited answer'])
    const editedTurn = {
      ...assistantTurn,
      childThreadUuids: ['b'],
      edits: [edit],
    }

    const payload = await createSharedConversationPayload(
      createConversationContext([], [assistantTurn, editedTurn]),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.messages.map((turn) => turn.childThreadUuids)).toEqual([
      [],
      [],
    ])
  })

  it('leaves out the page content and duplicate rich results of web sources', async () => {
    const assistantTurn = SampleConversation[1]
    expect(assistantTurn.characterType).toBe(Mojom.CharacterType.ASSISTANT)
    const history = [{ ...assistantTurn, events: searchEvents }]

    const payload = await createSharedConversationPayload(
      createConversationContext([], history),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.messages[0].events).toEqual(sharedSearchEvents)
  })

  it('leaves out the page content of web sources in an edited answer', async () => {
    const assistantTurn = { ...SampleConversation[1], events: searchEvents }
    const [edit] = createEdits(assistantTurn, [''])
    const history = [
      { ...assistantTurn, edits: [{ ...edit, events: searchEvents }] },
    ]

    const payload = await createSharedConversationPayload(
      createConversationContext([], history),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.messages[0].events).toEqual(sharedSearchEvents)
    expect(payload.messages[0].edits).toEqual([
      { ...edit, events: sharedSearchEvents },
    ])
  })

  it('leaves out the contents of uploaded documents, but not of images', async () => {
    const [firstTurn, ...otherTurns] = SampleConversation
    const image = createUploadedFile(Mojom.UploadedFileType.kImage, 'a.png')
    const screenshot = createUploadedFile(
      Mojom.UploadedFileType.kScreenshot,
      'b.png',
    )
    const pdf = createUploadedFile(
      Mojom.UploadedFileType.kPdf,
      'c.pdf',
      'The text of the PDF',
    )
    const text = createUploadedFile(
      Mojom.UploadedFileType.kText,
      'd.txt',
      'The text of the file',
    )
    const history = [
      { ...firstTurn, uploadedFiles: [image, screenshot, pdf, text] },
      ...otherTurns,
    ]

    const payload = await createSharedConversationPayload(
      createConversationContext([], history),
      faviconContext,
      'A shared conversation',
    )

    // The viewer shows a thumbnail of an image, but only the name and size of
    // a document.
    expect(payload.messages[0].uploadedFiles).toEqual([
      image,
      screenshot,
      { ...pdf, data: [], extractedText: undefined },
      { ...text, data: [], extractedText: undefined },
    ])
  })

  it('omits staged content when a shared turn has no uuid', async () => {
    const [firstTurn, ...otherTurns] = SampleConversation
    const history = [{ ...firstTurn, uuid: null }, ...otherTurns]
    const stagedContent = createAssociatedContent(
      1,
      'https://example.com/staged',
      null,
    )

    const payload = await createSharedConversationPayload(
      createConversationContext([stagedContent], history),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.associatedContent).toEqual([])
    expect(getFaviconDataURL).not.toHaveBeenCalled()
  })

  it('omits a workspace even when it is attached to a shared turn', async () => {
    // A tool attaches the workspace to the assistant turn that used it.
    const assistantTurn = SampleConversation[1]
    expect(assistantTurn.characterType).toBe(Mojom.CharacterType.ASSISTANT)
    const workspace: Mojom.AssociatedContent = {
      ...createAssociatedContent(
        1,
        'workspace://example-workspace',
        assistantTurn.uuid,
      ),
      contentType: Mojom.ContentType.Workspace,
    }

    const payload = await createSharedConversationPayload(
      createConversationContext([workspace]),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.associatedContent).toEqual([])
    expect(getFaviconDataURL).not.toHaveBeenCalled()
  })

  it('omits content attached to a turn that is not in the shared history', async () => {
    const content = createAssociatedContent(
      1,
      'https://example.com/1',
      'turn-not-in-history',
    )

    const payload = await createSharedConversationPayload(
      createConversationContext([content]),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.associatedContent).toEqual([])
    expect(getFaviconDataURL).not.toHaveBeenCalled()
  })

  it('does not request favicons when there is no associated content', async () => {
    const payload = await createSharedConversationPayload(
      createConversationContext([]),
      faviconContext,
      'A shared conversation',
    )

    expect(payload.associatedContent).toEqual([])
    expect(getFaviconDataURL).not.toHaveBeenCalled()
  })
})
