// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Prints workspace files to PDF. The page can't do that itself, so the browser
// prints for it (LeoWorkspaceHandler.PrintFileToPdf), but the file is rendered
// exactly as it is for display: the workspace frames the file on its `view.`
// sibling origin, where the browser serves it from the workspace's origin
// private file system. That keeps relative stylesheets, images and fonts
// working, and keeps the file's content out of the workspace origin, which
// holds the folder handle:
//
//   workspace   chrome-untrusted://<uuid>.leo-workspace/
//   └ file      chrome-untrusted://view.<uuid>.leo-workspace/<path>
//
// The file frame is given a unique name, which is how the browser finds the
// frame to print.

import {
  LeoWorkspaceHandler,
  LeoWorkspaceHandlerRemote,
} from 'gen/brave/components/ai_chat/core/common/mojom/leo_workspace.mojom.m.js'
import type { BigBuffer } from 'gen/mojo/public/mojom/base/big_buffer.mojom.m.js'
import { workspaceFileUrl } from './file_url'

// The Mojo JS API that WebUI bindings are given, which isn't in this bundle's
// type declarations.
declare const Mojo: { RESULT_OK: number }

// How long to wait for the file to load before giving up.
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

// The part of LeoWorkspaceHandlerRemote used here. PrintFileToPdf returns a
// result<>, which the bindings unwrap: they resolve with the PDF or reject
// with the error. The .m.js JSDoc, which typescript reads, doesn't know that
// and types the response as `{ result }`, so it is typed here instead.
export interface PdfPrintingHandler {
  printFileToPdf(fileFrameName: string, landscape: boolean): Promise<BigBuffer>
}

let handler: LeoWorkspaceHandlerRemote | undefined
function getHandler(): PdfPrintingHandler {
  handler ??= LeoWorkspaceHandler.getRemote()
  return handler as unknown as PdfPrintingHandler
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

// Displays |path| in a frame that is laid out but out of sight, and resolves
// once it has loaded. A file that couldn't be read loads too, as an error page,
// which the browser refuses to print.
async function displayFile(
  path: string,
  frameName: string,
  origin: string,
): Promise<HTMLIFrameElement> {
  // Throws for a path that would escape the workspace.
  const url = workspaceFileUrl(origin, path)
  if (!url) {
    throw new Error('the workspace has no origin to display files from')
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

  const loaded = new Promise<void>((resolve, reject) => {
    const timeout = setTimeout(() => {
      iframe.removeEventListener('load', onLoad)
      reject(new Error(`timed out rendering ${path}`))
    }, kDisplayTimeoutMs)
    const onLoad = () => {
      clearTimeout(timeout)
      resolve()
    }
    iframe.addEventListener('load', onLoad, { once: true })
  })

  iframe.src = url
  document.body.appendChild(iframe)
  try {
    await loaded
  } catch (e) {
    iframe.remove()
    throw e
  }
  return iframe
}

/**
 * Prints workspace files to PDF via the browser. |origin| is the workspace's
 * own origin, which the origin of its files is derived from.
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
