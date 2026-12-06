# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Add the imports for the preference check below.
#
# Anchored on the package statement rather than on neighbouring imports, so
# an upstream import churn cannot break this.
re.match(re.pattern(r"^(package org\.chromium\.chrome\.browser\.tab_ui\.undo_tab_close_snackbar;)$", multiline = True), replace = "${1}\n\nimport org.chromium.base.BravePreferenceKeys;\nimport org.chromium.chrome.browser.preferences.ChromeSharedPreferences;")

java.type(
    "UndoBarController",
    java.method(
        "showUndoBar",
        # Honour Brave's "show undo when tabs closed" preference.
        #
        # With the preference off there is no snackbar left to dismiss, so the
        # closures must be committed here or the tabs stay pending forever. The
        # entry is out of the queue and not tracked as shown, so the commits
        # cannot change its remaining tabs.
        #
        # Anchored after the empty-entry early return that opens the method, so an
        # empty entry still returns before any commit.
        java.condition(
            "entry.mRemainingTabIds.isEmpty() && entry.mSnapshot.savedTabGroupSyncIds.isEmpty()",
            insert_after = """if (!ChromeSharedPreferences.getInstance()
        .readBoolean(BravePreferenceKeys.SHOW_UNDO_WHEN_TABS_CLOSED, true)) {
    for (@TabId int tabId : entry.mRemainingTabIds) {
        commitTabClosure(tabId);
    }
    return;
}""",
        ),
    ),
)
