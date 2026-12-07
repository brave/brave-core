# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

ts.function(
    "getSyncAllPrefs",
    # Add the AI Chat flags to the getSyncAllPrefs() test fixture.
    #
    # Brave extends SyncPrefs with AI Chat fields, so this fixture must populate
    # them to remain a complete SyncPrefs for the settings sync tests.
    ts.object_key("wifiConfigurationsSynced", insert_after = [
        "aiChatManaged: false",
        "aiChatRegistered: true",
        "aiChatSynced: true",
    ]),
)
