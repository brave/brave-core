// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Extracts the text of a PDF with PDF.js, which parses it in a dedicated worker
// (see pdf_worker.ts). PDF.js is large, so tools.ts only imports this module,
// as its own chunk, the first time a PDF is converted.

import { getDocument, PasswordException } from 'pdfjs-dist'
import type { PDFDocumentLoadingTask } from 'pdfjs-dist'
import { startPdfWorker } from './pdf_worker'

async function readPages(loadingTask: PDFDocumentLoadingTask) {
  let doc
  try {
    doc = await loadingTask.promise
  } catch (e) {
    if (e instanceof PasswordException) {
      throw new Error('the PDF is password-protected')
    }
    // PDF.js rejects with its own exceptions, e.g. InvalidPDFException.
    throw new Error(`not a readable PDF: ${(e as Error).message}`)
  }
  const pages: string[] = []
  for (let i = 1; i <= doc.numPages; i++) {
    const { items } = await (await doc.getPage(i)).getTextContent()
    pages.push(
      items
        .map((item) =>
          'str' in item ? item.str + (item.hasEOL ? '\n' : '') : '',
        )
        .join('')
        .trim(),
    )
  }
  return pages
}

// Returns the text of each page of |pdf|, the contents of a PDF file, in
// order. Throws if |pdf| can't be read as a PDF.
export async function extractPdfText(pdf: Uint8Array): Promise<string[]> {
  // A worker for each PDF, stopped once it has been read.
  const worker = startPdfWorker()
  const loadingTask = getDocument({
    data: pdf,
    worker: worker.pdfWorker,
    // Only text is needed: no fonts are loaded to render it, and nothing is
    // fetched from the network.
    disableFontFace: true,
    useSystemFonts: false,
    useWasm: false,
    useWorkerFetch: false,
    // Errors only, rather than a warning for every font PDF.js can't load.
    verbosity: 0,
  })
  try {
    return await Promise.race([readPages(loadingTask), worker.failed])
  } finally {
    // Stopping the worker frees everything PDF.js parsed. destroy() frees what
    // this page holds, but isn't awaited: it waits for the worker to confirm,
    // which a worker that failed never does.
    loadingTask.destroy().catch(() => {})
    worker.destroy()
  }
}
