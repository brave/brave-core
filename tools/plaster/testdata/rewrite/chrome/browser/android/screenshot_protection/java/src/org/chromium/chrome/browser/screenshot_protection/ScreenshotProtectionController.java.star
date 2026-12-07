# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Add Brave browser-lock import beneath the package declaration.
#
# Needed by the two Browser Lock substitutions below.
re.match(re.pattern(r"^(package [^;]+;\n)", multiline = True), replace = "${1}\nimport org.chromium.chrome.browser.privacy.BraveBrowserLockManager;")

java.type(
    "ScreenshotProtectionController",
    java.constructor(
        # Re-evaluate FLAG_SECURE immediately whenever BraveBrowserLockManager's
        # own screenshot mode changes.
        #
        # Part of Brave's Browser Lock feature's "Entire application" lock +
        # "Prevent capture" combination. Without this, a window this class last
        # forced secure for enterprise/policy reasons can be left non-secure
        # after that combination is turned off, until this class's own
        # (unrelated) triggers happen to fire next.
        java.statement("mTabModelSelector.addObserver(this);", insert_after = """BraveBrowserLockManager.addScreenshotModeObserver(
        activity, this::updateScreenshotProtectionState);"""),
    ),
    java.method(
        "updateScreenshotProtectionState",
        # Also require FLAG_SECURE for BraveBrowserLockManager's own "Entire
        # application" lock + "Prevent capture" combination, instead of only the
        # tab/policy-based decision.
        #
        # Part of Brave's Browser Lock feature. Done by widening the condition
        # rather than an early return, so this method's own tracking
        # (recents-screenshot visibility, FLAG_SECURE) always runs and is never
        # skipped by it.
        java.statement("boolean expectedSecureState = isScreenshotBlocked();", replace = """boolean expectedSecureState =
        isScreenshotBlocked() || BraveBrowserLockManager.shouldForceSecureWindow();"""),
    ),
)
