# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Instantiate Brave's tab list editor manager, which hides the "Add tabs to
# new group" multi-select menu item when the "Enable tab groups" master
# switch is off.
java.construction("TabListEditorManager", replace = "BraveTabListEditorManager")
