# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "TileRenderer",
    # Only show the "Add new" custom-links button in shortcuts (pinned) mode,
    # not in frequently-visited mode, since adding a custom shortcut doesn't
    # make sense for frequency-based suggestions.
    java.method("shouldShowAddNewButton", prepend = """if (org.chromium.chrome.browser.ntp.NtpUtil.getTopSitesDisplayMode()
        != org.chromium.chrome.browser.ntp.NtpUtil.TOP_SITES_MODE_SHORTCUTS) {
    return false;
}"""),
    java.method(
        "buildAddCustomLinksButton",
        # Open Brave's NTP top-sites widget menu on long-press of the "Add new"
        # custom-links button, matching the long-press menu on regular tiles.
        # Part of NTP improvements in PR#39092
        java.statement("return tileView;", insert_before = """tileView.setOnLongClickListener(
        (View v) -> {
            org.chromium.chrome.browser.ntp.BraveNtpWidgetMenu.show(v);
            return true;
        });"""),
    ),
)
