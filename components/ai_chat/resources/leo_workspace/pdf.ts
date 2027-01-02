// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Prints workspace files to PDF, and reads the text of workspace PDFs. The page
// can't do either itself, so the browser does them for it
// (LeoWorkspaceHandler.PrintFileToPdf and ExtractPdfText).
//
// A PDF's text is extracted from its bytes alone. A file being printed,
// though, is rendered exactly as it is for display: the workspace frames its
// `view.` sibling origin, which frames the file itself, served from the
// workspace folder by the viewer's service worker (see
// leo_workspace_view.tsx). That keeps relative stylesheets, images and fonts
// working, and keeps the file's content out of the workspace origin, which
// holds the folder handle:
//
//   workspace   chrome-untrusted://<uuid>.leo-workspace/
//   └ viewer    chrome-untrusted://view.<uuid>.leo-workspace/#file=<path>
//     └ file    chrome-untrusted://view.<uuid>.leo-workspace/<path>
//
// The viewer frame is given a unique name, which is how the browser finds the
// frame to print.

import {
  LeoWorkspaceHandler,
  LeoWorkspaceHandlerRemote,
} from 'gen/brave/components/ai_chat/core/common/mojom/leo_workspace.mojom.m.js'
import type { BigBuffer } from 'gen/mojo/public/mojom/base/big_buffer.mojom.m.js'
import {
  kFileDisplayed,
  kFileDisplayFailed,
  viewOrigin,
} from './message_handler'

// The Mojo JS API that WebUI bindings are given, which isn't in this bundle's
// type declarations.
declare const Mojo: {
  RESULT_OK: number
  createSharedBuffer(numBytes: number): {
    result: number
    handle: {
      mapBuffer(
        offset: number,
        numBytes: number,
      ): { result: number; buffer: ArrayBuffer }
    }
  }
}

// How long to wait for the viewer to display the file before giving up.
const kDisplayTimeoutMs = 30000

// The viewport the file is laid out in before printing, for any layout that
// depends on it rather than on the printed page.
const kViewportWidthPx = 1280
const kViewportHeightPx = 800

export interface PrintToPdfOptions {
  landscape: boolean
}

/** Renders the workspace file at |path| and returns it as a PDF. */
export type PrintFileToPdf = (
  path: string,
  options: PrintToPdfOptions,
) => Promise<Uint8Array<ArrayBuffer>>

/** Returns the text of the PDF |pdf|, which is empty if it has none. */
export type ExtractPdfText = (pdf: Uint8Array<ArrayBuffer>) => Promise<string>

// The parts of LeoWorkspaceHandlerRemote used here. Their methods return a
// result<>, which the bindings unwrap: they resolve with the value or reject
// with the error. The .m.js JSDoc, which typescript reads, doesn't know that
// and types the response as `{ result }`, so they are typed here instead.
export interface PdfPrintingHandler {
  printFileToPdf(
    viewerFrameName: string,
    landscape: boolean,
  ): Promise<BigBuffer>
}
export interface PdfTextHandler {
  extractPdfText(pdf: BigBuffer): Promise<string>
}

let handler: LeoWorkspaceHandlerRemote | undefined
function getHandler(): PdfPrintingHandler & PdfTextHandler {
  handler ??= LeoWorkspaceHandler.getRemote()
  return handler as unknown as PdfPrintingHandler & PdfTextHandler
}

// The most a BigBuffer inlines in its message, as mojo_base::BigBuffer does.
// Anything larger is put in shared memory.
const kMaxInlineBytes = 64 * 1024

// BigBuffer is a mojo union: either inlined bytes or shared memory to map.
export function toBigBuffer(bytes: Uint8Array<ArrayBuffer>): BigBuffer {
  if (bytes.byteLength <= kMaxInlineBytes) {
    return { bytes: Array.from(bytes) } as BigBuffer
  }
  const { result, handle } = Mojo.createSharedBuffer(bytes.byteLength)
  if (result !== Mojo.RESULT_OK) {
    throw new Error('could not allocate memory to share the PDF')
  }
  const mapping = handle.mapBuffer(0, bytes.byteLength)
  if (mapping.result !== Mojo.RESULT_OK) {
    throw new Error('could not map memory to share the PDF')
  }
  new Uint8Array(mapping.buffer).set(bytes)
  return {
    sharedMemory: { bufferHandle: handle, size: bytes.byteLength },
  } as unknown as BigBuffer
}

// BigBuffer is a mojo union: either inlined bytes or shared memory to map.
export function readBigBuffer(buffer: BigBuffer): Uint8Array<ArrayBuffer> {
  if (buffer.bytes) {
    return new Uint8Array(buffer.bytes)
  }
  if (buffer.sharedMemory) {
    const { buffer: mapped, result } =
      buffer.sharedMemory.bufferHandle.mapBuffer(0, buffer.sharedMemory.size)
    if (result !== Mojo.RESULT_OK) {
      throw new Error('could not map the PDF')
    }
    // Copied, so the PDF outlives the mapping.
    return new Uint8Array(mapped).slice()
  }
  throw new Error('the browser returned no PDF')
}

// Displays |path| in a viewer frame that is laid out but out of sight, and
// resolves once the viewer reports that the file has loaded.
async function displayFile(
  path: string,
  frameName: string,
  origin: string,
): Promise<HTMLIFrameElement> {
  const viewerOrigin = viewOrigin(origin)
  if (!viewerOrigin) {
    throw new Error('the workspace has no viewer to render files with')
  }

  const iframe = document.createElement('iframe')
  iframe.name = frameName
  iframe.setAttribute('aria-hidden', 'true')
  iframe.tabIndex = -1
  Object.assign(iframe.style, {
    position: 'fixed',
    left: `-${kViewportWidthPx * 2}px`,
    top: '0',
    width: `${kViewportWidthPx}px`,
    height: `${kViewportHeightPx}px`,
    border: 'none',
  })

  const displayed = new Promise<void>((resolve, reject) => {
    const timeout = setTimeout(() => {
      done()
      reject(new Error(`timed out rendering ${path}`))
    }, kDisplayTimeoutMs)
    const onMessage = (event: MessageEvent) => {
      // Only this frame's viewer speaks for this file; the frame name could
      // be reused by any document.
      if (
        event.origin !== viewerOrigin
        || event.source !== iframe.contentWindow
      ) {
        return
      }
      const data = event.data as {
        type?: unknown
        file?: unknown
        error?: unknown
      } | null
      if (data?.file !== path) {
        return
      }
      if (data.type === kFileDisplayed) {
        done()
        resolve()
      } else if (data.type === kFileDisplayFailed) {
        done()
        reject(new Error(`could not render ${path}: ${String(data.error)}`))
      }
    }
    const done = () => {
      clearTimeout(timeout)
      window.removeEventListener('message', onMessage)
    }
    window.addEventListener('message', onMessage)
  })

  iframe.src = `${viewerOrigin}/#file=${encodeURIComponent(path)}`
  document.body.appendChild(iframe)
  try {
    await displayed
  } catch (e) {
    iframe.remove()
    throw e
  }
  return iframe
}

/**
 * Prints workspace files to PDF via the browser. |origin| is the workspace's
 * own origin, which its viewer origin is derived from.
 */
export function createPdfPrinter(
  origin = window.location.origin,
  getRemote: () => PdfPrintingHandler = getHandler,
): PrintFileToPdf {
  return async (path, { landscape }) => {
    const frameName = `leo-workspace-pdf-${crypto.randomUUID()}`
    const iframe = await displayFile(path, frameName, origin)
    try {
      let pdf: BigBuffer
      try {
        // Rejects with the browser's error message if it couldn't print.
        pdf = await getRemote().printFileToPdf(frameName, landscape)
      } catch (error) {
        throw new Error(`could not print ${path} to PDF: ${error}`)
      }
      return readBigBuffer(pdf)
    } finally {
      iframe.remove()
    }
  }
}

/** Extracts the text of PDFs via the browser. */
export function createPdfTextExtractor(
  getRemote: () => PdfTextHandler = getHandler,
): ExtractPdfText {
  // Rejects with the browser's error message if it couldn't extract the text.
  return async (pdf) => getRemote().extractPdfText(toBigBuffer(pdf))
}
