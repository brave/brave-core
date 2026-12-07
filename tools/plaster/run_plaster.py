#!/usr/bin/env python3
#
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Builds and runs the plaster prototype, the crate in this directory.

Arguments other than its own are passed to plaster, e.g.
`brave/tools/plaster/run_plaster.py help cxx.function`. It builds with Chromium's
Rust toolchain, its target and cargo home directories under `out/plaster`, as
`tools/crates/run_gnrt.py` builds gnrt.
"""

import argparse
import sys
from pathlib import Path

CHROMIUM_SRC = Path(__file__).resolve().parents[3]
PLASTER_MANIFEST = Path(__file__).resolve().parent / 'Cargo.toml'

sys.path.append(str(CHROMIUM_SRC / 'tools' / 'crates'))
# pylint: disable=wrong-import-position
from run_cargo import DEFAULT_SYSROOT, RunCargo  # noqa: E402


def run_plaster(
    rust_sysroot: Path, out_dir: Path, plaster_args: list[str]
) -> int:
    """Builds plaster in release mode under `out_dir` and runs it with
    `plaster_args`, returning its exit code."""
    target_dir = out_dir.resolve() / 'target'
    cargo_args = [
        '--locked',
        'run',
        '--release',
        '--manifest-path',
        str(PLASTER_MANIFEST),
        '--target-dir',
        str(target_dir),
        '--',
    ] + plaster_args
    return RunCargo(rust_sysroot, str(target_dir / 'cargo_home'), cargo_args)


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
    args, plaster_args = parser.parse_known_args()
    return run_plaster(args.rust_sysroot, args.out_dir, plaster_args)


if __name__ == '__main__':
    sys.exit(main())
