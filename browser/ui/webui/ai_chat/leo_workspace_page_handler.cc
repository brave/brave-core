// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/leo_workspace_page_handler.h"

#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/types/expected.h"
#include "brave/browser/ui/webui/ai_chat/leo_workspace_ui.h"
#include "brave/components/ai_chat/core/common/leo_workspace_util.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "printing/buildflags/buildflags.h"
#include "url/gurl.h"
#include "url/origin.h"

#if BUILDFLAG(ENABLE_PRINTING)
#include <variant>

#include "base/memory/ref_counted_memory.h"
#include "base/memory/scoped_refptr.h"
#include "chrome/browser/printing/printing_init.h"
#include "components/printing/browser/headless/headless_print_manager.h"
#include "components/printing/browser/print_to_pdf/pdf_print_job.h"
#include "components/printing/browser/print_to_pdf/pdf_print_result.h"
#include "components/printing/browser/print_to_pdf/pdf_print_utils.h"
#include "components/printing/common/print.mojom.h"
#if BUILDFLAG(ENABLE_PRINT_PREVIEW)
#include "chrome/browser/printing/print_view_manager.h"
#else
#include "chrome/browser/printing/print_view_manager_basic.h"
#endif  // BUILDFLAG(ENABLE_PRINT_PREVIEW)
#endif  // BUILDFLAG(ENABLE_PRINTING)

namespace ai_chat {

namespace {

#if BUILDFLAG(ENABLE_PRINTING)

#if BUILDFLAG(ENABLE_PRINT_PREVIEW)
using ActivePrintManager = printing::PrintViewManager;
#else
using ActivePrintManager = printing::PrintViewManagerBasic;
#endif  // BUILDFLAG(ENABLE_PRINT_PREVIEW)

void OnPdfPrinted(mojom::LeoWorkspaceHandler::PrintFileToPdfCallback callback,
                  print_to_pdf::PdfPrintResult result,
                  scoped_refptr<base::RefCountedMemory> data) {
  if (result != print_to_pdf::PdfPrintResult::kPrintSuccess || !data) {
    std::move(callback).Run(
        base::unexpected(print_to_pdf::PdfPrintResultToString(result)));
    return;
  }
  std::move(callback).Run(
      mojo_base::BigBuffer(base::span<const uint8_t>(*data)));
}

#endif  // BUILDFLAG(ENABLE_PRINTING)

// The active child of |workspace_frame| named |file_frame_name| whose URL is a
// file of that workspace, whether or not the file loaded, if |workspace_frame|
// is a workspace document. Checking the URL rather than the document's origin
// also rules out a frame that inherited its origin, such as an initial
// about:blank document.
content::RenderFrameHost* FindNamedFileFrame(
    content::RenderFrameHost* workspace_frame,
    std::string_view file_frame_name) {
  if (!workspace_frame || file_frame_name.empty()) {
    return nullptr;
  }
  const url::Origin& workspace_origin =
      workspace_frame->GetLastCommittedOrigin();
  if (workspace_origin.scheme() != content::kChromeUIUntrustedScheme ||
      !IsAIChatLeoWorkspaceHost(workspace_origin.host())) {
    return nullptr;
  }
  const url::Origin viewer_origin =
      GetLeoWorkspaceViewerOrigin(workspace_origin.host());

  content::RenderFrameHost* file_frame = nullptr;
  workspace_frame->ForEachRenderFrameHostWithAction(
      [&](content::RenderFrameHost* frame) {
        if (frame == workspace_frame) {
          return content::RenderFrameHost::FrameIterationAction::kContinue;
        }
        // Only the workspace's own children are candidates. The files' origin
        // serves nothing at its root.
        if (frame->GetParent() == workspace_frame && frame->IsActive() &&
            frame->GetFrameName() == file_frame_name &&
            viewer_origin.IsSameOriginWith(frame->GetLastCommittedURL()) &&
            frame->GetLastCommittedURL().path() != "/") {
          file_frame = frame;
          return content::RenderFrameHost::FrameIterationAction::kStop;
        }
        return content::RenderFrameHost::FrameIterationAction::kSkipChildren;
      });
  return file_frame;
}

// Whether |file_frame| shows the file it was navigated to. The file's document
// is on its URL's origin once it has loaded. The error document committed for a
// file that couldn't be read has an opaque one.
bool IsLoadedFile(content::RenderFrameHost* file_frame) {
  return file_frame->IsRenderFrameLive() &&
         file_frame->GetLastCommittedOrigin().IsSameOriginWith(
             file_frame->GetLastCommittedURL());
}

}  // namespace

content::RenderFrameHost* FindLeoWorkspaceFileFrame(
    content::RenderFrameHost* workspace_frame,
    std::string_view file_frame_name) {
  content::RenderFrameHost* file_frame =
      FindNamedFileFrame(workspace_frame, file_frame_name);
  return file_frame && IsLoadedFile(file_frame) ? file_frame : nullptr;
}

LeoWorkspacePageHandler::LeoWorkspacePageHandler(
    content::WebUI* web_ui,
    mojo::PendingReceiver<mojom::LeoWorkspaceHandler> receiver)
    : web_ui_(web_ui), receiver_(this, std::move(receiver)) {}

LeoWorkspacePageHandler::~LeoWorkspacePageHandler() = default;

void LeoWorkspacePageHandler::PrintFileToPdf(const std::string& file_frame_name,
                                             bool landscape,
                                             PrintFileToPdfCallback callback) {
  content::RenderFrameHost* file_frame =
      FindNamedFileFrame(web_ui_->GetRenderFrameHost(), file_frame_name);
  // A file that couldn't be read fails to load, and its frame commits an error
  // document, whose opaque origin would otherwise make it look undisplayed.
  if (file_frame && file_frame->IsErrorDocument()) {
    std::move(callback).Run(
        base::unexpected("The file to print could not be loaded"));
    return;
  }
  if (!file_frame || !IsLoadedFile(file_frame)) {
    std::move(callback).Run(
        base::unexpected("The file to print is not being displayed"));
    return;
  }

#if BUILDFLAG(ENABLE_PRINTING)
  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(file_frame);
  // The hidden workspace WebContents is created bare, without the print
  // managers a tab gets, so they are attached the first time something is
  // printed from it. This does nothing for any that are already attached, e.g.
  // to a tab that frames the workspace in the file lightbox.
  printing::InitializePrintingForWebContents(web_contents);

  std::variant<printing::mojom::PrintPagesParamsPtr, std::string> params =
      print_to_pdf::GetPrintPagesParams(
          file_frame->GetLastCommittedURL(), landscape,
          /*display_header_footer=*/false,
          // Documents are being converted, not printed on paper, so keep the
          // page's own look.
          /*print_background=*/true, /*scale=*/std::nullopt,
          /*paper_width=*/std::nullopt, /*paper_height=*/std::nullopt,
          /*margin_top=*/std::nullopt, /*margin_bottom=*/std::nullopt,
          /*margin_left=*/std::nullopt, /*margin_right=*/std::nullopt,
          /*header_template=*/std::nullopt, /*footer_template=*/std::nullopt,
          /*prefer_css_page_size=*/true, /*generate_tagged_pdf=*/std::nullopt,
          /*generate_document_outline=*/std::nullopt);
  if (std::holds_alternative<std::string>(params)) {
    std::move(callback).Run(
        base::unexpected(std::move(std::get<std::string>(params))));
    return;
  }
  auto print_pages_params =
      std::move(std::get<printing::mojom::PrintPagesParamsPtr>(params));
  auto on_printed = base::BindOnce(&OnPdfPrinted, std::move(callback));

  if (auto* headless_manager =
          headless::HeadlessPrintManager::FromWebContents(web_contents)) {
    headless_manager->PrintToPdf(file_frame, /*page_ranges=*/"",
                                 std::move(print_pages_params),
                                 std::move(on_printed));
    return;
  }
  auto* print_manager = ActivePrintManager::FromWebContents(web_contents);
  CHECK(print_manager);
  print_manager->PrintToPdf(file_frame, /*page_ranges=*/"",
                            std::move(print_pages_params),
                            std::move(on_printed));
#else
  std::move(callback).Run(
      base::unexpected("Printing is not supported on this platform"));
#endif  // BUILDFLAG(ENABLE_PRINTING)
}

}  // namespace ai_chat
