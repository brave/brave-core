#!/usr/bin/env python3
#
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Builds and runs plaster, the Starlark plaster engine in this directory.

Arguments other than its own are passed to plaster, e.g.
`brave/tools/plaster/run_plaster.py help cxx.function`. It builds with
Chromium's Rust toolchain, its target and cargo home directories under
`out/plaster`, as `tools/crates/run_gnrt.py` builds gnrt.

With `--test`, it runs the crate's tests instead, with arguments other than its
own passed to `cargo test`: `brave/tools/plaster/run_plaster.py --test`.
"""

import argparse
import sys
from pathlib import Path

CHROMIUM_SRC = Path(__file__).resolve().parents[3]
PLASTER_MANIFEST = Path(__file__).resolve().parent / 'Cargo.toml'

sys.path.append(str(CHROMIUM_SRC / 'tools' / 'crates'))
# pylint: disable=wrong-import-position
from run_cargo import DEFAULT_SYSROOT, RunCargo  # noqa: E402


def run_cargo(
    rust_sysroot: Path, out_dir: Path, command: list[str], args: list[str]
) -> int:
    """Runs cargo's `command` on the crate, with its target and cargo home
    directories under `out_dir`, returning its exit code."""
    target_dir = out_dir.resolve() / 'target'
    cargo_args = [
        '--locked',
        *command,
        '--manifest-path',
        str(PLASTER_MANIFEST),
        '--target-dir',
        str(target_dir),
        *args,
    ]
    return RunCargo(rust_sysroot, str(target_dir / 'cargo_home'), cargo_args)


def run_plaster(
    rust_sysroot: Path, out_dir: Path, plaster_args: list[str]
) -> int:
    """Builds plaster in release mode under `out_dir` and runs it with
    `plaster_args`, returning its exit code."""
    return run_cargo(
        rust_sysroot, out_dir, ['run', '--release'], ['--', *plaster_args]
    )


def test_plaster(
    rust_sysroot: Path, out_dir: Path, cargo_test_args: list[str]
) -> int:
    """Runs the crate's tests under `out_dir`, with `cargo_test_args` passed to
    `cargo test`, returning its exit code."""
    return run_cargo(rust_sysroot, out_dir, ['test'], cargo_test_args)


def main() -> int:
    parser = argparse.ArgumentParser(description='build and run plaster')
    parser.add_argument(
        '--rust-sysroot',
        default=DEFAULT_SYSROOT,
        type=Path,
        help='use cargo and rustc from here',
    )
    parser.add_argument(
        '--out-dir',
        default=CHROMIUM_SRC / 'out' / 'plaster',
        type=Path,
        help='put the target and cargo home directories here',
    )
    parser.add_argument(
        '--test',
        action='store_true',
        help="run the crate's tests, with other arguments passed to cargo",
    )
    args, passed = parser.parse_known_args()
    if args.test:
        return test_plaster(args.rust_sysroot, args.out_dir, passed)
    return run_plaster(args.rust_sysroot, args.out_dir, passed)


if __name__ == '__main__':
    sys.exit(main())
