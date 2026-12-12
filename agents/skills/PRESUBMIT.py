# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

PRESUBMIT_VERSION = '2.0.0'


def CheckSkillMetadata(input_api, output_api):
    if not input_api.HasAffectedFiles(extensions=('.md', '.yaml', '.py')):
        return []

    test = input_api.Command(
        name='Check skill frontmatter and invocation policy',
        cmd=[input_api.python3_executable, 'invocation_policy_test.py'],
        kwargs={'cwd': input_api.PresubmitLocalPath()},
        message=output_api.PresubmitError,
    )
    return input_api.RunTests([test])
