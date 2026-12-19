#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Runs `cargo build` from a response file (see `gn_run_rsp.py`), copies the
package's `cdylib` `.wasm` to `--output`, so GN doesn't need the crate name, and
turns cargo's dep-info into `--depfile`, failing if it lists a file missing from
`--inputs`."""

import argparse
import json
import os
import pathlib
import shutil
import subprocess
import sys

sys.path.append(str(pathlib.Path(__file__).resolve().parents[2] / 'script'))

from brave_chromium_utils import sys_path

with sys_path('//build'), sys_path('//brave/build'):
    import action_helpers
    import gn_run_rsp


def write_depfile(cargo_depfile, depfile, output, inputs):
    with open(cargo_depfile, encoding='utf-8') as f:
        _, deps = f.read().split(': ', 1)
    deps = [os.path.relpath(dep).replace('\\', '/') for dep in deps.split()]

    if missing := [dep for dep in deps if dep not in inputs]:
        print(
            '\n'.join(
                f'ERROR: {dep} is used by cargo but not listed in GN inputs!'
                for dep in missing
            ),
            file=sys.stderr,
        )
        sys.exit(1)

    action_helpers.write_depfile(depfile, output, deps)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('response_file')
    parser.add_argument('--depfile', required=True)
    parser.add_argument('--output', required=True)
    parser.add_argument('--inputs', nargs='*', default=[])
    args = parser.parse_args()

    env, cmd = gn_run_rsp.read_response_file(args.response_file)

    result = subprocess.run(
        cmd + ['--message-format=json-render-diagnostics'],
        env=env,
        stdout=subprocess.PIPE,
        encoding='utf-8',
        check=False,
    )
    if result.returncode != 0:
        sys.exit(result.returncode)

    wasm_files = []
    for line in result.stdout.splitlines():
        message = json.loads(line)
        if (
            message.get('reason') == 'compiler-artifact'
            and 'cdylib' in message['target']['kind']
        ):
            wasm_files += [
                f for f in message['filenames'] if f.endswith('.wasm')
            ]

    if len(wasm_files) != 1:
        print(
            f'Expected one cdylib .wasm, found: {wasm_files}!',
            file=sys.stderr,
        )
        sys.exit(1)

    write_depfile(
        os.path.splitext(wasm_files[0])[0] + '.d',
        args.depfile,
        args.output,
        set(args.inputs),
    )
    shutil.copyfile(wasm_files[0], args.output)


if __name__ == '__main__':
    main()
