# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Build the ChromeOS-only Polymer elements on every desktop platform
#
# Brave uses them outside ChromeOS too.
gn.condition("is_chromeos", set_condition = "!is_android", expect = 3)

# Let the Brave WebUI targets use Polymer.
gn.target(
    "library",
    add = {"visibility": "brave_polymer_library_visibility"},
)

# Let the Brave WebUI targets use Polymer.
gn.imports(add = ["//brave/third_party/polymer/v3_0/sources.gni"])
