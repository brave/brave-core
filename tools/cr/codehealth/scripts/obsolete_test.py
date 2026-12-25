#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests for obsolete.py."""

from __future__ import annotations

from collections.abc import Iterator
from dataclasses import dataclass, field
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

import obsolete
from obsolete import (
    CitedBugs,
    Git,
    LiftOverrides,
    PatchAdoptions,
    RangeCommit,
    RemovedNames,
    ShadowedTests,
    TestFilters,
    TestIndex,
)
import test_filters  # noqa: E402  -- after obsolete's _boot


def _git_env() -> dict[str, str]:
    """Isolates git from the user's config, e.g. `tag.gpgsign` opening an
    editor that hangs the test."""
    return {
        **os.environ,
        'GIT_CONFIG_GLOBAL': os.devnull,
        'GIT_CONFIG_NOSYSTEM': '1',
    }


def _git(cwd: Path, *args: str) -> None:
    subprocess.run(
        ['git', '-C', str(cwd), '-c', 'user.name=t', '-c', 'user.email=t@t']
        + list(args),
        check=True,
        capture_output=True,
        env=_git_env(),
    )


class FakeGit:
    """Files by `(ref, path)`; `ref` None is the working tree."""

    def __init__(
        self,
        files: dict[tuple[str | None, str], str] | None = None,
        ref: str | None = None,
        grep: list[tuple[str, str, str]] | None = None,
        log: str = '',
    ):
        self.files_at = files or {}
        self.ref = ref
        self._grep = grep or []
        self._log = log

    def files(self, *paths: str) -> list[str]:
        return sorted(
            p
            for (ref, p) in self.files_at
            if ref is None and p.startswith(paths)
        )

    def show(self, path: str, ref: str | None = None) -> str | None:
        return self.files_at.get((ref, path))

    def grep_lines(
        self, *args: str, paths: tuple[str, ...] = ()
    ) -> Iterator[tuple[str, str, str]]:
        del args, paths  # The fake's lines are fixed.
        yield from self._grep

    def run(self, *args: str, stdin: str | None = None) -> str:
        del args, stdin  # The fake's output is fixed.
        return self._log


@dataclass
class FakeRange:
    """A `Range` over fakes, at the tags `old` and `new`."""

    brave: FakeGit = field(default_factory=FakeGit)
    chromium: FakeGit = field(default_factory=FakeGit)
    range_commits: list[RangeCommit] = field(default_factory=list)
    debt: bool = False
    old: str = 'old'
    new: str = 'new'

    def commits(self) -> list[RangeCommit]:
        return list(self.range_commits)


class CitedBugsTest(unittest.TestCase):
    def setUp(self) -> None:
        self.generated = self.enterContext(
            mock.patch('obsolete.generated_strings', return_value=frozenset())
        )

    def test_regenerated_strings_are_not_citations(self) -> None:
        self.generated.return_value = frozenset({'app/generated_resources.grd'})
        brave = FakeGit(
            grep=[
                (
                    'app/generated_resources.grd',
                    '7',
                    '<!-- crbug.com/1234567 -->',
                ),
                ('app/brave_generated_resources.grd', '3', 'crbug.com/2222222'),
            ]
        )
        commits = [RangeCommit('1' * 40, 'Fix', ['Fixed: 1234567, 2222222'])]
        lines = CitedBugs(FakeRange(brave, range_commits=commits)).run()
        self.assertEqual(
            [
                'crbug 2222222  brave: app/brave_generated_resources.grd:3',
                f'    Fixed        {"1" * 12} Fix',
                '1 cited ids named in the range',
            ],
            lines,
        )

    def test_named(self):
        commit = RangeCommit(
            'a' * 40,
            's',
            [
                'Bug: 1234567, chromium:7654321, b:9999999',
                'Fixed: https://crbug.com/2222222',
                '> Bug: 3333333',
                'Mentions https://chromium-review.googlesource.com/'
                'c/chromium/src/+/111111',
                '> Reviewed-on: https://chromium-review.googlesource.com/'
                'c/chromium/src/+/222222',
                'Reviewed-on: https://chromium-review.googlesource.com/'
                'c/chromium/src/+/333333',
            ],
        )
        self.assertEqual(
            [
                ('crbug', '1234567', 'Bug'),
                ('crbug', '7654321', 'Bug'),
                ('crbug', '2222222', 'Fixed'),
                ('crbug', '3333333', 'quoted Bug'),
                ('CL', '222222', 'quoted CL'),
                ('CL', '333333', 'Reviewed-on'),
            ],
            list(CitedBugs(None).named(commit)),
        )

    def test_run(self):
        brave = FakeGit(
            grep=[
                ('chromium_src/a.cc', '3', '// https://crbug.com/1234567'),
                ('patches/b.patch', '9', ' // crbug.com/5555555 (context)'),
                ('patches/b.patch', '10', '+// crbug.com/2222222'),
            ],
            log='@@@ abc Brave fix\nhttps://crrev.com/c/333333\n'
            'https://issues.chromium.org/issues/4444444\n',
        )
        commits = [
            RangeCommit('1' * 40, 'Fix it', ['Fixed: 1234567']),
            RangeCommit('2' * 40, 'Revert "Fix it"', ['> Fixed: 1234567']),
            RangeCommit('3' * 40, 'Land', ['Bug: 4444444, 5555555']),
            RangeCommit(
                '4' * 40,
                'Own CL',
                [
                    'Reviewed-on: https://chromium-review.googlesource.com/'
                    'c/chromium/src/+/333333'
                ],
            ),
        ]
        lines = CitedBugs(FakeRange(brave, range_commits=commits)).run()
        self.assertEqual(
            [
                'crbug 1234567  brave: chromium_src/a.cc:3',
                f'    Fixed        {"1" * 12} Fix it (reverted in range)',
                f'    quoted Fixed {"2" * 12} Revert "Fix it"',
                'crbug 4444444  brave: commit abc Brave fix',
                f'    Bug          {"3" * 12} Land',
                '2 cited ids named in the range',
            ],
            lines,
        )

    def test_quoted_culprit_messages_are_not_citations(self) -> None:
        brave = FakeGit(
            log='@@@ abc [cr159] Follow a rename\n'
            'Chromium changes:\n'
            'commit 1111111111111111111111111111111111111111\n'
            '    Rename it\n'
            '    Bug: https://crbug.com/1234567\n'
        )
        commits = [RangeCommit('1' * 40, 'Rename it', ['Bug: 1234567'])]
        lines = CitedBugs(FakeRange(brave, range_commits=commits)).run()
        self.assertEqual(['0 cited ids named in the range'], lines)

    def test_umbrella_bugs_are_skipped(self):
        brave = FakeGit(grep=[('a.cc', '1', 'crbug.com/1234567')])
        commits = [
            RangeCommit(str(i) * 40, f'c{i}', ['Bug: 1234567'])
            for i in range(CitedBugs.UMBRELLA + 1)
        ]
        lines = CitedBugs(FakeRange(brave, range_commits=commits)).run()
        self.assertEqual(
            [
                'Umbrella bugs, skipped: 1234567 (6 commits)',
                '0 cited ids named in the range',
            ],
            lines,
        )


class PatchAdoptionsTest(unittest.TestCase):
    _PATCH = (
        'diff --git a/a/x.cc b/a/x.cc\n'
        'index 1..2 100644\n'
        '--- a/a/x.cc\n'
        '+++ b/a/x.cc\n'
        '@@ -1,2 +1,3 @@\n'
        ' context();\n'
        '+UpstreamAddsThisLine(argument);\n'
        '+BraveOnlyLine(argument_two);\n'
        '+}\n'
        'diff --git a/a/y.cc b/a/y.cc\n'
        '+AlreadyThereAtBothTags(arg);\n'
        '-MovedLineInsideTheHunk(arg);\n'
        '+MovedLineInsideTheHunk(arg);\n'
        'diff --git a/a/z.cc b/a/z.cc\n'
        '+AlsoThereAtBothTags(arg);\n'
        '+  BRAVE_Z_HOOK(arg);\n'
    )

    _CHROMIUM = {
        ('old', 'a/x.cc'): 'context();\n',
        ('new', 'a/x.cc'): 'context();\n  UpstreamAddsThisLine(argument);\n',
        ('old', 'a/y.cc'): 'AlreadyThereAtBothTags(arg);\n',
        ('new', 'a/y.cc'): 'AlreadyThereAtBothTags(arg);\n',
        ('old', 'a/z.cc'): 'AlsoThereAtBothTags(arg);\n',
        ('new', 'a/z.cc'): 'AlsoThereAtBothTags(arg);\n',
    }

    def test_run(self):
        """A patch that also adds a line naming Brave (`a/z.cc`) still does
        something, even when upstream has its other lines."""
        brave = FakeGit({(None, 'patches/a.patch'): self._PATCH})
        self.assertEqual(
            [
                'adopted (0 -> 1)\tpatches/a.patch\ta/x.cc\t'
                '+UpstreamAddsThisLine(argument);',
                '0 patched files outside chromium/src skipped',
                '1 patched files already upstream',
                '    (list them with --debt)',
            ],
            PatchAdoptions(FakeRange(brave, FakeGit(self._CHROMIUM))).run(),
        )

    def test_already_upstream_is_listed_with_debt(self):
        brave = FakeGit({(None, 'patches/a.patch'): self._PATCH})
        lines = PatchAdoptions(
            FakeRange(brave, FakeGit(self._CHROMIUM), debt=True)
        ).run()
        self.assertEqual(
            [
                '1 patched files already upstream',
                'already upstream\tpatches/a.patch\ta/y.cc\t'
                'all 1 added lines, e.g. +AlreadyThereAtBothTags(arg);',
            ],
            lines[-2:],
        )

    def test_a_moved_file_is_read_at_its_old_path(self):
        """A patch that moved with its file had its lines before the range,
        under the file's old path."""
        brave = FakeGit(
            {
                (
                    None,
                    'patches/a.patch',
                ): 'diff --git a/new/x.cc b/new/x.cc\n+Lines(argument);\n'
            }
        )
        chromium = FakeGit(
            {
                ('old', 'old/x.cc'): 'Lines(argument);\n',
                ('new', 'new/x.cc'): 'Lines(argument);\nLines(argument);\n',
            },
            log='R100\told/x.cc\tnew/x.cc\n',
        )
        self.assertEqual(
            [
                'adopted (1 -> 2)\tpatches/a.patch\tnew/x.cc\t'
                '+Lines(argument);',
                '0 patched files outside chromium/src skipped',
                '1 patched files already upstream',
                '    (list them with --debt)',
            ],
            PatchAdoptions(FakeRange(brave, chromium)).run(),
        )
        chromium.files_at[('new', 'new/x.cc')] = 'Lines(argument);\n'
        self.assertEqual(
            [
                '0 patched files outside chromium/src skipped',
                '1 patched files already upstream',
                '    (list them with --debt)',
            ],
            PatchAdoptions(FakeRange(brave, chromium)).run(),
        )

    def test_subdirectories_and_missing_files(self):
        brave = FakeGit(
            {
                (
                    None,
                    'patches/v8/a.patch',
                ): 'diff --git a/b.cc b/b.cc\n+Lines(x, y);\n'
            }
        )
        self.assertEqual(
            [
                '1 patched files outside chromium/src skipped',
                '0 patched files already upstream',
            ],
            PatchAdoptions(FakeRange(brave)).run(),
        )


_OLD_TESTS = """\
TEST_F(FooTest, Renamed) {
IN_PROC_BROWSER_TEST_F(MAYBE_BarTest,
                       Split) {
TEST_F(ParamTest, Becomes) {
TEST_P(LosesParam, Case) {
INSTANTIATE_TEST_SUITE_P(
    All,
    LosesParam,
TEST_F(FlakyTest, DISABLED_Flaky) {
TEST_F(OldSuite, PreloadedProductionPins) {
FRIEND_TEST_ALL_PREFIXES(FriendOnly, Test);
TEST_P(KeepsParam, Case) {
INSTANTIATE_TEST_SUITE_P(Captured, KeepsParam, testing::Values(1));
INSTANTIATE_TEST_SUITE_P(Kept, KeepsParam, testing::Values(1));
""".splitlines()

_NEW_TESTS = """\
TEST_F(FooTest, NewName) {
TEST_F(OtherTest, Renamed) {
IN_PROC_BROWSER_TEST_F(MAYBE_BarTest,
                       Split) {
TEST_P(ParamTest, Becomes) {
TEST_F(LosesParam, Case) {
TEST_F(FlakyTest, Flaky) {
TEST_F(OldSuite, PreloadedProductionPins) {
TEST_F(KeyPinningState, PreloadedProductionPins) {
TEST_P(KeepsParam, Case) {
INSTANTIATE_TEST_SUITE_P(Kept, KeepsParam, testing::Values(1));
""".splitlines()


class TestFiltersTest(unittest.TestCase):
    def setUp(self):
        self.filters = TestFilters(
            FakeRange(), TestIndex(_OLD_TESTS), TestIndex(_NEW_TESTS)
        )

    def _check(self, text: str) -> list[str]:
        return self.filters.check(test_filters.Entry.parse(text, 'f:1'))

    def test_index(self):
        index = TestIndex(_OLD_TESTS)
        self.assertEqual({('F', False)}, index.suites['BarTest']['Split'])
        self.assertEqual({('F', True)}, index.suites['FlakyTest']['Flaky'])
        self.assertEqual({'All'}, index.prefixes['LosesParam'])
        self.assertNotIn('FriendOnly', index.suites)

    def test_index_wrapper_macro_names_its_test_macro_first(self) -> None:
        index = TestIndex(
            [
                'TEST_WITH_SIGNED_IN_FROM_PRE(IN_PROC_BROWSER_TEST_P,',
                '                             RaceTest, Promo) {',
            ]
        )
        self.assertEqual({('P', False)}, index.suites['RaceTest']['Promo'])
        self.assertEqual({'browser'}, index.families['RaceTest'])
        self.assertNotIn('IN_PROC_BROWSER_TEST_P', index.suites)

    def test_index_matches_pre_entries(self) -> None:
        index = TestIndex(['IN_PROC_BROWSER_TEST_F(ToastTest, PRE_Overlap) {'])
        entry = test_filters.Entry.parse('-ToastTest.PRE_Overlap', 'f:1')
        self.assertEqual({'Overlap'}, set(index.matches(entry)))

    def test_index_split_instantiation_without_prefix(self) -> None:
        index = TestIndex(
            [
                'INSTANTIATE_TEST_SUITE_P(',
                '    ,',
                '    GlicApiActorTest,',
                '    testing::Values(1));',
            ]
        )
        self.assertEqual({''}, index.prefixes['GlicApiActorTest'])

    def test_index_at_a_tag(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / 'a_unittest.cc').write_text(
                'TEST_F(FooTest,\n       Bar) {}\nint TEST_ignored;\n',
                encoding='utf-8',
                newline='',
            )
            env = {
                'GIT_AUTHOR_NAME': 't',
                'GIT_AUTHOR_EMAIL': 't@t',
                'GIT_COMMITTER_NAME': 't',
                'GIT_COMMITTER_EMAIL': 't@t',
                'HOME': tmp,
                'PATH': '/usr/bin:/bin',
            }
            for args in (
                ['init', '-q'],
                ['add', '.'],
                ['commit', '-q', '-m', 'x'],
                ['tag', 't'],
            ):
                subprocess.run(['git', '-C', tmp, *args], check=True, env=env)
            index = TestIndex.at(Git(root), 't')
        self.assertEqual({('F', False)}, index.suites['FooTest']['Bar'])

    def test_entries_name_a_suite(self):
        brave = FakeGit(
            files={
                (None, 'test/filters/unit_tests.filter'): (
                    '# Why.\n-All/Suite.Test/0 # note\n-*.Test\n-*Glic*\n'
                ),
                (None, 'test/filters/README.md'): '-Not.AFilter\n',
            }
        )
        filters = TestFilters(
            FakeRange(brave=brave), TestIndex(_OLD_TESTS), TestIndex(_NEW_TESTS)
        )
        self.assertEqual(
            [('test/filters/unit_tests.filter:2', 'Suite', 'Test', True)],
            [(e.where, e.suite, e.test, e.prefixed) for e in filters.entries()],
        )
        self.assertEqual(
            ['Suite', '*'],
            [e.suite for e in filters.entries(wildcards=True)],
        )

    def test_checks(self):
        self.assertEqual(
            ['gone in range; now in OtherTest'], self._check('-FooTest.Renamed')
        )
        self.assertEqual([], self._check('-BarTest.Split'))
        self.assertEqual(
            ['became TEST_P: the filter no longer applies'],
            self._check('-ParamTest.Becomes'),
        )
        self.assertEqual(
            ['became TEST_F: the prefixed entry matches nothing'],
            self._check('-All/LosesParam.Case/0'),
        )
        # An empty instantiation prefix leaves only the parameter suffix.
        self.assertEqual(
            ['became TEST_F: the parameter suffix matches nothing'],
            self._check('-LosesParam.Case/WithSyncToSignin'),
        )
        self.assertEqual([], self._check('-LosesParam.Case'))
        # The suite stays parameterized, but loses one instantiation.
        self.assertEqual(
            ['instantiation Captured gone in range'],
            self._check('-Captured/KeepsParam.Case/*'),
        )
        self.assertEqual([], self._check('-Kept/KeepsParam.Case/*'))
        self.assertEqual(
            ['DISABLED_ dropped upstream'], self._check('-FlakyTest.Flaky')
        )
        self.assertEqual(
            ['copied into new KeyPinningState'],
            self._check('-OldSuite.PreloadedProductionPins'),
        )
        self.assertEqual(
            ['matches nothing at either tag'], self._check('-Gone.Test')
        )
        self.assertEqual([], self._check('-FooTest.*'))

    def test_copies_only_into_suites_the_filters_binary_can_hold(self):
        filters = TestFilters(
            FakeRange(),
            TestIndex(['IN_PROC_BROWSER_TEST_F(GlicTest, AccountMismatch) {']),
            TestIndex(
                [
                    'IN_PROC_BROWSER_TEST_F(GlicTest, AccountMismatch) {',
                    'TEST(DrivePickerUtilTest, AccountMismatch) {',
                    'IN_PROC_BROWSER_TEST_F(GlicNewTest, AccountMismatch) {',
                ]
            ),
        )

        def check(where: str) -> list[str]:
            return filters.check(
                test_filters.Entry.parse('-GlicTest.AccountMismatch', where)
            )

        self.assertEqual(
            ['copied into new GlicNewTest'],
            check('test/filters/browser_tests.filter:1'),
        )
        self.assertEqual(
            ['copied into new DrivePickerUtilTest'],
            check('test/filters/unit_tests.filter:1'),
        )
        self.assertEqual(
            ['copied into new DrivePickerUtilTest, GlicNewTest'], check('f:1')
        )

    def test_names_many_suites_define_are_not_followed_into_copies(self):
        shared = [
            f'IN_PROC_BROWSER_TEST_F(Dialog{i}Test, InvokeUi_default) {{'
            for i in range(5)
        ]
        filters = TestFilters(
            FakeRange(),
            TestIndex(shared),
            TestIndex(
                shared
                + ['IN_PROC_BROWSER_TEST_F(NewDialogTest, InvokeUi_default) {']
            ),
        )
        self.assertEqual(
            [],
            filters.check(
                test_filters.Entry.parse(
                    '-Dialog0Test.InvokeUi_default',
                    'test/filters/browser_tests.filter:1',
                )
            ),
        )

    def test_new_subclass_suite_of_a_filtered_fixture(self):
        brave = FakeGit({(None, 'test/filters/a.filter'): '-FooTest.*\n'})
        log = (
            '@@@ 18d83271faee\n'
            'diff --git a/a_unittest.cc b/a_unittest.cc\n'
            '+++ b/a_unittest.cc\n'
            '@@ -1,0 +2,3 @@\n'
            '+class NewVisualTest\n'
            '+    : public ns::FooTest {\n'
            '+class Helper : public FooTest {};\n'
        )
        filters = TestFilters(
            FakeRange(brave, FakeGit(log=log)),
            TestIndex(_OLD_TESTS),
            TestIndex(_NEW_TESTS + ['TEST_F(NewVisualTest, Case) {']),
        )
        self.assertIn(
            'test/filters/a.filter:1\t-FooTest.*\tnew subclass suite '
            'NewVisualTest (18d83271faee)',
            filters.run(),
        )
        self.assertFalse(any('Helper' in line for line in filters.run()))

    def test_wildcard_entry_reports_tests_moved_to_another_suite(self):
        filters = TestFilters(
            FakeRange(),
            TestIndex(
                [
                    'TEST_F(RegionTest, StaysInRegionTest) {',
                    'TEST_F(RegionTest, MovesToTheBaseSuite) {',
                    'TEST_F(RegionTest, Short) {',
                ]
            ),
            TestIndex(
                [
                    'TEST_F(RegionTest, StaysInRegionTest) {',
                    'TEST_P(BaseRegionTest, MovesToTheBaseSuite) {',
                    'TEST_P(BaseRegionTest, Short) {',
                ]
            ),
        )
        self.assertEqual(
            ['1 tests moved to BaseRegionTest: MovesToTheBaseSuite'],
            filters.check(test_filters.Entry.parse('-RegionTest.*', 'f:1')),
        )

    def test_wildcard_entry_gone_names_where_its_tests_went(self):
        filters = TestFilters(
            FakeRange(),
            TestIndex(['TEST_F(RegionTest, MovesToTheBaseSuite) {']),
            TestIndex(['TEST_P(BaseRegionTest, MovesToTheBaseSuite) {']),
        )
        self.assertEqual(
            ['gone in range; now in BaseRegionTest'],
            filters.check(test_filters.Entry.parse('-RegionTest.*', 'f:1')),
        )

    def test_subclass_of_a_new_subclass_of_a_filtered_fixture(self):
        brave = FakeGit({(None, 'test/filters/a.filter'): '-FooTest.*\n'})
        log = (
            '@@@ 24723be3fa2b\n'
            '+++ b/a_browsertest.cc\n'
            '@@ -1,0 +2,2 @@\n'
            '+class EphemeralTest : public FooTest {\n'
            '+class IsolationTest : public EphemeralTest {\n'
        )
        filters = TestFilters(
            FakeRange(brave, FakeGit(log=log)),
            TestIndex(_OLD_TESTS),
            TestIndex(
                _NEW_TESTS
                + [
                    'TEST_F(EphemeralTest, Case) {',
                    'TEST_F(IsolationTest, Case) {',
                ]
            ),
        )
        lines = filters.run()
        self.assertIn(
            'test/filters/a.filter:1\t-FooTest.*\tnew subclass suite '
            'EphemeralTest (24723be3fa2b)',
            lines,
        )
        self.assertIn(
            'test/filters/a.filter:1\t-FooTest.*\tnew subclass suite '
            'IsolationTest (24723be3fa2b, via EphemeralTest)',
            lines,
        )

    def test_new_alias_a_suite_pattern_misses(self) -> None:
        brave = FakeGit(
            {
                (None, 'test/filters/a.filter'): (
                    '-GlicApiTest*.*\n-SomePrefix/*.*/*\n'
                ),
                (None, 'test/filters/generated/a-linux.filter'): (
                    '-GlicApiCaptureRegionTest.Capture\n'
                ),
            }
        )
        log = (
            '@@@ 18d83271faee\n'
            '+++ b/glic_api_browsertest.cc\n'
            '+using GlicApiCaptureRegionTest = GlicApiTest;\n'
            '+using GlicApiTestWithFlag = GlicApiTest;\n'
        )
        filters = TestFilters(
            FakeRange(brave, FakeGit(log=log)),
            TestIndex(['IN_PROC_BROWSER_TEST_F(GlicApiTest, Old) {']),
            TestIndex(
                [
                    'IN_PROC_BROWSER_TEST_F(GlicApiTest, Old) {',
                    'IN_PROC_BROWSER_TEST_F(GlicApiCaptureRegionTest, Capture) {',
                    'IN_PROC_BROWSER_TEST_F(GlicApiTestWithFlag, Flagged) {',
                ]
            ),
        )
        self.assertEqual(
            [
                'test/filters/a.filter:1\t-GlicApiTest*.*\tnew subclass suite '
                'GlicApiCaptureRegionTest (18d83271faee)'
            ],
            [line for line in filters.run() if 'new subclass suite' in line],
        )

    def test_new_subclass_suite_in_another_binary_is_not_reported(self):
        """A filter of one binary doesn't run a subclass that the source's
        name puts in another."""
        brave = FakeGit(
            {
                (None, 'test/filters/unit_tests.filter'): '-FooTest.*\n',
                (None, 'test/filters/interactive_ui_tests-linux.filter'): (
                    '-FooTest.*\n'
                ),
            }
        )
        log = (
            '@@@ 18d83271faee\n'
            '+++ b/foo_interactive_uitest.cc\n'
            '+class NewVisualTest : public FooTest {\n'
        )
        filters = TestFilters(
            FakeRange(brave, FakeGit(log=log)),
            TestIndex(_OLD_TESTS),
            TestIndex(_NEW_TESTS + ['TEST_F(NewVisualTest, Case) {']),
        )
        self.assertEqual(
            [
                'test/filters/interactive_ui_tests-linux.filter:1\t-FooTest.*'
                '\tnew subclass suite NewVisualTest (18d83271faee)'
            ],
            [line for line in filters.run() if 'new subclass suite' in line],
        )

    def test_new_content_subclass_suite_skips_chrome_filters(self):
        """A `//content` suite builds only into `content_*` binaries, so a
        `browser_tests` entry for a chrome fixture of the same name doesn't
        cover it."""
        brave = FakeGit(
            {
                (None, 'test/filters/browser_tests.filter'): '-FooTest.*\n',
                (None, 'test/filters/content_browsertests.filter'): (
                    '-FooTest.*\n'
                ),
            }
        )
        log = (
            '@@@ 2f797208620a\n'
            '+++ b/content/browser/foo_browsertest.cc\n'
            '+class NewTracingTest : public FooTest {\n'
        )
        filters = TestFilters(
            FakeRange(brave, FakeGit(log=log)),
            TestIndex(_OLD_TESTS),
            TestIndex(_NEW_TESTS + ['TEST_F(NewTracingTest, Case) {']),
        )
        self.assertEqual(
            [
                'test/filters/content_browsertests.filter:1\t-FooTest.*'
                '\tnew subclass suite NewTracingTest (2f797208620a)'
            ],
            [line for line in filters.run() if 'new subclass suite' in line],
        )

    def test_new_subclass_suite_needs_the_filtered_test(self):
        log = (
            '@@@ 18d83271faee\n'
            '+++ b/a_unittest.cc\n'
            '+class NewVisualTest : public FooTest {\n'
        )

        def subclass_lines(filter_text: str) -> list[str]:
            brave = FakeGit({(None, 'test/filters/a.filter'): filter_text})
            filters = TestFilters(
                FakeRange(brave, FakeGit(log=log)),
                TestIndex(_OLD_TESTS),
                TestIndex(_NEW_TESTS + ['TEST_F(NewVisualTest, Case) {']),
            )
            return [
                line for line in filters.run() if 'new subclass suite' in line
            ]

        self.assertEqual([], subclass_lines('-FooTest.Renamed\n'))
        self.assertEqual(
            [
                'test/filters/a.filter:2\t-FooTest.Case\tnew subclass suite '
                'NewVisualTest (18d83271faee)'
            ],
            subclass_lines('-FooTest.Renamed\n-FooTest.Case\n'),
        )

    def test_debt_is_counted(self):
        brave = FakeGit(
            {(None, 'test/filters/a.filter'): '-Gone.Test\n-FooTest.Renamed\n'}
        )
        filters = TestFilters(
            FakeRange(brave), TestIndex(_OLD_TESTS), TestIndex(_NEW_TESTS)
        )
        self.assertEqual(
            [
                'test/filters/a.filter:2\t-FooTest.Renamed\t'
                'gone in range; now in OtherTest',
                '1 entries match nothing at either tag',
                '    1 in test/filters/a.filter',
                '    (list them with --debt)',
            ],
            filters.run(),
        )


class RemovedNamesTest(unittest.TestCase):
    def test_api_names(self):
        api = RemovedNames._API
        for name in (
            'OriginalProfileSupplier',
            'kChromeUntrustedPrefix',
            'TreatAsPublicAddress',
            'IDS_UPGRADE_ERROR_DETAILS',
        ):
            self.assertTrue(api.fullmatch(name), name)
        for name in (
            'has_initialized',
            'REMOVING',
            'IDR_BRAVE_LOGO',
            'Bluetooth',
            'mOnResetListener',
        ):
            self.assertFalse(api.fullmatch(name), name)

    def test_names_say_where_upstream_had_them(self) -> None:
        with tempfile.TemporaryDirectory() as root:
            chromium, brave = Path(root, 'src'), Path(root, 'brave')

            def git(cwd: Path, *args: str) -> None:
                subprocess.run(
                    [
                        'git',
                        '-C',
                        str(cwd),
                        '-c',
                        'user.name=t',
                        '-c',
                        'user.email=t@t',
                        *args,
                    ],
                    check=True,
                    capture_output=True,
                    env=_git_env(),
                )

            for repo in (chromium, brave):
                repo.mkdir()
                git(repo, 'init', '-q', '-b', 'main')
            (chromium / 'ios').mkdir()
            (chromium / 'ios/a.mm').write_text('void SetUpHTTPSServer();\n')
            (chromium / 'chrome').mkdir()
            (chromium / 'chrome/a.grd').write_text(
                '<message name="IDS_UPGRADE_ERROR_DETAILS">x</message>\n'
                '<message name="IDS_KEPT_MESSAGE">y</message>\n'
            )
            git(chromium, 'add', '.')
            git(chromium, 'commit', '-q', '-m', 'old')
            git(chromium, 'tag', 'old')
            (chromium / 'ios/a.mm').write_text('void Other();\n')
            (chromium / 'chrome/a.grd').write_text(
                '<message name="IDS_KEPT_MESSAGE">y</message>\n'
            )
            git(chromium, 'commit', '-q', '-am', 'new')
            git(chromium, 'tag', 'new')
            (brave / 'b.cc').write_text('void SetUpHTTPSServer() override;\n')
            (brave / 'c.mm').write_text(
                'GetStringUTF16(IDS_UPGRADE_ERROR_DETAILS);\n'
                'GetStringUTF16(IDS_KEPT_MESSAGE);\n'
            )
            git(brave, 'add', '.')
            names = RemovedNames(FakeRange(Git(brave), Git(chromium))).names()
        self.assertEqual(
            [
                'name\tIDS_UPGRADE_ERROR_DETAILS\tupstream: chrome/a.grd'
                '\tbrave: c.mm:1',
                'name\tSetUpHTTPSServer\tupstream: ios/a.mm\tbrave: b.cc:1',
            ],
            names,
        )

    def test_dotted_string_names_are_not_removed_names(self) -> None:
        with tempfile.TemporaryDirectory() as root:
            chromium, brave = Path(root, 'src'), Path(root, 'brave')

            def git(cwd: Path, *args: str) -> None:
                subprocess.run(
                    [
                        'git',
                        '-C',
                        str(cwd),
                        '-c',
                        'user.name=t',
                        '-c',
                        'user.email=t@t',
                        *args,
                    ],
                    check=True,
                    capture_output=True,
                    env=_git_env(),
                )

            for repo in (chromium, brave):
                repo.mkdir()
                git(repo, 'init', '-q', '-b', 'main')
            (chromium / 'a.cc').write_text(
                'Record("Enterprise.BrowserSignin.UserScope.PolicyValue");\n'
            )
            git(chromium, 'add', '.')
            git(chromium, 'commit', '-q', '-m', 'old')
            git(chromium, 'tag', 'old')
            (chromium / 'a.cc').write_text('Record();\n')
            git(chromium, 'commit', '-q', '-am', 'new')
            git(chromium, 'tag', 'new')
            (brave / 'b.cc').write_text('enum class UserScope { kUser };\n')
            git(brave, 'add', '.')
            names = RemovedNames(FakeRange(Git(brave), Git(chromium))).names()
        self.assertEqual([], names)

    def test_swift_only_sees_names_from_objective_c_headers(self) -> None:
        with tempfile.TemporaryDirectory() as root:
            chromium, brave = Path(root, 'src'), Path(root, 'brave')
            for repo in (chromium, brave):
                repo.mkdir()
                _git(repo, 'init', '-q', '-b', 'main')
            (chromium / 'A.java').write_text('class FakePrefService {}\n')
            (chromium / 'a.h').write_text('@interface BridgedPrefService\n')
            _git(chromium, 'add', '.')
            _git(chromium, 'commit', '-q', '-m', 'old')
            _git(chromium, 'tag', 'old')
            (chromium / 'A.java').write_text('class Other {}\n')
            (chromium / 'a.h').write_text('@interface Other\n')
            _git(chromium, 'commit', '-q', '-am', 'new')
            _git(chromium, 'tag', 'new')
            (brave / 'b.swift').write_text(
                'let a = FakePrefService()\nlet b = BridgedPrefService()\n'
            )
            _git(brave, 'add', '.')
            names = RemovedNames(FakeRange(Git(brave), Git(chromium))).names()
        self.assertEqual(
            [
                'name\tBridgedPrefService\tupstream: a.h\tbrave: b.swift:2',
            ],
            names,
        )

    def test_files_named_in_brave_json(self) -> None:
        with tempfile.TemporaryDirectory() as root:
            chromium, brave = Path(root, 'src'), Path(root, 'brave')

            def git(cwd: Path, *args: str) -> None:
                subprocess.run(
                    [
                        'git',
                        '-C',
                        str(cwd),
                        '-c',
                        'user.name=t',
                        '-c',
                        'user.email=t@t',
                        *args,
                    ],
                    check=True,
                    capture_output=True,
                    env=_git_env(),
                )

            for repo in (chromium, brave):
                repo.mkdir()
                git(repo, 'init', '-q', '-b', 'main')
            icons = chromium / 'components/vector_icons'
            icons.mkdir(parents=True)
            (icons / 'share.icon').write_text('MOVE_TO, 0, 0\n')
            (icons / 'kept.icon').write_text('MOVE_TO, 0, 0\n')
            git(chromium, 'add', '.')
            git(chromium, 'commit', '-q', '-m', 'old')
            git(chromium, 'tag', 'old')
            git(chromium, 'rm', '-q', 'components/vector_icons/share.icon')
            git(chromium, 'commit', '-q', '-m', 'new')
            git(chromium, 'tag', 'new')
            (brave / 'overrides.json').write_text(
                '{\n'
                '  "//components/vector_icons/kept.icon": "leo_kept",\n'
                '  "//components/vector_icons/share.icon": "leo_share"\n'
                '}\n'
            )
            git(brave, 'add', '.')
            files = RemovedNames(FakeRange(Git(brave), Git(chromium))).files()
        self.assertEqual(
            [
                'file\tcomponents/vector_icons/share.icon'
                '\tbrave: overrides.json:3'
            ],
            files,
        )

    def test_comment_mentions_are_not_uses(self):
        brave = FakeGit(
            grep=[
                (
                    'a.java',
                    '20',
                    "   * Replaces upstream's OldSupplier, removed",
                ),
                ('b.cc', '3', '  // GoneThing is gone'),
                ('c.py', '1', '# GoneThing'),
                ('d.cc', '7', '  GoneThing x = MakeGoneThing();'),
            ]
        )
        uses, comments = RemovedNames(FakeRange(brave))._code_locations(
            {'OldSupplier', 'GoneThing'}
        )
        self.assertEqual({'GoneThing': ['d.cc:7']}, dict(uses))
        self.assertEqual({'OldSupplier': ['a.java:20']}, dict(comments))

    def test_headers(self):
        brave = FakeGit(
            {
                (None, 'chromium_src/a/b.h'): (
                    '// Copyright (c) 2026\n'
                    'inline constexpr char kKept[] = "";\n'
                    'inline constexpr char kDeletedInRange[] = "";\n'
                    'inline constexpr char kNeverUpstream[] = "";\n'
                    'inline constexpr char kBraveOwn[] = "";\n'
                ),
                (
                    None,
                    'chromium_src/a/c.h',
                ): '#include <a/c.h>\nint kAnything;\n',
            }
        )
        chromium = FakeGit(
            {
                ('old', 'a/b.h'): 'kKept kDeletedInRange',
                ('new', 'a/b.h'): 'kKept',
                ('old', 'a/c.h'): '',
                ('new', 'a/c.h'): '',
            }
        )
        self.assertEqual(
            [
                'header\tchromium_src/a/b.h\t'
                '1 deleted in range: kDeletedInRange',
                'header\tchromium_src/a/b.h\t1 not upstream: kNeverUpstream',
            ],
            RemovedNames(FakeRange(brave, chromium)).headers(),
        )

    def test_features_generated_from_json5_are_upstream(self) -> None:
        with tempfile.TemporaryDirectory() as root:
            chromium, brave = Path(root, 'src'), Path(root, 'brave')

            def git(cwd: Path, *args: str) -> None:
                subprocess.run(
                    [
                        'git',
                        '-C',
                        str(cwd),
                        '-c',
                        'user.name=t',
                        '-c',
                        'user.email=t@t',
                        *args,
                    ],
                    check=True,
                    capture_output=True,
                    env=_git_env(),
                )

            for repo in (chromium, brave):
                repo.mkdir()
                git(repo, 'init', '-q', '-b', 'main')
            (chromium / 'a.json5').write_text('{ name: "ProfilerAPI" }\n')
            git(chromium, 'add', '.')
            git(chromium, 'commit', '-q', '-m', 'old')
            git(chromium, 'tag', 'old')
            git(chromium, 'tag', 'new')
            (brave / 'base').mkdir()
            (brave / 'base/compile_overridden_features.inc').write_text(
                'X("ProfilerAPI")\nX("BravePlastered")\nX("Gone")\n'
            )
            plaster = brave / (
                'rewrite/third_party/blink/renderer/platform/'
                'runtime_enabled_features.json5.yaml'
            )
            plaster.parent.mkdir(parents=True)
            plaster.write_text("replace: 'base_feature: \"BravePlastered\",'\n")
            git(brave, 'add', '.')
            git(brave, 'commit', '-q', '-m', 'brave')
            features = RemovedNames(
                FakeRange(Git(brave), Git(chromium))
            ).features()
        self.assertEqual(
            [
                'feature\tbase/compile_overridden_features.inc\tGone'
                '\tmissing at both'
            ],
            features,
        )

    def test_rows_predating_the_range_are_counted(self):
        removed = RemovedNames(FakeRange())
        with (
            mock.patch.object(removed, 'files', return_value=[]),
            mock.patch.object(
                removed,
                'headers',
                return_value=[
                    'header\ta.h\t1 deleted in range: kA',
                    'header\ta.h\t1 not upstream: kB',
                ],
            ),
            mock.patch.object(
                removed,
                'features',
                return_value=['feature\tf.inc\tGone\tmissing at both'],
            ),
            mock.patch.object(removed, 'names', return_value=[]),
        ):
            self.assertEqual(
                [
                    'header\ta.h\t1 deleted in range: kA',
                    '2 header names and features missing at both tags',
                    '    (list them with --debt)',
                ],
                removed.run(),
            )


class LiftOverridesTest(unittest.TestCase):
    def setUp(self):
        self.start = self.enterContext(
            mock.patch.object(
                obsolete.versioning,
                'branch_start',
                side_effect=lambda ref, on: f'start-on-{on}',
            )
        )

    def test_overrides_the_range_does_not_touch_are_counted(self):
        brave = FakeGit(log='chromium_src/a.cc\nchromium_src/b.cc\n')
        overrides = LiftOverrides(FakeRange(brave))
        touching = {'added\tchromium_src/a.cc': ['abc Change a']}
        with mock.patch.object(
            overrides,
            '_touching',
            side_effect=lambda path: touching.get(path, []),
        ):
            self.assertEqual(
                [
                    'added\tchromium_src/a.cc\n    abc Change a',
                    '1 lift overrides no range commit touches',
                    '    (list them with --debt)',
                ],
                overrides.run(),
            )

    def test_diffs_from_where_the_branch_starts_on_its_upstream(self):
        class UpstreamGit(FakeGit):
            def __init__(self, upstream):
                super().__init__()
                self.upstream = upstream
                self.spans = []

            def run(self, *args, stdin=None):
                if args[0] == 'rev-parse':
                    if self.upstream is None:
                        raise subprocess.CalledProcessError(128, args)
                    return f'{self.upstream}\n'
                self.spans += [a for a in args if '..' in a]
                return ''

        for upstream, base in (
            ('origin/cr158', 'origin/cr158'),
            (None, 'origin/master'),
        ):
            brave = UpstreamGit(upstream)
            LiftOverrides(FakeRange(brave)).run()
            self.start.assert_called_with('HEAD', base)
            self.assertEqual([f'start-on-{base}..HEAD'] * 2, brave.spans)


class ShadowedTestsTest(unittest.TestCase):
    _UPSTREAM = 'components/omnibox/browser/autocomplete_match_unittest.cc'

    def _run(self, brave_files, chromium_files, log='', debt=False):
        brave = FakeGit({(None, p): text for p, text in brave_files.items()})
        chromium = FakeGit(
            {('new', p): text for p, text in chromium_files.items()}, log=log
        )
        return ShadowedTests(FakeRange(brave, chromium, debt=debt)).run()

    def test_a_test_not_including_its_upstream_namesake_is_listed(self):
        self.assertEqual(
            [
                f'shadowed\tchromium_src/{self._UPSTREAM}\n'
                '    ebb1d796c461 [AIM] Translate notes_spark_old.icon',
                "0 shadowed upstream tests the range didn't change",
            ],
            self._run(
                {f'chromium_src/{self._UPSTREAM}': 'TEST(BraveFoo, Bar) {}\n'},
                {self._UPSTREAM: 'TEST(AutocompleteMatchTest, X) {}\n'},
                log='ebb1d796c461 [AIM] Translate notes_spark_old.icon\n',
            ),
        )

    def test_a_test_including_its_upstream_namesake_is_not_listed(self):
        self.assertEqual(
            ["0 shadowed upstream tests the range didn't change"],
            self._run(
                {
                    f'chromium_src/{self._UPSTREAM}': (
                        f'#include <{self._UPSTREAM}>\n'
                    )
                },
                {self._UPSTREAM: ''},
                log='ebb1d796c461 [AIM] Translate notes_spark_old.icon\n',
            ),
        )

    def test_brave_only_tests_and_non_tests_are_not_listed(self):
        self.assertEqual(
            ["0 shadowed upstream tests the range didn't change"],
            self._run(
                {
                    'chromium_src/components/foo/brave_foo_unittest.cc': '',
                    'chromium_src/components/foo/foo.cc': '',
                },
                {'components/foo/foo.cc': ''},
                log='0123456789ab Touch foo\n',
            ),
        )

    def test_a_shadowed_test_the_range_left_alone_is_debt(self):
        files = {f'chromium_src/{self._UPSTREAM}': ''}
        chromium = {self._UPSTREAM: ''}
        self.assertEqual(
            [
                "1 shadowed upstream tests the range didn't change",
                '    (list them with --debt)',
            ],
            self._run(files, chromium),
        )
        self.assertEqual(
            [
                "1 shadowed upstream tests the range didn't change",
                f'shadowed\tchromium_src/{self._UPSTREAM}',
            ],
            self._run(files, chromium, debt=True),
        )


if __name__ == '__main__':
    unittest.main()
