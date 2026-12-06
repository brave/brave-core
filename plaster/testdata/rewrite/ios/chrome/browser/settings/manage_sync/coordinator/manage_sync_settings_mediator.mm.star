# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.switch(
    "dataType",
    # Group the kAIChat UserSelectableType with the unhandled cases in
    # tableViewItemWithDataType:. Anchored on the method and the NOTREACHED()
    # outcome rather than a sibling case key.
    cxx.case("syncer::UserSelectableType::kCookies", add_entries = "syncer::UserSelectableType::kAIChat"),
)
