#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Runs `wasm-bindgen` into `--out-dir`, then `wasm-opt` on its `.wasm` in
place.

The two run together so that inline JS snippets land next to the JS glue that
imports them. With separate steps, `wasm-bindgen` would have to write elsewhere,
and a copy step would have to track the files in `snippets/`, whose names GN
can't know. The other ways to split them don't work either: both steps would
produce `index_bg.wasm`, which GN doesn't allow, or `wasm-opt` would have to
modify `wasm-bindgen`'s output in place as its own step. That step would rerun
alone when only `wasm-opt` changes, optimizing already optimized output, and
`-O` isn't idempotent, so incremental builds would differ from clean ones."""

import argparse
import os
import shutil
import subprocess
import sys

OUT_NAME = 'index'


def run(cmd):
    returncode = subprocess.call(cmd)
    if returncode != 0:
        sys.exit(returncode)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--wasm-bindgen', required=True)
    parser.add_argument('--wasm-opt', required=True)
    parser.add_argument('--input', required=True)
    parser.add_argument('--out-dir', required=True)
    args = parser.parse_args()

    shutil.rmtree(os.path.join(args.out_dir, 'snippets'), ignore_errors=True)
    run(
        [
            os.path.abspath(args.wasm_bindgen),
            args.input,
            '--out-dir',
            args.out_dir,
            '--typescript',
            '--target',
            'bundler',
            '--out-name',
            OUT_NAME,
        ]
    )

    pkg_wasm_file = os.path.join(args.out_dir, f'{OUT_NAME}_bg.wasm')
    run(
        [
            os.path.abspath(args.wasm_opt),
            pkg_wasm_file,
            '-o',
            pkg_wasm_file,
            '-O',
        ]
    )


if __name__ == '__main__':
    main()
