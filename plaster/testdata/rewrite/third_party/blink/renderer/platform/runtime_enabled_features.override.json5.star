# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Declare the Brave-only Global Privacy Control runtime flag.
#
# Declare the Brave-only Window Management runtime flag.
#
# Guards `Screen.isExtended`, `Screen.onchange`, `Window.getScreenDetails()`,
# `ScreenDetails` and `ScreenDetailed`, which expose the multi-screen
# layout.
#
# It has no `status`, so the generated `blink::features::kBraveWindowManagement`
# is disabled by default and the flag stays off. The `brave://flags` entry
# toggles that base::Feature, and `UpdateStatusFromBaseFeatures()` copies it
# into the flag at renderer startup.
json5.list(
    "data",
    prepend = [
        """{
  name: "BraveWindowManagement",
}""",
        """{
  name: "BraveGlobalPrivacyControl",
  public: true,
  base_feature: "none",
}""",
    ],
)
