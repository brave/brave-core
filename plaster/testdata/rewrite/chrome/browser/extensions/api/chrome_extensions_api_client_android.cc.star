# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.static_assert(
    "BUILDFLAG(ENABLE_DESKTOP_ANDROID_EXTENSIONS)",
    # Build the Android extensions code with the core.
    re.match(re.literal("BUILDFLAG(ENABLE_DESKTOP_ANDROID_EXTENSIONS)"), replace = "BUILDFLAG(ENABLE_EXTENSIONS_CORE)"),
)
