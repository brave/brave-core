# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Presubmit script for changes affecting tools/plaster/

Runs the Python tests of the launcher, and the Rust tests of the engine.

See http://dev.chromium.org/developers/how-tos/depottools/presubmit-scripts
for more details about the presubmit API built into depot_tools.
"""

import chromium_presubmit_overrides
import os

PRESUBMIT_VERSION = '2.0.0'


# Adds support for chromium_presubmit_config.json5 and some helpers.
def CheckToModifyInputApi(input_api, _output_api):
    chromium_presubmit_overrides.modify_input_api(input_api)
    return []


def CheckPythonTests(input_api, output_api):
    """Runs the `*_test.py` files here when a change touches Python."""
    if not input_api.AffectedFiles(
        file_filter=lambda f: f.LocalPath().endswith('.py')
    ):
        return []
    script_dir = input_api.PresubmitLocalPath()
    tests = []
    for root, dirs, files in os.walk(script_dir):
        dirs[:] = [d for d in dirs if d not in ('__pycache__', 'target')]
        for name in sorted(files):
            if name.endswith('_test.py'):
                test_path = input_api.os_path.join(root, name)
                tests.append(
                    input_api.Command(
                        name=os.path.relpath(test_path, script_dir).replace(
                            os.sep, '/'
                        ),
                        cmd=[input_api.python3_executable, test_path],
                        kwargs={'cwd': root},
                        message=output_api.PresubmitError,
                    )
                )
    return input_api.RunTestsWithProgress(
        'CheckPythonTests', tests, clean_git_env=True
    )


def CheckRustTests(input_api, output_api):
    """Runs the engine's Rust tests when a change touches anything but the
    README: the sources, their tests and the generated reference, which a test
    checks is current."""
    if not input_api.AffectedFiles(
        file_filter=lambda f: not f.LocalPath().endswith('README.md')
    ):
        return []
    script_dir = input_api.PresubmitLocalPath()
    # `run_plaster.py --test` builds under `out/plaster` with Chromium's Rust
    # toolchain, as `run_plaster.py` does, so the build is shared. The first
    # build fetches the crates, which needs network access.
    tests = [
        input_api.Command(
            name='cargo test',
            cmd=[
                input_api.python3_executable,
                input_api.os_path.join(script_dir, 'run_plaster.py'),
                '--test',
            ],
            kwargs={'cwd': script_dir},
            message=output_api.PresubmitError,
        )
    ]
    return input_api.RunTestsWithProgress(
        'CheckRustTests', tests, clean_git_env=True
    )
