// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/screenshot/screenshot_controller.h"

#include <memory>
#include <optional>
#include <utility>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/test/bind.h"
#include "base/test/test_future.h"
#include "base/types/expected.h"
#include "brave/ui/base/clipboard/test/privacy_capturing_test_clipboard.h"
#include "chrome/browser/image_editor/screenshot_flow.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "printing/buildflags/buildflags.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/test/clipboard_test_util.h"
#include "ui/base/clipboard/test/test_clipboard.h"
#include "ui/base/unowned_user_data/unowned_user_data_host.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/shell_dialogs/fake_select_file_dialog.h"
#include "ui/shell_dialogs/select_file_dialog.h"

namespace screenshot {

namespace {

SkBitmap MakeSolidBitmap(int width, int height, SkColor color) {
  SkBitmap bm;
  bm.allocN32Pixels(width, height);
  SkCanvas canvas(bm);
  canvas.drawColor(color);
  return bm;
}

}  // namespace

using Error = ScreenshotController::Error;
using Result = base::expected<base::FilePath, Error>;

class ScreenshotControllerTest : public ChromeRenderViewHostTestHarness {
 protected:
  // Stands in for the real (views-based) preview dialog: immediately accepts,
  // as if the user clicked Download, so the existing save-dialog pipeline
  // tests don't need to know about the preview step.
  static void AutoConfirmPreview(
      gfx::NativeWindow parent,
      std::vector<uint8_t> png,
      base::OnceCallback<void(std::vector<uint8_t>)> on_download,
      base::OnceCallback<void(std::vector<uint8_t>)> on_copy,
      base::OnceClosure on_cancel) {
    std::move(on_download).Run(std::move(png));
  }

  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();

    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());

    // Create a TestClipboard for test clipboard operations.
    ui::TestClipboard::CreateForCurrentThread();

    // Install the fake select-file-dialog factory.  It intercepts every
    // SelectFileDialog::Create() call for the lifetime of this test; the
    // previous factory is restored in TearDown().
    auto dialog_factory = std::make_unique<ui::FakeSelectFileDialog::Factory>();
    dialog_factory_ = dialog_factory.get();
    scoped_dialog_factory_.emplace(std::move(dialog_factory));

    // Inject a simple download-dir getter so the controller never touches
    // DownloadPrefs (which requires a full download-service stack).
    const base::FilePath download_dir = temp_dir_.GetPath();
    controller_ = std::make_unique<ScreenshotController>(
        user_data_host_, profile(),
        base::BindRepeating([]() { return gfx::NativeWindow(); }),
        base::BindRepeating(&ScreenshotControllerTest::AutoConfirmPreview));
    controller_->set_download_dir_for_testing(download_dir);
  }

  void TearDown() override {
    // Destroy the test clipboard created in SetUp
    ui::TestClipboard::DestroyClipboardForCurrentThread();
    controller_.reset();
    // Restoring the previous factory destroys the fake one.
    dialog_factory_ = nullptr;
    scoped_dialog_factory_.reset();
    ChromeRenderViewHostTestHarness::TearDown();
  }

  // Drives the pipeline from OnVisibleAreaCopied() onward, bypassing
  // CopyFromSurface (which returns kNotImplemented in the test environment).
  // Sets the controller into the same busy state that CaptureVisibleArea()
  // would set before dispatching CopyFromSurface.
  void InjectBitmap(SkBitmap bitmap, ScreenshotController::ResultCallback cb) {
    controller_->pending_callback_ = std::move(cb);
    controller_->OnVisibleAreaCopied(std::move(bitmap));
  }

  static std::vector<uint8_t> EncodeBitmapAsPng(const SkBitmap& bitmap) {
    auto encoded = gfx::PNGCodec::EncodeBGRASkBitmap(bitmap, false);
    CHECK(encoded);
    return *encoded;
  }

#if BUILDFLAG(ENABLE_PRINT_PREVIEW)
  // Drives the pipeline from OnFullPageChunks() onward, bypassing
  // CaptureFullPage and the real PrintPreviewExtractor.
  void InjectChunks(
      base::expected<std::vector<std::vector<uint8_t>>, std::string> chunks,
      ScreenshotController::ResultCallback cb) {
    controller_->pending_callback_ = std::move(cb);
    controller_->OnFullPageChunks(std::move(chunks));
  }
#endif  // BUILDFLAG(ENABLE_PRINT_PREVIEW)

  // Like InjectBitmap(), but for a caller-owned controller instance (used to
  // exercise a controller built with a custom PreviewDialogShower).
  static void InjectBitmapInto(ScreenshotController* controller,
                               SkBitmap bitmap,
                               ScreenshotController::ResultCallback cb) {
    controller->pending_callback_ = std::move(cb);
    controller->OnVisibleAreaCopied(std::move(bitmap));
  }

  // Drives the pipeline from OnRegionCaptured() onward, bypassing
  // CaptureSelectedArea() and the real ScreenshotFlow UI overlay.
  void InjectRegionCapture(image_editor::ScreenshotCaptureResult result,
                           ScreenshotController::ResultCallback cb) {
    controller_->pending_callback_ = std::move(cb);
    controller_->OnRegionCaptured(result);
  }

  // Drives the pipeline from OnFullPageDevToolsCaptured() onward, bypassing
  // the real DevToolsFullPageExtractor. Pass nullopt to simulate a failure.
  void InjectFullPageCapture(std::optional<std::vector<uint8_t>> png_bytes,
                             ScreenshotController::ResultCallback cb) {
    controller_->pending_callback_ = std::move(cb);
    if (png_bytes) {
      controller_->OnFullPageDevToolsCaptured(base::ok(std::move(*png_bytes)));
    } else {
      controller_->OnFullPageDevToolsCaptured(
          base::unexpected(std::string("test error")));
    }
  }

  static image_editor::ScreenshotCaptureResult MakeSuccessResult(
      const SkBitmap& bitmap) {
    image_editor::ScreenshotCaptureResult result;
    result.result_code = image_editor::ScreenshotCaptureResultCode::SUCCESS;
    result.image = gfx::Image::CreateFrom1xBitmap(bitmap);
    return result;
  }

  static image_editor::ScreenshotCaptureResult MakeFailureResult(
      image_editor::ScreenshotCaptureResultCode code) {
    image_editor::ScreenshotCaptureResult result;
    result.result_code = code;
    return result;
  }

  base::ScopedTempDir temp_dir_;
  std::optional<ui::ScopedSetSelectFileDialogFactory> scoped_dialog_factory_;
  raw_ptr<ui::FakeSelectFileDialog::Factory> dialog_factory_ = nullptr;
  ui::UnownedUserDataHost user_data_host_;
  std::unique_ptr<ScreenshotController> controller_;
};

// ---------------------------------------------------------------------------
// CanCapture / early-reject tests (no bitmap injection needed)
// ---------------------------------------------------------------------------

TEST_F(ScreenshotControllerTest, CanCapture_ReturnsFalseForNullWebContents) {
  EXPECT_FALSE(controller_->CanCapture(nullptr).has_value());
}

TEST_F(ScreenshotControllerTest, CanCapture_ReturnsTrueWhenViewExists) {
  EXPECT_TRUE(controller_->CanCapture(web_contents()).has_value());
}

TEST_F(ScreenshotControllerTest, CanCapture_ReturnsBusyDuringCapture) {
  base::test::TestFuture<Result> first_capture;
  controller_->CaptureVisibleArea(web_contents(), first_capture.GetCallback());

  auto result = controller_->CanCapture(web_contents());
  EXPECT_EQ(result, base::unexpected(Error::kBusy));
  EXPECT_EQ(first_capture.Get(), base::unexpected(Error::kCaptureFailed));
}

TEST_F(ScreenshotControllerTest,
       CaptureVisibleArea_NullWebContents_ReturnsNoTab) {
  base::test::TestFuture<Result> future;
  controller_->CaptureVisibleArea(nullptr, future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kNoTab));
}

// Calling CaptureVisibleArea twice before the first completes: the second call
// should be rejected immediately with kBusy because the controller is busy.
TEST_F(ScreenshotControllerTest,
       CaptureVisibleArea_AlreadyBusy_SecondCallReturnsBusy) {
  base::test::TestFuture<Result> future1;
  base::test::TestFuture<Result> future2;

  // First call starts the async pipeline (CopyFromSurface is a no-op in tests;
  // its base-class implementation calls back with kNotImplemented immediately,
  // but the result is posted, not synchronous).
  controller_->CaptureVisibleArea(web_contents(), future1.GetCallback());

  // Second call sees busy_ == true and rejects immediately.
  controller_->CaptureVisibleArea(web_contents(), future2.GetCallback());
  EXPECT_EQ(future2.Get(), base::unexpected(Error::kBusy));

  // Let the first pipeline drain (kNotImplemented → empty bitmap →
  // kCaptureFailed).
  EXPECT_EQ(future1.Get(), base::unexpected(Error::kCaptureFailed));
}

// When CopyFromSurface fails (the test environment's base-class implementation
// returns kNotImplemented), the controller should report kCaptureFailed.
TEST_F(ScreenshotControllerTest,
       CaptureVisibleArea_CopyFromSurfaceFails_ReturnsCaptureFailed) {
  base::test::TestFuture<Result> future;
  controller_->CaptureVisibleArea(web_contents(), future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kCaptureFailed));
}

// ---------------------------------------------------------------------------
// Pipeline tests — inject a valid bitmap to reach the dialog / write stages
// ---------------------------------------------------------------------------

TEST_F(ScreenshotControllerTest, Pipeline_EmptyBitmap_ReturnsCaptureFailed) {
  base::test::TestFuture<Result> future;
  InjectBitmap(SkBitmap(), future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kCaptureFailed));
}

TEST_F(ScreenshotControllerTest,
       PreviewDialog_UserCancels_ReturnsUserCancelledWithoutSaveDialog) {
  base::test::TestFuture<void> preview_shown;
  base::OnceClosure captured_cancel;
  auto shower = base::BindLambdaForTesting(
      [&](gfx::NativeWindow, std::vector<uint8_t>,
          base::OnceCallback<void(std::vector<uint8_t>)>,
          base::OnceCallback<void(std::vector<uint8_t>)>,
          base::OnceClosure on_cancel) {
        captured_cancel = std::move(on_cancel);
        preview_shown.SetValue();
      });

  ui::UnownedUserDataHost user_data_host;
  auto controller = std::make_unique<ScreenshotController>(
      user_data_host, profile(),
      base::BindRepeating([]() { return gfx::NativeWindow(); }), shower);
  controller->set_download_dir_for_testing(temp_dir_.GetPath());

  base::test::TestFuture<Result> future;
  InjectBitmapInto(controller.get(), MakeSolidBitmap(64, 64, SK_ColorBLUE),
                   future.GetCallback());

  ASSERT_TRUE(preview_shown.Wait());
  std::move(captured_cancel).Run();

  EXPECT_EQ(future.Get(), base::unexpected(Error::kUserCancelled));
  EXPECT_FALSE(dialog_factory_->GetLastDialog());
}

TEST_F(ScreenshotControllerTest,
       PreviewDialog_UserCopies_ReturnsSuccessWithoutSaveDialog) {
  // The test clipboard is already set up by the test harness.

  base::test::TestFuture<void> preview_shown;
  std::vector<uint8_t> captured_png;
  base::OnceCallback<void(std::vector<uint8_t>)> captured_copy;
  auto shower = base::BindLambdaForTesting(
      [&](gfx::NativeWindow, std::vector<uint8_t> png,
          base::OnceCallback<void(std::vector<uint8_t>)>,
          base::OnceCallback<void(std::vector<uint8_t>)> on_copy,
          base::OnceClosure) {
        captured_png = std::move(png);
        captured_copy = std::move(on_copy);
        preview_shown.SetValue();
      });

  ui::UnownedUserDataHost user_data_host;
  auto controller = std::make_unique<ScreenshotController>(
      user_data_host, profile(),
      base::BindRepeating([]() { return gfx::NativeWindow(); }), shower);
  controller->set_download_dir_for_testing(temp_dir_.GetPath());

  SkBitmap bitmap = MakeSolidBitmap(64, 64, SK_ColorBLUE);
  const int bitmap_width = bitmap.width();
  const int bitmap_height = bitmap.height();

  base::test::TestFuture<Result> future;
  InjectBitmapInto(controller.get(), std::move(bitmap), future.GetCallback());

  ASSERT_TRUE(preview_shown.Wait());
  ASSERT_FALSE(captured_png.empty());
  ASSERT_FALSE(captured_copy.is_null());
  std::move(captured_copy).Run(std::move(captured_png));

  Result result = future.Get();
  ASSERT_TRUE(result.has_value());
  EXPECT_TRUE(result.value().empty());
  EXPECT_FALSE(dialog_factory_->GetLastDialog());

  // Verify the image was actually written to clipboard
  // Read the PNG that was written to clipboard and decode it
  std::vector<uint8_t> clipboard_png = ui::clipboard_test_util::ReadPng(
      ui::Clipboard::GetForCurrentThread(), ui::ClipboardBuffer::kCopyPaste,
      /*data_dst=*/nullptr);
  ASSERT_FALSE(clipboard_png.empty());
  SkBitmap clipboard_bitmap = gfx::PNGCodec::Decode(clipboard_png);
  EXPECT_EQ(clipboard_bitmap.width(), bitmap_width);
  EXPECT_EQ(clipboard_bitmap.height(), bitmap_height);
  EXPECT_EQ(clipboard_bitmap.getColor(0, 0), SK_ColorBLUE);
}

// Verifies CopyToClipboard() calls MarkAsOffTheRecord() (setting
// kNoLocalClipboardHistory | kNoCloudClipboard) when profile_->IsOffTheRecord()
// is true. See ScreenshotController::CopyToClipboard()
// (brave/browser/ui/screenshot/screenshot_controller.cc) and
// ScopedClipboardWriter::MarkAsOffTheRecord()
// (ui/base/clipboard/scoped_clipboard_writer.cc).
TEST_F(ScreenshotControllerTest,
       CopyToClipboard_OffTheRecordProfile_MarksPrivacyBits) {
  // Swap the fixture-installed TestClipboard for our capturing fake, for the
  // duration of this test only.
  brave::ScopedPrivacyCapturingTestClipboard fake_clipboard;

  Profile* otr_profile =
      profile()->GetPrimaryOTRProfile(/*create_if_needed=*/true);
  ASSERT_TRUE(otr_profile->IsOffTheRecord());

  base::test::TestFuture<void> preview_shown;
  std::vector<uint8_t> captured_png;
  base::OnceCallback<void(std::vector<uint8_t>)> captured_copy;
  auto shower = base::BindLambdaForTesting(
      [&](gfx::NativeWindow, std::vector<uint8_t> png,
          base::OnceCallback<void(std::vector<uint8_t>)>,
          base::OnceCallback<void(std::vector<uint8_t>)> on_copy,
          base::OnceClosure) {
        captured_png = std::move(png);
        captured_copy = std::move(on_copy);
        preview_shown.SetValue();
      });

  ui::UnownedUserDataHost user_data_host;
  auto controller = std::make_unique<ScreenshotController>(
      user_data_host, otr_profile,
      base::BindRepeating([]() { return gfx::NativeWindow(); }), shower);
  controller->set_download_dir_for_testing(temp_dir_.GetPath());

  base::test::TestFuture<Result> future;
  InjectBitmapInto(controller.get(), MakeSolidBitmap(64, 64, SK_ColorBLUE),
                   future.GetCallback());

  ASSERT_TRUE(preview_shown.Wait());
  ASSERT_FALSE(captured_png.empty());
  ASSERT_FALSE(captured_copy.is_null());
  std::move(captured_copy).Run(std::move(captured_png));

  Result result = future.Get();
  ASSERT_TRUE(result.has_value());

  EXPECT_EQ(fake_clipboard.last_privacy_types(),
            static_cast<uint32_t>(ui::Clipboard::kNoCloudClipboard |
                                  ui::Clipboard::kNoLocalClipboardHistory));
}

// Verifies CopyToClipboard() also marks privacy bits for a Tor profile.
// A Tor profile is just a specially-tagged off-the-record profile:
// Profile::IsTor() == IsOffTheRecord() && GetOTRProfileID() == TorID() (see
// brave/chromium_src/chrome/browser/profiles/profile.cc). So
// profile_->IsOffTheRecord() in CopyToClipboard() is already true for Tor and
// requires no separate check. This constructs the profile the same way
// TorProfileManager::GetTorProfile() does at the Profile layer (see
// brave/browser/tor/tor_profile_manager.cc), without going through
// TorProfileServiceFactory/TorLauncherFactory, to keep this test fast and
// hermetic.
TEST_F(ScreenshotControllerTest, CopyToClipboard_TorProfile_MarksPrivacyBits) {
  brave::ScopedPrivacyCapturingTestClipboard fake_clipboard;

  Profile* tor_profile = profile()->GetOffTheRecordProfile(
      Profile::OTRProfileID::TorID(), /*create_if_needed=*/true);
  ASSERT_TRUE(tor_profile->IsOffTheRecord());
  ASSERT_TRUE(tor_profile->IsTor());

  base::test::TestFuture<void> preview_shown;
  std::vector<uint8_t> captured_png;
  base::OnceCallback<void(std::vector<uint8_t>)> captured_copy;
  auto shower = base::BindLambdaForTesting(
      [&](gfx::NativeWindow, std::vector<uint8_t> png,
          base::OnceCallback<void(std::vector<uint8_t>)>,
          base::OnceCallback<void(std::vector<uint8_t>)> on_copy,
          base::OnceClosure) {
        captured_png = std::move(png);
        captured_copy = std::move(on_copy);
        preview_shown.SetValue();
      });

  ui::UnownedUserDataHost user_data_host;
  auto controller = std::make_unique<ScreenshotController>(
      user_data_host, tor_profile,
      base::BindRepeating([]() { return gfx::NativeWindow(); }), shower);
  controller->set_download_dir_for_testing(temp_dir_.GetPath());

  base::test::TestFuture<Result> future;
  InjectBitmapInto(controller.get(), MakeSolidBitmap(64, 64, SK_ColorBLUE),
                   future.GetCallback());

  ASSERT_TRUE(preview_shown.Wait());
  ASSERT_FALSE(captured_png.empty());
  ASSERT_FALSE(captured_copy.is_null());
  std::move(captured_copy).Run(std::move(captured_png));

  Result result = future.Get();
  ASSERT_TRUE(result.has_value());

  EXPECT_EQ(fake_clipboard.last_privacy_types(),
            static_cast<uint32_t>(ui::Clipboard::kNoCloudClipboard |
                                  ui::Clipboard::kNoLocalClipboardHistory));
}

// Verifies CopyToClipboard() does NOT mark any privacy bits when the profile
// is a regular (non-off-the-record) profile.
TEST_F(ScreenshotControllerTest,
       CopyToClipboard_RegularProfile_DoesNotMarkPrivacyBits) {
  brave::ScopedPrivacyCapturingTestClipboard fake_clipboard;

  ASSERT_FALSE(profile()->IsOffTheRecord());

  base::test::TestFuture<void> preview_shown;
  std::vector<uint8_t> captured_png;
  base::OnceCallback<void(std::vector<uint8_t>)> captured_copy;
  auto shower = base::BindLambdaForTesting(
      [&](gfx::NativeWindow, std::vector<uint8_t> png,
          base::OnceCallback<void(std::vector<uint8_t>)>,
          base::OnceCallback<void(std::vector<uint8_t>)> on_copy,
          base::OnceClosure) {
        captured_png = std::move(png);
        captured_copy = std::move(on_copy);
        preview_shown.SetValue();
      });

  ui::UnownedUserDataHost user_data_host;
  auto controller = std::make_unique<ScreenshotController>(
      user_data_host, profile(),
      base::BindRepeating([]() { return gfx::NativeWindow(); }), shower);
  controller->set_download_dir_for_testing(temp_dir_.GetPath());

  base::test::TestFuture<Result> future;
  InjectBitmapInto(controller.get(), MakeSolidBitmap(64, 64, SK_ColorBLUE),
                   future.GetCallback());

  ASSERT_TRUE(preview_shown.Wait());
  ASSERT_FALSE(captured_png.empty());
  ASSERT_FALSE(captured_copy.is_null());
  std::move(captured_copy).Run(std::move(captured_png));

  Result result = future.Get();
  ASSERT_TRUE(result.has_value());

  EXPECT_EQ(fake_clipboard.last_privacy_types(),
            static_cast<uint32_t>(ui::Clipboard::kNone));
}

TEST_F(ScreenshotControllerTest,
       Pipeline_UserCancelsDialog_ReturnsUserCancelled) {
  // Signal when the fake dialog is opened so we can cancel it from outside
  // the callback (avoiding re-entrant dialog destruction).
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  base::test::TestFuture<Result> future;
  InjectBitmap(MakeSolidBitmap(64, 64, SK_ColorBLUE), future.GetCallback());

  // Wait for the encode + path-build background tasks to complete and for
  // ShowSaveDialogWithPath to open the dialog.
  ASSERT_TRUE(dialog_opened.Wait());

  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);
  dialog->CallFileSelectionCanceled();

  EXPECT_EQ(future.Get(), base::unexpected(Error::kUserCancelled));
}

TEST_F(ScreenshotControllerTest,
       Pipeline_FileSelected_WritesToDiskAndReturnsPath) {
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  base::test::TestFuture<Result> future;
  InjectBitmap(MakeSolidBitmap(1200, 675, SK_ColorGREEN), future.GetCallback());

  ASSERT_TRUE(dialog_opened.Wait());

  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);

  base::FilePath save_path =
      temp_dir_.GetPath().AppendASCII("test_screenshot.png");
  ASSERT_TRUE(dialog->CallFileSelected(save_path, "png"));

  Result result = future.Get();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result.value(), save_path);
  ASSERT_TRUE(base::PathExists(save_path));

  // The preview dialog only ever sees a copy of the encoded PNG for display;
  // the bytes written to disk must still be the original, full-resolution
  // capture.
  std::optional<std::vector<uint8_t>> saved_bytes =
      base::ReadFileToBytes(save_path);
  ASSERT_TRUE(saved_bytes);
  SkBitmap saved_bitmap = gfx::PNGCodec::Decode(*saved_bytes);
  EXPECT_EQ(saved_bitmap.width(), 1200);
  EXPECT_EQ(saved_bitmap.height(), 675);
}

TEST_F(ScreenshotControllerTest,
       Pipeline_WriteToUnwritablePath_ReturnsWriteFailed) {
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  base::test::TestFuture<Result> future;
  InjectBitmap(MakeSolidBitmap(64, 64, SK_ColorRED), future.GetCallback());

  ASSERT_TRUE(dialog_opened.Wait());

  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);

  // Select a path whose parent directory does not exist so WriteFile fails.
  base::FilePath bad_path = temp_dir_.GetPath()
                                .AppendASCII("nonexistent_subdir")
                                .AppendASCII("screenshot.png");
  ASSERT_TRUE(dialog->CallFileSelected(bad_path, "png"));

  EXPECT_EQ(future.Get(), base::unexpected(Error::kWriteFailed));
}

#if BUILDFLAG(ENABLE_PRINT_PREVIEW)

// ---------------------------------------------------------------------------
// Full-page capture pipeline tests (OnFullPageChunks / StitchAndEncode)
// ---------------------------------------------------------------------------

TEST_F(ScreenshotControllerTest, FullPage_ExtractorError_ReturnsCaptureFailed) {
  base::test::TestFuture<Result> future;
  InjectChunks(base::unexpected(std::string("extractor failed")),
               future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kCaptureFailed));
}

// An empty chunks vector causes StitchAndEncode to return nullopt, which the
// controller surfaces as kEncodeFailed.
TEST_F(ScreenshotControllerTest, FullPage_EmptyChunks_ReturnsEncodeFailed) {
  base::test::TestFuture<Result> future;
  InjectChunks(std::vector<std::vector<uint8_t>>{}, future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kEncodeFailed));
}

TEST_F(ScreenshotControllerTest, FullPage_SingleChunk_SavesToDisk) {
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  std::vector<std::vector<uint8_t>> chunks = {
      EncodeBitmapAsPng(MakeSolidBitmap(64, 48, SK_ColorBLUE))};

  base::test::TestFuture<Result> future;
  InjectChunks(std::move(chunks), future.GetCallback());

  ASSERT_TRUE(dialog_opened.Wait());
  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);

  base::FilePath save_path =
      temp_dir_.GetPath().AppendASCII("fullpage_single.png");
  ASSERT_TRUE(dialog->CallFileSelected(save_path, "png"));

  Result result = future.Get();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result.value(), save_path);
  EXPECT_TRUE(base::PathExists(save_path));
}

// Two chunks of different heights should be stitched into an image whose width
// is the maximum chunk width and whose height is the sum of the chunk heights.
TEST_F(ScreenshotControllerTest,
       FullPage_MultiChunk_StitchesToCorrectDimensions) {
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  // Chunk 0: 64×48, chunk 1: 64×32 → stitched: 64×80.
  std::vector<std::vector<uint8_t>> chunks = {
      EncodeBitmapAsPng(MakeSolidBitmap(64, 48, SK_ColorRED)),
      EncodeBitmapAsPng(MakeSolidBitmap(64, 32, SK_ColorGREEN))};

  base::test::TestFuture<Result> future;
  InjectChunks(std::move(chunks), future.GetCallback());

  ASSERT_TRUE(dialog_opened.Wait());
  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);

  base::FilePath save_path =
      temp_dir_.GetPath().AppendASCII("fullpage_multi.png");
  ASSERT_TRUE(dialog->CallFileSelected(save_path, "png"));

  Result result = future.Get();
  ASSERT_TRUE(result.has_value());

  std::optional<std::vector<uint8_t>> png_bytes =
      base::ReadFileToBytes(save_path);
  ASSERT_TRUE(png_bytes);
  SkBitmap stitched = gfx::PNGCodec::Decode(*png_bytes);
  EXPECT_EQ(stitched.width(), 64);
  EXPECT_EQ(stitched.height(), 80);  // 48 + 32
  // Verify vertical ordering: chunk 0 (red) is drawn above chunk 1 (green).
  EXPECT_EQ(stitched.getColor(0, 0), SK_ColorRED);
  EXPECT_EQ(stitched.getColor(0, 48), SK_ColorGREEN);
}

#endif  // BUILDFLAG(ENABLE_PRINT_PREVIEW)

// ---------------------------------------------------------------------------
// CaptureSelectedArea / OnRegionCaptured tests
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// CaptureFullPage — early-reject and non-PDF (ScreenshotFlow) pipeline tests
// ---------------------------------------------------------------------------

TEST_F(ScreenshotControllerTest, CaptureFullPage_NullWebContents_ReturnsNoTab) {
  base::test::TestFuture<Result> future;
  controller_->CaptureFullPage(nullptr, future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kNoTab));
}

TEST_F(ScreenshotControllerTest, CaptureFullPage_AlreadyBusy_ReturnsBusy) {
  base::test::TestFuture<Result> first_capture;
  controller_->CaptureVisibleArea(web_contents(), first_capture.GetCallback());

  base::test::TestFuture<Result> future;
  controller_->CaptureFullPage(web_contents(), future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kBusy));
  EXPECT_EQ(first_capture.Get(), base::unexpected(Error::kCaptureFailed));
}

TEST_F(ScreenshotControllerTest, FullPage_DevToolsError_ReturnsCaptureFailed) {
  base::test::TestFuture<Result> future;
  InjectFullPageCapture(std::nullopt, future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kCaptureFailed));
}

TEST_F(ScreenshotControllerTest,
       FullPage_UserCancelsDialog_ReturnsUserCancelled) {
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  base::test::TestFuture<Result> future;
  InjectFullPageCapture(
      EncodeBitmapAsPng(MakeSolidBitmap(64, 64, SK_ColorBLUE)),
      future.GetCallback());

  ASSERT_TRUE(dialog_opened.Wait());
  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);
  dialog->CallFileSelectionCanceled();

  EXPECT_EQ(future.Get(), base::unexpected(Error::kUserCancelled));
}

TEST_F(ScreenshotControllerTest,
       FullPage_FileSelected_WritesToDiskAndReturnsPath) {
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  base::test::TestFuture<Result> future;
  InjectFullPageCapture(
      EncodeBitmapAsPng(MakeSolidBitmap(64, 64, SK_ColorGREEN)),
      future.GetCallback());

  ASSERT_TRUE(dialog_opened.Wait());
  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);

  base::FilePath save_path = temp_dir_.GetPath().AppendASCII("fullpage.png");
  ASSERT_TRUE(dialog->CallFileSelected(save_path, "png"));

  Result result = future.Get();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result.value(), save_path);
  EXPECT_TRUE(base::PathExists(save_path));
}

// ---------------------------------------------------------------------------
// CaptureSelectedArea / OnRegionCaptured tests
// ---------------------------------------------------------------------------

TEST_F(ScreenshotControllerTest,
       CaptureSelectedArea_NullWebContents_ReturnsNoTab) {
  base::test::TestFuture<Result> future;
  controller_->CaptureSelectedArea(nullptr, future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kNoTab));
}

TEST_F(ScreenshotControllerTest, CaptureSelectedArea_AlreadyBusy_ReturnsBusy) {
  base::test::TestFuture<Result> first_capture;
  controller_->CaptureVisibleArea(web_contents(), first_capture.GetCallback());

  base::test::TestFuture<Result> future;
  controller_->CaptureSelectedArea(web_contents(), future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kBusy));
  EXPECT_EQ(first_capture.Get(), base::unexpected(Error::kCaptureFailed));
}

TEST_F(ScreenshotControllerTest, SelectedArea_EscapeExit_ReturnsCaptureFailed) {
  base::test::TestFuture<Result> future;
  InjectRegionCapture(
      MakeFailureResult(
          image_editor::ScreenshotCaptureResultCode::USER_ESCAPE_EXIT),
      future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kCaptureFailed));
}

TEST_F(ScreenshotControllerTest,
       SelectedArea_NavigationExit_ReturnsCaptureFailed) {
  base::test::TestFuture<Result> future;
  InjectRegionCapture(
      MakeFailureResult(
          image_editor::ScreenshotCaptureResultCode::USER_NAVIGATED_EXIT),
      future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kCaptureFailed));
}

TEST_F(ScreenshotControllerTest,
       SelectedArea_SuccessButEmptyImage_ReturnsCaptureFailed) {
  base::test::TestFuture<Result> future;
  // result_code is SUCCESS but image is empty (no bitmap).
  image_editor::ScreenshotCaptureResult result;
  result.result_code = image_editor::ScreenshotCaptureResultCode::SUCCESS;
  InjectRegionCapture(std::move(result), future.GetCallback());
  EXPECT_EQ(future.Get(), base::unexpected(Error::kCaptureFailed));
}

TEST_F(ScreenshotControllerTest,
       SelectedArea_UserCancelsDialog_ReturnsUserCancelled) {
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  base::test::TestFuture<Result> future;
  InjectRegionCapture(MakeSuccessResult(MakeSolidBitmap(64, 64, SK_ColorBLUE)),
                      future.GetCallback());

  ASSERT_TRUE(dialog_opened.Wait());
  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);
  dialog->CallFileSelectionCanceled();

  EXPECT_EQ(future.Get(), base::unexpected(Error::kUserCancelled));
}

TEST_F(ScreenshotControllerTest,
       SelectedArea_FileSelected_WritesToDiskAndReturnsPath) {
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  base::test::TestFuture<Result> future;
  InjectRegionCapture(MakeSuccessResult(MakeSolidBitmap(64, 64, SK_ColorGREEN)),
                      future.GetCallback());

  ASSERT_TRUE(dialog_opened.Wait());
  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);

  base::FilePath save_path =
      temp_dir_.GetPath().AppendASCII("selected_area.png");
  ASSERT_TRUE(dialog->CallFileSelected(save_path, "png"));

  Result result = future.Get();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result.value(), save_path);
  EXPECT_TRUE(base::PathExists(save_path));
}

TEST_F(ScreenshotControllerTest,
       SelectedArea_WriteToUnwritablePath_ReturnsWriteFailed) {
  base::test::TestFuture<void> dialog_opened;
  dialog_factory_->SetOpenCallback(dialog_opened.GetRepeatingCallback());

  base::test::TestFuture<Result> future;
  InjectRegionCapture(MakeSuccessResult(MakeSolidBitmap(64, 64, SK_ColorRED)),
                      future.GetCallback());

  ASSERT_TRUE(dialog_opened.Wait());
  ui::FakeSelectFileDialog* dialog = dialog_factory_->GetLastDialog();
  ASSERT_TRUE(dialog);

  base::FilePath bad_path = temp_dir_.GetPath()
                                .AppendASCII("nonexistent_subdir")
                                .AppendASCII("selected_area.png");
  ASSERT_TRUE(dialog->CallFileSelected(bad_path, "png"));

  EXPECT_EQ(future.Get(), base::unexpected(Error::kWriteFailed));
}

}  // namespace screenshot
