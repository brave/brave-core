/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_TABS_TAB_DOUBLE_CLICK_CLOSE_H_
#define BRAVE_BROWSER_UI_TABS_TAB_DOUBLE_CLICK_CLOSE_H_

class PrefService;

namespace ui {
class MouseEvent;
}  // namespace ui

// Returns true if `press` should close the tab it was pressed on: it's the
// second press of a plain left mouse double-click on that tab, and `prefs`
// (null when there is no browser) allows closing tabs that way.
//
// The chromium_src override of
// //chrome/browser/ui/views/tabs/common/tab_view.cc forward-declares this, so
// keep the signature in sync with it.
bool ShouldCloseTabOnDoubleClick(const ui::MouseEvent& press,
                                 const PrefService* prefs);

#endif  // BRAVE_BROWSER_UI_TABS_TAB_DOUBLE_CLICK_CLOSE_H_
