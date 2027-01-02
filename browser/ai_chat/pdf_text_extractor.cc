// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/pdf_text_extractor.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/ai_chat/content/browser/pdf_text_helper.h"
#include "components/pdf/browser/pdf_document_helper.h"
#include "content/public/browser/web_contents.h"

namespace ai_chat {

PdfTextExtractor::PdfTextExtractor() = default;

PdfTextExtractor::~PdfTextExtractor() = default;

network::mojom::WebSandboxFlags PdfTextExtractor::AdditionalUnsandboxFlags()
    const {
  // Plugins are required for the PDF viewer MimeHandlerView.
  return network::mojom::WebSandboxFlags::kPlugins;
}

void PdfTextExtractor::DidFinishLoad(
    content::RenderFrameHost* render_frame_host,
    const GURL& validated_url) {
  TryRegisterForDocumentLoad();
}

void PdfTextExtractor::TryRegisterForDocumentLoad() {
  if (registered_for_load_ || !GetWebContents()) {
    return;
  }
  auto* pdf_helper =
      pdf::PDFDocumentHelper::MaybeGetForWebContents(*GetWebContents());
  if (!pdf_helper) {
    return;
  }
  registered_for_load_ = true;
  pdf_helper->RegisterForDocumentLoadComplete(
      base::BindOnce(&PdfTextExtractor::OnDocumentLoadComplete,
                     weak_ptr_factory_.GetWeakPtr()));
}

void PdfTextExtractor::OnDocumentLoadComplete() {
  // This runs from inside PDFDocumentHelper (either its PdfHost
  // OnDocumentLoadComplete() handler, or RegisterForDocumentLoadComplete()
  // during a DidFinishLoad() observer notification). OnDocumentReady() can
  // reach Finish() synchronously (e.g. GetPdfBytes() fails inline when the
  // renderer never bound a PdfListener), which destroys the WebContents and
  // the PDFDocumentHelper with it while the helper is still on the stack.
  // Post so that destruction happens after the helper has returned.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&PdfTextExtractor::OnDocumentReady,
                                weak_ptr_factory_.GetWeakPtr()));
}

void PdfTextExtractor::OnDocumentReady() {
  // Extraction may already have finished (e.g. timeout) while the task posted
  // by OnDocumentLoadComplete() was pending.
  if (!GetWebContents()) {
    return;
  }
  ExtractTextFromLoadedPdf(*GetWebContents(),
                           base::BindOnce(&PdfTextExtractor::Finish,
                                          weak_ptr_factory_.GetWeakPtr()));
}

}  // namespace ai_chat
