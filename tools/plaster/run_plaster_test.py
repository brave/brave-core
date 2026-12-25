#!/usr/bin/env python3
#
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests for run_plaster.py: the cargo commands it builds."""

import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import run_plaster


class RunPlasterTest(unittest.TestCase):
    def setUp(self):
        self.out_dir = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.out_dir)
        self.target_dir = self.out_dir.resolve() / 'target'
        self.sysroot = Path('/rust-sysroot')
        self.cargo = self.enterContext(
            mock.patch.object(run_plaster, 'RunCargo', return_value=0)
        )

    def cargo_call(self) -> tuple[Path, str, list[str]]:
        """The sysroot, cargo home and arguments cargo was run with."""
        self.cargo.assert_called_once()
        return self.cargo.call_args.args

    def test_run_builds_in_release_mode_and_passes_arguments_on(self):
        run_plaster.run_plaster(
            self.sysroot, self.out_dir, ['help', 'cxx.function']
        )
        sysroot, home, args = self.cargo_call()
        self.assertEqual(sysroot, self.sysroot)
        self.assertEqual(home, str(self.target_dir / 'cargo_home'))
        self.assertEqual(
            args,
            [
                '--locked',
                'run',
                '--release',
                '--manifest-path',
                str(run_plaster.PLASTER_MANIFEST),
                '--target-dir',
                str(self.target_dir),
                '--',
                'help',
                'cxx.function',
            ],
        )

    def test_test_runs_cargo_test_with_the_arguments_given(self):
        run_plaster.test_plaster(self.sysroot, self.out_dir, ['--lib', 'help'])
        _, _, args = self.cargo_call()
        self.assertEqual(
            args,
            [
                '--locked',
                'test',
                '--manifest-path',
                str(run_plaster.PLASTER_MANIFEST),
                '--target-dir',
                str(self.target_dir),
                '--lib',
                'help',
            ],
        )

    def test_the_exit_code_is_cargos(self):
        self.cargo.return_value = 101
        self.assertEqual(
            run_plaster.run_plaster(self.sysroot, self.out_dir, []), 101
        )

    def test_main_passes_other_arguments_to_plaster(self):
        argv = ['run_plaster.py', '--out-dir', str(self.out_dir), 'try', 'a']
        with mock.patch.object(sys, 'argv', argv):
            self.assertEqual(run_plaster.main(), 0)
        _, _, args = self.cargo_call()
        self.assertEqual(args[-3:], ['--', 'try', 'a'])

    def test_main_with_test_runs_the_crates_tests(self):
        argv = ['run_plaster.py', '--out-dir', str(self.out_dir), '--test']
        with mock.patch.object(sys, 'argv', argv):
            run_plaster.main()
        _, _, args = self.cargo_call()
        self.assertEqual(args[:2], ['--locked', 'test'])

    def test_the_manifest_is_the_crates(self):
        self.assertTrue(run_plaster.PLASTER_MANIFEST.is_file())
        self.assertEqual(run_plaster.PLASTER_MANIFEST.name, 'Cargo.toml')


if __name__ == '__main__':
    unittest.main()
