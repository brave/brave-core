# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

py.function(
    "_OptimizeWithR8",
    # Never pass --map-id-template to R8.
    #
    # Upstream added the flag in
    # https://github.com/chromium/chromium/commit/278cce40eb2c6ee4c04ab40febb120e563186e7e
    # to stamp a `pg_map_id` comment carrying the apk package name at the top
    # of the .mapping file. Dropping the flag and its template argument omits
    # that comment, so the package check on the mapping file does not apply.
    # --source-file-template is left in place.
    py.assignment("cmd", where_element = "'--map-id-template'", remove_element = [
        "'--map-id-template'",
        "f'{options.source_file} ({options.package_name})'",
    ]),
)
