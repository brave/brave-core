# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

py.assignment(
    "hooks",
    py.entry(
        "mac_toolchain",
        # Disable the mac_toolchain hook by neutralising its condition.
        #
        # Brave has its own script to download the hermetic toolchain,
        # brave/build/mac/download_hermetic_xcode.py, so it is okay to disable the
        # upstream hook as it causes confusing output to be printed to the user.
        py.dict_key("condition", set = "'False'"),
    ),
)
