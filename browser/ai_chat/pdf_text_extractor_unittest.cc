// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/pdf_text_extractor.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/location.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/test_future.h"
#include "chrome/test/base/testing_profile.h"
#include "components/pdf/browser/pdf_document_helper.h"
#include "components/pdf/browser/pdf_document_helper_client.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/mock_render_process_host.h"
#include "content/public/test/test_renderer_host.h"
#include "content/test/test_render_frame_host.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "pdf/mojom/pdf.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ai_chat {

class PdfTextExtractorTest : public content::RenderViewHostTestHarness {
 public:
  PdfTextExtractorTest()
      : content::RenderViewHostTestHarness(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  std::unique_ptr<content::BrowserContext> CreateBrowserContext() override {
    return std::make_unique<TestingProfile>();
  }
};

// Without a real PDF viewer extension, the hidden WebContents will never
// produce a PDFDocumentHelper. The extraction should time out and return
// nullopt.
TEST_F(PdfTextExtractorTest, BytesOverload_TimeoutReturnsNullopt) {
  auto extractor = std::make_unique<PdfTextExtractor>();
  base::test::TestFuture<std::optional<std::string>> future;

  std::vector<uint8_t> dummy_pdf = {0x25, 0x50, 0x44, 0x46};  // %PDF
  extractor->ExtractText(browser_context(), std::move(dummy_pdf),
                         FILE_PATH_LITERAL("pdf"), future.GetCallback());

  // Fast-forward past the 30s extraction timeout.
  // This also processes pending ThreadPool tasks (temp-file write).
  task_environment()->FastForwardBy(base::Seconds(31));

  auto result = future.Take();
  EXPECT_FALSE(result.has_value());
}

// Same timeout test but using the file-path overload (no temp file).
TEST_F(PdfTextExtractorTest, PathOverload_TimeoutReturnsNullopt) {
  base::ScopedTempDir temp_dir;
  ASSERT_TRUE(temp_dir.CreateUniqueTempDir());
  base::FilePath pdf_path = temp_dir.GetPath().AppendASCII("test.pdf");
  ASSERT_TRUE(base::WriteFile(pdf_path, "%PDF-1.4 dummy content for test"));

  auto extractor = std::make_unique<PdfTextExtractor>();
  base::test::TestFuture<std::optional<std::string>> future;

  extractor->ExtractText(browser_context(), pdf_path, future.GetCallback());

  task_environment()->FastForwardBy(base::Seconds(31));

  auto result = future.Take();
  EXPECT_FALSE(result.has_value());
}

// Destroying the extractor while an extraction is in-flight must not crash
// or leak.
TEST_F(PdfTextExtractorTest, DestroyDuringExtraction_NoCrash) {
  auto extractor = std::make_unique<PdfTextExtractor>();

  base::ScopedTempDir temp_dir;
  ASSERT_TRUE(temp_dir.CreateUniqueTempDir());
  base::FilePath pdf_path = temp_dir.GetPath().AppendASCII("test.pdf");
  ASSERT_TRUE(base::WriteFile(pdf_path, "%PDF-1.4 dummy content for test"));

  bool callback_called = false;
  extractor->ExtractText(
      browser_context(), pdf_path,
      base::BindOnce(
          [](bool* called, std::optional<std::string>) { *called = true; },
          &callback_called));

  // Destroy while extraction is in progress — should not crash.
  extractor.reset();

  EXPECT_FALSE(callback_called);
}

// The bytes overload writes to a temp file. Verify the extraction and cleanup
// complete without crashing after timeout.
TEST_F(PdfTextExtractorTest, BytesOverload_CleanupAfterTimeout) {
  auto extractor = std::make_unique<PdfTextExtractor>();
  base::test::TestFuture<std::optional<std::string>> future;

  std::vector<uint8_t> dummy_pdf = {0x25, 0x50, 0x44, 0x46};
  extractor->ExtractText(browser_context(), std::move(dummy_pdf),
                         FILE_PATH_LITERAL("pdf"), future.GetCallback());

  // Fast-forward past timeout to trigger cleanup.
  // This also processes pending ThreadPool tasks (temp-file write).
  task_environment()->FastForwardBy(base::Seconds(31));

  ASSERT_TRUE(future.Wait());
}

// The file-path overload should NOT delete the original file after extraction.
TEST_F(PdfTextExtractorTest, PathOverload_OriginalFileNotDeleted) {
  base::ScopedTempDir temp_dir;
  ASSERT_TRUE(temp_dir.CreateUniqueTempDir());
  base::FilePath pdf_path = temp_dir.GetPath().AppendASCII("keep_me.pdf");
  ASSERT_TRUE(base::WriteFile(pdf_path, "%PDF-1.4 dummy content for test"));

  auto extractor = std::make_unique<PdfTextExtractor>();
  base::test::TestFuture<std::optional<std::string>> future;

  extractor->ExtractText(browser_context(), pdf_path, future.GetCallback());

  task_environment()->FastForwardBy(base::Seconds(31));

  ASSERT_TRUE(future.Wait());

  // The original file must still exist — only temp files are cleaned up.
  EXPECT_TRUE(base::PathExists(pdf_path));
}

// Tests driving PdfHost the way a (possibly compromised) PDF renderer would,
// without the PdfListener that the PDF plugin normally binds via SetListener().
// Without a listener PDFDocumentHelper::GetPdfBytes() fails synchronously, so
// the extractor can reach Finish() - which destroys the hidden WebContents and
// the PDFDocumentHelper with it - from inside a PDFDocumentHelper call.
class PdfTextExtractorListenerlessPdfHostTest : public PdfTextExtractorTest {
 public:
  void SetUp() override {
    PdfTextExtractorTest::SetUp();
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    pdf_path_ = temp_dir_.GetPath().AppendASCII("test.pdf");
    ASSERT_TRUE(base::WriteFile(pdf_path_, "%PDF-1.4 dummy content for test"));

    extractor_ = std::make_unique<PdfTextExtractor>();
    extractor_->ExtractText(browser_context(), pdf_path_,
                            future_.GetCallback());

    // The extractor observes the WebContents it owns.
    ASSERT_TRUE(observer()->web_contents());
    pdf::PDFDocumentHelper::BindPdfHost(
        pdf_host_.BindNewEndpointAndPassDedicatedReceiver(), main_frame(),
        std::make_unique<pdf::PDFDocumentHelperClient>());
  }

  void TearDown() override {
    pdf_host_.reset();
    extractor_.reset();
    PdfTextExtractorTest::TearDown();
  }

 protected:
  content::WebContentsObserver* observer() {
    return static_cast<content::WebContentsObserver*>(extractor_.get());
  }

  content::RenderFrameHost* main_frame() {
    return observer()->web_contents()->GetPrimaryMainFrame();
  }

  // Dispatches DidFinishLoad through WebContentsImpl's real observer list,
  // so destroying the WebContents during it trips the same CHECK as in
  // production.
  void SimulateDidFinishLoad() {
    static_cast<content::TestRenderFrameHost*>(main_frame())
        ->DidFinishLoad(GURL("file:///test.pdf"));
  }

  base::ScopedTempDir temp_dir_;
  base::FilePath pdf_path_;
  std::unique_ptr<PdfTextExtractor> extractor_;
  base::test::TestFuture<std::optional<std::string>> future_;
  mojo::AssociatedRemote<pdf::mojom::PdfHost> pdf_host_;
};

// OnDocumentLoadComplete arrives after the extractor registered its callback.
// The callback must not destroy the PDFDocumentHelper while
// PDFDocumentHelper::OnDocumentLoadComplete() is still running.
TEST_F(PdfTextExtractorListenerlessPdfHostTest,
       DocumentLoadCompleteAfterRegistration_NoUseAfterFree) {
  // DidFinishLoad is where the extractor registers its completion callback.
  SimulateDidFinishLoad();

  pdf_host_->OnDocumentLoadComplete();

  // Never completing means the synchronous-failure path never ran.
  ASSERT_TRUE(future_.Wait());
  EXPECT_FALSE(future_.Get().has_value());
}

// OnDocumentLoadComplete arrives before DidFinishLoad, so
// RegisterForDocumentLoadComplete() runs the callback synchronously during
// the DidFinishLoad observer notification. The WebContents must not be
// destroyed during that notification.
TEST_F(PdfTextExtractorListenerlessPdfHostTest,
       DocumentLoadCompleteBeforeRegistration_NoDestroyDuringNotification) {
  pdf_host_->OnDocumentLoadComplete();
  pdf_host_.FlushForTesting();
  ASSERT_FALSE(future_.IsReady());

  SimulateDidFinishLoad();

  ASSERT_TRUE(future_.Wait());
  EXPECT_FALSE(future_.Get().has_value());
}

// If extraction finishes (here: the renderer goes away) while the deferred
// OnDocumentReady() is still pending, it must not touch the destroyed
// WebContents.
TEST_F(PdfTextExtractorListenerlessPdfHostTest,
       FinishBeforeDeferredDocumentReady_NoCrash) {
  pdf_host_->OnDocumentLoadComplete();
  pdf_host_.FlushForTesting();

  // Registers and queues the deferred OnDocumentReady().
  SimulateDidFinishLoad();

  // Finish() before the queued task runs. Crash the renderer through the
  // RenderProcessHost so PrimaryMainFrameRenderProcessGone() is dispatched by
  // WebContentsImpl's real observer loop, which must tolerate an observer
  // destroying the WebContents.
  static_cast<content::MockRenderProcessHost*>(main_frame()->GetProcess())
      ->SimulateCrash();
  ASSERT_TRUE(future_.IsReady());
  EXPECT_FALSE(future_.Get().has_value());

  // Let the queued OnDocumentReady() run; tasks on the sequence run in order.
  base::RunLoop run_loop;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, run_loop.QuitClosure());
  run_loop.Run();
}

}  // namespace ai_chat
