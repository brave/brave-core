# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "ChromeContextMenuPopulator",
    java.type(
        "ContextMenuUma",
        # Register COPY_CLEAN_LINK at the end of the Action @IntDef list
        #
        # Define COPY_CLEAN_LINK at the end of @interface Action
        #
        # Notice that the value for `COPY_CLEAN_LINK` is being whatever was the value for
        # `NUM_ENTRIES`, which allows us to take over the end of the list.
        java.intdef("Action", add_entries = "COPY_CLEAN_LINK"),
    ),
    java.method(
        "buildContextMenu",
        # Append the COPY_CLEAN_LINK list item after COPY_LINK_ADDRESS
        re.match(
            re.pattern(r"( *)(linkGroup\.add\(createListItem\(Item\.COPY_LINK_ADDRESS\)\);)"),
            replace = "${1}${2}\n${1}linkGroup.add(createListItem(Item.COPY_CLEAN_LINK));",
        ),
    ),
)
