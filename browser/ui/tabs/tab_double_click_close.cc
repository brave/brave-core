/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/tab_double_click_close.h"

#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "components/prefs/pref_service.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"

bool ShouldCloseTabOnDoubleClick(const ui::MouseEvent& press,
                                 const PrefService* prefs) {
  constexpr int kExcludedFlags = ui::EF_SHIFT_DOWN | ui::EF_CONTROL_DOWN |
                                 ui::EF_ALT_DOWN | ui::EF_ALTGR_DOWN |
                                 ui::EF_COMMAND_DOWN | ui::EF_FROM_TOUCH;
  // views::RootView drops the double-click flag when the first click went to
  // another view, so a click count of 2 means both clicks landed on this tab.
  return press.GetClickCount() == 2 && press.IsOnlyLeftMouseButton() &&
         !(press.flags() & kExcludedFlags) && prefs &&
         prefs->GetBoolean(brave_tabs::kDoubleClickCloseTabEnabled);
}
