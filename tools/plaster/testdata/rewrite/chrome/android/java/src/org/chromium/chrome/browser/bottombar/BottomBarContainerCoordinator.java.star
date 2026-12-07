# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Add Brave imports beneath the bottom bar container package declaration.
re.match(re.pattern(r"^(package [^;]+;\n)", multiline = True), replace = "${1}\nimport org.chromium.chrome.browser.ui.bottombar.BraveBottomBarCoordinator;")

# Instantiate Brave's bottom bar coordinator.
#
# BraveBottomBarCoordinator gives the bottom bar the button set Brave's own
# bottom navigation controls used to show. The upstream import stays in use by
# the field declaration it is assigned to.
java.construction("BottomBarCoordinator", replace = "BraveBottomBarCoordinator")
