# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "NewTabPage",
    java.method(
        "isInSingleUrlBarMode",
        # Force single URL bar mode off (return false instead of negating the arg)
        #
        # The match is generic enough so the name of the arguments are not as
        # important.
        java.statement("return !isLff;", replace = "return false;"),
        params = ["boolean"],
    ),
)
