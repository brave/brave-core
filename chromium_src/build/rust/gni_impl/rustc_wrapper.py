# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import re
import subprocess
import sys
import time

import override_utils

# On Windows, a third-party process (indexer, filesystem minifilter, EDR, etc.)
# may briefly open rustc's freshly created `.temp-archive` directory without
# FILE_SHARE_DELETE, causing archive creation to fail with
# ERROR_SHARING_VIOLATION (os error 32). Retry transiently.
_SHARING_VIOLATION_RE = re.compile(rb'\(os error 32\)')
_MAX_ATTEMPTS = 3
_RETRY_DELAY_SECONDS = 5


def _run_with_sharing_violation_retry(original_run, *args, **kwargs):
    if (
        kwargs.get('stdout') is not None
        or kwargs.get('stderr') is not None
        or kwargs.get('capture_output')
    ):
        return original_run(*args, **kwargs)

    run_kwargs = dict(kwargs, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    for attempt in range(1, _MAX_ATTEMPTS + 1):
        result = original_run(*args, **run_kwargs)
        sys.stdout.buffer.write(result.stdout)
        sys.stdout.flush()
        sys.stderr.buffer.write(result.stderr)
        sys.stderr.flush()

        if result.returncode == 0 or not _SHARING_VIOLATION_RE.search(
            result.stdout + result.stderr
        ):
            break
        if attempt < _MAX_ATTEMPTS:
            print(
                f'rustc_wrapper.py: sharing violation (os error 32) detected, '
                f'retrying in {_RETRY_DELAY_SECONDS}s '
                f'(attempt {attempt + 1}/{_MAX_ATTEMPTS})',
                file=sys.stderr,
                flush=True,
            )
            time.sleep(_RETRY_DELAY_SECONDS)
        else:
            print(
                f'rustc_wrapper.py: sharing violation (os error 32) persisted '
                f'after {_MAX_ATTEMPTS} attempts, giving up',
                file=sys.stderr,
                flush=True,
            )

    return result


@override_utils.override_function(globals())
def main(original_function):
    with override_utils.override_scope_function(
        subprocess,
        _run_with_sharing_violation_retry,
        name='run',
        condition=sys.platform == 'win32',
    ):
        return original_function()
