# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Ignore d8/r8 warnings coming from Brave classes.
py.assignment("DEFAULT_IGNORE_WARNINGS", prepend_element = "r'.Brave'")
