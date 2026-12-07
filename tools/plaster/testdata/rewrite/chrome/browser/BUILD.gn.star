# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Depend on the Brave browser core.
gn.target(
    "browser",
    insert = {"public_deps": "//brave/browser:core"},
)

# Our about_flags.cc override includes brave/browser/about_flags.cc, which directly includes the v8 buildflags header.
gn.target(
    "core",
    add = {"deps": "[ \"//brave/components/v8/buildflags\" ]"},
)

# Depend on the Android extensions UI with the core.
gn.condition("enable_desktop_android_extensions", set_condition = "is_android && enable_extensions_core")
