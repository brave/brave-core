// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/profiles/custom_profile_image/profile_image.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/numerics/byte_conversions.h"
#include "base/scoped_observation.h"
#include "base/strings/string_view_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/browser/ui/webui/custom_profile_image/features.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_init_params.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/testing_browser_process.h"
#include "chrome/test/base/testing_profile.h"
#include "chrome/test/base/testing_profile_manager.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/image/image.h"

namespace custom_profile_image {
namespace {

class AvatarObserver : public ProfileAttributesStorage::Observer {
 public:
  AvatarObserver(ProfileAttributesStorage& storage,
                 base::RepeatingClosure changed)
      : changed_(std::move(changed)) {
    observation_.Observe(&storage);
  }
  void OnProfileAvatarChanged(const base::FilePath&) override {
    ++changes_;
    changed_.Run();
  }
  void OnProfileHighResAvatarLoaded(const base::FilePath&) override {
    ++loads_;
    changed_.Run();
  }
  int changes() const { return changes_; }
  int loads() const { return loads_; }

 private:
  base::RepeatingClosure changed_;
  int changes_ = 0;
  int loads_ = 0;
  base::ScopedObservation<ProfileAttributesStorage,
                          ProfileAttributesStorage::Observer>
      observation_{this};
};

SkBitmap Bitmap(SkColor color, int width = 16, int height = 16) {
  SkBitmap bitmap;
  bitmap.allocN32Pixels(width, height);
  bitmap.eraseColor(color);
  return bitmap;
}

std::vector<uint8_t> Png(const SkBitmap& bitmap) {
  return gfx::PNGCodec::EncodeBGRASkBitmap(bitmap, false).value();
}

SkColor IconColor(const ProfileAttributesEntry& entry) {
  return entry.GetAvatarIcon().AsBitmap().getColor(8, 8);
}

class CustomProfileImageTest : public testing::Test {
 protected:
  CustomProfileImageTest() : manager_(TestingBrowserProcess::GetGlobal()) {
    features_.InitAndEnableFeature(features::kBraveCustomProfileImage);
  }
  void SetUp() override {
    ASSERT_TRUE(manager_.SetUp());
    // TestingProfileManager stops the storage loading avatar images.
    storage().set_disable_avatar_download_for_testing(false);
    profile_ = manager_.CreateTestingProfile("image-test");
    path_ = profile_->GetPath();
    ASSERT_TRUE(base::CreateDirectory(path_));
    entry().SetAvatarIconIndex(26);
  }
  ProfileAttributesStorage& storage() {
    return manager_.profile_manager()->GetProfileAttributesStorage();
  }
  ProfileAttributesEntry& entry() {
    return *storage().GetProfileAttributesWithPath(path_);
  }
  std::string Url() {
    return entry().GetLastDownloadedGAIAPictureUrlWithSize();
  }
  base::FilePath ImagePath() const {
    return path_.Append(profiles::kGAIAPictureFileName);
  }
  bool UsingGaiaPref() {
    return profile_->GetPrefs()->GetBoolean(prefs::kProfileUsingGAIAAvatar);
  }
  // A second storage over the same Local State, as after a restart. It has
  // not cached the image.
  std::unique_ptr<ProfileAttributesStorage> Reload() {
    return std::make_unique<ProfileAttributesStorage>(
        TestingBrowserProcess::GetGlobal()->local_state(),
        manager_.profile_manager()->user_data_dir());
  }
  size_t CountSelectedPresets() {
    size_t count = 0;
    for (const auto& avatar :
         profiles::GetIconsAndLabelsForProfileAvatarSelector(path_)) {
      const std::optional<bool> selected =
          avatar.GetDict().FindBool("selected");
      EXPECT_TRUE(selected.has_value());
      count += selected.value_or(false);
    }
    return count;
  }
  // As ProfileImpl does when SetDefaultProfileAvatarIndex changes the prefs.
  void ChoosePreset(bool placeholder) {
    profile_->GetPrefs()->SetBoolean(prefs::kProfileUsingGAIAAvatar, false);
    entry().SetIsUsingGAIAPicture(false);
    entry().SetIsUsingDefaultAvatar(placeholder);
  }
  // Runs one operation and returns its result. Every reply must arrive
  // asynchronously, including early failures.
  Result Run(base::OnceCallback<void(Callback)> start) {
    bool replied = false;
    base::test::TestFuture<Result> result;
    std::move(start).Run(base::BindLambdaForTesting([&](Result value) {
      replied = true;
      result.SetValue(value);
    }));
    EXPECT_FALSE(replied) << "Replied synchronously";
    return result.Get();
  }
  Result Replace(const SkBitmap& bitmap, Profile* profile = nullptr) {
    return Run(base::BindLambdaForTesting([&](Callback callback) {
      custom_profile_image::Replace(profile ? *profile : *profile_, bitmap,
                                    std::move(callback));
    }));
  }
  Result Remove(Profile* profile = nullptr) {
    return Run(base::BindLambdaForTesting([&](Callback callback) {
      custom_profile_image::Remove(profile ? *profile : *profile_,
                                   std::move(callback));
    }));
  }
  Result Select(Profile* profile = nullptr) {
    return Run(base::BindLambdaForTesting([&](Callback callback) {
      custom_profile_image::Select(profile ? *profile : *profile_,
                                   std::move(callback));
    }));
  }
  // Waits for a write started after `previous_url` was read. Each write
  // records a new URL when it finishes.
  void WaitForWrite(const std::string& previous_url) {
    ASSERT_TRUE(base::test::RunUntil([&] { return Url() != previous_url; }));
  }
  void Save(SkColor color,
            const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    const std::string previous_url = Url();
    ASSERT_EQ(Replace(Bitmap(color)), Result::kSuccess);
    ASSERT_NO_FATAL_FAILURE(WaitForWrite(previous_url));
  }
  // Saves through another storage, so this one has to read the file.
  void SaveInEarlierSession() {
    auto earlier = Reload();
    auto* earlier_entry = earlier->GetProfileAttributesWithPath(path_);
    ASSERT_TRUE(earlier_entry);
    earlier_entry->SetGAIAPicture(
        "earlier", gfx::Image::CreateFrom1xBitmap(Bitmap(SK_ColorRED)));
    earlier_entry->SetIsUsingGAIAPicture(true);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return !earlier_entry->GetLastDownloadedGAIAPictureUrlWithSize().empty();
    }));
  }
  // Runs the file tasks posted so far, and then the replies they posted.
  // Cancelled replies leave nothing else to wait for.
  void FlushFileTasks() {
    base::ThreadPoolInstance::Get()->FlushForTesting();
    base::test::TestFuture<void> replies_ran;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, replies_ran.GetCallback());
    EXPECT_TRUE(replies_ran.Wait());
  }

  base::test::ScopedFeatureList features_;
  content::BrowserTaskEnvironment task_environment_;
  TestingProfileManager manager_;
  raw_ptr<TestingProfile> profile_ = nullptr;
  base::FilePath path_;
};

// Observers see the final state on their last notification, and a second
// save replaces the first, which needs a new URL token each time.
TEST_F(CustomProfileImageTest, ReplaceSavesSelectsAndNotifies) {
  const SkColor preset = IconColor(entry());
  ASSERT_NE(preset, SK_ColorRED);
  bool last_selected = false;
  SkColor last_color = preset;
  AvatarObserver observer(storage(), base::BindLambdaForTesting([&] {
                            last_selected = IsSelected(entry());
                            last_color = IconColor(entry());
                          }));
  ASSERT_NO_FATAL_FAILURE(Save(SK_ColorRED));
  EXPECT_TRUE(last_selected);
  EXPECT_EQ(last_color, SK_ColorRED);
  EXPECT_TRUE(HasSavedImage(entry()));
  EXPECT_EQ(CountSelectedPresets(), 0u);
  EXPECT_TRUE(UsingGaiaPref());
  EXPECT_TRUE(base::PathExists(ImagePath()));
  // Brave renames upstream's "Google Profile Picture.png".
  EXPECT_EQ(ImagePath().BaseName(),
            base::FilePath(FILE_PATH_LITERAL("Brave Profile Picture.png")));
  ASSERT_NO_FATAL_FAILURE(Save(SK_ColorBLUE));
  EXPECT_EQ(last_color, SK_ColorBLUE);
}

TEST_F(CustomProfileImageTest, UnusableBitmapIsRejected) {
  AvatarObserver observer(storage(), base::DoNothing());
  for (const SkBitmap& bitmap :
       {SkBitmap(), Bitmap(SK_ColorRED, 16, 8),
        Bitmap(SK_ColorRED, kMaxImageSide + 1, kMaxImageSide + 1)}) {
    SCOPED_TRACE(testing::Message()
                 << bitmap.width() << "x" << bitmap.height());
    EXPECT_EQ(Replace(bitmap), Result::kInvalidImage);
  }
  // Rejected before anything changes.
  EXPECT_FALSE(HasSavedImage(entry()));
  EXPECT_FALSE(IsSelected(entry()));
  EXPECT_EQ(observer.changes(), 0);
  EXPECT_FALSE(UsingGaiaPref());
  EXPECT_TRUE(
      profile_->GetPrefs()->GetBoolean(prefs::kProfileUsingDefaultAvatar));
}

TEST_F(CustomProfileImageTest, OtherColorTypesAreSavedAsN32) {
  SkBitmap wide;
  wide.allocPixels(
      SkImageInfo::Make(16, 16, kRGBA_F16_SkColorType, kPremul_SkAlphaType));
  wide.eraseColor(SK_ColorRED);
  ASSERT_EQ(Replace(wide), Result::kSuccess);
  const gfx::Image* picture = entry().GetGAIAPicture();
  ASSERT_TRUE(picture);
  const SkBitmap saved = picture->AsBitmap();
  EXPECT_EQ(saved.colorType(), kN32_SkColorType);
  EXPECT_EQ(saved.getColor(8, 8), SK_ColorRED);
}

// An off-the-record profile reports its parent's path, so it must not reach
// the parent's entry.
TEST_F(CustomProfileImageTest, OffTheRecordProfileIsUnavailable) {
  Profile* otr = profile_->GetPrimaryOTRProfile(/*create_if_needed=*/true);
  ASSERT_TRUE(otr);
  EXPECT_EQ(Replace(Bitmap(SK_ColorRED), otr), Result::kUnavailable);
  EXPECT_EQ(Select(otr), Result::kUnavailable);
  EXPECT_EQ(Remove(otr), Result::kUnavailable);
  EXPECT_FALSE(HasSavedImage(entry()));
  EXPECT_FALSE(IsSelected(entry()));
}

TEST_F(CustomProfileImageTest, RemoveDeletesImageAndSelectsPreset) {
  const SkColor preset = IconColor(entry());
  ASSERT_NO_FATAL_FAILURE(Save(SK_ColorRED));
  ASSERT_EQ(Remove(), Result::kSuccess);
  EXPECT_FALSE(HasSavedImage(entry()));
  EXPECT_FALSE(IsSelected(entry()));
  EXPECT_EQ(IconColor(entry()), preset);
  EXPECT_EQ(CountSelectedPresets(), 1u);
  EXPECT_FALSE(UsingGaiaPref());
  // The deletion posts no reply, so wait for the thread pool instead.
  base::ThreadPoolInstance::Get()->FlushForTesting();
  EXPECT_FALSE(base::PathExists(ImagePath()));
  EXPECT_EQ(Select(), Result::kUnavailable);
  // Removing again changes nothing, so observers are not told.
  AvatarObserver observer(storage(), base::DoNothing());
  ASSERT_EQ(Remove(), Result::kSuccess);
  EXPECT_EQ(observer.changes(), 0);
}

TEST_F(CustomProfileImageTest, RemovalRunsAfterPendingWrite) {
  const std::string previous_url = Url();
  ASSERT_EQ(Replace(Bitmap(SK_ColorRED)), Result::kSuccess);
  ASSERT_EQ(Remove(), Result::kSuccess);
  // The deletion runs after the write, on the same sequence, and cancels the
  // write's reply, so its URL is never recorded.
  FlushFileTasks();
  EXPECT_EQ(Url(), previous_url);
  EXPECT_FALSE(base::PathExists(ImagePath()));
  EXPECT_FALSE(HasSavedImage(entry()));
  EXPECT_FALSE(IsSelected(entry()));
}

TEST_F(CustomProfileImageTest, RemovingDuringLoadThenAgainIsSafe) {
  ASSERT_NO_FATAL_FAILURE(SaveInEarlierSession());
  entry().GetGAIAPicture();
  ASSERT_EQ(Remove(), Result::kSuccess);
  // The removal cancels the read, which then caches nothing.
  FlushFileTasks();
  EXPECT_FALSE(entry().IsGAIAPictureLoaded());
  ASSERT_EQ(Remove(), Result::kSuccess);
  EXPECT_FALSE(HasSavedImage(entry()));
  EXPECT_FALSE(IsSelected(entry()));
}

TEST_F(CustomProfileImageTest, ChoosingPresetDeselectsAndSelectRestores) {
  for (bool placeholder : {false, true}) {
    SCOPED_TRACE(placeholder ? "placeholder" : "preset");
    ASSERT_NO_FATAL_FAILURE(Save(SK_ColorRED));
    ChoosePreset(placeholder);
    EXPECT_TRUE(HasSavedImage(entry()));
    EXPECT_FALSE(IsSelected(entry()));
    EXPECT_NE(IconColor(entry()), SK_ColorRED);
    EXPECT_EQ(Select(), Result::kSuccess);
    EXPECT_TRUE(IsSelected(entry()));
    EXPECT_EQ(IconColor(entry()), SK_ColorRED);
  }
}

TEST_F(CustomProfileImageTest, PresetChoiceWinsOverPendingWrite) {
  const std::string previous_url = Url();
  ASSERT_EQ(Replace(Bitmap(SK_ColorRED)), Result::kSuccess);
  ChoosePreset(/*placeholder=*/false);
  ASSERT_NO_FATAL_FAILURE(WaitForWrite(previous_url));
  EXPECT_TRUE(HasSavedImage(entry()));
  EXPECT_FALSE(IsSelected(entry()));
  EXPECT_NE(IconColor(entry()), SK_ColorRED);
}

// Turning the feature off hides the image and blocks changes but keeps it.
// Turning it back on restores it, unless a preset was chosen meanwhile.
TEST_F(CustomProfileImageTest, DisabledFeatureHidesAndKeepsImage) {
  ASSERT_NO_FATAL_FAILURE(Save(SK_ColorRED));
  {
    base::test::ScopedFeatureList disabled;
    disabled.InitAndDisableFeature(features::kBraveCustomProfileImage);
    EXPECT_FALSE(IsEnabled());
    EXPECT_FALSE(IsSelected(entry()));
    EXPECT_NE(IconColor(entry()), SK_ColorRED);
    EXPECT_EQ(CountSelectedPresets(), 1u);
    EXPECT_EQ(Replace(Bitmap(SK_ColorBLUE)), Result::kUnavailable);
    EXPECT_EQ(Remove(), Result::kUnavailable);
    EXPECT_EQ(Select(), Result::kUnavailable);
    EXPECT_TRUE(base::PathExists(ImagePath()));
  }
  EXPECT_TRUE(IsSelected(entry()));
  EXPECT_EQ(IconColor(entry()), SK_ColorRED);
  {
    base::test::ScopedFeatureList disabled;
    disabled.InitAndDisableFeature(features::kBraveCustomProfileImage);
    ChoosePreset(/*placeholder=*/false);
  }
  EXPECT_FALSE(IsSelected(entry()));
  EXPECT_TRUE(HasSavedImage(entry()));
  EXPECT_NE(IconColor(entry()), SK_ColorRED);
}

// After a restart the preset shows until the latest saved image loads.
TEST_F(CustomProfileImageTest, ReloadShowsPresetUntilLatestImageLoads) {
  ASSERT_NO_FATAL_FAILURE(Save(SK_ColorRED));
  ASSERT_NO_FATAL_FAILURE(Save(SK_ColorBLUE));
  auto reloaded = Reload();
  auto* reopened = reloaded->GetProfileAttributesWithPath(path_);
  ASSERT_TRUE(reopened);
  bool loaded_with_image = false;
  AvatarObserver observer(*reloaded, base::BindLambdaForTesting([&] {
    loaded_with_image |= IconColor(*reopened) == SK_ColorBLUE;
  }));
  EXPECT_TRUE(IsSelected(*reopened));
  EXPECT_NE(IconColor(*reopened), SK_ColorBLUE);
  ASSERT_TRUE(base::test::RunUntil([&] { return observer.loads() > 0; }));
  EXPECT_TRUE(loaded_with_image);
  EXPECT_TRUE(IsSelected(*reopened));
}

// How the saved file is damaged before a later session reads it. Missing and
// empty files fall back upstream. The others still start like a PNG, and
// without Brave's read guard in ReadBitmap() would be drawn as gfx's red
// error image.
class CustomProfileImageUnreadableTest
    : public CustomProfileImageTest,
      public testing::WithParamInterface<std::string> {
 protected:
  void DamageFile() {
    const std::string& damage = GetParam();
    if (damage == "MissingFile") {
      ASSERT_TRUE(base::DeleteFile(ImagePath()));
      return;
    }
    std::vector<uint8_t> bytes;
    if (damage == "NotPng") {
      bytes = {'n', 'o', 't', ' ', 'p', 'n', 'g'};
    } else if (damage == "Truncated") {
      bytes = Png(Bitmap(SK_ColorRED));
      bytes.resize(40);
    } else if (damage == "CorruptBody") {
      bytes = Png(Bitmap(SK_ColorRED));
      bytes.resize(bytes.size() - 12);
    } else if (damage == "Oversized") {
      bytes = Png(Bitmap(SK_ColorRED, kMaxImageSide + 1, kMaxImageSide + 1));
    } else if (damage == "NonSquare") {
      bytes = Png(Bitmap(SK_ColorRED, 16, 8));
    } else {
      ASSERT_EQ(damage, "EmptyFile");
    }
    ASSERT_TRUE(base::WriteFile(ImagePath(), bytes));
  }
};

TEST_P(CustomProfileImageUnreadableTest, FallsBackAndCanBeReplaced) {
  ASSERT_NO_FATAL_FAILURE(SaveInEarlierSession());
  ASSERT_NO_FATAL_FAILURE(DamageFile());
  // Selected while the file loads, so no preset is shown as chosen.
  EXPECT_TRUE(IsSelected(entry()));
  entry().GetAvatarIcon();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return entry().IsGAIAPictureLoaded(); }));
  EXPECT_TRUE(LoadFailed(entry()));
  EXPECT_TRUE(HasSavedImage(entry()));
  EXPECT_FALSE(IsSelected(entry()));
  EXPECT_EQ(CountSelectedPresets(), 1u);
  EXPECT_NE(IconColor(entry()), SK_ColorRED);
  EXPECT_FALSE(entry().GetAvatarIcon().IsEmpty());
  EXPECT_EQ(Select(), Result::kFileError);
  ASSERT_NO_FATAL_FAILURE(Save(SK_ColorBLUE));
  EXPECT_FALSE(LoadFailed(entry()));
  EXPECT_TRUE(IsSelected(entry()));
  EXPECT_EQ(IconColor(entry()), SK_ColorBLUE);
}

INSTANTIATE_TEST_SUITE_P(,
                         CustomProfileImageUnreadableTest,
                         testing::Values("MissingFile",
                                         "EmptyFile",
                                         "NotPng",
                                         "Truncated",
                                         "CorruptBody",
                                         "Oversized",
                                         "NonSquare"),
                         [](const auto& info) { return info.param; });

TEST_F(CustomProfileImageTest, NewProfileAtSamePathHasNoImage) {
  ASSERT_NO_FATAL_FAILURE(Save(SK_ColorRED));
  // A write still pending at removal must not reach the new profile.
  ASSERT_EQ(Replace(Bitmap(SK_ColorBLUE)), Result::kSuccess);
  storage().RemoveProfile(path_);
  ProfileAttributesInitParams params;
  params.profile_path = path_;
  params.profile_name = u"Reused";
  storage().AddProfile(std::move(params));
  // The removal cancels the old write's reply, so the new entry records
  // neither its URL nor its file.
  FlushFileTasks();
  EXPECT_EQ(Url(), std::string());
  EXPECT_FALSE(HasSavedImage(entry()));
  EXPECT_FALSE(IsSelected(entry()));
  EXPECT_FALSE(entry().GetGAIAPicture());
}

// The storage writes a PNG re-encoded from the decoded bitmap, so no
// metadata from a source file can survive.
TEST_F(CustomProfileImageTest, StoredFileHasNoMetadataChunks) {
  ASSERT_NO_FATAL_FAILURE(Save(SK_ColorRED));
  const std::optional<std::vector<uint8_t>> bytes =
      base::ReadFileToBytes(ImagePath());
  ASSERT_TRUE(bytes);
  ASSERT_GT(bytes->size(), 8u);
  base::span<const uint8_t> rest = base::span(*bytes).subspan(8u);
  std::vector<std::string> chunks;
  while (rest.size() >= 12) {
    const uint32_t length = base::U32FromBigEndian(rest.first<4>());
    ASSERT_LE(length + 12u, rest.size());
    chunks.emplace_back(base::as_string_view(rest.subspan(4u, 4u)));
    rest = rest.subspan(length + 12u);
  }
  EXPECT_TRUE(rest.empty());
  for (const std::string& chunk : chunks) {
    EXPECT_TRUE(chunk == "IHDR" || chunk == "IDAT" || chunk == "IEND") << chunk;
  }
}

// Damaged files are covered end to end by
// CustomProfileImageUnreadableTest.FallsBackAndCanBeReplaced. These are the
// limits.
TEST(CustomProfileImageUsablePictureTest, AcceptsUpToTheLimits) {
  EXPECT_TRUE(internal::IsUsablePicture(Png(Bitmap(SK_ColorRED))));
  EXPECT_TRUE(internal::IsUsablePicture(
      Png(Bitmap(SK_ColorRED, kMaxImageSide, kMaxImageSide))));
  std::vector<uint8_t> too_long = Png(Bitmap(SK_ColorRED));
  too_long.resize(kMaxFileBytes + 1);
  EXPECT_FALSE(internal::IsUsablePicture(too_long));
}

}  // namespace
}  // namespace custom_profile_image
