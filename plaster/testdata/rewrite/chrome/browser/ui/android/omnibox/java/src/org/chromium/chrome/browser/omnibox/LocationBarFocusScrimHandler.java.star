# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "LocationBarFocusScrimHandler",
    # Apply the omnibox focus scrim to the navigation bar.
    #
    # Brave hides its bottom toolbar while the omnibox is focused. The system
    # navigation area must use the same scrim treatment as the focused page.
    # Upstream's Android bottom bar owns the bottom controls when enabled, so
    # keep upstream behavior there.
    java.constructor(append = """if (!ChromeFeatureList.sAndroidBottomBar.isEnabled()) {
    mScrimModel.set(ScrimProperties.AFFECTS_NAVIGATION_BAR, true);
}"""),
    # Set the omnibox focus scrim bottom margin to zero.
    #
    # The focused omnibox hides Brave's bottom toolbar, so it must not reserve
    # the bottom-chin area. This keeps the gesture-navigation region covered.
    # Upstream's Android bottom bar keeps upstream's margin.
    java.method("updateScrimVisualState", append = """if (!ChromeFeatureList.sAndroidBottomBar.isEnabled()) {
    mScrimModel.set(ScrimProperties.BOTTOM_MARGIN, 0);
}"""),
)
