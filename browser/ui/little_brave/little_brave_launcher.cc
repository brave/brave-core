/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/little_brave/little_brave_launcher.h"

#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"

namespace little_brave {

DEFINE_USER_DATA(LittleBraveLauncher);

LittleBraveLauncher::LittleBraveLauncher(BrowserWindowInterface& browser)
    : scoped_unowned_user_data_(browser.GetUnownedUserDataHost(), *this) {}

LittleBraveLauncher::~LittleBraveLauncher() = default;

// static
LittleBraveLauncher* LittleBraveLauncher::From(
    BrowserWindowInterface* browser) {
  return browser ? Get(browser->GetUnownedUserDataHost()) : nullptr;
}

}  // namespace little_brave
