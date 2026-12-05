/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/base_paths.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/synchronization/lock.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/thread_annotations.h"
#include "base/threading/thread_restrictions.h"
#include "brave/browser/image_metadata_stripper/file_upload_controller.h"
#include "brave/components/image_metadata_stripper/common/features.h"
#include "brave/components/misc_metrics/image_metadata_stripper_metrics.h"
#include "brave/components/misc_metrics/image_metadata_stripper_metrics_test_util.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/shell_dialogs/fake_select_file_dialog.h"

namespace brave {

namespace {

// The actual file we will upload that has the FBMD iptc data.
constexpr char kUploadTestFileName[] = "fbmd_test_image.jpg";

constexpr std::string_view kFbmdMarker = "FBMD";

bool ContainsFbmd(std::string_view data) {
  return data.find(kFbmdMarker) != std::string_view::npos;
}

constexpr char kUploadFormPagePath[] = "/upload_form.html";
constexpr char kUploadEndpointPath[] = "/upload";

}  // namespace

class FileSelectImageMetadataStripperBase : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();

    const base::FilePath test_data_dir =
        base::PathService::CheckedGet(base::DIR_SRC_TEST_DATA_ROOT)
            .AppendASCII("brave/test/data/image_metadata_stripper");
    fbmd_test_image_path_ = test_data_dir.AppendASCII(kUploadTestFileName);

    // Serve the upload form page from our test-data directory.
    embedded_test_server()->ServeFilesFromDirectory(test_data_dir);
    // To observe the actual uploaded file. This helps to compare if fbmd was
    // stripped or not.
    embedded_test_server()->RegisterRequestHandler(
        base::BindRepeating(&FileSelectImageMetadataStripperBase::HandleUpload,
                            base::Unretained(this)));
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  void TearDownOnMainThread() override {
    dialog_factory_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  explicit FileSelectImageMetadataStripperBase(bool strip_metadata) {
    feature_list_.InitWithFeatureState(
        image_metadata_stripper::features::kStripImageMetadataV1,
        strip_metadata);
  }

  // Opens a fresh tab on the upload form page and returns its WebContents.
  content::WebContents* OpenUploadTab() {
    EXPECT_TRUE(
        AddTabAtIndex(1, embedded_test_server()->GetURL(kUploadFormPagePath),
                      ui::PAGE_TRANSITION_TYPED));
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  ui::FakeSelectFileDialog* OpenFilePicker(content::WebContents* web_contents) {
    // A fresh factory, so that GetLastDialog() is null until this picker opens.
    ui::FakeSelectFileDialog::ScopedFactory& factory =
        dialog_factory_.emplace();
    // FakeSelectFileDialog unconditionally runs this closure when the picker
    // opens, so it must be non-null
    factory.SetOpenCallback(base::DoNothing());

    // 1. Register listener for change event to drive WaitForFileChange()
    // 2. Click the file input. This should open the file picker dialog which we
    // wait for below.
    EXPECT_TRUE(ExecJs(web_contents, R"(
       const input = document.getElementById('fileinput');
       window.fileInputChanged = new Promise(resolve => {
         input.addEventListener('change',
             () => resolve(input.files.length), {once: true});
       });
       // Blink dispatches a 'cancel' event on the input when the picker is
       // dismissed. Awaiting this gives a real synchronization point for the
       // cancel reply reaching the renderer.
       window.fileInputCanceled = new Promise(resolve => {
         input.addEventListener('cancel', () => resolve(true), {once: true});
       });
       input.click();
     )"));

    // Waits for the dialog.
    EXPECT_TRUE(base::test::RunUntil(
        [&]() { return factory.GetLastDialog() != nullptr; }));
    return factory.GetLastDialog();
  }

  int WaitForFileSelected(content::WebContents* web_contents) {
    return content::EvalJs(web_contents, "window.fileInputChanged")
        .ExtractInt();
  }

  // Waits for Blink to dispatch the 'cancel' event on the input, i.e. the
  // cancel reply has reached the renderer.
  void WaitForFileCanceled(content::WebContents* web_contents) {
    EXPECT_EQ(true, content::EvalJs(web_contents, "window.fileInputCanceled")
                        .ExtractBool());
  }

  void SelectFilesInPicker(content::WebContents* web_contents,
                           const std::vector<base::FilePath>& files) {
    ui::FakeSelectFileDialog* dialog = OpenFilePicker(web_contents);
    ASSERT_TRUE(dialog);
    dialog->CallMultiFilesSelected(files);
    EXPECT_EQ(static_cast<int>(files.size()),
              WaitForFileSelected(web_contents));
  }

  // Opens a fresh tab and selects |files| through the fake dialog.
  content::WebContents* OpenTabAndSelectFiles(
      const std::vector<base::FilePath>& files) {
    content::WebContents* web_contents = OpenUploadTab();
    SelectFilesInPicker(web_contents, files);
    return web_contents;
  }

  // Cancel flow. Opens a fresh tab and cancels the picker.
  content::WebContents* OpenTabAndCancelPicker() {
    content::WebContents* web_contents = OpenUploadTab();
    ui::FakeSelectFileDialog* dialog = OpenFilePicker(web_contents);
    EXPECT_TRUE(dialog);
    if (dialog) {
      dialog->CallFileSelectionCanceled();
      // Synchronize on the cancel reaching the renderer before callers run
      // EvalJs assertions over the frame's associated interface.
      WaitForFileCanceled(web_contents);
    }
    return web_contents;
  }

  // Uploads every selected file via multipart/form-data and returns the body
  // the server received.
  std::string UploadFileAndInterceptContent(
      content::WebContents* web_contents) {
    EXPECT_EQ(true, content::EvalJs(web_contents, R"(
       (async () => {
         const data = new FormData();
         for (const file of document.getElementById('fileinput').files) {
           data.append('file', file);
         }
         const resp = await fetch('/upload', {method: 'POST', body: data});
         return resp.ok;
       })()
     )")
                        .ExtractBool());

    base::AutoLock lock(lock_);
    return uploaded_body_;
  }

  bool PathExists(const base::FilePath& path) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    return base::PathExists(path);
  }

  base::FilePath StripperRootDir() {
    return base::PathService::CheckedGet(chrome::DIR_USER_DATA)
        .Append(image_metadata_stripper::kStripperRootDirName);
  }

  // Every stripped copy on disk, sorted. Each copy lives at
  // <stripper root>/<tab dir>/<index>/<original basename>.
  std::vector<base::FilePath> StrippedCopies() {
    base::ScopedAllowBlockingForTesting allow_blocking;
    std::vector<base::FilePath> copies;
    base::FileEnumerator enumerator(StripperRootDir(), /*recursive=*/true,
                                    base::FileEnumerator::FILES);
    for (base::FilePath path = enumerator.Next(); !path.empty();
         path = enumerator.Next()) {
      copies.push_back(path);
    }
    std::ranges::sort(copies);
    return copies;
  }

  // The per-tab directory holding |copy|.
  base::FilePath TabDirOf(const base::FilePath& copy) {
    return copy.DirName().DirName();
  }

  // Where the tab's |index|th stripped image is copied to.
  base::FilePath StrippedCopyIn(const base::FilePath& tab_dir, size_t index) {
    return tab_dir.AppendASCII(base::NumberToString(index))
        .AppendASCII(kUploadTestFileName);
  }

  std::string SelectedFileName(content::WebContents* web_contents) {
    return content::EvalJs(web_contents,
                           "document.getElementById('fileinput').files[0].name")
        .ExtractString();
  }

  // Reads an FBMD stripped count recorded in local state for |count_key|
  // (kDownloadStrippedPrefKey or kUploadStrippedPrefKey).
  int GetFbmdStrippedCountInLocalState(std::string_view count_key) {
    return misc_metrics::GetFbmdStrippedCountInLocalState(
        g_browser_process->local_state(), count_key);
  }

  base::FilePath fbmd_test_image_path_;

 private:
  // This intercepts the uploaded image and converts its contents to text to
  // later test for the existence of FBMD makers.
  std::unique_ptr<net::test_server::HttpResponse> HandleUpload(
      const net::test_server::HttpRequest& request) {
    if (request.relative_url != kUploadEndpointPath) {
      return nullptr;
    }
    // Gaurd to prevent this callback which runs on server's i/o thread
    // accessing |uploaded_body_| at the same time as the UI thread where the
    // test is running.
    {
      base::AutoLock lock(lock_);
      uploaded_body_ = request.content;
    }
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    response->set_content_type("text/plain");
    response->set_content("ok");
    return response;
  }

  // This lock guard is used to prevent cases where |uploaded_body_| could be
  // mutated on the IO thread and gets read on UI thread at the same time.
  // See `RegisterRequestHandler` documentation in embedded_test_server.h
  base::Lock lock_;
  std::string uploaded_body_ GUARDED_BY(lock_);

  std::optional<ui::FakeSelectFileDialog::ScopedFactory> dialog_factory_;
  base::test::ScopedFeatureList feature_list_;
};

// Stripping enabled fixture.
class FileSelectImageMetadataStripperBrowserTest
    : public FileSelectImageMetadataStripperBase {
 public:
  FileSelectImageMetadataStripperBrowserTest()
      : FileSelectImageMetadataStripperBase(
            /*strip_metadata=*/true) {}
};

IN_PROC_BROWSER_TEST_F(FileSelectImageMetadataStripperBrowserTest,
                       RemovesFbmdMetadataDuringUploadAndCleansUpTempFile) {
  // Selecting implictly invokes the stripping event.
  content::WebContents* web_contents =
      OpenTabAndSelectFiles({fbmd_test_image_path_});

  EXPECT_EQ(kUploadTestFileName, SelectedFileName(web_contents));

  // 1. Check a single stripped copy was made in the tab's directory.
  const std::vector<base::FilePath> copies = StrippedCopies();
  ASSERT_EQ(1u, copies.size());
  const base::FilePath tab_dir = TabDirOf(copies[0]);
  EXPECT_EQ(StrippedCopyIn(tab_dir, 0), copies[0]);

  // 2. Check the bytes the server received are the scrubbed bytes.
  EXPECT_FALSE(ContainsFbmd(UploadFileAndInterceptContent(web_contents)))
      << "FBMD metadata should have been stripped before upload";

  // 3. Check closing the tab destroys its FileUploadController, which deletes
  // the tab's directory. Nothing should be left behind after the upload flow.
  browser()->tab_strip_model()->CloseWebContentsAt(
      1, TabCloseTypes::CLOSE_USER_GESTURE);
  EXPECT_TRUE(base::test::RunUntil([&]() { return !PathExists(tab_dir); }))
      << "Temporary upload files should be deleted after the tab closes";
}

// Reloading commits a new primary page, which drops the tab's stripped copies.
IN_PROC_BROWSER_TEST_F(FileSelectImageMetadataStripperBrowserTest,
                       ReloadDeletesTheTemporaryFile) {
  content::WebContents* web_contents =
      OpenTabAndSelectFiles({fbmd_test_image_path_});

  const std::vector<base::FilePath> copies = StrippedCopies();
  ASSERT_EQ(1u, copies.size());
  const base::FilePath tab_dir = TabDirOf(copies[0]);
  ASSERT_TRUE(PathExists(tab_dir));

  content::TestNavigationObserver reload_observer(web_contents);
  web_contents->GetController().Reload(content::ReloadType::NORMAL,
                                       /*check_for_repost=*/false);
  reload_observer.Wait();

  EXPECT_TRUE(base::test::RunUntil([&]() { return !PathExists(tab_dir); }))
      << "Temporary upload files should be deleted when the page reloads";
  EXPECT_TRUE(StrippedCopies().empty());
}

IN_PROC_BROWSER_TEST_F(FileSelectImageMetadataStripperBrowserTest,
                       RepickAfterStripUsesFreshTempFileAndCleansUpAll) {
  // Selecting implictly invokes the stripping event.
  content::WebContents* web_contents =
      OpenTabAndSelectFiles({fbmd_test_image_path_});

  // Keep track of the tab's directory the first pick was copied into.
  const std::vector<base::FilePath> first_copies = StrippedCopies();
  ASSERT_EQ(1u, first_copies.size());
  const base::FilePath tab_dir = TabDirOf(first_copies[0]);

  // Pick the same file again.
  SelectFilesInPicker(web_contents, {fbmd_test_image_path_});

  // 1. Check each pick creates a distinct copy in the same tab directory, and
  // the earlier one is kept alive until the tab goes away.
  EXPECT_EQ(std::vector<base::FilePath>(
                {StrippedCopyIn(tab_dir, 0), StrippedCopyIn(tab_dir, 1)}),
            StrippedCopies());
  EXPECT_EQ(kUploadTestFileName, SelectedFileName(web_contents));

  // The most recently picked file is scrubbed and is what gets uploaded.
  EXPECT_FALSE(ContainsFbmd(UploadFileAndInterceptContent(web_contents)))
      << "FBMD metadata should have been stripped before upload";

  // 2. Check closing the tab deletes all the copies the picks created.
  browser()->tab_strip_model()->CloseWebContentsAt(
      1, TabCloseTypes::CLOSE_USER_GESTURE);
  EXPECT_TRUE(base::test::RunUntil([&]() { return !PathExists(tab_dir); }))
      << "All temporary upload files should be deleted after the tab closes";
}

IN_PROC_BROWSER_TEST_F(FileSelectImageMetadataStripperBrowserTest,
                       MultipleFileUploadStripsOnlyStrippableImages) {
  // A non-JPEG companion file that the stripper must leave untouched.
  constexpr std::string_view kTextContents = "plain-text-not-an-image";
  // A dummy directory created for this test which will hold the new txt file.
  base::ScopedTempDir scratch_dir;
  base::FilePath text_path;
  // Create a fake txt file.
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(scratch_dir.CreateUniqueTempDir());
    text_path = scratch_dir.GetPath().AppendASCII("notes.txt");
    ASSERT_TRUE(base::WriteFile(text_path, kTextContents));
  }

  content::WebContents* web_contents =
      OpenTabAndSelectFiles({fbmd_test_image_path_, text_path});

  // 1. Check since only the JPEG is strippable, exactly one copy was made.
  const std::vector<base::FilePath> copies = StrippedCopies();
  ASSERT_EQ(1u, copies.size());
  EXPECT_EQ(StrippedCopyIn(TabDirOf(copies[0]), 0), copies[0]);
  EXPECT_EQ(kUploadTestFileName, SelectedFileName(web_contents));

  // 2. Check the uploaded payload carries both files: the image scrubbed of
  // FBMD and the text file intact.
  const std::string uploaded_body = UploadFileAndInterceptContent(web_contents);
  EXPECT_FALSE(ContainsFbmd(uploaded_body))
      << "FBMD metadata should have been stripped from the JPEG";
  EXPECT_NE(std::string::npos, uploaded_body.find(kTextContents))
      << "The non-image companion file should be uploaded unchanged";

  // Delete the scratch dir here (blocking is disallowed in ScopedTempDir's
  // destructor, which runs on this UI thread at end of scope).
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(scratch_dir.Delete());
  }
}

IN_PROC_BROWSER_TEST_F(FileSelectImageMetadataStripperBrowserTest,
                       CleanJpegIsUploadedUnchangedAndLeavesNoTempFile) {
  // Minimal valid JPEG: SOI + COM segment (our marker) + EOI, no FBMD record.
  constexpr std::string_view kCleanMarker = "NO_META_MARKER";
  const std::vector<uint8_t> clean_jpeg = {
      0xFF, 0xD8,              // SOI
      0xFF, 0xFE, 0x00, 0x10,  // COM segment, length 16 (2 + 14)
      'N',  'O',  '_',  'M',  'E', 'T', 'A',  '_',
      'M',  'A',  'R',  'K',  'E', 'R', 0xFF, 0xD9,  // EOI
  };
  base::ScopedTempDir scratch_dir;
  base::FilePath clean_jpeg_path;
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(scratch_dir.CreateUniqueTempDir());
    clean_jpeg_path = scratch_dir.GetPath().AppendASCII("clean.jpg");
    ASSERT_TRUE(base::WriteFile(clean_jpeg_path, clean_jpeg));
  }

  content::WebContents* web_contents = OpenTabAndSelectFiles({clean_jpeg_path});

  // 1. Check the strip ran but found nothing to remove, so it retained no temp
  // file.
  EXPECT_TRUE(StrippedCopies().empty());

  // 2. Check the original bytes are uploaded unchanged: our marker survives and
  // no FBMD record was introduced.
  const std::string uploaded_body = UploadFileAndInterceptContent(web_contents);
  EXPECT_NE(std::string::npos, uploaded_body.find(kCleanMarker));
  EXPECT_FALSE(ContainsFbmd(uploaded_body));

  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(scratch_dir.Delete());
  }
}

IN_PROC_BROWSER_TEST_F(FileSelectImageMetadataStripperBrowserTest,
                       CancellingPickerDoesNotStripOrCreateTempFile) {
  content::WebContents* web_contents = OpenTabAndCancelPicker();

  // 1. Check the strip pipeline was never entered, so nothing was selected.
  EXPECT_TRUE(StrippedCopies().empty());
  EXPECT_EQ(0,
            content::EvalJs(web_contents,
                            "document.getElementById('fileinput').files.length")
                .ExtractInt());
}

// Selecting a JPEG that carries an FBMD record for upload bumps the stripped
// count in local state under the upload flow (and leaves the download flow
// untouched).
IN_PROC_BROWSER_TEST_F(FileSelectImageMetadataStripperBrowserTest,
                       RecordsStrippedCountInLocalState) {
  // Nothing recorded before any file is selected.
  EXPECT_EQ(0, GetFbmdStrippedCountInLocalState(
                   misc_metrics::kUploadStrippedPrefKey));

  OpenTabAndSelectFiles({fbmd_test_image_path_});

  EXPECT_EQ(1, GetFbmdStrippedCountInLocalState(
                   misc_metrics::kUploadStrippedPrefKey));
  EXPECT_EQ(0, GetFbmdStrippedCountInLocalState(
                   misc_metrics::kDownloadStrippedPrefKey));
}

// Stripping disabled fixture.
class FileSelectImageMetadataStripperFeatureDisabledBrowserTest
    : public FileSelectImageMetadataStripperBase {
 public:
  FileSelectImageMetadataStripperFeatureDisabledBrowserTest()
      : FileSelectImageMetadataStripperBase(
            /*strip_metadata=*/false) {}
};

IN_PROC_BROWSER_TEST_F(
    FileSelectImageMetadataStripperFeatureDisabledBrowserTest,
    DoesNotStripOrCreateTempFileWhenFeatureDisabled) {
  content::WebContents* web_contents =
      OpenTabAndSelectFiles({fbmd_test_image_path_});
  // Stripping code shouldn't have been run.
  EXPECT_TRUE(StrippedCopies().empty());

  EXPECT_TRUE(ContainsFbmd(UploadFileAndInterceptContent(web_contents)))
      << "FBMD metadata should be untouched when the feature is disabled";
}

}  // namespace brave
