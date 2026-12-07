# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "TabGridItemTouchHelperCallback",
    # Let subclasses update the drag layout after construction.
    java.field("mLayoutType", visibility = java.PROTECTED, drop_modifiers = "final"),
)
