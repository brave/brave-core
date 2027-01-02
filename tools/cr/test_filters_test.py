#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests for test_filters.py."""

import contextlib
import io
import pathlib
import tempfile
import textwrap
import unittest
from unittest import mock

import test_filters

_FILE = textwrap.dedent("""\
    # Copyright notice.

    ##
    ## Upstream tests to disable
    ##

    # #foo-disabled
    # These tests fail because we disable Foo.
    -FooTest.Second
    -FooTest.First

    # #undiagnosed
    """) + textwrap.dedent(f"""\
    {test_filters.UNDIAGNOSED}
    -Undiagnosed.Test

    # #bar-disabled
    # These tests fail because we disable Bar.
    -BarTest.*
""")


class EntryTest(unittest.TestCase):
    def test_parse(self):
        entry = test_filters.Entry.parse('-All/Suite.Test/0  # comment', 'f:1')
        self.assertEqual(
            ('All/Suite.Test/0', 'comment', 'f:1'),
            (entry.pattern, entry.note, entry.where),
        )
        self.assertEqual('-All/Suite.Test/0 # comment', entry.text)
        self.assertIsNone(test_filters.Entry.parse('# -Suite.Test'))
        self.assertIsNone(test_filters.Entry.parse('Suite.Test'))
        self.assertIsNone(test_filters.Entry.parse('-'))

    def test_suite_and_test(self):
        def parts(pattern):
            entry = test_filters.Entry(pattern)
            return entry.suite, entry.test, entry.prefixed, entry.parametrized

        self.assertEqual(
            ('Suite', 'Test', True, True), parts('All/Suite.Test/0')
        )
        self.assertEqual(('Typed', 'Test', False, False), parts('Typed/1.Test'))
        self.assertEqual(('Suite', 'Test', False, False), parts('Suite.Test'))
        self.assertEqual(('', '', False, False), parts('*Glic*'))

    def test_matches_as_the_launcher_does(self):
        entry = test_filters.Entry('GlicApiTest*.Opens?')
        self.assertTrue(entry.matches('GlicApiTestWithFre.Opens1'))
        self.assertFalse(entry.matches('GlicApiTestWithFre.Opens12'))
        self.assertTrue(
            test_filters.Entry('Suite.Test').matches('Suite.DISABLED_Test')
        )
        self.assertTrue(
            test_filters.Entry('Suite.Test').matches('Suite.PRE_PRE_Test')
        )
        self.assertFalse(test_filters.Entry('Suite.Test').matches('Suite.Tes'))
        # Only `*` and `?` are special, as for gtest.
        self.assertFalse(test_filters.Entry('Suite.[T]est').matches('Suite.T'))

    def test_names_fixture(self):
        self.assertTrue(
            test_filters.Entry('All/Foo.Bar/0').names_fixture('Foo')
        )
        self.assertTrue(test_filters.Entry('Foo*.Bar').names_fixture('FooTest'))
        self.assertFalse(test_filters.Entry('*.Bar').names_fixture('Foo'))
        self.assertFalse(test_filters.Entry('*Glic*').names_fixture('Glic'))


class _FilterDirTest(unittest.TestCase):
    """A test with `test/filters/` in a temporary directory."""

    def setUp(self):
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        self.root = pathlib.Path(
            stack.enter_context(tempfile.TemporaryDirectory())
        )
        stack.enter_context(
            mock.patch.object(test_filters, 'FILTERS_DIR', self.root)
        )

    def _write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding='utf-8', newline='')

    def _read(self, name):
        return (self.root / name).read_bytes().decode('utf-8')


class FilterFileTest(_FilterDirTest):
    def test_header_and_groups(self):
        file = test_filters.FilterFile.parse('unit_tests.filter', _FILE)
        self.assertFalse(file.generated)
        self.assertEqual(
            [
                ('foo-disabled', 'These tests fail because we disable Foo.'),
                (
                    'undiagnosed',
                    'Tests below this point have not been diagnosed or had '
                    'issues created yet.',
                ),
                ('bar-disabled', 'These tests fail because we disable Bar.'),
            ],
            [(group.tag, group.summary) for group in file.groups],
        )
        self.assertTrue(file.groups[1].undiagnosed)
        self.assertEqual(
            'test/filters/unit_tests.filter:9', file.groups[0].entries[0].where
        )

    def test_canonical_text(self):
        file = test_filters.FilterFile.parse('unit_tests.filter', _FILE)
        self.assertEqual(
            [
                '9: group 1 is not sorted',
                '14: the undiagnosed group is not last',
            ],
            file.problems,
        )
        self.assertEqual(
            textwrap.dedent("""\
                # Copyright notice.

                ##
                ## Upstream tests to disable
                ##

                # #foo-disabled
                # These tests fail because we disable Foo.
                -FooTest.First
                -FooTest.Second

                # #bar-disabled
                # These tests fail because we disable Bar.
                -BarTest.*

                # #undiagnosed
            """)
            + f'{test_filters.UNDIAGNOSED}\n-Undiagnosed.Test\n',
            file.text,
        )
        self.assertEqual(
            [], test_filters.FilterFile.parse('x.filter', file.text).problems
        )

    def test_merges_repeats_and_groups_of_the_same_tag(self):
        file = test_filters.FilterFile.parse(
            'x.filter',
            '# #why\n# Why.\n-B.Test\n-B.Test\n\n'
            '# #other\n# Other.\n-C.Test\n\n'
            '# #why\n# Why, too.\n-A.Test\n',
        )
        self.assertEqual(
            [
                '3: B.Test repeats in group 1',
                '12: group 3 is the reason of group 1',
            ],
            file.problems,
        )
        self.assertEqual(
            '# #why\n# Why.\n# Why, too.\n-A.Test\n-B.Test\n\n'
            '# #other\n# Other.\n-C.Test\n',
            file.text,
        )

    def test_entries_without_a_reason_are_undiagnosed(self):
        file = test_filters.FilterFile.parse(
            'x.filter', '# #why\n# Why.\n-B.Test\n\n-A.Test\n'
        )
        self.assertEqual(
            [
                '5: group 2 has no reason, so it belongs in the undiagnosed '
                'group'
            ],
            file.problems,
        )
        self.assertEqual(
            '# #why\n# Why.\n-B.Test\n\n'
            f'# #undiagnosed\n{test_filters.UNDIAGNOSED}\n-A.Test\n',
            file.text,
        )

    def test_a_tag_line_that_is_not_a_tag_says_why(self):
        for tag, length in (
            ('a' * 33, ' It is 33 characters long.'),
            ('Not_A_Tag', ''),
        ):
            with self.subTest(tag=tag):
                file = test_filters.FilterFile.parse(
                    'x.filter', f'# #{tag}\n# Why.\n-A.Test\n'
                )
                self.assertEqual(
                    [
                        f'3: group 1: #{tag} is not a tag: lowercase letters, '
                        'digits and hyphens, starting with a letter, up to 32 '
                        f'characters.{length}'
                    ],
                    file.problems,
                )

    def test_groups_need_a_tag_but_in_generated_files(self):
        text = '# Why.\n-A.Test\n'
        self.assertEqual(
            ['2: group 1 has no `# #<tag>` line opening its reason'],
            test_filters.FilterFile.parse('x.filter', text).problems,
        )
        generated = test_filters.FilterFile.parse('generated/x.filter', text)
        self.assertTrue(generated.generated)
        self.assertEqual([], generated.problems)
        self.assertEqual(
            '# 1% flaky.\n-A.Test\n-B.Test\n',
            test_filters.FilterFile.parse(
                'generated/x.filter',
                '# 1% flaky.\n-B.Test\n\n# 1% flaky.\n-A.Test\n',
            ).text,
        )

    def test_a_comment_after_entries_starts_a_group(self):
        file = test_filters.FilterFile.parse(
            'x.filter', '# #one\n-A.Test\n# #two\n-B.Test\n'
        )
        self.assertEqual(
            ['3: a comment after entries, with no blank line before it'],
            file.problems,
        )
        self.assertEqual('# #one\n-A.Test\n\n# #two\n-B.Test\n', file.text)

    def test_formatting_problems(self):
        file = test_filters.FilterFile.parse(
            'x.filter', '# #why\r\n-A.Test\r\n\r\n\r\n# #other\n-B.Test'
        )
        self.assertEqual(
            ['1: the blank lines, line endings or spaces are not canonical'],
            file.problems,
        )
        self.assertEqual('# #why\n-A.Test\n\n# #other\n-B.Test\n', file.text)

    def test_comment_block_without_entries(self):
        file = test_filters.FilterFile.parse(
            'x.filter', '# #why\n-A.Test\n\n# Stray.\n\n# #other\n-B.Test\n'
        )
        self.assertEqual(['4: a comment block with no entries'], file.problems)
        self.assertEqual('# #why\n-A.Test\n\n# #other\n-B.Test\n', file.text)

    def test_write_refuses_lines_it_would_drop(self):
        self._write('x.filter', '# #why\nA.Test\n')
        file = test_filters.FilterFile.read('x')
        self.assertEqual(
            ['2: not an entry or a comment: A.Test'], file.problems
        )
        with self.assertRaises(test_filters.FilterError):
            file.write()
        self.assertEqual('# #why\nA.Test\n', self._read('x.filter'))

    def test_read_and_all(self):
        self._write('unit_tests.filter', _FILE)
        self._write('generated/unit_tests-linux.filter', '# Flaky.\n-A.Test\n')
        self.assertEqual(
            ['generated/unit_tests-linux.filter', 'unit_tests.filter'],
            [file.name for file in test_filters.FilterFile.all()],
        )
        self.assertTrue(
            test_filters.FilterFile.read(
                'test/filters/generated/unit_tests-linux.filter'
            ).generated
        )
        with self.assertRaisesRegex(test_filters.FilterError, 'No filter'):
            test_filters.FilterFile.read('missing')

    def test_add_to_a_tag_the_file_has(self):
        self._write('unit_tests.filter', _FILE)
        file = test_filters.FilterFile.read('unit_tests')
        file.add(['-FooTest.Third', 'FooTest.Before'], '#foo-disabled')
        file.write()
        self.assertIn(
            '# #foo-disabled\n# These tests fail because we disable Foo.\n'
            '-FooTest.Before\n-FooTest.First\n-FooTest.Second\n'
            '-FooTest.Third\n',
            self._read('unit_tests.filter'),
        )

    def test_add_to_a_tag_another_file_has_takes_its_reason(self):
        self._write('unit_tests.filter', _FILE)
        self._write('browser_tests.filter', '# #other\n-Other.Test\n')
        file = test_filters.FilterFile.read('browser_tests')
        file.add(['Foo.Test'], 'foo-disabled')
        self.assertEqual(
            '# #other\n-Other.Test\n\n'
            '# #foo-disabled\n# These tests fail because we disable Foo.\n'
            '-Foo.Test\n',
            file.text,
        )

    def test_add_to_a_tag_other_files_word_differently_takes_the_shortest(self):
        self._write('unit_tests.filter', _FILE)
        self._write(
            'components_unittests.filter',
            '# #foo-disabled\n# These tests fail because we disable Foo, so\n'
            '# the Foo-specific thing they check returns nothing at all.\n'
            '-Specific.Test\n',
        )
        self._write('browser_tests.filter', '# #other\n-Other.Test\n')
        file = test_filters.FilterFile.read('browser_tests')
        file.add(['Foo.Test'], 'foo-disabled')
        self.assertEqual(
            '# #other\n-Other.Test\n\n'
            '# #foo-disabled\n# These tests fail because we disable Foo.\n'
            '-Foo.Test\n',
            file.text,
        )

    def test_add_with_a_new_tag_goes_before_the_undiagnosed(self):
        self._write('unit_tests.filter', _FILE)
        file = test_filters.FilterFile.read('unit_tests')
        reason = (
            'These tests fail because Brave replaces the upstream thing with '
            'its own thing, which the tests do not expect at all.'
        )
        file.add(['New.Test'], 'own-thing', reason)
        self.assertIn(
            '-BarTest.*\n\n# #own-thing\n'
            '# These tests fail because Brave replaces the upstream thing '
            'with its own thing,\n# which the tests do not expect at all.\n'
            '-New.Test\n\n# #undiagnosed\n',
            file.text,
        )

    def test_add_refusals(self):
        self._write('unit_tests.filter', _FILE)
        file = test_filters.FilterFile.read('unit_tests')
        for tag, reason, error in (
            ('undiagnosed', None, 'find its reason'),
            ('Not_A_Tag', 'Why.', 'not a tag'),
            ('brand-new', None, 'new tag: give its reason'),
            ('foo-disabled', 'Why.', 'already has a reason'),
        ):
            with self.subTest(tag=tag):
                with self.assertRaisesRegex(test_filters.FilterError, error):
                    file.add(['New.Test'], tag, reason)

    def test_remove_drops_groups_left_empty(self):
        file = test_filters.FilterFile.parse('unit_tests.filter', _FILE)
        removed = file.remove(['-BarTest.*', 'FooTest.First'])
        self.assertEqual(
            ['FooTest.First', 'BarTest.*'], [e.pattern for e in removed]
        )
        self.assertNotIn('Bar', file.text)
        self.assertIn('-FooTest.Second\n', file.text)
        with self.assertRaisesRegex(test_filters.FilterError, '-Gone.Test'):
            file.remove(['Gone.Test'])

    def test_retarget_keeps_reasons_and_notes(self):
        file = test_filters.FilterFile.parse(
            'x.filter',
            '# #one\n-Old.Test # note\n\n# #two\n-Old.Test\n-Z.Test\n',
        )
        file.retarget('-Old.Test', 'New.Test')
        self.assertEqual(
            '# #one\n-New.Test # note\n\n# #two\n-New.Test\n-Z.Test\n',
            file.text,
        )
        with self.assertRaises(test_filters.FilterError):
            file.retarget('Old.Test', 'Other.Test')

    def test_reword_keeps_the_tag(self):
        file = test_filters.FilterFile.parse('unit_tests.filter', _FILE)
        file.reword('#foo-disabled', 'These tests fail because we disable Baz.')
        group = file.group('foo-disabled')
        self.assertEqual(
            ['# #foo-disabled', '# These tests fail because we disable Baz.'],
            group.reason,
        )
        with self.assertRaisesRegex(test_filters.FilterError, 'no group'):
            file.reword('gone', 'Why.')


class MainTest(_FilterDirTest):
    def setUp(self):
        super().setUp()
        self._write('unit_tests.filter', _FILE)

    def _run(self, *argv):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            status = test_filters._main(list(argv))
        return status, out.getvalue(), err.getvalue()

    def test_check_then_format(self):
        status, out, _ = self._run('check')
        self.assertEqual(1, status)
        self.assertIn('test/filters/unit_tests.filter:9: group 1 is not', out)
        self.assertEqual((0, '', ''), self._run('format'))
        self.assertEqual((0, '', ''), self._run('check', 'unit_tests'))

    def test_find(self):
        status, out, _ = self._run('find', 'BarTest.Anything')
        self.assertEqual(0, status)
        self.assertEqual(
            'test/filters/unit_tests.filter:18: -BarTest.*\n'
            '    #bar-disabled: These tests fail because we disable Bar.\n',
            out,
        )
        self.assertIn('No filter excludes', self._run('find', 'Q.T')[1])

    def test_groups(self):
        self._write('browser_tests.filter', _FILE)
        self.assertIn(
            '#undiagnosed (1): Tests below',
            self._run('groups', 'unit_tests')[1],
        )
        self.assertIn(
            '#foo-disabled: These tests fail because we disable Foo.\n'
            '    browser_tests.filter, unit_tests.filter\n',
            self._run('groups')[1],
        )

    def test_add(self):
        status, out, _ = self._run(
            'add', 'unit_tests', '-New.Test', '--tag', 'new', '--reason', 'Why.'
        )
        self.assertEqual((0, '#new (1): Why.\n'), (status, out))

    def test_add_starts_a_new_file_with_the_standard_header(self):
        status, out, _ = self._run(
            'add',
            'components_unittests-win-x86',
            '-Suite.Test',
            '--tag',
            'win-x86-no-on-device-execution',
            '--reason',
            'These tests need on-device execution, which x86 Windows lacks.',
        )
        self.assertEqual(0, status)
        self.assertIn('#win-x86-no-on-device-execution (1)', out)
        text = self._read('components_unittests-win-x86.filter')
        self.assertEqual(
            '##\n## Upstream tests to disable\n##\n'
            '## When adding a new filter to this list, please include a short '
            'description of\n'
            '## why the filter is required and create an associated tracking '
            'issue.\n##\n\n'
            '# #win-x86-no-on-device-execution\n'
            '# These tests need on-device execution, which x86 Windows lacks.\n'
            '-Suite.Test\n',
            text,
        )
        self.assertEqual(
            (0, '', ''), self._run('check', 'components_unittests-win-x86')
        )

    def test_a_new_file_must_be_one_the_tests_read(self):
        for name in (
            'unit_tests-plan9',
            'unit_tests-win-x86-asan',
            'Unit-Tests',
        ):
            with self.subTest(name):
                status, _, err = self._run(
                    'add', name, '-A.B', '--tag', 'x', '--reason', 'Why.'
                )
                self.assertEqual(1, status)
                self.assertIn('not a name the tests read', err)
                self.assertFalse((self.root / f'{name}.filter').exists())

    def test_only_add_makes_a_file(self):
        name = 'unit_tests-win-x86'
        for command in (
            ['remove', name, 'A.B'],
            ['groups', name],
            ['reword', name, 'tag', 'Why.'],
        ):
            with self.subTest(command):
                status, _, err = self._run(*command)
                self.assertEqual(1, status)
                self.assertIn('No filter file', err)
                self.assertFalse(
                    (self.root / 'unit_tests-win-x86.filter').exists()
                )

    def test_errors_go_to_stderr(self):
        status, _, err = self._run('remove', 'unit_tests', 'Gone.Test')
        self.assertEqual(1, status)
        self.assertIn('has no entry -Gone.Test', err)


if __name__ == '__main__':
    unittest.main()
