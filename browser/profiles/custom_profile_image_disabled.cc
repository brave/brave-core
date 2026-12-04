// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <optional>
#include <string_view>

#include "base/files/file_path.h"

class ProfileAttributesEntry;

// Keep upstream behavior on platforms without custom profile images.

std::optional<bool> BraveIsUsingGAIAPicture(const ProfileAttributesEntry&,
                                            bool) {
  return std::nullopt;
}

bool BraveIsUsableAvatarPicture(const base::FilePath&, std::string_view) {
  return true;
}
