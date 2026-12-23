/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_PROFILE_H_
#define BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_PROFILE_H_

#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"

class Profile;
class ProfileAttributesEntry;

namespace mini_brave {

// Returns the profiles a Mini Brave window can switch to, sorted by name.
std::vector<ProfileAttributesEntry*> GetProfilesForMiniBrave();

// Returns the path of the profile picked for Mini Brave from the profile
// button of a Mini Brave window, or an empty path if none was picked or it
// can't be used anymore (e.g. it was deleted).
base::FilePath GetChosenProfilePath();

// Remembers `profile_path` as the profile Mini Brave windows open in.
void SetChosenProfilePath(const base::FilePath& profile_path);

// Runs `callback` with the profile Mini Brave windows should open in: the
// chosen one, or the one at `fallback_path` if none was chosen or it fails to
// load. `callback` gets nullptr if neither loads. Runs synchronously when the
// profile is already loaded.
void LoadProfileForMiniBrave(const base::FilePath& fallback_path,
                             base::OnceCallback<void(Profile*)> callback);

}  // namespace mini_brave

#endif  // BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_PROFILE_H_
