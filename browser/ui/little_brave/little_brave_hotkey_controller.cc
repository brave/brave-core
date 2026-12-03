/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/little_brave/little_brave_hotkey_controller.h"

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/no_destructor.h"
#include "brave/browser/ui/little_brave/little_brave_features.h"
#include "brave/browser/ui/little_brave/little_brave_launcher.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "brave/browser/ui/little_brave/little_brave_profile.h"
#include "brave/browser/ui/little_brave/little_brave_utils.h"
#include "brave/browser/ui/little_brave/little_brave_window.h"
#include "brave/components/commands/common/accelerator_parsing.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/prefs/pref_service.h"
#include "ui/base/accelerators/command.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/gfx/native_ui_types.h"
#include "url/gurl.h"

namespace little_brave {

namespace {

// Identify the Little Brave hotkey to listeners that handle registration
// externally (the XDG global shortcuts portal on Linux). The hotkey is
// browser-wide, so a fixed id stands in for the profile.
constexpr char kAcceleratorGroupId[] = "brave_little_brave";
constexpr char kAcceleratorProfileId[] = "browser";
constexpr char kCommandName[] = "open_little_brave";

// Returns a Little Brave window that is still collapsed to its omnibox.
LittleBraveLauncher* FindCollapsedLauncher() {
  LittleBraveLauncher* collapsed = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&collapsed](BrowserWindowInterface* browser) {
        LittleBraveLauncher* launcher = LittleBraveLauncher::From(browser);
        if (launcher && launcher->IsCollapsed()) {
          collapsed = launcher;
          return false;
        }
        return true;
      });
  return collapsed;
}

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
  // Pressing the hotkey again goes back to the open launcher, keeping what was
  // typed in it.
  if (LittleBraveLauncher* launcher = FindCollapsedLauncher()) {
    launcher->Activate();
    return;
  }
  // Unless a profile was picked for Little Brave, use the one of the last
  // active window, or else the last used one.
  base::FilePath fallback_path;
  if (BrowserWindowInterface* browser =
          GlobalBrowserCollection::GetInstance()->GetLastActiveBrowser()) {
    fallback_path = browser->GetProfile()->GetOriginalProfile()->GetPath();
  } else if (ProfileManager* profile_manager =
                 g_browser_process->profile_manager()) {
    fallback_path = profile_manager->GetLastUsedProfileDir();
  } else {
    return;
  }
  // Runs right away if the profile is already loaded.
  LoadProfileForLittleBrave(fallback_path, base::BindOnce(&OpenForProfile));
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
      prefs::kEnabled,
      base::BindRepeating(&LittleBraveHotkeyController::UpdateRegistration,
                          base::Unretained(this)));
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
  if (listener_) {
    if (listener_->IsRegistrationHandledExternally()) {
      weak_ptr_factory_.InvalidateWeakPtrs();
      listener_->OnCommandsChanged(
          kAcceleratorGroupId, kAcceleratorProfileId, ui::CommandMap(),
          gfx::kNullAcceleratedWidget, base::DoNothing());
    } else if (!registered_hotkey_.IsEmpty()) {
      listener_->UnregisterAccelerator(registered_hotkey_, this);
    }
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

  const ui::Accelerator hotkey =
      IsHotkeyEnabled(local_state_)
          ? commands::FromCodesString(local_state_->GetString(prefs::kHotkey))
          : ui::Accelerator();

  if (listener_->IsRegistrationHandledExternally()) {
    UpdateExternalRegistration(hotkey);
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
  if (!hotkey.IsEmpty() && listener_->RegisterAccelerator(hotkey, this)) {
    registered_hotkey_ = hotkey;
  }

  listener_->SetShortcutHandlingSuspended(suspended);
}

void LittleBraveHotkeyController::UpdateExternalRegistration(
    const ui::Accelerator& hotkey) {
  // The listener replaces the group's commands with these, so an empty map
  // removes the hotkey.
  ui::CommandMap commands;
  if (!hotkey.IsEmpty()) {
    commands.emplace(kCommandName,
                     ui::Command(kCommandName,
                                 l10n_util::GetStringUTF16(
                                     IDS_LITTLE_BRAVE_HOTKEY_DESCRIPTION),
                                 /*global=*/true));
    commands.at(kCommandName).set_accelerator(hotkey);
  }
  // Drop callbacks bound for the previous set of commands.
  weak_ptr_factory_.InvalidateWeakPtrs();
  listener_->PruneStaleCommands();
  listener_->OnCommandsChanged(
      kAcceleratorGroupId, kAcceleratorProfileId, commands,
      gfx::kNullAcceleratedWidget,
      base::BindRepeating(&LittleBraveHotkeyController::ExecuteCommand,
                          weak_ptr_factory_.GetWeakPtr()));
  registered_hotkey_ = hotkey;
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
    const std::string& command_id) {
  if (accelerator_group_id == kAcceleratorGroupId &&
      command_id == kCommandName && !registered_hotkey_.IsEmpty()) {
    OpenLittleBraveFromHotkey();
  }
}

}  // namespace little_brave
