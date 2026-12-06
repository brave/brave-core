# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "InAppUpdatePolicy",
    java.method(
        "isBrandedOfficialBuild",
        # Allow the in-app update flow in official Brave builds.
        #
        # Brave is not Chrome branded, which upstream otherwise requires.
        re.match(re.literal("BuildConfig.IS_CHROME_BRANDED"), replace = "true"),
    ),
)
