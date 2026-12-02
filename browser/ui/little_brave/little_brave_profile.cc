/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/little_brave/little_brave_profile.h"

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/keep_alive_registry/keep_alive_registry.h"
#include "components/keep_alive_registry/keep_alive_types.h"
#include "components/keep_alive_registry/scoped_keep_alive.h"
#include "components/prefs/pref_service.h"

namespace little_brave {

namespace {

bool CanUseProfileEntry(const ProfileAttributesEntry& entry) {
  return !entry.IsOmitted() && !entry.IsSigninRequired();
}

void LoadProfile(const base::FilePath& path,
                 base::OnceCallback<void(Profile*)> callback) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile_manager || path.empty() ||
      KeepAliveRegistry::GetInstance()->IsShuttingDown()) {
    std::move(callback).Run(nullptr);
    return;
  }
  if (Profile* profile = profile_manager->GetProfileByPath(path)) {
    std::move(callback).Run(profile);
    return;
  }
  // Loading can finish after startup would otherwise have shut the browser
  // down for having no windows, e.g. for a link from another app on a cold
  // start.
  auto keep_alive = std::make_unique<ScopedKeepAlive>(
      KeepAliveOrigin::PROFILE_MANAGER, KeepAliveRestartOption::DISABLED);
  profile_manager->LoadProfileByPath(
      path, /*incognito=*/false,
      base::BindOnce([](std::unique_ptr<ScopedKeepAlive>,
                        base::OnceCallback<void(Profile*)> callback,
                        Profile* profile) { std::move(callback).Run(profile); },
                     std::move(keep_alive), std::move(callback)));
}

}  // namespace

std::vector<ProfileAttributesEntry*> GetProfilesForLittleBrave() {
  std::vector<ProfileAttributesEntry*> profiles;
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile_manager) {
    return profiles;
  }
  for (ProfileAttributesEntry* entry :
       profile_manager->GetProfileAttributesStorage()
           .GetAllProfilesAttributesSortedByNameWithCheck()) {
    if (CanUseProfileEntry(*entry)) {
      profiles.push_back(entry);
    }
  }
  return profiles;
}

base::FilePath GetChosenProfilePath() {
  PrefService* local_state = g_browser_process->local_state();
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!local_state || !profile_manager) {
    return base::FilePath();
  }
  const base::FilePath name =
      base::FilePath::FromUTF8Unsafe(local_state->GetString(prefs::kProfile));
  if (name.empty() || name.BaseName() != name) {
    return base::FilePath();
  }
  const base::FilePath path = profile_manager->user_data_dir().Append(name);
  ProfileAttributesEntry* entry = profile_manager->GetProfileAttributesStorage()
                                      .GetProfileAttributesWithPath(path);
  return entry && CanUseProfileEntry(*entry) ? path : base::FilePath();
}

void SetChosenProfilePath(const base::FilePath& profile_path) {
  if (PrefService* local_state = g_browser_process->local_state()) {
    local_state->SetString(prefs::kProfile,
                           profile_path.BaseName().AsUTF8Unsafe());
  }
}

void LoadProfileForLittleBrave(const base::FilePath& fallback_path,
                               base::OnceCallback<void(Profile*)> callback) {
  const base::FilePath chosen_path = GetChosenProfilePath();
  if (chosen_path.empty() || chosen_path == fallback_path) {
    LoadProfile(fallback_path, std::move(callback));
    return;
  }
  LoadProfile(
      chosen_path,
      base::BindOnce(
          [](const base::FilePath& fallback_path,
             base::OnceCallback<void(Profile*)> callback, Profile* profile) {
            if (profile) {
              std::move(callback).Run(profile);
              return;
            }
            LoadProfile(fallback_path, std::move(callback));
          },
          fallback_path, std::move(callback)));
}

}  // namespace little_brave
