// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/base_paths.h"
#include "base/check.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "brave/browser/ai_chat/file_text_extractor.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"

#if BUILDFLAG(IS_ANDROID)
#include <set>

#include "base/files/file_enumerator.h"
#include "base/functional/callback_helpers.h"
#include "base/task/bind_post_task.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/run_until.h"
#include "brave/browser/ai_chat/android/pdf_text_extractor_android.h"
#else
#include "brave/browser/ai_chat/pdf_text_extractor.h"
#endif

namespace ai_chat {

namespace {

constexpr char kDummyPdfText[] = "This is the way\nI have spoken";

}  // namespace

class PdfTextExtractorBrowserTest : public PlatformBrowserTest {
 public:
  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();
#if BUILDFLAG(IS_ANDROID)
    if (!PdfTextExtractorAndroid::IsSupported()) {
      GTEST_SKIP() << "PDF text extraction needs Android 15, or Android 12+ "
                      "with S extension 13";
    }
#endif  // BUILDFLAG(IS_ANDROID)
  }

 protected:
  static std::unique_ptr<FileTextExtractor> CreateExtractor() {
#if BUILDFLAG(IS_ANDROID)
    return std::make_unique<PdfTextExtractorAndroid>();
#else
    return std::make_unique<PdfTextExtractor>();
#endif
  }

  static base::FilePath GetTestPdfPath(std::string_view filename) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return base::PathService::CheckedGet(base::DIR_SRC_TEST_DATA_ROOT)
        .AppendASCII("brave/test/data/leo")
        .AppendASCII(filename);
  }

  static std::vector<uint8_t> ReadTestPdf(std::string_view filename) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    std::optional<std::vector<uint8_t>> bytes =
        base::ReadFileToBytes(GetTestPdfPath(filename));
    CHECK(bytes.has_value()) << filename;
    return std::move(*bytes);
  }

  std::optional<std::string> ExtractText(std::vector<uint8_t> pdf_bytes) {
    auto extractor = CreateExtractor();
    base::test::TestFuture<std::optional<std::string>> future;
    extractor->ExtractText(browser_context(), std::move(pdf_bytes),
                           FILE_PATH_LITERAL("pdf"), future.GetCallback());
    return future.Take();
  }

  content::BrowserContext* browser_context() {
    return chrome_test_utils::GetProfile(this);
  }
};

IN_PROC_BROWSER_TEST_F(PdfTextExtractorBrowserTest, ExtractsTextOfAllPages) {
  EXPECT_EQ(ExtractText(ReadTestPdf("dummy.pdf")), kDummyPdfText);
}

IN_PROC_BROWSER_TEST_F(PdfTextExtractorBrowserTest, EmptyPdf_ReturnsEmpty) {
  std::optional<std::string> result = ExtractText(ReadTestPdf("empty_pdf.pdf"));
  // Empty PDF should either return empty string or nullopt.
  if (result.has_value()) {
    EXPECT_TRUE(result->empty());
  }
}

IN_PROC_BROWSER_TEST_F(PdfTextExtractorBrowserTest,
                       DestroyDuringExtraction_NoCallback) {
  auto extractor = CreateExtractor();
  bool called = false;
  extractor->ExtractText(
      browser_context(), ReadTestPdf("dummy.pdf"), FILE_PATH_LITERAL("pdf"),
      base::BindOnce(
          [](bool* called, std::optional<std::string>) { *called = true; },
          &called));
  extractor.reset();

  base::RunLoop run_loop;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, run_loop.QuitClosure(), base::Seconds(2));
  run_loop.Run();
  EXPECT_FALSE(called);
}

#if BUILDFLAG(IS_ANDROID)
// Unlike the desktop PDF viewer, the platform renderer has no OCR.
IN_PROC_BROWSER_TEST_F(PdfTextExtractorBrowserTest, ImageOnlyPdf_ReturnsEmpty) {
  EXPECT_EQ(ExtractText(ReadTestPdf("hello-world-in-image-has-blank.pdf")), "");
}

IN_PROC_BROWSER_TEST_F(PdfTextExtractorBrowserTest, CorruptPdf_ReturnsNullopt) {
  constexpr std::string_view kCorruptPdf =
      "%PDF-1.4\nThis is not a PDF document, only its header is.\n";
  EXPECT_EQ(
      ExtractText(std::vector<uint8_t>(kCorruptPdf.begin(), kCorruptPdf.end())),
      std::nullopt);
}

IN_PROC_BROWSER_TEST_F(PdfTextExtractorBrowserTest,
                       DestroyDuringTempFileWrite_DeletesTempFile) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::FilePath temp_dir;
  ASSERT_TRUE(base::GetTempDir(&temp_dir));
  auto pdfs_in_temp_dir = [&] {
    std::set<base::FilePath> pdfs;
    base::FileEnumerator(temp_dir, /*recursive=*/false,
                         base::FileEnumerator::FILES,
                         FILE_PATH_LITERAL("*.pdf"))
        .ForEach([&](const base::FilePath& path) { pdfs.insert(path); });
    return pdfs;
  };
  const std::set<base::FilePath> pdfs_before = pdfs_in_temp_dir();

  auto extractor = CreateExtractor();
  extractor->ExtractText(browser_context(), ReadTestPdf("dummy.pdf"),
                         FILE_PATH_LITERAL("pdf"), base::DoNothing());
  extractor.reset();

  base::test::TestFuture<void> written;
  base::ThreadPoolInstance::Get()->FlushAsyncForTesting(
      base::BindPostTaskToCurrentDefault(written.GetCallback()));
  ASSERT_TRUE(written.Wait());
  EXPECT_TRUE(
      base::test::RunUntil([&] { return pdfs_in_temp_dir() == pdfs_before; }));
}

// Catches failed opens leaking the isolated process, which breaks later ones.
IN_PROC_BROWSER_TEST_F(PdfTextExtractorBrowserTest,
                       RepeatedExtractions_Succeed) {
  constexpr std::string_view kCorruptPdf =
      "%PDF-1.4\nThis is not a PDF document, only its header is.\n";
  for (int i = 0; i < 5; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(ExtractText(
                  std::vector<uint8_t>(kCorruptPdf.begin(), kCorruptPdf.end())),
              std::nullopt);
    EXPECT_EQ(ExtractText(ReadTestPdf("dummy.pdf")), kDummyPdfText);
  }
}
#else
IN_PROC_BROWSER_TEST_F(PdfTextExtractorBrowserTest, PathOverload_ExtractsText) {
  PdfTextExtractor extractor;
  base::test::TestFuture<std::optional<std::string>> future;
  extractor.ExtractText(browser_context(), GetTestPdfPath("dummy.pdf"),
                        future.GetCallback());
  EXPECT_EQ(future.Take(), kDummyPdfText);
}
#endif  // BUILDFLAG(IS_ANDROID)

}  // namespace ai_chat
