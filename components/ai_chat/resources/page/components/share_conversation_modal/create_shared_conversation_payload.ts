/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

import { isWorkspaceContent } from '../../../common/conversation_history_utils'
import { type ConversationData } from '../../../common/conversation_serialization'
import * as Mojom from '../../../common/mojom'

/**
 * The parts of the conversation context that a shared conversation payload is
 * built from. Defined structurally, instead of as a subset of
 * ConversationContext, so that callers (including tests) can provide only this
 * data.
 */
export interface ShareableConversationContext {
  api: {
    getConversationHistory: {
      current: () => Mojom.ConversationTurn[]
    }
    getState: {
      current: () => Pick<Mojom.ConversationState, 'associatedContent'>
    }
  }
}

/**
 * The part of the AI Chat context used to resolve favicons. The UI renders
 * favicons from the browser's favicon service (chrome://favicon2), which serves
 * a different origin, so the image data has to come from the browser process.
 */
export interface FaviconContext {
  api: {
    getFaviconDataURL: {
      fetch: (pageUrl: { url: string }) => Promise<string | null>
    }
  }
}

/**
 * Resolves a page's favicon to a data URI, or `undefined` when the browser
 * doesn't have one. A missing favicon only affects how the shared conversation
 * looks, so it must never prevent sharing.
 */
async function getFaviconDataUrl(
  faviconContext: FaviconContext,
  pageUrl: string,
) {
  try {
    return (
      (await faviconContext.api.getFaviconDataURL.fetch({ url: pageUrl }))
      ?? undefined
    )
  } catch (error) {
    console.error(`Could not get the favicon for ${pageUrl}`, error)
    return undefined
  }
}

/**
 * A web source's page content and extra snippets are context for the model,
 * which the viewer doesn't display. They are usually most of the size of a
 * conversation that searched the web.
 */
function toSharedWebSource(source: Mojom.WebSource): Mojom.WebSource {
  return { ...source, pageContent: undefined, extraSnippets: undefined }
}

/**
 * Of a web search tool's output, the viewer displays only the queries. The
 * browser copies the sources and rich results to a sources event, which the
 * viewer displays them from, so this copy of the rich results is left out.
 */
function toSharedContentBlock(block: Mojom.ContentBlock): Mojom.ContentBlock {
  const webSources = block.webSourcesContentBlock
  if (!webSources) {
    return block
  }
  return {
    ...block,
    webSourcesContentBlock: {
      ...webSources,
      sources: webSources.sources.map(toSharedWebSource),
      richResults: [],
    },
  }
}

function toSharedEvent(
  event: Mojom.ConversationEntryEvent,
): Mojom.ConversationEntryEvent {
  const { toolUseEvent, sourcesEvent } = event
  if (toolUseEvent?.output) {
    return {
      ...event,
      toolUseEvent: {
        ...toolUseEvent,
        output: toolUseEvent.output.map(toSharedContentBlock),
      },
    }
  }
  if (sourcesEvent) {
    return {
      ...event,
      sourcesEvent: {
        ...sourcesEvent,
        sources: sourcesEvent.sources.map(toSharedWebSource),
      },
    }
  }
  return event
}

/**
 * The viewer shows a thumbnail of an uploaded image, but only the name and
 * size of an uploaded document, so the document's bytes and extracted text are
 * left out.
 */
function toSharedUploadedFile(file: Mojom.UploadedFile): Mojom.UploadedFile {
  if (
    file.type === Mojom.UploadedFileType.kImage
    || file.type === Mojom.UploadedFileType.kScreenshot
  ) {
    return file
  }
  return { ...file, data: [], extractedText: undefined }
}

/**
 * Leaves out the data of a version of a turn which the viewer doesn't display.
 * The threads that branch from a turn aren't shared, so neither are their ids.
 */
function toSharedTurnVersion(
  turn: Mojom.ConversationTurn,
): Mojom.ConversationTurn {
  return {
    ...turn,
    events: turn.events?.map(toSharedEvent) ?? turn.events,
    uploadedFiles:
      turn.uploadedFiles?.map(toSharedUploadedFile) ?? turn.uploadedFiles,
    childThreadUuids: [],
  }
}

/**
 * Each edit of a turn is a new version of it, which replaces the turn's own
 * content: its text, events and uploaded files. So that nothing the user
 * removed by editing is shared, an edited turn is shared as its most recent
 * edit, and neither the original version nor earlier edits are shared.
 *
 * Only the turn's uuid, and the verification status the viewer displays from
 * the turn rather than its edit, come from the original version. The edit is
 * also kept in `edits`, because that is what makes the viewer label the turn
 * as edited.
 */
function toSharedTurn(turn: Mojom.ConversationTurn): Mojom.ConversationTurn {
  const lastEdit = turn.edits?.at(-1)
  if (!lastEdit) {
    return toSharedTurnVersion(turn)
  }
  const sharedEdit = toSharedTurnVersion(lastEdit)
  return {
    ...sharedEdit,
    uuid: turn.uuid,
    nearVerificationStatus: turn.nearVerificationStatus,
    edits: [sharedEdit],
  }
}

/**
 * Builds the data for a shared conversation from the conversation on display.
 *
 * The data the viewer doesn't display is left out of each turn, so that it
 * isn't shared without the user seeing it, and so are the versions of a turn
 * that the user replaced by editing it (see toSharedTurn).
 *
 * Only the associated content attached to a turn of the shared history, or to
 * its most recent edit, is included, because that is all the viewer displays.
 * Anything else, such as a tab staged in the input box for a message that
 * hasn't been sent, would otherwise be shared, with its URL and title, without
 * ever being shown.
 *
 * Workspace content is left out even when it's attached to a shared turn. The
 * payload would carry only its metadata, never its files, so the
 * `::workspace[path]` file chips it enables in the viewer couldn't open
 * anything. Without it, the viewer doesn't render those chips.
 *
 * Attached tabs are rendered with the page's favicon, which the local UI gets
 * from the browser's favicon service. The shared conversation viewer is a
 * regular website with no access to that service, so each favicon is resolved
 * here and inlined in the payload as a data URI.
 */
export async function createSharedConversationPayload(
  conversationContext: ShareableConversationContext,
  faviconContext: FaviconContext,
  conversationTitle: string,
): Promise<ConversationData> {
  const { api } = conversationContext
  const messages = api.getConversationHistory.current().map(toSharedTurn)

  const sharedTurnUuids = new Set(
    messages.flatMap((turn) => [
      turn.uuid,
      ...(turn.edits?.map((edit) => edit.uuid) ?? []),
    ]),
  )

  const sharedContent = api.getState.current().associatedContent.filter(
    // Staged content has no turn uuid, so it must not match a turn that
    // lacks one either.
    (content) =>
      !!content.conversationTurnUuid
      && sharedTurnUuids.has(content.conversationTurnUuid)
      && !isWorkspaceContent(content),
  )

  const associatedContent = await Promise.all(
    sharedContent.map(
      async (content): Promise<Mojom.AssociatedContentWithFavicon> => ({
        ...content,
        faviconUrl: await getFaviconDataUrl(faviconContext, content.url.url),
      }),
    ),
  )

  return {
    messages,
    associatedContent,
    title: conversationTitle,
  }
}
