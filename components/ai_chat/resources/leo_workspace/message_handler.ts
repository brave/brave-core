// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// postMessage handler that lets the AI Chat page download the whole workspace
// folder as a zip. Only that origin is accepted: the workspace holds an
// auto-granted File System Access handle to a user-picked folder.

import {
  DownloadWorkspaceResponse,
  kAIChatOrigin,
  kDownloadWorkspaceRequest,
  kDownloadWorkspaceResponse,
} from './download'
import { zipWorkspace } from './file_ops'

// Waits for the directory handle, with a timeout so a request doesn't hang
// forever when the workspace never gets a folder.
function awaitRoot(
  root: Promise<FileSystemDirectoryHandle>,
): Promise<FileSystemDirectoryHandle> {
  const timeoutPromise = new Promise<never>((_resolve, reject) => {
    setTimeout(
      () => reject(new Error('Workspace folder not available (timeout)')),
      5000,
    )
  })
  return Promise.race([root, timeoutPromise])
}

function errorMessage(e: unknown): string {
  return e instanceof Error ? e.message : String(e)
}

async function downloadWorkspacePayload(
  root: Promise<FileSystemDirectoryHandle>,
): Promise<{ file?: File; error?: string }> {
  try {
    const handle = await awaitRoot(root)
    const zip = await zipWorkspace(handle)
    const blob = await zip.generateAsync({ type: 'blob' })
    // The OPFS root has an empty name.
    const name = `${handle.name || 'workspace'}.zip`
    return { file: new File([blob], name, { type: 'application/zip' }) }
  } catch (e) {
    return { error: errorMessage(e) }
  }
}

// Replies to an AI Chat page request to download the workspace as a zip.
async function handleDownloadRequest(
  root: Promise<FileSystemDirectoryHandle>,
  event: MessageEvent,
) {
  const data = event.data as Record<string, unknown> | null
  if (
    typeof data !== 'object'
    || data === null
    || data.type !== kDownloadWorkspaceRequest
  ) {
    console.debug('[leo-workspace] ignoring non-DOWNLOAD_WORKSPACE message')
    return
  }
  const source = event.source as Window | null
  if (!source) {
    console.error(
      '[leo-workspace] DOWNLOAD_WORKSPACE has no source to reply to',
    )
    return
  }
  const response: DownloadWorkspaceResponse = {
    type: kDownloadWorkspaceResponse,
    requestId: data.requestId,
    ...(await downloadWorkspacePayload(root)),
  }
  source.postMessage(response, kAIChatOrigin)
}

// |root| resolves when the directory handle arrives via launchQueue, so a
// request that races ahead of it is served once it lands.
export function installMessageHandler(
  root: Promise<FileSystemDirectoryHandle>,
) {
  window.addEventListener('message', async (event: MessageEvent) => {
    if (event.origin !== kAIChatOrigin) {
      console.debug(
        '[leo-workspace] ignoring message from wrong origin',
        event.origin,
      )
      return
    }
    await handleDownloadRequest(root, event)
  })
}
