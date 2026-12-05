# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Import Brave's settings search coordinator next to upstream's, which is
# still referenced as the field type.
java.imports(add = "org.chromium.chrome.browser.settings.search.BraveSettingsSearchCoordinator")

# Instantiate Brave's settings search coordinator.
#
# BraveSettingsSearchCoordinator keeps the search query field from taking
# the focus a fragment's local search gives up, which would otherwise pop
# back to the search results.
java.construction("SettingsSearchCoordinator", replace = "BraveSettingsSearchCoordinator")

# Create Brave's settings window.
#
# BraveSettingsWindowAndroid hands native code the activity's modal dialog
# manager, without which native dialogs, e.g. the extension uninstall
# dialog, are silently dropped.
java.construction("ActivityWindowAndroid", replace = "BraveSettingsWindowAndroid")
