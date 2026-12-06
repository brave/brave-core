# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Add the AI Chat flags to the SyncPrefs interface.
#
# Brave adds an AI Chat sync data type, so its managed/registered/synced
# flags must be part of SyncPrefs alongside the other data types.
ts.interface(
    "SyncPrefs",
    add_members = [
        "aiChatManaged: boolean;",
        "aiChatRegistered: boolean;",
        "aiChatSynced: boolean;",
    ],
    after = "wifiConfigurationsSynced",
)

# Add aiChatSynced to the syncPrefsIndividualDataTypes list.
#
# This list names the per-type prefs cached when "Sync All" is on, so the
# AI Chat type must be present to be cached and restored correctly.
ts.variable("syncPrefsIndividualDataTypes", append_element = "'aiChatSynced'")

# Append AI_CHAT to the UserSelectableType enum.
#
# Mirrors the C++ UserSelectableType, which is kept in sync via the
# LINT.IfChange annotation; AI_CHAT = 14 follows COOKIES = 13.
ts.enum("UserSelectableType", add_entries = ["AI_CHAT = 14"])
