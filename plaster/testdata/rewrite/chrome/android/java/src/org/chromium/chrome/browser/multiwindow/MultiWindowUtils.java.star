# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "MultiWindowUtils",
    # Gate link navigation to a new window on Brave's multi-window preference.
    #
    # Replaces the BraveMultiWindowUtilsClassAdapter redirect, which matched by
    # method name only and so also caught the private
    # isLinkNavigationToNewWindowSupported(Set<Integer>) overload added by
    # c934e7cc992b7.
    #
    # isMoveToOtherWindowSupported() is still gated by a BraveMultiWindowUtils
    # override instead.
    java.method("isLinkNavigationToNewWindowSupported", params = [], return_if = "!BraveMultiWindowUtils.shouldEnableMultiWindows()", return_value = "false"),
    # Gate link navigation to an incognito window on Brave's multi-window
    # preference.
    java.method("isLinkNavigationToIncognitoWindowSupported", params = [], return_if = "!BraveMultiWindowUtils.shouldEnableMultiWindows()", return_value = "false"),
    # Gate link navigation to another window on Brave's multi-window preference,
    # keeping the upstream answer reachable.
    #
    # Replaces the BraveMultiWindowUtils override of this method. The gate cannot
    # go straight into the body, because shouldShowEnableWindow() needs the
    # ungated answer to decide whether to offer the preference at all: gating it
    # too would hide the Appearance row on SDK 29-31 non-Samsung whenever the
    # preference is off, leaving no way of turning multi-window back on. So the
    # guard goes into a wrapper and the upstream body is left untouched under a
    # second name.
    java.method(
        "isLinkNavigationToOtherWindowSupported",
        rename_to_impl = "isLinkNavigationToOtherWindowSupportedChromiumImpl",
        wrapper = "if (!BraveMultiWindowUtils.shouldEnableMultiWindows()) return false;\nreturn isLinkNavigationToOtherWindowSupportedChromiumImpl(activity);",
    ),
)
