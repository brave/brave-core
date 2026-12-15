// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_PROFILES_CUSTOM_PROFILE_IMAGE_PROFILE_IMAGE_H_
#define BRAVE_BROWSER_PROFILES_CUSTOM_PROFILE_IMAGE_PROFILE_IMAGE_H_

#include <cstddef>
#include <cstdint>

#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "brave/ui/webui/custom_profile_image/buildflags/buildflags.h"

static_assert(BUILDFLAG(ENABLE_CUSTOM_PROFILE_IMAGE));

class Profile;
class ProfileAttributesEntry;
class SkBitmap;

// A profile's custom image is stored as its GAIA picture, which Brave does not
// otherwise use. ProfileAttributesStorage saves, loads, caches and deletes the
// file in the profile directory and notifies its observers. Upstream then
// shows the image wherever the avatar appears and deselects it when the user
// picks a preset.
namespace custom_profile_image {

// The largest width and height of a stored image, in pixels.
inline constexpr int kMaxImageSide = 512;
// The largest stored file that is decoded.
inline constexpr size_t kMaxFileBytes = 2 * 1024 * 1024;

enum class Result { kSuccess, kInvalidImage, kFileError, kUnavailable };
using Callback = base::OnceCallback<void(Result)>;

bool IsEnabled();
// Saved, selected or not. Stays true if the file later proves unreadable.
bool HasSavedImage(const ProfileAttributesEntry& entry);
// Shown instead of the preset: the feature is on, and the image is saved,
// chosen and not known to be unreadable. True while the file loads.
bool IsSelected(const ProfileAttributesEntry& entry);
// The storage read the saved file and found it missing or unusable.
bool LoadFailed(const ProfileAttributesEntry& entry);

// Callbacks always run asynchronously. All return kUnavailable when the
// feature is off or the profile has no profile entry.

// Saves `bitmap` (square, at most kMaxImageSide px) and selects it. Returns
// kInvalidImage for any other bitmap. As for GAIA pictures, the image is used
// at once, the file is written afterwards on the storage's file sequence, and
// a failed write is not reported. A preset chosen in the meantime wins.
void Replace(Profile& profile, const SkBitmap& bitmap, Callback callback);
// Deletes the saved image and selects the stored preset.
void Remove(Profile& profile, Callback callback);
// Selects the saved image again. Returns kFileError if the storage already
// found it unreadable, and kUnavailable if nothing is saved. An image not yet
// read is selected, and falls back to the preset if its later read fails.
void Select(Profile& profile, Callback callback);

namespace internal {
// Whether `bytes` are a PNG that decodes to a square of at most kMaxImageSide
// px. Checks the header before decoding, so a damaged or replaced file cannot
// make the browser allocate a large bitmap.
bool IsUsablePicture(base::span<const uint8_t> bytes);
}  // namespace internal

}  // namespace custom_profile_image

#endif  // BRAVE_BROWSER_PROFILES_CUSTOM_PROFILE_IMAGE_PROFILE_IMAGE_H_
