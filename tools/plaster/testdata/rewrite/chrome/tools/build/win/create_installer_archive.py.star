# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

py.function(
    "_ParseOptions",
    # Add `--skip_signing` CLI option for Brave installer builds.
    py.call("parser.add_option", where_arg = "'-v'", insert_after = "parser.add_option('--skip_signing', action='store_true', default=False)"),
)

# Load the Brave chromium_src override.
py.inline_chromium_src_override()
