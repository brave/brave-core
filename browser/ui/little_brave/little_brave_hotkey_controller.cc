/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/little_brave/little_brave_hotkey_controller.h"

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "brave/browser/ui/little_brave/little_brave_features.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "brave/browser/ui/little_brave/little_brave_utils.h"
#include "brave/browser/ui/little_brave/little_brave_window.h"
#include "brave/components/commands/common/accelerator_parsing.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace little_brave {

namespace {

void OpenForProfile(Profile* profile) {
  if (!profile) {
    return;
  }
  // The hotkey never opens Little Brave in Private or Tor windows.
  profile = profile->GetOriginalProfile();
  if (!CanOpenLittleBrowserForProfile(profile)) {
    return;
  }
  OpenLittleBrowser(profile, GURL(), {.launcher = true});
}

}  // namespace

void OpenLittleBraveFromHotkey() {
  if (BrowserWindowInterface* browser =
          GlobalBrowserCollection::GetInstance()->GetLastActiveBrowser()) {
    OpenForProfile(browser->GetProfile());
    return;
  }
  if (Profile* profile = ProfileManager::GetLastUsedProfileIfLoaded()) {
    OpenForProfile(profile);
    return;
  }
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile_manager) {
    return;
  }
  profile_manager->LoadProfileByPath(profile_manager->GetLastUsedProfileDir(),
                                     /*incognito=*/false,
                                     base::BindOnce(&OpenForProfile));
}

// static
LittleBraveHotkeyController* LittleBraveHotkeyController::GetInstance() {
  static base::NoDestructor<LittleBraveHotkeyController> instance;
  return instance.get();
}

LittleBraveHotkeyController::LittleBraveHotkeyController() = default;
LittleBraveHotkeyController::~LittleBraveHotkeyController() = default;

void LittleBraveHotkeyController::Init(
    PrefService* local_state,
    ui::GlobalAcceleratorListener* listener) {
  if (!IsLittleBraveEnabled() || local_state_) {
    return;
  }
  local_state_ = local_state;
  // May be null where global accelerators aren't supported.
  listener_ =
      listener ? listener : ui::GlobalAcceleratorListener::GetInstance();

  pref_change_registrar_.Init(local_state_);
  pref_change_registrar_.Add(
      prefs::kHotkeyEnabled,
      base::BindRepeating(&LittleBraveHotkeyController::UpdateRegistration,
                          base::Unretained(this)));
  pref_change_registrar_.Add(
      prefs::kHotkey,
      base::BindRepeating(&LittleBraveHotkeyController::UpdateRegistration,
                          base::Unretained(this)));
  UpdateRegistration();
}

void LittleBraveHotkeyController::Shutdown() {
  if (listener_ && !registered_hotkey_.IsEmpty()) {
    listener_->UnregisterAccelerator(registered_hotkey_, this);
  }
  registered_hotkey_ = ui::Accelerator();
  pref_change_registrar_.RemoveAll();
  listener_ = nullptr;
  local_state_ = nullptr;
}

void LittleBraveHotkeyController::UpdateRegistration() {
  if (!listener_) {
    return;
  }

  // Registration is rejected while shortcut handling is suspended, e.g. while
  // a shortcut is being recorded in settings, so lift the suspension while
  // updating it.
  const bool suspended = listener_->IsShortcutHandlingSuspended();
  listener_->SetShortcutHandlingSuspended(false);

  if (!registered_hotkey_.IsEmpty()) {
    listener_->UnregisterAccelerator(registered_hotkey_, this);
    registered_hotkey_ = ui::Accelerator();
  }

  if (IsHotkeyEnabled(local_state_)) {
    const ui::Accelerator hotkey =
        commands::FromCodesString(local_state_->GetString(prefs::kHotkey));
    if (!hotkey.IsEmpty() && listener_->RegisterAccelerator(hotkey, this)) {
      registered_hotkey_ = hotkey;
    }
  }

  listener_->SetShortcutHandlingSuspended(suspended);
}

void LittleBraveHotkeyController::OnKeyPressed(
    const ui::Accelerator& accelerator) {
  if (accelerator != registered_hotkey_) {
    return;
  }
  OpenLittleBraveFromHotkey();
}

void LittleBraveHotkeyController::ExecuteCommand(
    const std::string& accelerator_group_id,
    const std::string& command_id) {}

}  // namespace little_brave
