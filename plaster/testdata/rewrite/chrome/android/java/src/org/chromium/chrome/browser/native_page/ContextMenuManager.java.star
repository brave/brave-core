# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Hook for subclasses to customize the built menu model, e.g. adding extra
# items or altering existing ones, after the standard items are added but
# before the menu is shown. Default is a no-op.
java.type(
    "ContextMenuManager",
    java.method(
        "showListContextMenu",
        # Let subclasses customize the built menu model before showListContextMenu
        # checks whether it ended up empty. Part of NTP improvements in PR#39092
        java.condition("menuModel.isEmpty()", insert_before = "customizeMenuModel(menuModel, delegate);"),
    ),
    prepend = "protected void customizeMenuModel(MVCListAdapter.ModelList menuModel, Delegate delegate) {}",
)
