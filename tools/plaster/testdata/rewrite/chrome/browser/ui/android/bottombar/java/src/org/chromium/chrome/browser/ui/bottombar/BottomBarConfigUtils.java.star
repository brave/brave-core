# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "BottomBarConfigUtils",
    java.method(
        "isBottomBarUserEnabled",
        # Default the bottom bar setting to Brave's prior bottom toolbar choices.
        #
        # Both the setting's fallback in isBottomBarUserEnabled() and the default
        # that maybePinDefaultUserEnabled() saves as a pin read it, so a pin never
        # overrides the user's earlier Brave choice with upstream's default.
        java.statement(
            "boolean defaultValue = ChromeFeatureList.sAndroidBottomBarDefaultUserEnabled.getValue();",
            replace = "boolean defaultValue = BraveBottomBarUserPrefs.getDefaultUserEnabled(ChromeFeatureList.sAndroidBottomBarDefaultUserEnabled.getValue());",
        ),
    ),
    java.method(
        "maybePinDefaultUserEnabled",
        # Default the bottom bar setting to Brave's prior bottom toolbar choices.
        #
        # Both the setting's fallback in isBottomBarUserEnabled() and the default
        # that maybePinDefaultUserEnabled() saves as a pin read it, so a pin never
        # overrides the user's earlier Brave choice with upstream's default.
        java.statement(
            "boolean defaultValue = ChromeFeatureList.sAndroidBottomBarDefaultUserEnabled.getValue();",
            replace = "boolean defaultValue = BraveBottomBarUserPrefs.getDefaultUserEnabled(ChromeFeatureList.sAndroidBottomBarDefaultUserEnabled.getValue());",
        ),
    ),
)
