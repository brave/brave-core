#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import contextlib
import logging
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import setup


class SetupTest(unittest.TestCase):
    def setUp(self):
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        tmp = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        self.root = tmp / 'brave'
        self.home = tmp / 'home'
        self.home.mkdir()
        self.skills_src = self.root / 'agents' / 'skills'
        for name in ('alpha', 'beta'):
            (self.skills_src / name).mkdir(parents=True)
            (self.skills_src / name / 'SKILL.md').write_text(name)
        for patcher in (
            mock.patch.object(setup, '_BRAVE_SRC', self.root),
            mock.patch.object(setup, '_SKILLS_SRC', self.skills_src),
            mock.patch.object(setup, '_IS_WINDOWS', False),
            mock.patch.object(Path, 'home', return_value=self.home),
        ):
            patcher.start()
            self.addCleanup(patcher.stop)
        self.targets = [
            self.root / '.claude' / 'skills',
            self.root / '.agents' / 'skills',
        ]

    def test_link_creates_relative_links_in_both_targets(self):
        self.assertTrue(setup.link_skills(user=False))
        for target in self.targets:
            for name in ('alpha', 'beta'):
                dest = target / name
                self.assertTrue(dest.is_symlink())
                self.assertFalse(os.path.isabs(os.readlink(dest)))
                self.assertEqual(
                    dest.resolve(), (self.skills_src / name).resolve()
                )

    def test_second_link_is_silent(self):
        setup.link_skills(user=False)
        with self.assertNoLogs(level=logging.INFO):
            self.assertTrue(setup.link_skills(user=False))

    def test_user_link_targets_only_home_claude(self):
        self.assertTrue(setup.link_skills(user=True))
        self.assertTrue(
            (self.home / '.claude' / 'skills' / 'alpha').is_symlink()
        )
        self.assertFalse((self.home / '.agents').exists())
        self.assertFalse((self.root / '.agents').exists())

    def test_real_dir_in_agents_is_preserved(self):
        own = self.targets[1] / 'alpha'
        own.mkdir(parents=True)
        (own / 'SKILL.md').write_text('mine')
        (self.root / '.agents' / 'other.txt').write_text('keep')
        with self.assertLogs(level=logging.WARNING):
            setup.link_skills(user=False)
        setup.unlink_skills(user=False)
        self.assertEqual((own / 'SKILL.md').read_text(), 'mine')
        self.assertEqual(
            (self.root / '.agents' / 'other.txt').read_text(), 'keep'
        )
        self.assertFalse((self.targets[1] / 'beta').exists())

    def test_agents_aliasing_source_is_left_alone(self):
        (self.root / '.agents').symlink_to('agents')
        (self.skills_src / 'alpha' / '__pycache__').mkdir()
        with self.assertNoLogs(level=logging.WARNING):
            self.assertTrue(setup.link_skills(user=False))
        self.assertTrue(setup.unlink_skills(user=False))
        self.assertTrue((self.skills_src / 'alpha' / 'SKILL.md').exists())
        self.assertTrue((self.skills_src / 'alpha' / '__pycache__').exists())

    def test_unlink_removes_only_our_links(self):
        setup.link_skills(user=False)
        foreign = self.targets[1] / 'foreign'
        foreign.symlink_to(self.root)
        self.assertTrue(setup.unlink_skills(user=False))
        for target in self.targets:
            self.assertFalse((target / 'alpha').exists())
            self.assertFalse((target / 'beta').exists())
        self.assertTrue(foreign.is_symlink())

    def test_windows_replaces_only_marked_copies_outside_claude(self):
        with mock.patch.object(setup, '_IS_WINDOWS', True):
            own = self.targets[1] / 'alpha'
            own.mkdir(parents=True)
            (own / 'SKILL.md').write_text('mine')
            legacy = self.targets[0] / 'alpha'
            legacy.mkdir(parents=True)
            (legacy / 'SKILL.md').write_text('old copy')

            with self.assertLogs(level=logging.WARNING):
                setup.link_skills(user=False)
            self.assertEqual((own / 'SKILL.md').read_text(), 'mine')
            self.assertEqual((legacy / 'SKILL.md').read_text(), 'alpha')
            copy = self.targets[1] / 'beta'
            self.assertTrue((copy / setup._COPY_MARKER).exists())

            setup.unlink_skills(user=False)
            self.assertEqual((own / 'SKILL.md').read_text(), 'mine')
            self.assertFalse(legacy.exists())
            self.assertFalse(copy.exists())

    def test_windows_aliased_source_is_never_removed(self):
        (self.root / '.agents').symlink_to('agents')
        (self.root / '.claude').mkdir()
        self.targets[0].symlink_to('../agents/skills')
        with mock.patch.object(setup, '_IS_WINDOWS', True):
            self.assertTrue(setup.link_skills(user=False))
            self.assertTrue(setup.unlink_skills(user=False))
        self.assertTrue((self.skills_src / 'alpha' / 'SKILL.md').exists())

    def test_windows_copy_left_by_failed_refresh_is_retried(self):
        with mock.patch.object(setup, '_IS_WINDOWS', True):
            setup.link_skills(user=False)
            copy = self.targets[1] / 'alpha'
            locked = copy / 'locked'
            locked.mkdir()
            (locked / 'file').write_text('in use')
            locked.chmod(0o555)
            try:
                with self.assertLogs(level=logging.ERROR):
                    setup.link_skills(user=False)
            finally:
                locked.chmod(0o755)

            self.assertTrue(setup.link_skills(user=False))
            self.assertEqual((copy / 'SKILL.md').read_text(), 'alpha')
            self.assertFalse(locked.exists())


if __name__ == '__main__':
    unittest.main()
