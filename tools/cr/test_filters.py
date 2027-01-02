#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Reads and edits Brave's upstream test exclusions, in `test/filters/`.

A filter file excludes tests from the suite its name starts with, on the
configurations the rest of the name gives:
`<suite>[-<os>[-<cpu or sanitizer>]].filter`, in `test/filters/` or in
`test/filters/generated/`. Its entries are gtest negative patterns, one per
line, kept in groups that each start with the comment giving their reason,
opened by the reason's tag:

    # #no-glic
    # These tests fail because Brave doesn't ship Glic.
    -*Glic*
    -GlicApiTest.*

A tag names one reason wherever it is given, so a file has one group per tag,
and the files that share a reason share its tag. A blank line ends a group.
The comment blocks before the first group are the file's header, and the
`#undiagnosed` group keeps the entries no reason has been found for, which no
new entry joins. Only `generated/` files have groups without a tag. `add` starts
a file that doesn't exist yet, with the standard header, if its name is one the
tests read.

Every write leaves a file in its canonical form: entries sorted by their text,
once in each group, groups of the same tag merged, entries without a reason in
the undiagnosed group, one blank line between groups, and the undiagnosed
group last. From `src/brave`:

    vpython3 tools/cr/test_filters.py find <Suite.Test>
    vpython3 tools/cr/test_filters.py groups [<file>]
    vpython3 tools/cr/test_filters.py add <file> <entry>... --tag <tag> \\
        [--reason <text>]
    vpython3 tools/cr/test_filters.py remove <file> <entry>...
    vpython3 tools/cr/test_filters.py retarget <file> <entry> <new entry>
    vpython3 tools/cr/test_filters.py reword <file> <tag> <reason>
    vpython3 tools/cr/test_filters.py check [<file>...]
    vpython3 tools/cr/test_filters.py format [<file>...]

It uses the standard library alone, so that the presubmit and other tools'
environments can import it.
"""

from __future__ import annotations

import argparse
import collections.abc
import dataclasses
import functools
import pathlib
import re
import sys
import textwrap

FILTERS_DIR = pathlib.Path(__file__).resolve().parents[2] / 'test' / 'filters'

# What a new file starts with.
_HEADER = [
    '##',
    '## Upstream tests to disable',
    '##',
    '## When adding a new filter to this list, please include a short '
    'description of',
    '## why the filter is required and create an associated tracking issue.',
    '##',
]

# The parts of a file's name that `getSuiteFilters` (in `testUtils.ts`) reads
# after its suite: the target OS, then the target CPU or a sanitizer.
_OSES = ('android', 'ios', 'linux', 'mac', 'win')
_CPUS_AND_SANITIZERS = ('arm', 'arm64', 'x64', 'x86', 'asan', 'msan', 'ubsan')
_FILTER_NAME = re.compile(
    r'[a-z][a-z0-9_]*'
    rf'(?:-(?:{"|".join(_OSES)})(?:-(?:{"|".join(_CPUS_AND_SANITIZERS)}))?)?'
)

UNDIAGNOSED = (
    '# Tests below this point have not been diagnosed or had issues created '
    'yet.'
)

# A reason's first line: its tag.
_TAG_MAX_LENGTH = 32
_TAG_LINE = re.compile(rf'# #([a-z][a-z0-9-]{{0,{_TAG_MAX_LENGTH - 1}}})')

# The reason of the group of entries without one.
_UNDIAGNOSED_REASON = ['# #undiagnosed', UNDIAGNOSED]

# Reasons are wrapped to keep their lines, `# ` included, within this width.
_WIDTH = 80


def _not_a_tag(tag: str) -> str:
    """Why `tag`, which `_TAG_LINE` rejects, is not a tag."""
    length = (
        f' It is {len(tag)} characters long.'
        if len(tag) > _TAG_MAX_LENGTH
        else ''
    )
    return (
        f'#{tag} is not a tag: lowercase letters, digits and hyphens, '
        f'starting with a letter, up to {_TAG_MAX_LENGTH} characters.{length}'
    )


@functools.cache
def _gtest_pattern(pattern: str) -> re.Pattern[str]:
    """`pattern` as gtest matches it: `*` is any text, `?` any character."""
    return re.compile(
        ''.join(
            '.*' if c == '*' else '.' if c == '?' else re.escape(c)
            for c in pattern
        )
    )


def _without_prefixes(name: str) -> str:
    """`Suite.Test` without the `DISABLED_` and `PRE_` prefixes the test
    launcher also matches negative filters against."""
    suite, _, test = name.partition('.')
    suite = suite.removeprefix('DISABLED_')
    test = test.removeprefix('DISABLED_')
    while test.startswith('PRE_'):
        test = test.removeprefix('PRE_')
    return f'{suite}.{test}'


@dataclasses.dataclass(frozen=True)
class Entry:
    """A filter entry: a gtest pattern naming the tests it excludes.

    Attributes:
        pattern: The pattern, without the leading `-`.
        note: The comment after the pattern on its line, without the `#`.
        where: `test/filters/<file>:<line>` for an entry read from a file.
    """

    pattern: str
    note: str = ''
    where: str = dataclasses.field(default='', compare=False)

    @classmethod
    def parse(cls, line: str, where: str = '') -> Entry | None:
        """The entry on `line`, or None if it has none.

        Args:
            line: A filter file line, e.g. `-Suite.Test  # reason`.
            where: Where the line is, for `Entry.where`.

        Returns:
            The entry, or None for a blank line, a comment or a line without
            the leading `-` every entry has.
        """
        line = line.strip()
        if not line.startswith('-'):
            return None
        pattern, _, note = line[1:].partition('#')
        if not pattern.strip():
            return None
        return cls(pattern.strip(), note.strip(), where)

    @property
    def text(self) -> str:
        """The entry as a filter file line."""
        return f'-{self.pattern}' + (f' # {self.note}' if self.note else '')

    @property
    def _parts(self) -> tuple[str, str, bool]:
        """The suite and test the pattern names, and whether it names an
        instantiation prefix: `[Prefix/]Suite[/N].Test[/Param]`."""
        suite_part, dot, test_part = self.pattern.partition('.')
        if not dot:
            return '', '', False
        parts = suite_part.split('/')
        prefixed = len(parts) > 2 or (len(parts) > 1 and not parts[1].isdigit())
        suite = parts[1] if prefixed else parts[0]
        return suite, test_part.split('/')[0], prefixed

    @property
    def suite(self) -> str:
        """The fixture the pattern names, a pattern itself possibly; empty
        for one without a `.`, such as `*Glic*`."""
        return self._parts[0]

    @property
    def test(self) -> str:
        """The test the pattern names, without its parameter."""
        return self._parts[1]

    @property
    def prefixed(self) -> bool:
        """Whether the pattern names an instantiation prefix (`All/`)."""
        return self._parts[2]

    @property
    def parametrized(self) -> bool:
        """Whether the pattern names a parameter (`Test/Param`), which only a
        `TEST_P` has."""
        return '/' in self.pattern.partition('.')[2]

    def matches(self, name: str) -> bool:
        """Whether the entry excludes the test `name`, a full gtest name such
        as `All/Suite.Test/0`, as the test launcher matches it."""
        regex = _gtest_pattern(self.pattern)
        return bool(
            regex.fullmatch(name) or regex.fullmatch(_without_prefixes(name))
        )

    def names_fixture(self, fixture: str) -> bool:
        """Whether the pattern's suite matches `fixture`, a class name."""
        return bool(self.suite.strip('*')) and bool(
            _gtest_pattern(self.suite).fullmatch(fixture)
        )


@dataclasses.dataclass
class Group:
    """A reason, and the entries it excludes.

    Attributes:
        reason: The reason's comment lines, as they are in the file, the tag's
            first.
        entries: The entries, in the file's order.
    """

    reason: list[str]
    entries: list[Entry]

    @property
    def tag(self) -> str:
        """The reason's tag, without its `#`; empty if it has none."""
        if not self.reason:
            return ''
        match = _TAG_LINE.fullmatch(self.reason[0])
        return match.group(1) if match else ''

    @property
    def undiagnosed(self) -> bool:
        """Whether this is the group of entries with no reason found yet."""
        return self.tag == 'undiagnosed'

    @property
    def summary(self) -> str:
        """The reason's first line after its tag, without its `#`."""
        lines = self.reason[1:] if self.tag else self.reason
        return lines[0].lstrip('#').strip() if lines else ''

    @property
    def _key(self) -> str | tuple[str, ...]:
        """What two groups of one file share when they are one group."""
        return self.tag or tuple(self.reason) or 'undiagnosed'


def _reason(tag: str, text: str) -> list[str]:
    """The reason `text`, plain text, as comment lines opened by `tag`."""
    lines = [f'# #{tag}']
    for paragraph in text.strip().splitlines():
        lines += textwrap.wrap(
            paragraph,
            _WIDTH,
            initial_indent='# ',
            subsequent_indent='# ',
            break_long_words=False,
            break_on_hyphens=False,
        ) or ['#']
    return lines


class FilterError(ValueError):
    """An edit that the file can't take, with why."""


class FilterFile:
    """A filter file's header and groups, kept in canonical form on write."""

    def __init__(
        self, name: str, header: list[list[str]], groups: list[Group]
    ) -> None:
        """A new filter file, to write.

        Args:
            name: The file's path relative to `test/filters/`, e.g.
                `generated/browser_tests-linux.filter`.
            header: The comment blocks before the first group.
            groups: The groups, in the order to write them.
        """
        self._name = name
        self._header = header
        self._groups = groups
        self._problems: list[str] = []
        self._source: str | None = None

    @classmethod
    def read(cls, name: str, *, create: bool = False) -> FilterFile:
        """The file `name`, relative to `test/filters/`, `.filter` optional.

        Args:
            name: The file's name.
            create: Whether a file that doesn't exist is a new one, with the
                standard header, which a write creates.

        Raises:
            FilterError: If there is no such file, and `create` isn't given or
                `name` isn't one the filter lookup reads.
        """
        name = name.removeprefix('test/filters/')
        if not name.endswith('.filter'):
            name += '.filter'
        path = FILTERS_DIR / name
        if not path.is_file():
            if create:
                return cls._new(name)
            raise FilterError(f'No filter file test/filters/{name}.')
        return cls.parse(name, path.read_bytes().decode('utf-8'))

    @classmethod
    def _new(cls, name: str) -> FilterFile:
        """A file with the standard header and no groups, for a `name` the
        tests' filter lookup (`getSuiteFilters` in `testUtils.ts`) reads."""
        if not _FILTER_NAME.fullmatch(name.removesuffix('.filter')):
            raise FilterError(
                f'No filter file test/filters/{name}, and it is not a name '
                'the tests read: <suite>[-<os>[-<cpu or sanitizer>]]. OS is '
                f'one of {", ".join(_OSES)}, cpu or sanitizer one of '
                f'{", ".join(_CPUS_AND_SANITIZERS)}.'
            )
        return cls(name, [list(_HEADER)], [])

    @classmethod
    def all(cls) -> list[FilterFile]:
        """Every filter file, `generated/` ones included."""
        return [
            cls.read(path.relative_to(FILTERS_DIR).as_posix())
            for path in sorted(FILTERS_DIR.rglob('*.filter'))
        ]

    @classmethod
    def parse(cls, name: str, text: str) -> FilterFile:
        """The file `name`, relative to `test/filters/`, from its `text`."""
        file = cls(name, [], [])
        file._source = text
        comments: list[str] = []
        comments_from = 0
        group: Group | None = None

        def end_comments() -> None:
            if not comments:
                return
            if file._groups:
                file._problems.append(
                    f'{comments_from}: a comment block with no entries'
                )
            else:
                file._header.append(list(comments))
            comments.clear()

        for number, line in enumerate(text.splitlines(), 1):
            stripped = line.strip()
            if not stripped:
                end_comments()
                group = None
            elif stripped.startswith('#'):
                if group is not None:
                    file._problems.append(
                        f'{number}: a comment after entries, with no blank '
                        'line before it'
                    )
                    group = None
                if not comments:
                    comments_from = number
                comments.append(stripped)
            elif entry := Entry.parse(
                stripped, f'test/filters/{name}:{number}'
            ):
                if group is None:
                    group = Group(list(comments), [])
                    file._groups.append(group)
                    comments.clear()
                group.entries.append(entry)
            else:
                file._problems.append(
                    f'{number}: not an entry or a comment: {stripped}'
                )
        end_comments()
        file._problems += file._group_problems()
        return file

    def _group_problems(self) -> list[str]:
        """What keeps the groups from their canonical form."""
        problems = []
        seen: dict[str | tuple[str, ...], int] = {}
        for number, group in enumerate(self._groups, 1):
            first = group.entries[0].where.rpartition(':')[2]
            patterns = [entry.pattern for entry in group.entries]
            if patterns != sorted(patterns):
                problems.append(f'{first}: group {number} is not sorted')
            for pattern in sorted(
                {p for p in patterns if patterns.count(p) > 1}
            ):
                problems.append(f'{first}: {pattern} repeats in group {number}')
            if not group.reason:
                problems.append(
                    f'{first}: group {number} has no reason, so it belongs in '
                    'the undiagnosed group'
                )
                continue
            if not group.tag and not self.generated:
                opening = group.reason[0]
                why = (
                    f': {_not_a_tag(opening.removeprefix("# #"))}'
                    if opening.startswith('# #')
                    else ' has no `# #<tag>` line opening its reason'
                )
                problems.append(f'{first}: group {number}{why}')
            same = seen.setdefault(group._key, number)
            if same != number:
                problems.append(
                    f'{first}: group {number} is the reason of group {same}'
                )
            if group.undiagnosed and number != len(self._groups):
                problems.append(f'{first}: the undiagnosed group is not last')
        return problems

    @property
    def name(self) -> str:
        """The file's path relative to `test/filters/`."""
        return self._name

    @property
    def generated(self) -> bool:
        """Whether it is one of `generated/`'s, which a script rewrites."""
        return self._name.startswith('generated/')

    @property
    def groups(self) -> tuple[Group, ...]:
        """The groups, in the file's order."""
        return tuple(self._groups)

    @property
    def problems(self) -> list[str]:
        """What keeps the file from its canonical form, as `<line>: <why>`.

        Writing the file fixes all but lines that are neither entries nor
        comments, and groups without a tag.
        """
        if self._problems or self._source in (None, self.text):
            return list(self._problems)
        return ['1: the blank lines, line endings or spaces are not canonical']

    @property
    def text(self) -> str:
        """The file's canonical text."""
        blocks = ['\n'.join(block) for block in self._header]
        for group in self._canonical_groups():
            entries = dict.fromkeys(e.text for e in self._sorted(group))
            blocks.append('\n'.join([*group.reason, *entries]))
        return '\n\n'.join(blocks) + '\n'

    @staticmethod
    def _sorted(group: Group) -> list[Entry]:
        return sorted(group.entries, key=lambda entry: entry.pattern)

    def _canonical_groups(self) -> list[Group]:
        """The groups with entries, those of the same tag merged, those with
        no reason in the undiagnosed one, and that one last."""
        merged: dict[str | tuple[str, ...], Group] = {}
        for group in self._groups:
            if not group.entries:
                continue
            reason = group.reason or _UNDIAGNOSED_REASON
            into = merged.setdefault(group._key, Group(list(reason), []))
            into.reason += [line for line in reason if line not in into.reason]
            into.entries += group.entries
        return sorted(merged.values(), key=lambda group: group.undiagnosed)

    def write(self) -> None:
        """Writes the file's canonical text to `test/filters/<name>`.

        Raises:
            FilterError: If the file has lines that are neither entries nor
                comments, which it would otherwise drop.
        """
        invalid = [p for p in self._problems if 'not an entry' in p]
        if invalid:
            raise FilterError(
                f'test/filters/{self._name} has lines to fix by hand:\n'
                + '\n'.join(invalid)
            )
        path = FILTERS_DIR / self._name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(self.text, encoding='utf-8', newline='')

    def group(self, tag: str) -> Group:
        """The group of `tag`.

        Raises:
            FilterError: If the file has no such group.
        """
        tag = tag.removeprefix('#')
        for group in self._groups:
            if group.tag == tag:
                return group
        raise FilterError(f'test/filters/{self._name} has no group #{tag}.')

    def add(
        self,
        patterns: collections.abc.Iterable[str],
        tag: str,
        reason: str | None = None,
    ) -> Group:
        """Adds entries to the group of `tag`, made if the file has none.

        Args:
            patterns: The entries' patterns, a leading `-` optional.
            tag: The tag of the reason the entries are excluded for.
            reason: The reason as plain text, for a tag no file has yet; a new
                group of a tag other files have takes the shortest of their
                reasons, the least specific to the file it is in.

        Returns:
            The group the entries are in.

        Raises:
            FilterError: If `tag` isn't a tag or is `undiagnosed`, or `reason`
                is given for a tag a file has, or missing for a new one.
        """
        tag = tag.removeprefix('#')
        if not _TAG_LINE.fullmatch(f'# #{tag}'):
            raise FilterError(_not_a_tag(tag))
        if tag == 'undiagnosed':
            raise FilterError(
                'No entry joins the undiagnosed group: find its reason first.'
            )
        target = next((g for g in self._groups if g.tag == tag), None)
        given = min(
            (
                g
                for file in FilterFile.all()
                for g in file.groups
                if g.tag == tag
            ),
            key=lambda g: sum(len(line) for line in g.reason),
            default=target,
        )
        if reason is not None and given is not None:
            raise FilterError(
                f'#{tag} already has a reason: add without one, or reword it.'
            )
        if target is None:
            if given is None and reason is None:
                raise FilterError(f'#{tag} is a new tag: give its reason.')
            target = Group(
                list(given.reason) if given else _reason(tag, reason), []
            )
            self._groups.append(target)
        target.entries += [Entry(p.strip().removeprefix('-')) for p in patterns]
        return target

    def remove(self, patterns: collections.abc.Iterable[str]) -> list[Entry]:
        """Removes entries from every group, and the groups left empty.

        Args:
            patterns: The entries' patterns, a leading `-` optional.

        Returns:
            The entries removed.

        Raises:
            FilterError: If one of `patterns` is in no group.
        """
        wanted = {p.strip().removeprefix('-') for p in patterns}
        removed = [
            e for g in self._groups for e in g.entries if e.pattern in wanted
        ]
        missing = wanted - {e.pattern for e in removed}
        if missing:
            raise FilterError(
                f'test/filters/{self._name} has no entry '
                + ', '.join(f'-{p}' for p in sorted(missing))
                + '.'
            )
        for group in self._groups:
            group.entries = [
                e for e in group.entries if e.pattern not in wanted
            ]
        self._groups = [g for g in self._groups if g.entries]
        return removed

    def retarget(self, old: str, new: str) -> None:
        """Replaces the pattern of an entry, in every group it is in.

        Args:
            old: The entry's pattern, a leading `-` optional.
            new: The pattern to replace it with, a leading `-` optional.

        Raises:
            FilterError: If no group has `old`.
        """
        old = old.strip().removeprefix('-')
        new = new.strip().removeprefix('-')
        found = False
        for group in self._groups:
            for index, entry in enumerate(group.entries):
                if entry.pattern == old:
                    group.entries[index] = Entry(new, entry.note)
                    found = True
        if not found:
            raise FilterError(f'test/filters/{self._name} has no entry -{old}.')

    def reword(self, tag: str, reason: str) -> None:
        """Replaces the reason of the group of `tag` with `reason`, plain
        text, keeping its tag."""
        group = self.group(tag)
        group.reason = _reason(group.tag, reason)


def find(name: str) -> list[tuple[FilterFile, Group, Entry]]:
    """The entries that exclude the test `name`, a full gtest name, each with
    its file and group."""
    return [
        (file, group, entry)
        for file in FilterFile.all()
        for group in file.groups
        for entry in group.entries
        if entry.matches(name)
    ]


def _label(group: Group) -> str:
    return f'#{group.tag}' if group.tag else '(no tag)'


def _main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__.split('\n\n', 1)[0],
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    commands = parser.add_subparsers(dest='command', required=True)
    finding = commands.add_parser(
        'find', help='List the entries that exclude a test, in every file.'
    )
    finding.add_argument('test', help='A full gtest name, e.g. Suite.Test.')
    grouping = commands.add_parser(
        'groups',
        help="List a file's groups, or every tag of the hand-written files "
        'and the files that have it.',
    )
    grouping.add_argument('file', nargs='?')
    adding = commands.add_parser(
        'add',
        help="Add entries to a tag's group: the reason they are excluded for. "
        'Reuse a tag whose reason covers them (see `groups`) before making '
        'one. Starts the file if it is a name the tests read and is missing.',
    )
    adding.add_argument('file')
    adding.add_argument('entries', nargs='+')
    adding.add_argument('--tag', required=True)
    adding.add_argument(
        '--reason', help='The reason of a new tag, which no file has yet.'
    )
    removing = commands.add_parser(
        'remove', help='Remove entries, and the groups they leave empty.'
    )
    removing.add_argument('file')
    removing.add_argument('entries', nargs='+')
    retargeting = commands.add_parser(
        'retarget', help="Replace an entry's pattern, keeping its reasons."
    )
    retargeting.add_argument('file')
    retargeting.add_argument('entry')
    retargeting.add_argument('new_entry')
    rewording = commands.add_parser(
        'reword', help="Replace a group's reason, keeping its tag."
    )
    rewording.add_argument('file')
    rewording.add_argument('tag')
    rewording.add_argument('reason')
    for command, help_text in (
        ('check', 'Report what keeps files from their canonical form.'),
        ('format', 'Rewrite files in their canonical form.'),
    ):
        commands.add_parser(command, help=help_text).add_argument(
            'files', nargs='*', help='The files; every one if none is given.'
        )
    # An entry's `-` would read as an option, and every command takes entries
    # without it too.
    args = parser.parse_args(
        [
            arg[1:] if arg[:1] == '-' and arg[1:2] not in ('-', 'h') else arg
            for arg in argv
        ]
    )

    try:
        if args.command == 'find':
            found = find(args.test)
            for _, group, entry in found:
                print(f'{entry.where}: {entry.text}')
                print(f'    {_label(group)}: {group.summary}')
            if not found:
                print(f'No filter excludes {args.test}.')
            return 0
        if args.command in ('check', 'format'):
            files = (
                [FilterFile.read(name) for name in args.files]
                if args.files
                else FilterFile.all()
            )
            return _check(files, rewrite=args.command == 'format')
        if args.command == 'groups' and not args.file:
            _print_tags()
            return 0
        file = FilterFile.read(args.file, create=args.command == 'add')
        if args.command == 'groups':
            for group in file.groups:
                print(
                    f'{_label(group)} ({len(group.entries)}): {group.summary}'
                )
            return 0
        if args.command == 'add':
            tag = file.add(args.entries, args.tag, args.reason).tag
            file.write()
            group = FilterFile.read(file.name).group(tag)
            print(f'#{tag} ({len(group.entries)}): {group.summary}')
        elif args.command == 'remove':
            for entry in file.remove(args.entries):
                print(f'Removed {entry.text} ({entry.where})')
            file.write()
        elif args.command == 'retarget':
            file.retarget(args.entry, args.new_entry)
            file.write()
        elif args.command == 'reword':
            file.reword(args.tag, args.reason)
            file.write()
    except FilterError as error:
        print(error, file=sys.stderr)
        return 1
    return 0


def _print_tags() -> None:
    """Prints each tag of the hand-written files, its reason's first line and
    the files that have it."""
    tags: dict[str, tuple[str, list[str]]] = {}
    for file in FilterFile.all():
        if file.generated:
            continue
        for group in file.groups:
            if group.tag:
                tags.setdefault(group.tag, (group.summary, []))[1].append(
                    file.name
                )
    for tag, (summary, names) in sorted(tags.items()):
        print(f'#{tag}: {summary}')
        print(f'    {", ".join(names)}')


def _check(files: list[FilterFile], rewrite: bool) -> int:
    """Prints what keeps `files` from their canonical form, once rewritten
    in it if `rewrite`, and returns non-zero if any is left."""
    left = False
    for file in files:
        problems = file.problems
        if rewrite and problems:
            try:
                file.write()
                problems = FilterFile.read(file.name).problems
            except FilterError as error:
                print(error, file=sys.stderr)
        for problem in problems:
            print(f'test/filters/{file.name}:{problem}')
        left = left or bool(problems)
    return int(left)


if __name__ == '__main__':
    sys.exit(_main(sys.argv[1:]))
