#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Runs `cargo build` from a response file (see `gn_run_rsp.py`), copies the
package's `cdylib` `.wasm` to `--output`, so GN doesn't need the crate name, and
turns cargo's dep-info into `--depfile`."""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys

sys.path.append(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import gn_run_rsp


def write_depfile(cargo_depfile, output, depfile):
    with open(cargo_depfile, 'r', encoding='utf-8') as f:
        _, deps = f.read().split(': ', 1)
    deps = [
        os.path.relpath(dep.replace('\\ ', ' ')).replace(' ', '\\ ')
        for dep in re.split(r'(?<!\\) ', deps.strip())
        if dep
    ]
    with open(depfile, 'w', encoding='utf-8') as f:
        f.write(f'{output}: {" ".join(deps)}\n')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('response_file')
    parser.add_argument('--output', required=True)
    parser.add_argument('--depfile', required=True)
    args = parser.parse_args()

    env, cmd = gn_run_rsp.read_response_file(args.response_file)
    manifest_path = os.path.realpath(cmd[cmd.index('--manifest-path') + 1])

    result = subprocess.run(
        cmd + ['--message-format=json-render-diagnostics'],
        env=env,
        stdout=subprocess.PIPE,
        text=True,
        check=False,
    )
    if result.returncode != 0:
        sys.exit(result.returncode)

    wasm_files = []
    for line in result.stdout.splitlines():
        message = json.loads(line)
        if (
            message.get('reason') == 'compiler-artifact'
            and os.path.realpath(message['manifest_path']) == manifest_path
            and 'cdylib' in message['target']['kind']
        ):
            wasm_files += [
                f for f in message['filenames'] if f.endswith('.wasm')
            ]

    if len(wasm_files) != 1:
        print(
            f'Expected one cdylib .wasm for {manifest_path}, '
            f'found: {wasm_files}',
            file=sys.stderr,
        )
        sys.exit(1)

    shutil.copyfile(wasm_files[0], args.output)
    write_depfile(
        os.path.splitext(wasm_files[0])[0] + '.d', args.output, args.depfile
    )


if __name__ == '__main__':
    main()
