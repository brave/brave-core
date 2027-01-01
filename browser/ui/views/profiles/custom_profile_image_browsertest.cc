// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <ios>
#include <string>

#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "brave/browser/profiles/custom_profile_image/profile_image.h"
#include "brave/browser/ui/webui/custom_profile_image/features.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/delete_profile_helper.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_metrics.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/image/image_skia_rep.h"

namespace custom_profile_image {

class CustomProfileImageBrowserTest : public InProcessBrowserTest {
 protected:
  CustomProfileImageBrowserTest() {
    features_.InitAndEnableFeature(features::kBraveCustomProfileImage);
  }

  Profile& profile() { return *browser()->GetProfile(); }

  ProfileAttributesEntry& entry() {
    return *g_browser_process->profile_manager()
                ->GetProfileAttributesStorage()
                .GetProfileAttributesWithPath(profile().GetPath());
  }

  SkColor ToolbarColor() {
    AvatarToolbarButton* button =
        BrowserView::GetBrowserViewForBrowser(browser())
            ->toolbar()
            ->avatar_toolbar_button();
    if (!button) {
      ADD_FAILURE() << "No avatar toolbar button";
      return SK_ColorTRANSPARENT;
    }
    const SkBitmap bitmap = button->GetImage(views::Button::STATE_NORMAL)
                                .GetRepresentation(1.0f)
                                .GetBitmap();
    return bitmap.drawsNothing()
               ? SK_ColorTRANSPARENT
               : bitmap.getColor(bitmap.width() / 2, bitmap.height() / 2);
  }

  // Waits until the toolbar avatar is, or is no longer, `color`.
  void WaitForToolbarColor(
      SkColor color,
      bool equal,
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    ASSERT_TRUE(base::test::RunUntil([&] {
      return (ToolbarColor() == color) == equal;
    })) << "Toolbar color: "
        << std::hex << ToolbarColor();
  }

  // Saves an image and waits until storage has written it.
  void Save(Profile& target,
            SkColor color,
            const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    SkBitmap bitmap;
    bitmap.allocN32Pixels(64, 64);
    bitmap.eraseColor(color);
    ProfileAttributesEntry* target_entry =
        g_browser_process->profile_manager()
            ->GetProfileAttributesStorage()
            .GetProfileAttributesWithPath(target.GetPath());
    ASSERT_TRUE(target_entry);
    // Each save records a new URL once its write finishes.
    const std::string previous_url =
        target_entry->GetLastDownloadedGAIAPictureUrlWithSize();
    base::test::TestFuture<Result> saved;
    Replace(target, bitmap, saved.GetCallback());
    ASSERT_EQ(saved.Get(), Result::kSuccess);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return target_entry->GetLastDownloadedGAIAPictureUrlWithSize() !=
             previous_url;
    }));
  }

  base::test::ScopedFeatureList features_;
};

IN_PROC_BROWSER_TEST_F(CustomProfileImageBrowserTest,
                       ToolbarFollowsImageAndPreset) {
  ASSERT_NO_FATAL_FAILURE(Save(profile(), SK_ColorRED));
  ASSERT_NO_FATAL_FAILURE(WaitForToolbarColor(SK_ColorRED, /*equal=*/true));
  ASSERT_NO_FATAL_FAILURE(Save(profile(), SK_ColorBLUE));
  ASSERT_NO_FATAL_FAILURE(WaitForToolbarColor(SK_ColorBLUE, /*equal=*/true));

  // Choosing the preset already stored still deselects the image.
  profiles::SetDefaultProfileAvatarIndex(&profile(),
                                         entry().GetAvatarIconIndex());
  EXPECT_FALSE(entry().IsUsingGAIAPicture());
  ASSERT_NO_FATAL_FAILURE(WaitForToolbarColor(SK_ColorBLUE, /*equal=*/false));
  EXPECT_TRUE(HasSavedImage(entry()));

  base::test::TestFuture<Result> selected;
  Select(profile(), selected.GetCallback());
  ASSERT_EQ(selected.Get(), Result::kSuccess);
  ASSERT_NO_FATAL_FAILURE(WaitForToolbarColor(SK_ColorBLUE, /*equal=*/true));
}

IN_PROC_BROWSER_TEST_F(CustomProfileImageBrowserTest,
                       PlaceholderPresetDeselectsImage) {
  ASSERT_NO_FATAL_FAILURE(Save(profile(), SK_ColorRED));
  profiles::SetDefaultProfileAvatarIndex(&profile(),
                                         profiles::GetPlaceholderAvatarIndex());
  EXPECT_TRUE(entry().IsUsingDefaultAvatar());
  EXPECT_FALSE(entry().IsUsingGAIAPicture());
  ASSERT_NO_FATAL_FAILURE(WaitForToolbarColor(SK_ColorRED, /*equal=*/false));
}

IN_PROC_BROWSER_TEST_F(CustomProfileImageBrowserTest,
                       PRE_ImageSurvivesRestart) {
  ASSERT_NO_FATAL_FAILURE(Save(profile(), SK_ColorRED));
}

IN_PROC_BROWSER_TEST_F(CustomProfileImageBrowserTest, ImageSurvivesRestart) {
  EXPECT_TRUE(HasSavedImage(entry()));
  EXPECT_TRUE(IsSelected(entry()));
  ASSERT_NO_FATAL_FAILURE(WaitForToolbarColor(SK_ColorRED, /*equal=*/true));
}

// Brave keeps a deleted profile loaded until exit, so its directory, and the
// image in it, is removed at shutdown or the next launch.
IN_PROC_BROWSER_TEST_F(CustomProfileImageBrowserTest,
                       PRE_ProfileDeletionRemovesImage) {
  auto* manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      manager, manager->GenerateNextProfileDirectoryPath());
  const base::FilePath path = other.GetPath();
  ASSERT_NO_FATAL_FAILURE(Save(other, SK_ColorRED));
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::PathExists(path.Append(profiles::kGAIAPictureFileName)));
  }
  manager->GetDeleteProfileHelper().MaybeScheduleProfileForDeletion(
      path, base::DoNothing(), ProfileMetrics::DELETE_PROFILE_SETTINGS);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !manager->GetProfileAttributesStorage().GetProfileAttributesWithPath(
        path);
  }));
}

IN_PROC_BROWSER_TEST_F(CustomProfileImageBrowserTest,
                       ProfileDeletionRemovesImage) {
  const base::FilePath user_data_dir =
      g_browser_process->profile_manager()->user_data_dir();
  base::FilePath remaining;
  ASSERT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::FileEnumerator dirs(user_data_dir, /*recursive=*/false,
                              base::FileEnumerator::DIRECTORIES);
    for (base::FilePath dir = dirs.Next(); !dir.empty(); dir = dirs.Next()) {
      if (base::PathExists(dir.Append(profiles::kGAIAPictureFileName))) {
        remaining = dir;
        return false;
      }
    }
    return true;
  })) << "Image still in "
      << remaining;
}

}  // namespace custom_profile_image
