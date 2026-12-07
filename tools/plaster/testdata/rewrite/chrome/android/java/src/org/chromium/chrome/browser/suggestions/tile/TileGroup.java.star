# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Instantiate Brave's tile interaction delegate, which adds "Add site",
# "Show frequently visited", "Show shortcuts", and "Hide widget" items to
# the tile long-press context menu. Part of NTP improvements in PR#39092
java.construction("TileInteractionDelegateImpl", replace = "BraveTileInteractionDelegateImpl")

java.type(
    "TileGroup",
    # Track whether a pending tile-data update was user-triggered.
    #
    # loadTiles() otherwise only compares tile-list content to decide
    # whether to re-render, which misses a Brave-only display-mode switch
    # between two equally-empty lists (e.g. shortcuts mode with 0 pinned
    # tiles, switched to frequent mode with 0 frequent tiles).
    java.type(
        "PendingChanges",
        prepend = """/** Whether the most recently stored update was user-triggered. */
public boolean isUserTriggered;""",
    ),
    java.method(
        "onSiteSuggestionsAvailable",
        # Record isUserTriggered on PendingChanges for loadTiles() to use.
        java.statement(
            "mPendingChanges.siteSuggestions = new ArrayList<>(siteSuggestions);",
            insert_after = "mPendingChanges.isUserTriggered = isUserTriggered;",
        ),
    ),
    java.method(
        "loadTiles",
        # Force a tile re-render on a user-triggered update, even if the tile
        # list content itself is unchanged.
        #
        # See the PendingChanges.isUserTriggered substitution above for why.
        re.match(
            re.pattern(r"(boolean dataChanged =\s*isInitialLoad)\s*(\|\| !tileListAreEqual\(oldPersonalizedTiles, newPersonalizedTiles\);)"),
            replace = "${1}\n                        || mPendingChanges.isUserTriggered\n                        ${2}",
        ),
    ),
)
