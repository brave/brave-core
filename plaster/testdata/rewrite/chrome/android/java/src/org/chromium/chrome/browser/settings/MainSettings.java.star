# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "MainSettings",
    # Never show the address bar preference in the main settings list.
    #
    # Brave shows it in its own Appearance settings. Removing it once from
    # BraveMainPreferencesBase is not enough, because upstream re-adds it on
    # configuration changes and on toolbar position changes, neither of which
    # goes through onResume.
    java.method("shouldShowAddressBarPref", prepend = "if ((true)) return false;"),
)
