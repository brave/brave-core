// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Starts PDF.js's worker code in a dedicated worker of this page, so that
// parsing a PDF doesn't block the page, and so that everything PDF.js parsed
// goes when the worker is stopped. Kept apart from pdf_text.ts because webpack
// finds the worker's script through `import.meta.url`, which the
// CommonJS-based unit test runner can't parse.

// The page enforces Trusted Types, so new Worker() needs a policy to accept the
// worker's URL. This one only accepts the page's own scripts.
import '$web-common/defaultTrustedTypesPolicy'
import { PDFWorker } from 'pdfjs-dist'

export interface PdfWorker {
  // Passed to getDocument() as its `worker`.
  pdfWorker: PDFWorker
  // Rejects if the worker fails to start, or later throws. PDF.js doesn't
  // watch for either in a worker it is given, so it would otherwise wait
  // forever.
  failed: Promise<never>
  // Stops the worker. PDFWorker.destroy() doesn't stop a worker it was given.
  destroy(): void
}

export function startPdfWorker(): PdfWorker {
  const worker = new Worker(
    /* webpackChunkName: "pdfjs_worker" */
    new URL('pdfjs-dist/build/pdf.worker.mjs', import.meta.url),
    { type: 'module', name: 'pdfjs_worker' },
  )
  const failed = new Promise<never>((_resolve, reject) => {
    worker.addEventListener('error', (e) => {
      // Only errors the worker's code throws have a message: one that couldn't
      // be loaded, e.g. because of the page's CSP, doesn't.
      reject(
        new Error(
          e.message
            ? `the PDF reader failed: ${e.message}`
            : 'the PDF reader failed to start',
        ),
      )
    })
  })
  // Only of interest while a PDF is being read: see pdf_text.ts.
  failed.catch(() => {})
  const pdfWorker = PDFWorker.create({ port: worker, verbosity: 0 })
  return {
    pdfWorker,
    failed,
    destroy() {
      pdfWorker.destroy()
      worker.terminate()
    },
  }
}
