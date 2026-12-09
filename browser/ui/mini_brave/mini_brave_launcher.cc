/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/mini_brave/mini_brave_launcher.h"

#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"

namespace mini_brave {

DEFINE_USER_DATA(MiniBraveLauncher);

MiniBraveLauncher::MiniBraveLauncher(BrowserWindowInterface& browser)
    : scoped_unowned_user_data_(browser.GetUnownedUserDataHost(), *this) {}

MiniBraveLauncher::~MiniBraveLauncher() = default;

// static
MiniBraveLauncher* MiniBraveLauncher::From(BrowserWindowInterface* browser) {
  return browser ? Get(browser->GetUnownedUserDataHost()) : nullptr;
}

}  // namespace mini_brave
