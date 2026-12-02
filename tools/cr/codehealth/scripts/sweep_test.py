#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests for sweep.py."""

from __future__ import annotations

import contextlib
import subprocess
import tempfile
import unittest
from dataclasses import dataclass, field
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import _boot  # noqa: F401  -- adds tools/cr to sys.path
import knowledge_base
import sweep
from knowledge_base import Change
from sweep import Commit, RangeDump, Sweep

_RULES = 'tools/cr/codehealth/rules/s'

_METADATA = rf'''
agentic_review {{
  capability_groups {{
    path_expression: ".*\\.java"
    path_expression_exclusion: ".*Test\\.java"
    diff_patterns: "^-.*\\bfoo\\("
    diff_patterns: "^-package\\s"
    brave_mentions: "(\\w+)\\s*\\("
    rules: "{_RULES}/a.md"
    rules: "{_RULES}/b.md"
  }}
  capability_groups {{
    tool: "echo {{old}} {{new}}"
    rules: "{_RULES}/tool.md"
  }}
  capability_groups {{
    subject_patterns: "^Deprecate"
    rules: "{_RULES}/subjects.md"
  }}
  capability_groups {{
    path_expression: "ios/.*"
    overridden_by_brave: true
    rules: "{_RULES}/a.md"
  }}
  capability_groups {{
    rules: "{_RULES}/whole.md"
  }}
}}
'''


@dataclass(frozen=True)
class FakeBrave:
    """A `BraveTree` with the words and overridden files a test gives it."""

    words: set[str] = field(default_factory=set)
    overridden: set[str] = field(default_factory=set)
    adapted: set[str] = field(default_factory=set)


def _commit(sha: str, subject: str, path: str = '', *lines: str) -> Commit:
    diff = ''
    if path:
        diff = f'diff --git a/{path} b/{path}\n@@ -1 +1 @@\n' + ''.join(
            f'{line}\n' for line in lines
        )
    return Commit(sha, Change.parse(diff, subject=subject))


class RangeDumpTest(unittest.TestCase):
    """`git log -p` on a real repository: edits, renames and deletions."""

    def _git(self, *args: str) -> None:
        subprocess.run(
            ['git', '-C', str(self.root), *args],
            check=True,
            capture_output=True,
            env={
                'GIT_AUTHOR_NAME': 't',
                'GIT_AUTHOR_EMAIL': 't@t',
                'GIT_COMMITTER_NAME': 't',
                'GIT_COMMITTER_EMAIL': 't@t',
                'HOME': str(self.root),
                'PATH': '/usr/bin:/bin',
            },
        )

    def _write(self, path: str, text: str) -> None:
        (self.root / path).write_text(text, encoding='utf-8', newline='')

    def setUp(self):
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        self.root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        self._git('init', '-q', '-b', 'main')
        (self.root / 'a').mkdir()
        self._write(
            'a/Old.java',
            'package a;\n\nclass Old {\n'
            + ''.join(f'  int f{i};\n' for i in range(20))
            + '}\n',
        )
        self._write('gone.txt', '--- not a header\n')
        self._git('add', '.')
        self._git('commit', '-q', '-m', 'base')
        self._git('tag', 'old')
        (self.root / 'b').mkdir()
        self._git('mv', 'a/Old.java', 'b/Old.java')
        text = (self.root / 'b/Old.java').read_bytes().decode('utf-8')
        self._write('b/Old.java', text.replace('package a;', 'package b;'))
        self._git('rm', '-q', 'gone.txt')
        self._git(
            'commit',
            '-q',
            '-am',
            'move\n\nQuotes a diff:\ndiff --git a/x b/x\n-gone\n\nBug: 1',
        )
        self._git('tag', 'new')
        self.enterContext(
            mock.patch.object(
                sweep.repository, 'chromium', SimpleNamespace(root=self.root)
            )
        )

    def test_commits(self):
        (commit,) = RangeDump('old', 'new', self.root).commits()
        self.assertEqual('move', commit.subject)
        change = commit.change
        self.assertEqual(
            ['Quotes a diff:', 'diff --git a/x b/x', '-gone', '', 'Bug: 1'],
            change.body[:5],
        )
        self.assertEqual(['b/Old.java', 'gone.txt'], sorted(change.files))
        moved = change.files['b/Old.java']
        self.assertEqual(['-package a;', '+package b;'], moved.lines)
        self.assertEqual('a/Old.java', moved.old_path)
        self.assertEqual(['---- not a header'], change.files['gone.txt'].lines)
        # Its files are read as the commit leaves them.
        self.assertIn('package b;', change.read('b/Old.java'))
        self.assertIsNone(change.read('gone.txt'))

    def test_changes_name_each_line_commit_and_path(self):
        def run_git(*args, **_):
            return subprocess.run(
                ['git', '-C', str(self.root), *args],
                check=True,
                capture_output=True,
                text=True,
            ).stdout

        self.enterContext(
            mock.patch.object(
                sweep.repository,
                'chromium',
                SimpleNamespace(root=self.root, run_git=run_git),
            )
        )
        out = self.root / 'dump'
        out.mkdir()
        RangeDump('old', 'new', out).write_files()
        sha = run_git('rev-parse', '--short=12', 'new').strip()
        self.assertEqual(
            [
                f'{sha} b/Old.java:-package a;',
                f'{sha} b/Old.java:+package b;',
                f'{sha} gone.txt:---- not a header',
            ],
            (out / 'changes').read_text(encoding='utf-8').splitlines(),
        )

    def test_dumps_a_range_that_changes_a_file_not_in_utf8(self):
        (self.root / 'latin1.txt').write_bytes(b'caf\xe9\n')
        self._git('add', 'latin1.txt')
        self._git('commit', '-q', '-m', 'latin-1')
        self._git('tag', 'newer')

        def run_git(*args, **_):
            # Decodes strictly, as `terminal.run_git` does.
            return subprocess.run(
                ['git', '-C', str(self.root), *args],
                check=True,
                capture_output=True,
            ).stdout.decode('utf-8')

        self.enterContext(
            mock.patch.object(
                sweep.repository,
                'chromium',
                SimpleNamespace(root=self.root, run_git=run_git),
            )
        )
        out = self.root / 'dump'
        out.mkdir()
        RangeDump('old', 'newer', out).write_files()
        self.assertIn('+caf�', (out / 'range.diff').read_text(encoding='utf-8'))
        self.assertEqual(
            2, len((out / 'subjects').read_text(encoding='utf-8').splitlines())
        )


class RulesTest(unittest.TestCase):
    """The checked-in rules, matched against representative commits."""

    def test_triage_drops_ash_named_anywhere_in_the_subject(self):
        base = knowledge_base.KnowledgeBase(sweep.RULES_DIR / 'triage')
        rule = 'tools/cr/codehealth/rules/triage/migrations-and-clean-ups.md'
        for subject, listed in (
            (
                '[Bedrock] Migrate c/t:test_support (23/N) consumers in '
                'c/b/ash (pt 4)',
                False,
            ),
            ('[MiraclePtr] Refactor raw_ptr in maps in ash (1/2)', False),
            (
                '[Bedrock] Migrate c/t:test_support (25/N) consumers in c/b/ui',
                True,
            ),
            ('Refactor the hash of cached entries', True),
        ):
            matches = base.match(Change(subject=subject, body=[]))
            self.assertEqual(
                listed, rule in {m.rule.path for m in matches}, subject
            )

    def test_feature_flips_list_country_restricted_flips(self):
        self.enterContext(
            mock.patch.object(knowledge_base, 'brave_tree', FakeBrave)
        )
        base = knowledge_base.KnowledgeBase(sweep.RULES_DIR / 'defaults')
        change = Change.parse(
            'diff --git a/components/sync/base/features.cc '
            'b/components/sync/base/features.cc\n'
            '@@ -1 +1,2 @@\n'
            '-BASE_FEATURE(kA, base::FEATURE_DISABLED_BY_DEFAULT);\n'
            '+BASE_FEATURE_WITH_COUNTRY_RESTRICTIONS(kA,\n'
            '+    base::FEATURE_ENABLED_FOR_COUNTRIES,\n'
        )
        flips = {m.rule.path: list(m.files) for m in base.match(change)}.get(
            'tools/cr/codehealth/rules/defaults/feature-flips.md'
        )
        self.assertEqual(['components/sync/base/features.cc'], flips)

    def test_feature_flips_list_brace_initialised_bool_params(self):
        self.enterContext(
            mock.patch.object(knowledge_base, 'brave_tree', FakeBrave)
        )
        base = knowledge_base.KnowledgeBase(sweep.RULES_DIR / 'defaults')
        rule = 'tools/cr/codehealth/rules/defaults/feature-flips.md'
        path = 'components/performance_manager/features.cc'
        for name, added, listed in (
            (
                'flipped in place',
                ['+    &kPolicy, "high_priority", true};'],
                True,
            ),
            (
                'moved into an #if',
                [
                    '+    &kPolicy, "high_priority",',
                    '+#if BUILDFLAG(IS_ANDROID)',
                    '+    false',
                    '+#else',
                    '+    true',
                    '+#endif',
                    '+};',
                ],
                True,
            ),
            (
                'not a param',
                ['+    return {slot, true};'],
                False,
            ),
        ):
            removed = (
                '-    return {slot, false};'
                if not listed
                else '-    &kPolicy, "high_priority", false};'
            )
            change = Change.parse(
                f'diff --git a/{path} b/{path}\n'
                f'@@ -1 +1,{len(added)} @@\n'
                + '\n'.join([removed, *added])
                + '\n'
            )
            self.assertEqual(
                listed, rule in {m.rule.path for m in base.match(change)}, name
            )

    def test_feature_flips_list_widened_platform_conditions(self):
        self.enterContext(
            mock.patch.object(knowledge_base, 'brave_tree', FakeBrave)
        )
        base = knowledge_base.KnowledgeBase(sweep.RULES_DIR / 'defaults')
        rule = 'tools/cr/codehealth/rules/defaults/feature-flips.md'
        for path, listed in (
            ('services/network/public/cpp/features.cc', True),
            ('services/network/network_context.cc', False),
        ):
            change = Change.parse(
                f'diff --git a/{path} b/{path}\n'
                '@@ -1 +1 @@\n'
                '-#if BUILDFLAG(IS_WIN)\n'
                '+#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)\n'
            )
            self.assertEqual(
                listed, rule in {m.rule.path for m in base.match(change)}, path
            )

    def test_feature_removal_skips_platform_unit_tests(self):
        self.enterContext(
            mock.patch.object(knowledge_base, 'brave_tree', FakeBrave)
        )
        base = knowledge_base.KnowledgeBase(sweep.RULES_DIR / 'defaults')
        rule = (
            'tools/cr/codehealth/rules/defaults/'
            'upstream-removes-feature-brave-keeps.md'
        )
        for path, listed in (
            ('chrome/browser/a/a.cc', True),
            ('chrome/browser/a/a_unittest.cc', False),
            ('chrome/browser/a/a_unittest_win.cc', False),
        ):
            change = Change.parse(
                f'diff --git a/{path} b/{path}\n'
                '@@ -1 +1,2 @@\n'
                '+  base::DeletePathRecursively(dir);\n'
            )
            self.assertEqual(
                listed, rule in {m.rule.path for m in base.match(change)}, path
            )

    def test_warning_opt_outs_list_removed_flags_and_configs(self):
        self.enterContext(
            mock.patch.object(knowledge_base, 'brave_tree', FakeBrave)
        )
        base = knowledge_base.KnowledgeBase(sweep.RULES_DIR / 'enforcement')
        rule = 'tools/cr/codehealth/rules/enforcement/warning-opt-outs.md'
        for removed in (
            '    "-Wno-implicit-function-declaration",',
            '  configs += [ "//build/config/compiler:no_exit_time_destructors" ]',
        ):
            change = Change.parse(
                'diff --git a/a/BUILD.gn b/a/BUILD.gn\n'
                '@@ -1,1 +0,0 @@\n'
                f'-{removed}\n'
            )
            self.assertIn(
                rule, {m.rule.path for m in base.match(change)}, removed
            )


class SweepTest(unittest.TestCase):
    def setUp(self):
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        tmp = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        (tmp / '.git').mkdir()
        self.rules = tmp / _RULES
        self.rules.mkdir(parents=True)
        (self.rules / 'COMMON_METADATA').write_text(
            _METADATA, encoding='utf-8', newline=''
        )
        for name in ('a', 'b', 'subjects', 'tool', 'whole', 'unmatched'):
            (self.rules / f'{name}.md').write_text(
                f'---\nname: s/{name}\nrubric: s\nseverity: optional\n---\n',
                encoding='utf-8',
                newline='',
            )
        self.out = tmp / 'out'
        commits = [
            _commit('111', 'renames foo', 'x/A.java', '-  void foo(int a);'),
            _commit('222', 'unrelated', 'x/A.java', '-  void bar();'),
            _commit('333', 'overridden', 'ios/o.mm', '+x'),
            _commit('444', 'Deprecate Foo', 'x/B.java', '+y'),
        ]
        self.dump = SimpleNamespace(
            old='o', new='n', out=self.out, commits=lambda: iter(commits)
        )
        brave = FakeBrave({'foo'}, {'ios/o.mm'})
        for target, attribute, value in (
            (sweep, 'RULES_DIR', self.rules.parent),
            (knowledge_base, 'brave_tree', lambda: brave),
            (sweep.repository, 'brave', SimpleNamespace(root=None)),
        ):
            stack.enter_context(mock.patch.object(target, attribute, value))
        knowledge_base._RULE_CACHE.clear()
        self.addCleanup(knowledge_base._RULE_CACHE.clear)

    def _read(self, name: str) -> str:
        return (self.out / 'rules/s' / name).read_bytes().decode('utf-8')

    def _run(self) -> list[tuple[str, str, str]]:
        runner = Sweep(self.dump, None)
        return runner.write(runner.run())

    def test_run_and_write(self):
        self.assertEqual(
            [
                ('s', 'a', '2 commits'),
                ('s', 'b', '1 commits'),
                ('s', 'subjects', '1 commits'),
                ('s', 'tool', 'tool'),
                ('s', 'unmatched', '0 commits'),
                ('s', 'whole', 'whole range'),
            ],
            self._run(),
        )
        a = self._read('a.candidates')
        self.assertIn('111 renames foo', a)
        self.assertIn('333 overridden', a)
        self.assertNotIn('222', a)
        self.assertIn('o n', self._read('tool.candidates'))
        self.assertEqual(
            '444 Deprecate Foo\n', self._read('subjects.candidates')
        )
        self.assertEqual(
            'Read the whole range.\n', self._read('whole.candidates')
        )

    def test_rules_sharing_a_list(self):
        self.dump.commits = lambda: iter(
            [_commit('111', 'renames foo', 'x/A.java', '-  void foo(int a);')]
        )
        self.assertIn(('s', 'b', '1 commits, as a'), self._run())
        self.assertEqual('Same as a.candidates.\n', self._read('b.candidates'))

    def test_a_change_and_its_revert_are_marked(self):
        self.dump.commits = lambda: iter(
            [
                _commit(
                    '111', 'renames foo', 'x/A.java', '-  void foo(int a);'
                ),
                _commit(
                    '555',
                    'Revert "renames foo"',
                    'x/A.java',
                    '-  void foo();',
                    '+  void foo(int a);',
                ),
            ]
        )
        self._run()
        a = self._read('a.candidates')
        self.assertIn('111 renames foo (reverted in range)', a)
        self.assertIn('555 Revert "renames foo" (reverts a commit in range)', a)

    def test_a_shared_list_is_under_its_groups_first_rule(self):
        (self.rules / 'COMMON_METADATA').write_text(
            'agentic_review {\n'
            '  capability_groups {\n'
            '    tool: "echo {old} {new}"\n'
            f'    rules: "{_RULES}/tool.md"\n'
            f'    rules: "{_RULES}/a.md"\n'
            '  }\n'
            '}\n',
            encoding='utf-8',
            newline='',
        )
        rows = self._run()
        self.assertIn(('s', 'tool', 'tool'), rows)
        self.assertIn(('s', 'a', 'tool, as tool'), rows)
        self.assertIn('o n', self._read('tool.candidates'))
        self.assertEqual(
            'Same as tool.candidates.\n', self._read('a.candidates')
        )

    def test_sweep_filter(self):
        runner = Sweep(self.dump, ['other'])
        self.assertEqual([], runner.write(runner.run()))


if __name__ == '__main__':
    unittest.main()
