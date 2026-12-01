/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_LAUNCHER_H_
#define BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_LAUNCHER_H_

#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

class BrowserWindowInterface;

namespace little_brave {

// Per-window feature of Little Brave windows that collapses the window to just
// its omnibox, like a launcher, until the user navigates. The global hotkey
// opens Little Brave this way. Implemented by LittleBraveLauncherController in
// //brave/browser/ui/views/little_brave.
class LittleBraveLauncher {
 public:
  DECLARE_USER_DATA(LittleBraveLauncher);

  // Returns the launcher of a Little Brave window, or nullptr.
  static LittleBraveLauncher* From(BrowserWindowInterface* browser);

  LittleBraveLauncher(const LittleBraveLauncher&) = delete;
  LittleBraveLauncher& operator=(const LittleBraveLauncher&) = delete;
  virtual ~LittleBraveLauncher();

  // Collapses the window to its omnibox, shows it and focuses the omnibox.
  virtual void ShowCollapsed() = 0;

  // Brings the collapsed window to the front and focuses the omnibox.
  virtual void Activate() = 0;

  virtual bool IsCollapsed() const = 0;

 protected:
  explicit LittleBraveLauncher(BrowserWindowInterface& browser);

 private:
  ui::ScopedUnownedUserData<LittleBraveLauncher> scoped_unowned_user_data_;
};

}  // namespace little_brave

#endif  // BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_LAUNCHER_H_
