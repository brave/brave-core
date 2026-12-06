# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.namespace(
    "tabs_api",
    cxx.function(
        "TabStripModelAdapterImpl::MoveTab",
        cxx.switch(
            "collection->type()",
            # Treat TREE_NODE as an unsupported target, like SPLIT/TABSTRIP.
            #
            # Anchored on switch-case TABSTRIP/SPLIT handling, which forms a fallthrough
            # group so this doesn't also match TREE_NODE handling.
            cxx.case("tabs::TabCollection::Type::SPLIT", add_entries = "tabs::TabCollection::Type::TREE_NODE"),
        ),
    ),
    cxx.function(
        "TabStripModelAdapterImpl::MoveCollection",
        cxx.switch(
            "collection->type()",
            # Treat TREE_NODE as an unsupported target, like SPLIT/TABSTRIP.
            #
            # Anchored on switch-case TABSTRIP/SPLIT handling, which forms a fallthrough
            # group so this doesn't also match TREE_NODE handling.
            cxx.case("tabs::TabCollection::Type::TABSTRIP", add_entries = "tabs::TabCollection::Type::TREE_NODE"),
        ),
    ),
)
