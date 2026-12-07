# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "BottomBarView",
    java.method(
        "getContainerForAction",
        java.switch(
            "actionId",
            # Resolve Brave's bookmark action to the shared extra container.
            #
            # Brave's bookmark button occupies the container upstream shares between Glic
            # and AI Mode, so it has to resolve to it alongside them - BottomBarViewBinder
            # looks the container up by the action id that owns the slot.
            java.case("ActionId.GLIC", add_entries = "ActionId.BRAVE_BOOKMARK"),
        ),
    ),
)
