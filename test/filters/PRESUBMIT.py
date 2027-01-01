# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import brave_chromium_utils
import chromium_presubmit_overrides

with brave_chromium_utils.sys_path('//brave/tools/cr'):
    import test_filters

PRESUBMIT_VERSION = '2.0.0'


# Adds support for chromium_presubmit_config.json5 and some helpers.
def CheckToModifyInputApi(input_api, _output_api):
    chromium_presubmit_overrides.modify_input_api(input_api)
    return []


def CheckFilterFilesAreCanonical(input_api, output_api):
    """Every changed filter file is in the canonical form `test_filters.py`
    keeps: its entries sorted under the reasons for them."""

    def file_filter(f):
        return input_api.FilterSourceFile(f, files_to_check=(r'.+\.filter$',))

    items = []
    for f in input_api.AffectedSourceFiles(file_filter):
        name = input_api.os_path.relpath(
            f.AbsoluteLocalPath(), input_api.PresubmitLocalPath()
        ).replace(input_api.os_path.sep, '/')
        problems = test_filters.FilterFile.parse(
            name, input_api.ReadFile(f)
        ).problems
        items += [f'test/filters/{name}:{problem}' for problem in problems]

    if not items:
        return []
    return [
        output_api.PresubmitError(
            'Filter files are not in canonical form. Run '
            '`vpython3 tools/cr/test_filters.py format` for all but lines '
            'that are neither entries nor comments, and edit them with '
            '`vpython3 tools/cr/test_filters.py`.',
            items,
        )
    ]
