# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

py.function(
    "main",
    # Normalize `-chromium_lit.css` override naming to `_lit-chromium.css`.
    py.assignment("lit_in_file", set = "in_file.replace('.css', _LIT_SUFFIX).replace('-chromium_lit.css', '_lit-chromium.css')"),
)

# Load the Brave chromium_src override.
py.inline_chromium_src_override()
