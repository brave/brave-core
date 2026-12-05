# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Register AUTOPLAY and BRAVE_GOOGLE_SIGN_IN in the @IntDef list
re.match(re.pattern(r"(@IntDef\(\{.+,)(.+?\}\))", dotall = True), replace = "${1}\n        Type.AUTOPLAY,\n        Type.BRAVE_GOOGLE_SIGN_IN,${2}")

# Define AUTOPLAY and BRAVE_GOOGLE_SIGN_IN at the end of Type
#
# A javadoc comment describing NUM_ENTRIES sits between the last upstream entry
# and the sentinel, so we capture it separately (`\2`) and keep it adjacent to
# `NUM_ENTRIES`. The indent before `NUM_ENTRIES` is captured into `\3` and
# reused for the inserted lines, instead of hardcoding it.
#
# The prior value of `NUM_ENTRIES` is replaced to cascade over the keys we are
# inserting.
re.match(re.pattern(r"(@interface Type \{.+;\n)(.+?\n)(\s+)int NUM_ENTRIES = (\d+);", dotall = True), replace = "${1}${3}int AUTOPLAY = ${4};\n${3}int BRAVE_GOOGLE_SIGN_IN = AUTOPLAY + 1;\n${2}${3}int NUM_ENTRIES = BRAVE_GOOGLE_SIGN_IN + 1;")
