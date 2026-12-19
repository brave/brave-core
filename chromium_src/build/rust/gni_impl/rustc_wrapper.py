# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

from brave_chromium_utils import wspath

import sys

import override_utils


@override_utils.override_function(globals(), condition=sys.platform == 'win32')
def RunRustc(original_function, cmd, *args, **kwargs):
    diagnostics = wspath('//brave/build/rust/rustc_lock_diagnostics.py')
    return original_function(
        [sys.executable, diagnostics, *cmd], *args, **kwargs
    )
