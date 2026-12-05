# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Import Brave's settings search coordinator next to upstream's, which is
# still referenced as the field type.
java.imports(add = "org.chromium.chrome.browser.settings.search.BraveSettingsSearchCoordinator")

# Instantiate Brave's settings search coordinator for Settings in a tab,
# matching SettingsActivity.
java.construction("SettingsSearchCoordinator", replace = "BraveSettingsSearchCoordinator")
