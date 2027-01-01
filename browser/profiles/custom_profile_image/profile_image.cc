// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/profiles/custom_profile_image/profile_image.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/feature_list.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/numerics/byte_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/uuid.h"
#include "brave/browser/ui/webui/custom_profile_image/features.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/image/image.h"

namespace custom_profile_image {

namespace {

ProfileAttributesEntry* GetEntry(Profile& profile) {
  if (profile.IsOffTheRecord()) {
    return nullptr;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  return manager ? manager->GetProfileAttributesStorage()
                       .GetProfileAttributesWithPath(profile.GetPath())
                 : nullptr;
}

void ReplyLater(Callback callback, Result result) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(std::move(callback), result));
}

// Matches upstream's Settings action for the GAIA picture. ProfileImpl copies
// these prefs into the entry whenever any avatar pref changes, so the prefs
// must be set; the entry is also set so the change does not depend on that.
void SetSelected(Profile& profile, ProfileAttributesEntry& entry, bool value) {
  PrefService* prefs = profile.GetPrefs();
  if (value) {
    prefs->SetBoolean(prefs::kProfileUsingDefaultAvatar, false);
    entry.SetIsUsingDefaultAvatar(false);
  }
  prefs->SetBoolean(prefs::kProfileUsingGAIAAvatar, value);
  entry.SetIsUsingGAIAPicture(value);
}

}  // namespace

bool IsEnabled() {
  return base::FeatureList::IsEnabled(features::kBraveCustomProfileImage);
}

bool HasSavedImage(const ProfileAttributesEntry& entry) {
  return entry.HasGAIAPictureFile();
}

bool IsSelected(const ProfileAttributesEntry& entry) {
  return entry.IsUsingGAIAPicture();
}

bool LoadFailed(const ProfileAttributesEntry& entry) {
  // The storage caches a failed read as an empty image.
  return HasSavedImage(entry) && entry.IsGAIAPictureLoaded() &&
         !entry.GetGAIAPicture();
}

void Replace(Profile& profile, const SkBitmap& bitmap, Callback callback) {
  ProfileAttributesEntry* entry = GetEntry(profile);
  if (!IsEnabled() || !entry) {
    ReplyLater(std::move(callback), Result::kUnavailable);
    return;
  }
  if (bitmap.drawsNothing() || bitmap.width() != bitmap.height() ||
      bitmap.width() > kMaxImageSide) {
    ReplyLater(std::move(callback), Result::kInvalidImage);
    return;
  }
  // gfx::ImageSkiaRep requires N32, the format a later read decodes to. The
  // copy is immutable, so the storage can encode it later. Copying fails if
  // the pixels cannot be read.
  SkBitmap copy;
  if (!copy.tryAllocPixels(
          SkImageInfo::MakeN32Premul(bitmap.width(), bitmap.height())) ||
      !bitmap.readPixels(copy.pixmap(), 0, 0)) {
    ReplyLater(std::move(callback), Result::kInvalidImage);
    return;
  }
  copy.setImmutable();
  SetSelected(profile, *entry, true);
  // The storage skips a save whose URL matches the stored one while a picture
  // is cached, so each save needs its own. A random token avoids keeping a
  // hash of the image.
  entry->SetGAIAPicture("brave-custom-profile-image:" +
                            base::Uuid::GenerateRandomV4().AsLowercaseString(),
                        gfx::Image::CreateFrom1xBitmap(copy));
  ReplyLater(std::move(callback), Result::kSuccess);
}

void Remove(Profile& profile, Callback callback) {
  ProfileAttributesEntry* entry = GetEntry(profile);
  if (!IsEnabled() || !entry) {
    ReplyLater(std::move(callback), Result::kUnavailable);
    return;
  }
  // Clearing an empty slot would notify observers for no change, and DCHECKs
  // if a read that finished after an earlier removal cached the old image.
  if (HasSavedImage(*entry)) {
    entry->SetGAIAPicture(std::string(), gfx::Image());
  }
  SetSelected(profile, *entry, false);
  ReplyLater(std::move(callback), Result::kSuccess);
}

void Select(Profile& profile, Callback callback) {
  ProfileAttributesEntry* entry = GetEntry(profile);
  if (!IsEnabled() || !entry || !HasSavedImage(*entry)) {
    ReplyLater(std::move(callback), Result::kUnavailable);
    return;
  }
  if (LoadFailed(*entry)) {
    ReplyLater(std::move(callback), Result::kFileError);
    return;
  }
  SetSelected(profile, *entry, true);
  ReplyLater(std::move(callback), Result::kSuccess);
}

namespace internal {

bool IsUsablePicture(base::span<const uint8_t> bytes) {
  static constexpr uint8_t kSignature[] = {0x89, 'P',  'N',  'G',
                                           '\r', '\n', 0x1a, '\n'};
  static constexpr uint8_t kHeaderChunk[] = {0, 0, 0, 13, 'I', 'H', 'D', 'R'};
  // Not a PNG, or too large to read: an 8-byte signature followed by the
  // IHDR chunk, whose width and height are at bytes 16-23.
  if (bytes.size() < 24 || bytes.size() > kMaxFileBytes ||
      bytes.first<8>() != base::span(kSignature) ||
      bytes.subspan<8, 8>() != base::span(kHeaderChunk)) {
    return false;
  }
  const uint32_t width = base::U32FromBigEndian(bytes.subspan<16, 4>());
  const uint32_t height = base::U32FromBigEndian(bytes.subspan<20, 4>());
  // Brave only stores square images, so reject anything else before decoding.
  if (width == 0 || width != height ||
      width > static_cast<uint32_t>(kMaxImageSide)) {
    return false;
  }
  const SkBitmap bitmap = gfx::PNGCodec::Decode(bytes);
  return !bitmap.isNull() && static_cast<uint32_t>(bitmap.width()) == width &&
         static_cast<uint32_t>(bitmap.height()) == height;
}

}  // namespace internal

}  // namespace custom_profile_image

// Hooks called from upstream profile code. Platforms without the feature get
// the definitions in custom_profile_image_disabled.cc.

// Replaces ProfileAttributesEntry::IsUsingGAIAPicture(). Hides the image while
// the feature is off, and drops upstream's preference for a GAIA picture over
// a default avatar, which would bring the image back when the user picks the
// placeholder avatar.
std::optional<bool> BraveIsUsingGAIAPicture(const ProfileAttributesEntry& entry,
                                            bool selected) {
  return custom_profile_image::IsEnabled() && selected &&
         custom_profile_image::HasSavedImage(entry) &&
         !custom_profile_image::LoadFailed(entry);
}

// Runs on the storage's file sequence, before upstream wraps the bytes in an
// image that would be decoded later on the UI thread. A file that fails here
// is treated as missing, so the avatar falls back to the preset instead of
// upstream's error image. Other avatar files keep upstream's behavior.
bool BraveIsUsableAvatarPicture(const base::FilePath& image_path,
                                std::string_view image_data) {
  if (image_path.BaseName() != base::FilePath(profiles::kGAIAPictureFileName)) {
    return true;
  }
  return custom_profile_image::internal::IsUsablePicture(
      base::as_byte_span(image_data));
}
