/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_LAUNCHER_H_
#define BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_LAUNCHER_H_

#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

class BrowserWindowInterface;

namespace mini_brave {

// Per-window feature of Mini Brave windows that collapses the window to just
// its omnibox, like a launcher, until the user navigates. The global hotkey
// opens Mini Brave this way. Implemented by MiniBraveLauncherController in
// //brave/browser/ui/views/mini_brave.
class MiniBraveLauncher {
 public:
  DECLARE_USER_DATA(MiniBraveLauncher);

  // Returns the launcher of a Mini Brave window, or nullptr.
  static MiniBraveLauncher* From(BrowserWindowInterface* browser);

  MiniBraveLauncher(const MiniBraveLauncher&) = delete;
  MiniBraveLauncher& operator=(const MiniBraveLauncher&) = delete;
  virtual ~MiniBraveLauncher();

  // Collapses the window to its omnibox, shows it and focuses the omnibox.
  virtual void ShowCollapsed() = 0;

  // Brings the collapsed window to the front and focuses the omnibox.
  virtual void Activate() = 0;

  virtual bool IsCollapsed() const = 0;

 protected:
  explicit MiniBraveLauncher(BrowserWindowInterface& browser);

 private:
  ui::ScopedUnownedUserData<MiniBraveLauncher> scoped_unowned_user_data_;
};

}  // namespace mini_brave

#endif  // BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_LAUNCHER_H_
