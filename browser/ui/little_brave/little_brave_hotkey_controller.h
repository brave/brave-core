/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_HOTKEY_CONTROLLER_H_
#define BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_HOTKEY_CONTROLLER_H_

#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/accelerators/global_accelerator_listener/global_accelerator_listener.h"

class PrefService;

namespace little_brave {

// Registers the system-wide Little Brave hotkey, which opens a Little Brave
// window with the omnibox focused from any app, while Brave is running.
class LittleBraveHotkeyController
    : public ui::GlobalAcceleratorListener::Observer {
 public:
  static LittleBraveHotkeyController* GetInstance();

  LittleBraveHotkeyController(const LittleBraveHotkeyController&) = delete;
  LittleBraveHotkeyController& operator=(const LittleBraveHotkeyController&) =
      delete;

  // Starts tracking the hotkey prefs in `local_state`. `listener` overrides
  // the platform listener in tests.
  void Init(PrefService* local_state,
            ui::GlobalAcceleratorListener* listener = nullptr);
  void Shutdown();

  // Returns the hotkey currently registered with the OS (or offered to the
  // listener that registers it), or an empty accelerator if none is.
  const ui::Accelerator& registered_hotkey() const {
    return registered_hotkey_;
  }

  // ui::GlobalAcceleratorListener::Observer:
  void OnKeyPressed(const ui::Accelerator& accelerator) override;
  void ExecuteCommand(const std::string& accelerator_group_id,
                      const std::string& command_id) override;

 private:
  friend base::NoDestructor<LittleBraveHotkeyController>;

  LittleBraveHotkeyController();
  ~LittleBraveHotkeyController() override;

  void UpdateRegistration();
  // Publishes `hotkey` (or nothing, if empty) to listeners that handle
  // registration themselves, e.g. the XDG global shortcuts portal on Linux.
  void UpdateExternalRegistration(const ui::Accelerator& hotkey);

  raw_ptr<PrefService> local_state_ = nullptr;
  raw_ptr<ui::GlobalAcceleratorListener> listener_ = nullptr;
  PrefChangeRegistrar pref_change_registrar_;
  ui::Accelerator registered_hotkey_;
  base::WeakPtrFactory<LittleBraveHotkeyController> weak_ptr_factory_{this};
};

// Opens a Little Brave window with the omnibox focused for the last active
// regular profile, as the hotkey does. Never opens in Private, Tor or Guest
// windows.
void OpenLittleBraveFromHotkey();

}  // namespace little_brave

#endif  // BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_HOTKEY_CONTROLLER_H_
