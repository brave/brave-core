# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Use Brave's context menu manager, which hides "Open in new tab in group"
# on the Recent tabs page when the "Enable tab groups" master switch is off.
java.construction("ContextMenuManager", replace = "org.chromium.chrome.browser.native_page.BraveContextMenuManager")
