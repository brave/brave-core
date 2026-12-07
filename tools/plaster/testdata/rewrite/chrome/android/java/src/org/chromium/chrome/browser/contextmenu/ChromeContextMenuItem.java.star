# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Register COPY_CLEAN_LINK at the end of the @IntDef list
re.match(re.pattern(r"(@IntDef\(\{.+?),?(\n\s*\}\))", dotall = True), replace = "${1},\n        Item.COPY_CLEAN_LINK,${2}")

# Define COPY_CLEAN_LINK at the end of @interface Item
#
# A `// ALWAYS UPDATE!` comment sits between the last upstream entry and the
# sentinel, so we capture it separately (`\2`) and keep it adjacent to
# `NUM_ENTRIES`. The indent before `NUM_ENTRIES` is captured into `\3` and
# reused for the inserted line, instead of hardcoding it.
#
# ```
# int COPY_CLEAN_LINK = 43;
# // ALWAYS UPDATE!
# int NUM_ENTRIES = COPY_CLEAN_LINK + 1;
# ```
#
# Notice that the value for `COPY_CLEAN_LINK` is being whatever was the value for
# `NUM_ENTRIES`, which allows us to take over the end of the list.
re.match(re.pattern(r"(@interface Item \{.+;\n)(.+?\n)(\s+)int NUM_ENTRIES = (\d+);", dotall = True), replace = "${1}${3}int COPY_CLEAN_LINK = ${4};\n${2}${3}int NUM_ENTRIES = COPY_CLEAN_LINK + 1;")

# Append COPY_CLEAN_LINK at the end of the MENU_IDS array
re.match(re.pattern(r"(int\[\] MENU_IDS = \{[^}]+\n)([^}]+\};)"), replace = "${1}        R.id.contextmenu_copy_clean_link, // Item.COPY_CLEAN_LINK\n${2}")

# Append COPY_CLEAN_LINK at the end of the STRING_IDS array
re.match(re.pattern(r"(int\[\] STRING_IDS = \{[^}]+\n)([^}]+\};)"), replace = "${1}        R.string.contextmenu_copy_clean_link, // Item.COPY_CLEAN_LINK\n${2}")
