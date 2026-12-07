# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "ChromeFeatureList",
    java.field(
        "sAndroidTipsNotifications",
        java.call(
            "newMutableFlagWithSafeDefault",
            # Ship the AndroidTipsNotifications safe default disabled.
            #
            # Matches the C++ default Brave sets for kAndroidTipsNotifications, so the
            # tips opt-in promo stays off before native flags are cached.
            re.match(re.literal("true"), replace = "false"),
            where_arg = "ANDROID_TIPS_NOTIFICATIONS",
        ),
    ),
)
