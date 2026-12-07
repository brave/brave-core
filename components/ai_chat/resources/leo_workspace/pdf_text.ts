// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Extracts the text of a PDF with PDF.js, in this page. It is parsed here, in
// this page's renderer, rather than in a worker: the page's CSP doesn't allow
// workers, and setting globalThis.pdfjsWorker makes PDF.js run its worker code
// on this thread instead of creating one. PDF.js is large, so tools.ts only
// imports this module, as its own chunk, the first time a PDF is converted.

import { getDocument, PasswordException } from 'pdfjs-dist'
import * as pdfjsWorker from 'pdfjs-dist/build/pdf.worker.mjs'

declare global {
  var pdfjsWorker: unknown
}
globalThis.pdfjsWorker = pdfjsWorker

// Returns the text of each page of |pdf|, the contents of a PDF file, in
// order. Throws if |pdf| can't be read as a PDF.
export async function extractPdfText(pdf: Uint8Array): Promise<string[]> {
  const loadingTask = getDocument({
    data: pdf,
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
  } finally {
    // Frees the document, and with it everything PDF.js parsed.
    await loadingTask.destroy()
  }
}
