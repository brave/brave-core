#!/usr/bin/env python3
# Copyright (c) 2025 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""
Helper script for GN to run an arbitrary binary with environment variables from
a response file.

Run with:
  python3 gn_run_rsp.py <file.rsp>

Example response file:
  PATH=./ wasm-pack build
"""

import os
import re
import subprocess
import shlex
import sys
import time

# On Windows, a third-party process (indexer, filesystem minifilter, EDR, etc.)
# may briefly open a freshly created file or directory without
# FILE_SHARE_DELETE. Tools like rustc then fail to remove their temporary
# directories with ERROR_SHARING_VIOLATION, e.g.:
#   error: failed to build archive at `...rlib`: failed to remove temporary
#   directory: The process cannot access the file because it is being used by
#   another process. (os error 32) at path "...\.tmpI4gjQx.temp-archive"
# Such failures are transient, so the command is retried when it happens.
_SHARING_VIOLATION_RE = re.compile(rb'\(os error 32\)')
_MAX_ATTEMPTS = 3
_RETRY_DELAY_SECONDS = 5


def _run(args, env):
    """Runs the command, forwarding its output, and returns the exit code."""
    if sys.platform != 'win32':
        return subprocess.call(args, env=env)

    for attempt in range(1, _MAX_ATTEMPTS + 1):
        result = subprocess.run(
            args,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=False,
        )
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
                f'gn_run_rsp.py: sharing violation (os error 32) detected, '
                f'retrying in {_RETRY_DELAY_SECONDS}s '
                f'(attempt {attempt + 1}/{_MAX_ATTEMPTS})',
                file=sys.stderr,
                flush=True,
            )
            time.sleep(_RETRY_DELAY_SECONDS)
        else:
            print(
                f'gn_run_rsp.py: sharing violation (os error 32) persisted '
                f'after {_MAX_ATTEMPTS} attempts, giving up',
                file=sys.stderr,
                flush=True,
            )

    return result.returncode


# Paths prefixed with abs@ will be converted to absolute paths.
def maybe_abspath(value):
    entries = value.split(os.pathsep)
    for index, entry in enumerate(entries):
        prefix, marker, path = entry.partition('abs@')
        if marker:
            entries[index] = prefix + os.path.abspath(path)

    return os.pathsep.join(entries)


def main():
    if len(sys.argv) < 2:
        print('Usage: python3 gn_run_rsp.py <file.rsp>', file=sys.stderr)
        sys.exit(1)

    response_file = sys.argv[1]
    try:
        with open(response_file, 'r', encoding='utf-8') as f:
            content = f.read()
    except IOError as e:
        print(
            f'Error reading response file {response_file}: {e}', file=sys.stderr
        )
        sys.exit(1)

    args = shlex.split(content)

    # Resolve any abs@ paths
    for index, arg in enumerate(args):
        args[index] = maybe_abspath(arg)

    # Parse environment variables from command line arguments.
    env_vars = {}
    for arg in args:
        if '=' in arg:
            name, value = arg.split('=', 1)
            env_vars[name] = value
        else:
            break

    # Ensure the command contains a path (absolute or relative)
    cmd = args[len(env_vars)]
    if os.path.basename(cmd) == cmd:
        print(f'The command to run must have a path: {cmd}', file=sys.stderr)
        sys.exit(1)

    # The rest of the arguments are passed directly to the executable.
    args = args[len(env_vars) :]

    # Always prepend PATH if set
    if env_vars.get('PATH') is not None:
        env_vars['PATH'] = env_vars['PATH'] + os.pathsep + os.getenv('PATH')

    env = os.environ.copy()
    env.update(env_vars)

    ret = _run(args, env)
    if ret != 0:
        if ret <= -100:
            # Windows error codes such as 0xC0000005 and 0xC0000409 are much
            # easier to recognize and differentiate in hex. In order to print
            # them as unsigned hex we need to add 4 Gig to them.
            print(
                '%s failed with exit code 0x%08X'
                % (response_file, ret + (1 << 32))
            )
        else:
            print('%s failed with exit code %d' % (response_file, ret))
    sys.exit(ret)


if __name__ == '__main__':
    main()
