#!/usr/bin/env vpython3
# Copyright (c) 2025 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# update.py vendors the deps of a Rust workspace (default: `wasm`).
# Run this script via npm run update_wasm_resources
# whenever you need to add a new workspace member,
# or bump the version of an existing member's deps.

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import toml

import brave_chromium_utils

PRESERVE_PATTERNS = [
    'vendor/.clang-format',
    'vendor/*/README.chromium',
]

CLEANUP_PATTERNS = [
    'vendor/**/*.a',
    'vendor/**/*.dll',
    'vendor/**/*.o',
    'vendor/**/*.wasm',
]


def back_up_files(patterns):
    backed_up_files = {}
    for pattern in patterns:
        for path in Path().glob(pattern):
            print(f'Backing up: {path}')
            backed_up_files[str(path)] = path.read_text(encoding='utf-8')
    return backed_up_files


def restore_files(backed_up_files):
    for path_str, content in backed_up_files.items():
        path = Path(path_str)
        print(f'Restoring: {path}')
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write(content)


def clean_up_files(patterns):
    for pattern in patterns:
        for path in Path().glob(pattern):
            print(f'Removing: {path}')
            path.unlink()


def make_config_toml(member):
    """Build a cargo config that points to the shared vendor dir."""
    vendor_rel = os.path.relpath('vendor', member)
    vendor_rel = vendor_rel.replace(os.sep, '/')
    return {
        'source': {
            'crates-io': {'replace-with': 'vendored-sources'},
            'vendored-sources': {'directory': vendor_rel},
        }
    }


with brave_chromium_utils.sys_path('//tools/rust'):
    import update_rust

    CARGO = os.path.join(
        update_rust.RUST_TOOLCHAIN_OUT_DIR,
        'bin',
        'cargo' + ('.exe' if sys.platform == 'win32' else ''),
    )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument(
        'workspace',
        nargs='?',
        default=os.path.dirname(os.path.realpath(__file__)),
        help='Cargo workspace directory to vendor (default: this directory).',
    )
    os.chdir(parser.parse_args().workspace)

    members = toml.load('Cargo.toml')['workspace']['members']

    preserve = [f'{m}/.cargo/config.toml' for m in members] + PRESERVE_PATTERNS
    backed_up_files = back_up_files(preserve)

    shutil.rmtree('vendor', ignore_errors=True)
    for member in members:
        Path(f'{member}/.cargo/config.toml').unlink(missing_ok=True)

    subprocess.run([CARGO, 'vendor'], check=True)
    for member in members:
        Path(f'{member}/.cargo').mkdir(exist_ok=True)
        with open(Path(f'{member}/.cargo/config.toml'), 'w') as f:
            toml.dump(make_config_toml(member), f)

    restore_files(backed_up_files)
    clean_up_files(CLEANUP_PATTERNS)


if __name__ == '__main__':
    main()
