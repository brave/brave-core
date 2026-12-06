# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Construct BraveAppMenu instead of AppMenu.
#
# Scoped to this single construction site so that
# AppMenuButton::GetAppMenu() keeps returning AppMenu*, matching its
# declaration in app_menu_button.h. A blanket AppMenu -> BraveAppMenu
# rename (e.g. via a chromium_src #define) would also rewrite that
# return type, breaking the vtable ABI shared with BrowserAppMenuButton
# and WebAppMenuButton.
cxx.construction("AppMenu", replace = "BraveAppMenu")
