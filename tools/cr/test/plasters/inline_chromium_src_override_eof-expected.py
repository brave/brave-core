# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.


def helper(value):
    return value + 1
import pathlib, sys; sys.path.append(str(next(p / 'brave/script' for p in pathlib.Path(__file__).resolve().parents if (p / 'brave/script').is_dir())))
from brave_chromium_utils import inline_chromium_src_override; inline_chromium_src_override(globals(), locals())
