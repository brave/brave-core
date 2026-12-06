# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "SuggestionsConfig",
    java.field(
        "MAX_TILE_COUNT",
        # Expand MAX_TILE_COUNT to 15
        #
        # We want 15 items for our NTP top site tiles on Android:
        # 4 rows x 4 element -1 for plus button.
        re.match(re.literal("8;"), replace = "15;  // We want 15 tiles for Brave NTP"),
    ),
)
