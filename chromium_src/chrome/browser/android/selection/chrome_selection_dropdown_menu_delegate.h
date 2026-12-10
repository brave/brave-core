// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_CHROMIUM_SRC_CHROME_BROWSER_ANDROID_SELECTION_CHROME_SELECTION_DROPDOWN_MENU_DELEGATE_H_
#define BRAVE_CHROMIUM_SRC_CHROME_BROWSER_ANDROID_SELECTION_CHROME_SELECTION_DROPDOWN_MENU_DELEGATE_H_

// OnShowDropdownContextMenu has the same parameters, so its declaration is
// reused to declare GetSelectionPopupExtraItems_ChromiumImpl.
#define OnShowDropdownContextMenu(...)                                     \
  OnShowDropdownContextMenu(__VA_ARGS__);                                  \
  std::unique_ptr<ui::MenuModel> GetSelectionPopupExtraItems_ChromiumImpl( \
      __VA_ARGS__)

#include <chrome/browser/android/selection/chrome_selection_dropdown_menu_delegate.h>  // IWYU pragma: export

#undef OnShowDropdownContextMenu

#endif  // BRAVE_CHROMIUM_SRC_CHROME_BROWSER_ANDROID_SELECTION_CHROME_SELECTION_DROPDOWN_MENU_DELEGATE_H_
