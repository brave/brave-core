#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Helpers for the autonomous Chromium lift in tools/cr/autolift/SKILL.md.

`prepare`, `publish`, `autofix`, `ci-failures` and `status` take either a
milestone N, for a `cr<N>` run, or a Chromium TAG (e.g. 157.0.8103.38), for a
channel bump: a branch off each of Brave's release channels (master, then the
beta and release `1.<minor>.x` branches) on TAG's milestone M<N> and behind
it, `cr<N>.x` off master and `cr<N>.x-on-<channel>` off the others, lifted to
TAG and published together, each with its pull request against its channel.

`prepare` and `autofix` take `--dry-run`, which the run then keeps to: all the
work, but `lift` writes no version issue, and `publish` stops short of pushing
and opening pull requests.

Subcommands:
    prepare TAG [--force] [--dry-run]
        Creates the channel bump's branches from their channels, with each
        channel as upstream, records TAG as their lift target, copies the
        tooling to .autolift/tooling/cr/ (the channels don't carry it), and
        checks out the highest channel's. An earlier bump's branch left on
        GitHub is pushed over at `publish`. Exits 3 when every channel's bump
        to TAG is on GitHub already (an autofix run then).
    prepare N [--no-rebase] [--force] [--always] [--dry-run]
        Resets the local cr<N> branch to origin/cr<N>, sets its upstream to the
        base (origin/cr<N-1>, or origin/master once master is on milestone N-1),
        picks the lift target, and starts `brockit rebase --squash-minor-bumps`,
        with `--discard-regen-changes` when there will be a lift, or when the
        base got a bump since the branch was last rebased (for `brockit regen`
        to remake them after the rebase). The target is
        `@latest-for-branch`, until origin/cr<N+1> exists; then it is the
        newest beta or stable release of M<N> newer than cr<N>, if there is
        one. For a new milestone with no origin/cr<N> yet, creates cr<N> from
        the base instead, and leaves the rebase out. With no lift, and 20 base
        commits or fewer to rebase over within 12 hours of the last rebase, it
        exits 3 before rebasing, as a lift run isn't worth it (the run turns to
        an autofix run instead), unless `--always`, the branch conflicts with
        the base, or it has fixups or repeated pinned commits left to squash.
    plan N
        Says, without changing anything, whether a run of the checked-out
        cr<N> would lift, only rebase, or isn't worth it (exit 3), as
        `prepare` would decide. The recipe syncs the tooling only for a run
        that lifts or rebases.
    lift [--continue]
        Runs `brockit lift --with-github` (in infra mode) to the target
        `prepare` picked for the current cr<N> branch, keeps the log under
        .autolift/cr<N>/, and prints and appends to the run's report the
        bump range and what needs attention. Exits non-zero if anything does,
        even when Brockit itself exits 0, and when there is no lift to do.
    publish TAG [--built] [--no-rebase [--allow-new]]
        As for N, for each of the channel bump's branches, highest channel
        first: pushes none until every one is ready (rebuilt, presubmit
        clean), then pushes them all, opening each new one's pull request.
    publish N [--built] [--no-rebase [--allow-new]]
        At the very end of a run that finished with no issues: pushes cr<N>,
        keeping the base as its upstream. It refreshes CI's git cache, when
        there is one, so that `origin` is as recent as GitHub. First, it
        cherry-picks what landed on cr<N> since the run started, fetches the
        latest base (once per run), and runs
        `brockit rebase --squash-minor-bumps` if the base moved or picked
        fixups need squashing. If that changed the
        branch, it exits 2: rebuild, then run `publish --built` to push. A new
        milestone is pushed, and gets its version issue and pull request
        against the base from `brockit update-version-issue`. With
        `--no-rebase`, for an autofix run, it only picks what landed (and asks
        for a rebuild if that changed the branch), and refuses to push the
        run's commits unless each is a fixup, has a pinned subject, or is
        tooling `sync_tooling.py` picked (any commit with `--allow-new`). It
        squashes them with `brockit rebase --squash-minor-bumps` onto the
        branch's own fork point, which needs no rebuild unless it conflicts.
        With no fixes of the run's own, it does nothing.
    autofix N|TAG [--dry-run]
        Starts an autofix run: resets cr<N> to origin/cr<N>, with no rebase,
        keeping the tooling `sync_tooling.py` picked, sets the base as its
        upstream, and syncs the checkout if its Chromium version doesn't match
        the branch's. For TAG, does so for each channel bump branch on GitHub.
    ci-failures N|TAG
        Reports what failed behind each failed check of cr<N>'s pull request,
        in .autolift/cr<N>/ci-failures.md, and appends a summary to the
        report. For TAG, of each channel bump's pull request, in
        .autolift/cr<N>.x/ci-failures-<channel>.md. Exits 2 if any check failed,
        3 if only some are pending.
    channel-picks [--dry-run]
        On a lower channel's bump branch: cherry-picks the fixes the next
        higher channel's bump branch made, that this one lacks, in order.
        The lift's own commits (the version bump, plaster reruns, conflict
        resolutions, regenerated patches and strings, `gnrt`, the Lit
        snapshot) are left out: each channel's lift makes its own.
    build-summary LOG
        Summarises a `pnpm run build` log: the final status line, the steps
        that failed, and each distinct error with how often it occurred.
    culprits RANGE [--symbol S] [PATH ...]
        Lists the upstream commits in RANGE (e.g. 158.0.8117.1..158.0.8127.2)
        that touch PATH, or that add or remove the string S, with full hashes.
    next-fixes RANGE [PATH ...]
        For a maintenance branch's minor bump: lists the upstream cherry-picks
        in RANGE (touching PATH) whose origin a commit on a newer cr<M> branch
        already cites as its culprit.
    next-tracker RANGE
        For a maintenance branch's minor bump: lists the items of each newer
        branch's tools/cr/codehealth/M<M>.md that cite the origin of an
        upstream cherry-pick in RANGE, or name a file one of them changed,
        with each item's state and, for ticked ones, the newer branch's fix.
    pick-fix COMMIT [CULPRIT]
        Cherry-picks COMMIT, a fix next-fixes or next-tracker found on a newer
        branch, with its message as it is. With CULPRIT, a cherry-pick in this
        branch's range, it first checks that the fix cites its origin.
    status [N|TAG]
        Where the run is: the branch against origin, operations in progress,
        uncommitted changes, running builds, the lift target, the steps the
        report records since the last `prepare`, and the step to carry on
        with (and on which branch, for a channel bump).
    step N (--done OUTCOME | --skipped WHY)
        Records step N as done or skipped, as a `## Step N` report heading:
        for the checked-out channel bump branch, for the steps each channel
        takes.
    outcome (--complete SUMMARY | --incomplete WHY)
        Records how the run ended, for CI: `--complete` is refused while
        anything is in progress or uncommitted, or GitHub's branch lacks a
        commit of the run's.
    outcome N|TAG --json-output FILE
        Writes the outcome the run recorded, for CI; a run that recorded none
        is incomplete.
"""

from __future__ import annotations

import argparse
from collections import Counter
from collections.abc import Iterator, Mapping, Sequence
import contextlib
import os
import dataclasses
from dataclasses import dataclass
from datetime import datetime, timedelta
import fnmatch
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

import _boot  # noqa: F401  -- adds parent tools/cr to sys.path
from ci import failures as ci_failures  # noqa: E402  -- after _boot
from ci import github as ci_github  # noqa: E402  -- after _boot
from ci import report as ci_report  # noqa: E402  -- after _boot
from ci import systems as ci_systems  # noqa: E402  -- after _boot
import chromiumdash  # noqa: E402  -- after _boot
from exceptions import RebaseNeededException  # noqa: E402  -- after _boot
import pinned_commits  # noqa: E402  -- after _boot
import repository  # noqa: E402  -- after _boot
import test_filters  # noqa: E402  -- after _boot
from versioning import (  # noqa: E402  -- after _boot
    Version,
    branch_start,
    load_package_file,
    previous_version_commit,
    read_chromium_version_file,
)

# The checkout's own Brockit, which may not be this tooling's: a channel
# bump's branch regenerates its patches as its channel does.
_BROCKIT = 'brockit'

# `brockit rebase --dry-run`'s exit status when the rebase would change the
# branch.
_REBASE_NEEDED = RebaseNeededException.EXIT_CODE

# Logs and the run's report live in the workspace rather than in a temporary
# directory, and outside `out/`, so that a clean rebuild keeps them.
_RUN_ROOT = repository.brave.root / '.autolift'

# Brockit's log lines carry a `[hh:mm:ss]` prefix and a right-aligned
# `file.py:NNN` suffix.
_LOG_TIME = re.compile(r'^\[\d\d:\d\d:\d\d\]\s?')
_LOG_SOURCE = re.compile(r'\s{2,}[\w.]+\.py:\d+\s*$')
_LIFT_RANGE = re.compile(r'\+log/([0-9.]+\.\.[0-9.]+)')

_ANSI_ESCAPE = re.compile(r'\x1b\[[0-9;]*[A-Za-z]')

_STATUS_LINE = re.compile(
    r'Build (?:Failure|Succeeded):.*|The build has finished successfully\.'
)
_FAILED_STEP = re.compile(r'FAILED: \S+ (.*)')
_GN_NO_EFFECT = re.compile(r'The variable "(\w+)" was set as a build argument')
# Where the build's own output starts: after siso's banner, or at `gn gen`'s
# when the build stopped before siso ran. What precedes it is `pnpm run build`
# setup.
_SISO_BANNER = 'in another terminal to see build status.'
_GN_GEN_START = 'generate ninja files...'
_OUTPUT_COLUMNS = 300
_OUTPUT_HEAD = 150
_OUTPUT_TAIL = 30
# Leading progress dots, but not the dots of a relative path such as ../../a.
_PROGRESS_DOTS = re.compile(r'^\.+(?=[^./])')

# Each pattern captures the part of an error line worth deduplicating on. Paths
# and line numbers are kept for compile errors so that each failing location is
# reported once.
_ERROR_PATTERNS = (
    # clang: ../../foo/bar.cc:12:3: error: message (or fatal error:)
    re.compile(r'^(\S+:\d+:\d+: (?:fatal )?error: .*)$'),
    # javac / turbine: ../../Foo.java:12: error: message
    re.compile(r'^(\S+\.java:\d+: error: .*)$'),
    # gn gen / gn check
    re.compile(r'^(ERROR at .*)$'),
    # TypeScript: file.ts:6:41 - error TS2307: message
    re.compile(r'^(\S+\.ts:\d+:\d+ - error TS\d+: .*)$'),
    # eslint: "  25:65  error  message  rule-name"
    re.compile(r'^\s+\d+:\d+\s+error\s+(.*)$'),
    # linkers
    re.compile(r'^(\S+: error: undefined symbol: .*)$'),
    # d8 / r8
    re.compile(r'^(Type \S+ is defined multiple times: .*)$'),
    # siso scheduling
    re.compile(r'^(.* missing and no known rule to make it)$'),
    # Python tracebacks from build actions
    re.compile(r'^((?:ModuleNotFoundError|ImportError|AssertionError): .*)$'),
    # siso itself, after its elapsed time: "   3.58s Error: message"
    re.compile(r'^\s*(?:\d+[hm])*\d+(?:\.\d+)?s (Error: .*)$'),
)

# Errors that come from the build environment (remote execution, its
# credentials) rather than the code: fixing them is not the run's to do.
_ENVIRONMENT_ERROR = re.compile(
    r'rpc error|PermissionDenied|Unauthenticated|TLS certificate|'
    r'failed to check writable'
)

_CULPRIT_URL = re.compile(
    r'chromium\.googlesource\.com/chromium/src/\+/'
    r'([0-9a-f]{7,40})\b'
)

# The trailer upstream's release branches add to each merge from main.
_CHERRY_PICKED = re.compile(
    r'^\(cherry picked from commit ([0-9a-f]{40})\)$', re.MULTILINE
)


def strip_ansi(text: str) -> str:
    """Removes terminal colour escapes from build output."""
    return _ANSI_ESCAPE.sub('', text)


@dataclass(frozen=True)
class BuildSummary:
    status: str | None
    failed_steps: list[str]
    errors: list[tuple[int, str]]
    # Build args GN warned have no effect, even on a successful build.
    no_effect_args: list[str]
    # The build's own output when it didn't succeed, trimmed (see
    # `_build_output`); empty otherwise.
    output: list[str]

    @property
    def succeeded(self) -> bool:
        return self.status is not None and (
            self.status.startswith('Build Succeeded')
            or self.status == 'The build has finished successfully.'
        )

    @property
    def environment_errors(self) -> list[str]:
        """The errors that come from the build environment, not the code."""
        return [
            error
            for _, error in self.errors
            if _ENVIRONMENT_ERROR.search(error)
        ]


def _build_output(lines: list[str]) -> list[str]:
    """The lines from where the build's own output starts, made readable.

    Lines over `_OUTPUT_COLUMNS` (echoed compile commands) are cut, repeated
    lines collapsed, and the middle of a long output elided.
    """
    start = 0
    for index, line in enumerate(lines):
        if _SISO_BANNER in line:
            start = index + 1
        elif _GN_GEN_START in line and not start:
            start = index
    output: list[str] = []
    for line in lines[start:]:
        line = _PROGRESS_DOTS.sub('', line).rstrip()
        if len(line) > _OUTPUT_COLUMNS:
            line = (
                f'{line[:_OUTPUT_COLUMNS]}… '
                f'({len(line) - _OUTPUT_COLUMNS} more columns)'
            )
        if output and line == output[-1]:
            continue
        output.append(line)
    if len(output) > _OUTPUT_HEAD + _OUTPUT_TAIL:
        omitted = len(output) - _OUTPUT_HEAD - _OUTPUT_TAIL
        output = (
            output[:_OUTPUT_HEAD]
            + [f'… {omitted} lines omitted; see the log …']
            + output[-_OUTPUT_TAIL:]
        )
    return output


def summarize_build(log: str) -> BuildSummary:
    """Extracts the outcome, failed steps and distinct errors from a log."""
    status = None
    failed_steps = []
    no_effect_args = []
    counts: dict[str, int] = {}
    lines = strip_ansi(log).splitlines()
    for line in lines:
        if match := _GN_NO_EFFECT.search(line):
            if match.group(1) not in no_effect_args:
                no_effect_args.append(match.group(1))
        # siso prints progress dots before some messages on the same line.
        line = _PROGRESS_DOTS.sub('', line)
        if match := _STATUS_LINE.search(line):
            status = match.group(0)
        if match := _FAILED_STEP.search(line):
            if match.group(1) not in failed_steps:
                failed_steps.append(match.group(1))
            continue
        for pattern in _ERROR_PATTERNS:
            if match := pattern.match(line):
                error = match.group(1).strip()
                counts[error] = counts.get(error, 0) + 1
                break
    errors = sorted(
        ((n, e) for e, n in counts.items()),
        key=lambda item: (-item[0], item[1]),
    )
    summary = BuildSummary(status, failed_steps, errors, no_effect_args, [])
    if summary.succeeded:
        return summary
    return dataclasses.replace(summary, output=_build_output(lines))


def parse_culprit_hashes(message: str) -> list[str]:
    """Returns the hashes in the "Chromium changes:" block of a message.

    `git cr commit --culprit` writes that block, one URL per culprit, ending at
    the first blank line. Links elsewhere in the body are not culprits.
    """
    hashes = []
    in_block = False
    for line in message.splitlines():
        if line.strip() == 'Chromium changes:':
            in_block = True
            continue
        if not in_block:
            continue
        if not line.strip():
            break
        for found in _CULPRIT_URL.findall(line):
            if found not in hashes:
                hashes.append(found)
    return hashes


def cherry_pick_origins(message: str) -> list[str]:
    """The commits an upstream release-branch commit was cherry-picked from."""
    return _CHERRY_PICKED.findall(message)


def _same_commit(hashes: list[str], others: list[str]) -> bool:
    """Whether any hash names the same commit as any other (short or full)."""
    return any(
        a.startswith(b) or b.startswith(a) for a in hashes for b in others
    )


@dataclass(frozen=True)
class Commit:
    sha: str
    subject: str
    # Culprits for a Brave commit; cherry-pick origins for a Chromium one.
    # Either way, the hashes that identify the upstream change.
    upstream: list[str]
    # The files a Chromium commit changed, when asked for.
    files: tuple[str, ...] = ()
    # The Gerrit Change-Ids of the upstream change, which every cherry-pick
    # of it keeps: a Chromium commit's own, or those of a Brave commit's
    # culprits, as its "Chromium changes:" block quotes them.
    change_ids: tuple[str, ...] = ()

    # An unquoted trailer: a revert or reland quotes the original's with `>`.
    _CHANGE_ID = re.compile(r'^[ \t]*Change-Id: (I[0-9a-f]{40})[ \t]*$', re.M)
    # As `git log` quotes it, indented: the Brave commit's own trailer isn't.
    _QUOTED_CHANGE_ID = re.compile(
        r'^[ \t]+Change-Id: (I[0-9a-f]{40})[ \t]*$', re.M
    )

    @classmethod
    def change_ids_in(cls, message: str) -> tuple[str, ...]:
        """The Change-Id trailers of a Chromium commit message."""
        return tuple(dict.fromkeys(cls._CHANGE_ID.findall(message)))

    @classmethod
    def culprit_change_ids(cls, message: str) -> tuple[str, ...]:
        """The Change-Ids of a Brave commit's culprits, from the upstream
        messages its "Chromium changes:" block quotes."""
        _, found, quoted = message.partition('Chromium changes:')
        if not found:
            return ()
        return tuple(dict.fromkeys(cls._QUOTED_CHANGE_ID.findall(quoted)))

    def identities(self) -> list[str]:
        """Every name the upstream change goes by here: hashes and
        Change-Ids, as `_same_commit` compares them."""
        return [*self.upstream, *self.change_ids]


# A ticked task's ``(fixed in `<subject>`)``. A subject holding backticks is
# written in a longer run (``fixed in `` [cr159] Pin `kFoo` ``), as in Markdown,
# and may wrap.
_FIXED_IN = re.compile(r'fixed\s+in\s+(`+)\s?((?:(?!\1).)+?)\s?\1(?!`)', re.S)


def fixed_in_subjects(text: str) -> tuple[str, ...]:
    """The subjects the ticked tasks of a tracker item record."""
    return tuple(' '.join(m.group(2).split()) for m in _FIXED_IN.finditer(text))


# A file a tracker item names, such as `chrome/browser/foo.cc:12` or a bare
# `foo_impl.mm`.
_TRACKER_PATH = re.compile(
    r'(?<![\w./-])((?:[\w-]+/)*[\w.-]+\.'
    r'(?:cc|h|mm|m|java|kt|ts|js|py|gn|gni|grd|grdp|mojom|proto|json|html|'
    r'css|xml|yaml|star))\b'
)

# How many candidate fixes `next-tracker` lists for an item ticked without a
# recorded subject.
_CANDIDATES = 5


@dataclass(frozen=True)
class TrackerMatch:
    """A newer branch's tracker item that concerns a bump's cherry-picks."""

    title: str
    # The picks whose origin the item cites.
    cited: list[Commit]
    # (file the item names, pick that changed it).
    named: list[tuple[str, Commit]]
    # Every file the item names, upstream's and Brave's.
    paths: tuple[str, ...] = ()
    # Its `- [x]` and `- [ ]` tasks.
    ticked: int = 0
    open: int = 0
    # The subjects its ticked tasks were fixed in (``fixed in `<subject>` ``).
    fixed_in: tuple[str, ...] = ()
    # The item's bullets and paragraphs that cite or name what matched.
    lines: tuple[str, ...] = ()

    @property
    def state(self) -> str:
        if self.ticked and not self.open:
            return 'ticked'
        if self.ticked:
            return 'partly ticked'
        return 'open'

    def fixes(self, base: str, branch: str) -> list[str]:
        """`<hash> <subject>` of the commits on *branch*, and not on *base*,
        that fixed the item's ticked tasks.

        By the subjects the tasks record. An item ticked without one gets the
        commits that changed a file it names instead, as candidates.
        """
        log = ['log', '--format=%h %s', f'{base}..{branch}']
        if self.fixed_in:
            return [
                line
                for subject in self.fixed_in
                for line in repository.brave.run_git(
                    *log, '--fixed-strings', f'--grep={subject}'
                ).splitlines()
                if line.split(' ', 1)[1] == subject
            ]
        if not self.paths:
            return []
        return repository.brave.run_git(
            *log, '--', *(f':(glob)**/{path}*' for path in self.paths)
        ).splitlines()

    @classmethod
    def find(
        cls, cherry_picks: list[Commit], tracker: str
    ) -> list[TrackerMatch]:
        """The items of *tracker* that cite a pick's origin, or name a file a
        pick changed: each `###` item, and the bullets of a `##` section
        before its first `###`, as an item named after the section.

        Tooling TODOs are requests for tools rather than regressions, so
        their section is left out.
        """
        tracker = re.split(r'^## Tooling TODOs', tracker, flags=re.M)[0]
        matches = []
        for item in re.split(r'^(?=#{2,3} )', tracker, flags=re.M)[1:]:
            title, _, body = item.partition('\n')
            cited = [
                pick
                for pick in cherry_picks
                if _same_commit(
                    [pick.sha, *pick.upstream], _CULPRIT_URL.findall(body)
                )
            ]
            paths = tuple(sorted(set(_TRACKER_PATH.findall(body))))
            named = [
                (path, pick)
                for path in paths
                for pick in cherry_picks
                if any(f == path or f.endswith(f'/{path}') for f in pick.files)
            ]
            if not cited and not named:
                continue
            matched = {path for path, _ in named}
            matches.append(
                cls(
                    title.lstrip('#').strip(),
                    cited,
                    named,
                    paths,
                    len(re.findall(r'^\s*- \[x\]', body, flags=re.M)),
                    len(re.findall(r'^\s*- \[ \]', body, flags=re.M)),
                    fixed_in_subjects(body),
                    tuple(
                        block
                        for block in cls._blocks(body)
                        if matched & set(_TRACKER_PATH.findall(block))
                        or any(
                            _same_commit(
                                [pick.sha, *pick.upstream],
                                _CULPRIT_URL.findall(block),
                            )
                            for pick in cited
                        )
                    ),
                )
            )
        return matches

    @staticmethod
    def _blocks(body: str) -> list[str]:
        """*body*'s paragraphs and bullets, each on one line."""
        blocks: list[list[str]] = []
        for line in body.splitlines():
            if not line.strip():
                blocks.append([])
            elif re.match(r'\s*- ', line) or not blocks:
                blocks.append([line])
            else:
                blocks[-1].append(line)
        return [' '.join(' '.join(b).split()) for b in blocks if b]


@dataclass(frozen=True)
class NextFix:
    """A Brave fix on a newer branch for an upstream change this bump picked."""

    cherry_pick: Commit
    branch: str
    fix: Commit


def match_next_fixes(
    cherry_picks: list[Commit], branches: dict[str, list[Commit]]
) -> list[NextFix]:
    """Pairs each cherry-pick with the newer branches' fixes for its origin.

    A fix cites the change by the hash it has on its own branch, which differs
    from the cherry-pick's, so both sides are compared by every name they are
    known by: the cherry-pick by its own hash, its origins and its Change-Id,
    a fix by its culprits, theirs, and the Change-Ids its message quotes.
    """
    return [
        NextFix(pick, branch, fix)
        for pick in cherry_picks
        for branch, fixes in branches.items()
        for fix in fixes
        if _same_commit([pick.sha, *pick.identities()], fix.identities())
    ]


def chromium_pathspec(path: str, cwd: Path, chromium_root: Path) -> str:
    """`path` as a pathspec relative to the Chromium checkout.

    Absolute paths and paths starting with `./` or `../` are taken relative to
    `cwd`; anything else is already relative to `src/`.
    """
    if not (os.path.isabs(path) or path.startswith(('./', '../'))):
        return path
    absolute = os.path.normpath(os.path.join(cwd, path))
    relative = os.path.relpath(absolute, os.path.normpath(chromium_root))
    if relative == '..' or relative.startswith('..' + os.sep):
        raise ValueError(f'{path} is outside the Chromium checkout')
    return Path(relative).as_posix()


def _split_range(revision_range: str) -> tuple[str, str]:
    old, sep, new = revision_range.partition('..')
    if not sep or not old or not new:
        raise ValueError(f'Expected OLD..NEW, got {revision_range!r}')
    return old, new


def choose_base(milestone: int, master_major: int) -> str:
    """Returns the branch `cr<milestone>` should be rebased onto.

    The previous milestone lives on `cr<milestone - 1>` until it lands on
    master, at which point master's Chromium version moves to that milestone.
    Whether `origin/cr<milestone - 1>` still exists, or is an ancestor of
    master, says nothing: branches outlive their merges, and merges can be
    squashed.
    """
    if master_major >= milestone - 1:
        return 'origin/master'
    return f'origin/cr{milestone - 1}'


def _unpushed_commits(branch: str) -> int:
    """Commits on the local branch that origin's copy lacks (0 if no branch)."""
    brave = repository.brave
    try:
        brave.run_git(
            'rev-parse', '--verify', '--quiet', f'refs/heads/{branch}'
        )
    except subprocess.CalledProcessError:
        return 0
    return int(
        brave.run_git('rev-list', '--count', f'origin/{branch}..{branch}')
    )


def _remote_branch_exists(branch: str) -> bool:
    try:
        repository.brave.run_git(
            'ls-remote', '--exit-code', '--heads', 'origin', branch
        )
    except subprocess.CalledProcessError:
        return False
    return True


def _brockit_show(option: str, prefix: str) -> Version | None:
    """The version `brockit show <option>` prints after `prefix`, if any. When
    there is none, the error is printed."""
    result = subprocess.run(
        [_BROCKIT, 'show', option],
        cwd=repository.brave.root,
        check=False,
        capture_output=True,
        text=True,
    )
    output = result.stdout.strip()
    if output.startswith(prefix):
        return Version.from_value(output.rsplit(' ', 1)[-1])
    error = (result.stderr.strip() or output).splitlines()
    print(
        f'`brockit show {option}` failed: '
        f'{error[-1] if error else f"exit {result.returncode}"}'
    )
    return None


def _chromium_version(label: str) -> Version | None:
    """The version a `brockit lift --to` label resolves to, if it resolves."""
    return _brockit_show(f'--chromium-version-label={label}', 'version:')


def _rebased_on(base: Version, head: Version) -> Version | None:
    """The base's version where HEAD's own commits start.

    That is where `brockit rebase` starts replaying them from, found the same
    way: before the last bump, or the last major bump when the base is on
    another major.
    """
    label = '@previous' if base.major == head.major else '@previous-major'
    return _brockit_show(f'--from-ref-value={label}', 'base version:')


# Without a lift, a rebase over this many base commits or fewer isn't worth a
# run, unless the branch was last rebased longer than `_STALE_REBASE` ago, or it
# conflicts with the base.
_MAX_IDLE_BASE_COMMITS = 20
_STALE_REBASE = timedelta(hours=12)
# `prepare`'s exit status when the run isn't worth it.
NOT_WORTH_A_RUN = 3


def not_worth_a_run(
    lift: bool,
    base_commits: int,
    since_rebase: timedelta,
    conflicts: Sequence[str] = (),
    to_squash: bool = False,
) -> str | None:
    """Why a run would be wasted, or None when it's worth it.

    `base_commits` is how many commits the base has that the branch doesn't,
    `since_rebase` how long ago the branch was last rebased, `conflicts` the
    files the branch conflicts with the base in, and `to_squash` whether the
    branch has commits left for a rebase to squash.
    """
    if lift or to_squash:
        return None
    if base_commits == 0:
        return 'no lift, and nothing to rebase'
    if conflicts:
        return None
    if base_commits <= _MAX_IDLE_BASE_COMMITS and since_rebase <= _STALE_REBASE:
        hours = since_rebase.total_seconds() / 3600
        return (
            f'no lift, and only {base_commits} base commit(s) to rebase over, '
            f'{hours:.0f}h after the last rebase'
        )
    return None


def left_to_squash(base: str) -> bool | None:
    """Whether HEAD has commits `brockit rebase --squash-minor-bumps` would
    squash (fixups, repeated pinned subjects, minor bumps), whatever the
    base did since: by the dry run of a rebase of the commits the real
    rebase replays, from `branch_start()`, onto where they start. None when
    the dry run fails."""
    brave = repository.brave
    start = brave.run_git('rev-parse', branch_start('HEAD', base))
    returncode = subprocess.run(
        [
            _BROCKIT,
            'rebase',
            '--squash-minor-bumps',
            f'--from-ref={start}',
            f'--to-ref={start}',
            '--dry-run',
        ],
        cwd=brave.root,
        check=False,
        capture_output=True,
    ).returncode
    if returncode not in (0, _REBASE_NEEDED):
        return None
    return returncode == _REBASE_NEEDED


_SQUASH_MARKER = re.compile(r'^(?:(?:fixup|amend|squash)! )+')


def unsquashable_fixups(base: str) -> list[str]:
    """The `fixup!`, `amend!` and `squash!` commits the rebase onto `base`
    replays whose target isn't one of the commits it replays, so no rebase
    squashes them: a base commit, typically, which the branch can't rewrite.
    Matched as git's autosquash matches them, by subject prefix or hash."""
    brave = repository.brave
    start = brave.run_git('rev-parse', branch_start('HEAD', base))
    commits = [
        line.split(' ', 1)
        for line in brave.run_git(
            'log', '--reverse', '--format=%H %s', f'{start}..HEAD'
        ).splitlines()
    ]
    stuck = []
    for index, (sha, subject) in enumerate(commits):
        marker = _SQUASH_MARKER.match(subject)
        if not marker:
            continue
        target = subject[marker.end() :]
        if not any(
            other.startswith(target) or other_sha.startswith(target)
            for other_sha, other in commits[:index]
            if not _SQUASH_MARKER.match(other)
        ):
            stuck.append(f'{sha[:11]} {subject}')
    return stuck


def _since_rebase(base: str, head: str = 'HEAD') -> timedelta:
    """How long ago `head` was last rebased onto `base`: a rebase rewrites
    every commit, so the oldest one's committer date says when, which a
    commit pushed on top later doesn't change."""
    brave = repository.brave
    commits = brave.run_git('rev-list', '--reverse', f'{base}..{head}').split()
    stamp = brave.run_git(
        'log', '-1', '--format=%ct', commits[0] if commits else head
    )
    return datetime.now() - datetime.fromtimestamp(int(stamp))


def merge_conflicts(base: str, head: str = 'HEAD') -> list[str]:
    """The files merging `head` into `base` conflicts in, as the branch's
    pull request shows them on GitHub."""
    try:
        # `--quiet` exits 0 even on conflicts; `--name-only` exits 1 then.
        repository.brave.run_git(
            'merge-tree',
            '--write-tree',
            '--name-only',
            '--no-messages',
            # GitHub doesn't follow a file the base renamed, which a lift's
            # whole milestone of changes makes likely, and shows the branch's
            # change to the old path as a conflict.
            '-Xno-renames',
            head,
            base,
        )
    except subprocess.CalledProcessError as e:
        if e.returncode != 1:
            raise
        # The merged tree's id, then one conflicted path per line.
        return e.stdout.strip().splitlines()[1:]
    return []


def maintenance_target(
    milestone: int, current: Version, releases: list[Version | None]
) -> Version | None:
    """The tag a branch with a newer cr<N+1> above it should lift to, if any.

    Such a branch no longer follows `@latest-for-branch`: it only moves to a
    beta or stable release of its own milestone newer than its current tag.
    """
    return max(
        (
            release
            for release in releases
            if release is not None
            and release.major == milestone
            and release > current
        ),
        default=None,
    )


class UnknownBranch(Exception):
    """ChromiumDash couldn't say whether a milestone has branched."""


def milestone_branch(milestone: int) -> int | None:
    """The build number Chromium branched `milestone` at, per ChromiumDash,
    or None while it hasn't branched."""
    try:
        return chromiumdash.milestone_branch(milestone)
    except chromiumdash.ChromiumDashError as e:
        raise UnknownBranch(str(e)) from e


def lifts_branched_minor_bump(
    current: Version, tag: Version, branch: int | None
) -> bool:
    """Whether a head branch on `current` lifts to `tag`, a minor bump of it
    (only PATCH moves), which it otherwise skips: once its milestone has
    branched at `current`'s build, its milestone's tags only move PATCH. It
    stays the head branch, and so lifts them, until cr<N+1> is created."""
    return (
        tag.parts[:3] == current.parts[:3]
        and tag > current
        and branch == current.parts[2]
    )


def moves_to_master(milestone: int, base: str, fork_major: int | None) -> bool:
    """Whether this rebase is the one moving cr<milestone> onto master.

    That happens once, right after the previous milestone lands on master:
    master is then the base, but the branch still forked from master before
    master reached milestone - 1. `fork_major` is the Chromium major at the
    merge-base of origin/cr<milestone> and origin/master.
    """
    return (
        base == 'origin/master'
        and fork_major is not None
        and fork_major < milestone - 1
    )


def _fork_major(branch: str) -> int | None:
    fork = repository.brave.run_git(
        'merge-base', f'origin/{branch}', 'origin/master'
    )
    return Version.from_git(fork).major


def chromium_mismatch() -> str | None:
    """Says how the Chromium checkout is off the branch's version, if it is.

    `brockit rebase` regenerates conflicted patches from their plasters
    against the checkout, only when it is on the version rebased so far: the
    branch's own, for almost all of its commits. The checkout's version is
    `HEAD:chrome/VERSION`, as Brockit reads it: Brave's patches rewrite the
    working copy with Brave's own version.
    """
    checkout = read_chromium_version_file()
    branch = Version.from_git('HEAD')
    if checkout == branch:
        return None
    return f'Chromium is checked out at {checkout}, the branch is on {branch}'


def sync_chromium(run: Run) -> int:
    """Runs `pnpm run sync`, logged in the run's directory."""
    log = run.log('sync')
    with log.open('wb') as file:
        returncode = subprocess.run(
            ['pnpm', 'run', 'sync'],
            cwd=repository.brave.root,
            stdout=file,
            stderr=subprocess.STDOUT,
            check=False,
        ).returncode
    if returncode:
        print(f'`pnpm run sync` failed on {run.branch}; see {log}.')
    return returncode


def _synced_tooling(milestone: int, branch: str) -> bool:
    """Whether HEAD is where `sync_tooling.py` left cr<milestone>: on top of
    origin's, with the tooling it cherry-picked from the newer branches."""
    marker = Run.cr(milestone).state / 'synced-head'
    if not marker.exists():
        return False
    brave = repository.brave
    head = brave.run_git('rev-parse', 'HEAD')
    if marker.read_text(encoding='utf-8').strip() != head:
        return False
    try:
        brave.run_git('merge-base', '--is-ancestor', f'origin/{branch}', 'HEAD')
    except subprocess.CalledProcessError:
        return False
    return True


def _no_lift_plan(base: str, current: Version) -> tuple[bool, str] | None:
    """For a run that only rebases: whether it regenerates, and the summary
    lines saying so. None when the version the branch starts from on the
    base can't be found.

    A base bump brings its own regen commits, which conflict with the
    branch's: the rebase drops the branch's, and `brockit regen` remakes
    them. Without one, the rebase keeps them.
    """
    base_version = Version.from_git(base)
    rebased_on = _rebased_on(base_version, current)
    if rebased_on is None:
        return None
    summary = f'- Branch range: {base_version}..{current}\n'
    if rebased_on != base_version:
        return True, summary + (
            f'- No lift needed, but {base} moved from {rebased_on} to '
            f'{base_version}: rebase discarding the regen changes, then run '
            '`brockit regen`, build Linux only, and stop.'
        )
    return False, summary + (
        '- No lift needed: rebase only, keeping the regen changes. Then sync, '
        'build Linux only, and stop.'
    )


def _cmd_autofix(args: argparse.Namespace) -> int:
    """Starts an autofix run: cr<N> as GitHub has it, with no rebase."""
    if isinstance(args.target, Version):
        return ChannelBump(args.target, args.skip_channel).autofix(
            dry_run=args.dry_run
        )
    if args.skip_channel:
        print('--skip-channel is for a channel bump, given a tag.')
        return 1
    brave = repository.brave
    run = Run.cr(args.target)
    branch = run.branch
    if brave.is_rebase_in_progress():
        print('A rebase is in progress; finish or abort it first.')
        return 1
    dry_run = run.set_dry_run(args.dry_run)
    if brave.run_git('status', '--porcelain', '--untracked-files=no'):
        print(
            f'Tracked files have changes, and resetting {branch} would '
            'discard them. Commit or stash them first.'
        )
        return 1
    if not _remote_branch_exists(branch):
        print(f'{branch} is not on GitHub: there is no CI to fix.')
        return 1
    brave.run_git('fetch', 'origin', 'master', branch)
    # The tooling `sync_tooling.py` picked from the newer branches is the
    # run's own, and what it runs: kept, and pushed with the fixups.
    synced = _synced_tooling(run.milestone, branch)
    if not synced and (unpushed := _unpushed_commits(branch)):
        print(
            f'Local {branch} has {unpushed} commit(s) that origin/{branch} '
            'lacks, and resetting it would drop them. Push or drop them first.'
        )
        return 1
    base = choose_base(run.milestone, Version.from_git('origin/master').major)
    if base != 'origin/master':
        brave.run_git('fetch', 'origin', base.removeprefix('origin/'))
    start = brave.run_git('rev-parse', 'HEAD') if synced else f'origin/{branch}'
    brave.run_git('checkout', '-B', branch, start)
    brave.run_git('branch', f'--set-upstream-to={base}')
    head = brave.run_git('rev-parse', 'HEAD')
    Publish.record_start(run, brave.run_git('rev-parse', f'origin/{branch}'))
    run.lift_target_file.write_text('none\n', encoding='utf-8')
    where = (
        f'kept on origin/{branch} with the tooling `sync_tooling.py` picked'
        if synced
        else f'reset to origin/{branch}'
    )
    summary = dry_run + (
        f'- Autofix run: {branch} {where} ({head[:12]}), upstream {base}. No '
        'lift, no rebase; fixes go out with `publish --no-rebase`.'
    )
    mismatch = chromium_mismatch()
    if mismatch:
        summary += f'\n- {mismatch}: synced.'
    print(summary)
    run.append_report(f'autofix {run.milestone}', summary)
    if mismatch:
        return sync_chromium(run)
    return 0


class RunPlan:
    """Whether a run of cr<N> lifts, and whether it is worth running at all.

    Read from HEAD, the branch as checked out, and its base, changing
    nothing: `prepare` acts on it, and `plan` only reports it, so that the
    recipe can skip the tooling sync of a run that won't lift or rebase.
    """

    def __init__(self, milestone: int, base: str, exists: bool):
        self.milestone = milestone
        self.base = base
        self.exists = exists
        self.branch = f'cr{milestone}'
        # What `prepare` reports, added to as the plan is made.
        self.summary = ''
        # The `--to` of the lift, or None for none.
        self.lift_to: str | None = None
        # Whether a run without a lift regenerates after its rebase.
        self.regen = False

    @classmethod
    def fetched(cls, milestone: int) -> RunPlan:
        """The plan of a run of cr<milestone>, with the branch and its base
        fetched; a branch GitHub doesn't have yet needs nothing fetched."""
        brave = repository.brave
        branch = f'cr{milestone}'
        if not _remote_branch_exists(branch):
            return cls(milestone, '', exists=False)
        brave.run_git('fetch', 'origin', 'master', branch)
        base = choose_base(milestone, Version.from_git('origin/master').major)
        if base != 'origin/master':
            brave.run_git('fetch', 'origin', base.removeprefix('origin/'))
        return cls(milestone, base, exists=True)

    def verdict(self) -> tuple[str, str] | None:
        """What the run does, `lift`, `rebase` or `none`, and why; None,
        having said why, when that can't be told."""
        if not self.exists:
            return (
                'lift',
                f'{self.branch} is new: its first lift is worth a run.',
            )
        if not self.decide_lift():
            return None
        if self.lift_to:
            return 'lift', f'Lift, to {self.lift_to}.'
        if reason := self.not_worth():
            return 'none', f'Not worth a lift run: {reason}.'
        return 'rebase', 'Rebase, without a lift.'

    def decide_lift(self) -> bool:
        """Sets `lift_to` (and `regen` without a lift). False, having said
        why, when that can't be told."""
        branch = self.branch
        # Once cr<N+1> exists, cr<N> is no longer the head branch, and only
        # follows its milestone's beta and stable releases.
        maintenance = self.exists and _remote_branch_exists(
            f'cr{self.milestone + 1}'
        )
        current = Version.from_git('HEAD')
        if maintenance:
            beta = _chromium_version('@latest-beta')
            stable = _chromium_version('@latest-stable')
            failed = [
                label
                for label, version in (
                    ('@latest-beta', beta),
                    ('@latest-stable', stable),
                )
                if version is None
            ]
            if failed:
                print(
                    f'Could not resolve {" and ".join(failed)}, so whether '
                    f'{branch} needs a lift is unknown.'
                )
                return False
            target = maintenance_target(self.milestone, current, [beta, stable])
            self.lift_to = str(target) if target else None
            base_version = Version.from_git(self.base)
            self.summary += (
                f'- Maintenance run: origin/cr{self.milestone + 1} exists, so '
                f'{branch} lifts only to a beta or stable release of '
                f'M{self.milestone}.\n'
                f'- {branch} is on {current}; @latest-beta is {beta}, '
                f'@latest-stable is {stable}.\n'
            )
            if target:
                # The ranges the run will have once lifted, rather than now.
                self.summary += (
                    f'- Lift needed: to {target}.\n'
                    f'- Bump range: {current}..{target}\n'
                    f'- Branch range, once lifted: {base_version}..{target}'
                )
        else:
            self.lift_to = '@latest-for-branch'
            tag = _chromium_version(f'@latest-m{self.milestone}')
            self.summary += (
                f'- Target tag (@latest-m{self.milestone}): '
                f'{tag or "unknown"}.\n'
            )
            # A head branch already on its milestone's latest tag lifts
            # nothing, nor does it lift to a minor bump of its tag (only
            # PATCH moves): not worth a run's hassle until the build number
            # moves too, except once its milestone has branched, when only
            # PATCH moves.
            if (
                self.exists
                and tag is not None
                and tag.parts[:3] == current.parts[:3]
                and not self._lifts_branched_minor_bump(current, tag)
            ):
                self.lift_to = None
                if tag != current:
                    self.summary += (
                        f'- {tag} is only a minor bump of {current}: no lift.\n'
                    )
        if self.exists and not self.lift_to:
            plan = _no_lift_plan(self.base, current)
            if plan is None:
                print(f'Could not find the base version {branch} starts from.')
                return False
            self.regen, plan_summary = plan
            self.summary += plan_summary
        return True

    def _lifts_branched_minor_bump(
        self, current: Version, tag: Version
    ) -> bool:
        """`lifts_branched_minor_bump`, saying why in the summary."""
        if tag == current:
            return False
        try:
            branch = milestone_branch(self.milestone)
        except UnknownBranch as e:
            self.summary += (
                f'- Could not tell whether M{self.milestone} has branched '
                f'({e}), so its minor bumps are skipped.\n'
            )
            return False
        if not lifts_branched_minor_bump(current, tag, branch):
            return False
        self.summary += (
            f'- M{self.milestone} branched at {branch} and '
            f'origin/cr{self.milestone + 1} doesn\'t exist yet, so {branch}.x '
            f'minor bumps are lifted: to {tag}.\n'
        )
        return True

    def not_worth(self) -> str | None:
        """Why the run isn't worth it, after `decide_lift`, if it isn't."""
        lifts = bool(self.lift_to)
        base_commits = int(
            repository.brave.run_git(
                'rev-list', '--count', f'HEAD..{self.base}'
            )
        )
        conflicts = (
            merge_conflicts(self.base) if base_commits and not lifts else []
        )
        if conflicts:
            self.summary += (
                f'\n- {self.branch} conflicts with {self.base} in '
                f'{len(conflicts)} file(s), so it is rebased however little it '
                f'is behind: {", ".join(conflicts)}.'
            )
        to_squash = False if lifts else left_to_squash(self.base)
        if to_squash:
            self.summary += (
                f'\n- {self.branch} has fixups or repeated pinned commits left '
                'to squash, so it is rebased however little it is behind.'
            )
        elif to_squash is None:
            self.summary += (
                f'\n- `brockit rebase --dry-run` failed, so whether '
                f'{self.branch} has commits left to squash is unknown.'
            )
        stuck = unsquashable_fixups(self.base)
        if stuck:
            # A `cr<N>` base's commits are rewritten by its own runs, so a
            # fixup of one belongs there; master's and a channel's aren't.
            action = (
                f'it belongs on {self.base}, whose commit it fixes'
                if re.fullmatch(r'(?:origin/)?cr\d+', self.base)
                else 'reword each into a commit of its own'
            )
            self.summary += (
                f'\n- {len(stuck)} fixup(s) on {self.branch} target commits '
                f'only {self.base} has, so no rebase squashes them: '
                f'{action}.\n' + ''.join(f'  - `{line}`\n' for line in stuck)
            )
        return not_worth_a_run(
            lifts,
            base_commits,
            _since_rebase(self.base),
            conflicts,
            bool(to_squash),
        )


def _cmd_plan(args: argparse.Namespace) -> int:
    verdict = RunPlan.fetched(args.target).verdict()
    if verdict is None:
        return 1
    action, why = verdict
    print(why)
    return NOT_WORTH_A_RUN if action == 'none' else 0


def _cmd_prepare(args: argparse.Namespace) -> int:
    if isinstance(args.target, Version):
        return ChannelBump(args.target, args.skip_channel).prepare(
            force=args.force, dry_run=args.dry_run
        )
    if args.skip_channel:
        print('--skip-channel is for a channel bump, given a tag.')
        return 1
    brave = repository.brave
    run = Run.cr(args.target)
    milestone, branch = run.milestone, run.branch
    if brave.is_rebase_in_progress():
        print('A rebase is in progress; finish or abort it first.')
        return 1
    if not args.force and brave.run_git(
        'status', '--porcelain', '--untracked-files=no'
    ):
        print(
            f'Tracked files have changes, and resetting {branch} would '
            'discard them. Commit or stash them, or pass --force.'
        )
        return 1

    # A new milestone has no branch yet; it starts from its base instead.
    exists = _remote_branch_exists(branch)
    synced = False
    if exists and not args.force:
        brave.run_git('fetch', 'origin', branch)
        # Commits `sync_tooling.py` just made are the run's own.
        synced = _synced_tooling(milestone, branch)
        if not synced and (unpushed := _unpushed_commits(branch)):
            print(
                f'Local {branch} has {unpushed} commit(s) that origin/{branch} '
                'lacks, and resetting it would drop them. Push them, or pass '
                '--force.'
            )
            return 1
    brave.run_git('fetch', 'origin', 'master', *([branch] if exists else []))
    master_version = Version.from_git('origin/master')
    base = choose_base(milestone, master_version.major)
    if base != 'origin/master':
        brave.run_git('fetch', 'origin', base.removeprefix('origin/'))

    transition = exists and moves_to_master(
        milestone, base, _fork_major(branch)
    )

    start = f'origin/{branch}' if exists else base
    if synced:
        start = brave.run_git('rev-parse', 'HEAD')
    brave.run_git('checkout', '-B', branch, start)
    # A stopped run's lift is not this run's to continue.
    run.lift_stopped_file.unlink(missing_ok=True)
    # What `publish` takes as GitHub's tip when the run started.
    Publish.record_start(
        run,
        brave.run_git('rev-parse', f'origin/{branch}' if synced else 'HEAD'),
    )
    brave.run_git('branch', f'--set-upstream-to={base}')
    upstream = brave.run_git('rev-parse', '--abbrev-ref', '@{upstream}')
    if upstream != base:
        print(f'Upstream is {upstream}, expected {base}.')
        return 1
    if synced:
        picked = brave.run_git('rev-list', '--count', f'origin/{branch}..HEAD')
        where = (
            f'kept on origin/{branch} with the {picked} tooling commit(s) '
            '`sync_tooling.py` picked from the newer branches'
        )
    else:
        where = f'{"reset to" if exists else "created from"} {start}'
    summary = run.set_dry_run(args.dry_run) + (
        f'- master is on Chromium {master_version}.\n'
        f'- {branch} {where}.\n'
        f'- Upstream (base): {base}.\n'
    )

    plan = RunPlan(milestone, base, exists)
    plan.summary = summary
    if not plan.decide_lift():
        return 1
    lift_to, regen = plan.lift_to, plan.regen
    summary = plan.summary.rstrip('\n')
    run.lift_target_file.write_text(f'{lift_to or "none"}\n', encoding='utf-8')
    if exists and not args.always:
        plan.summary = summary
        reason = plan.not_worth()
        summary = plan.summary
        if reason:
            summary += (
                f'\n- Not worth a lift run: {reason}. No rebase: carry on '
                'with an autofix run of the CI; `--always` runs the lift '
                'anyway.'
            )
            print(summary)
            run.append_report(f'prepare {milestone}', summary)
            return NOT_WORTH_A_RUN
    if not exists:
        summary += (
            '\n- New milestone: no rebase; publish at the end once the '
            'builds pass.'
        )
    if transition:
        summary += (
            f'\n- Base moves to origin/master: cr{milestone - 1} has '
            f'landed, and {branch} still forks from master before it. Expect '
            "conflicts from master's own changes in this rebase, and retarget "
            f"{branch}'s pull request at master (the CI job's call)."
        )
    # A new branch has nothing of its own to rebase yet.
    do_rebase = exists and not args.no_rebase
    mismatch = chromium_mismatch() if do_rebase else None
    if mismatch:
        summary += f'\n- {mismatch}: synced before the rebase.'
    print(summary)
    run.append_report(f'prepare {milestone}', summary)

    if not do_rebase:
        return 0
    if mismatch and (returncode := sync_chromium(run)):
        return returncode
    cmd = [_BROCKIT, 'rebase', '--squash-minor-bumps']
    # Without a lift or `brockit regen` to remake them, they must stay.
    if lift_to or regen:
        cmd.append('--discard-regen-changes')
    return subprocess.run(cmd, cwd=brave.root, check=False).returncode


# The lines of a diff's file header, which say nothing about its content.
_DIFF_HEADER = (
    '--- ',
    '+++ ',
    'index ',
    'new file mode',
    'deleted file mode',
    'old mode',
    'new mode',
)


def _patch_line(line: str) -> str | None:
    """A line of a `.patch` file as its content: its own removed and added
    lines and file headers, and its hunks' function names, but not its
    context, hunk positions or `index` lines, which follow upstream."""
    if line.startswith('@@'):
        name = line.split('@@', 2)[-1].strip()
        return f'@@ {name}' if name else None
    if not line or line.startswith((' ', 'index ')):
        return None
    return line


def content_fingerprint(diff: str) -> dict[str, tuple]:
    """What a diff without context lines (`-U0`) changes, as a rebase alone
    doesn't change it: per file, the lines it removes and adds, in order,
    without hunk positions. A `.patch` file counts by `_patch_line`, as lines
    whose net count changed: what a refresh removes and adds back cancels.
    """
    lines: dict[str, list[str]] = {}
    path = ''
    for line in diff.splitlines():
        if line.startswith('diff --git '):
            path = line.rsplit(' b/', 1)[-1]
            lines.setdefault(path, [])
        elif path and not line.startswith(('@@', *_DIFF_HEADER)):
            lines[path].append(line)
    fingerprint: dict[str, tuple] = {}
    for path, changed in lines.items():
        if not path.endswith('.patch'):
            fingerprint[path] = tuple(changed)
            continue
        net: Counter[str] = Counter()
        for line in changed:
            if line[:1] in '+-' and (inner := _patch_line(line[1:])):
                net[inner] += 1 if line[0] == '+' else -1
        if counts := sorted((line, n) for line, n in net.items() if n):
            fingerprint[path] = tuple(counts)
    return fingerprint


class Publish:
    """`autolift.py publish`: brings cr<N> up to date with origin, and pushes.

    In order: cherry-picks what landed on origin's cr<N> since the run
    started; moves the upstream to the base's latest tip, once per run; runs
    `brockit rebase --squash-minor-bumps` if that would change the branch,
    with `--discard-regen-changes` and a `brockit regen` after it if the base
    had a lift of its own; and, once a branch it changed has been rebuilt and
    passes the presubmit against its upstream, force-pushes it with a lease.

    Its state between rounds lives in the run's directory, and what it does
    goes to the run's report, however the round ends.
    """

    # Exit status when the branch changed and wants a rebuild, or GitHub
    # moved just before the push: run publish again.
    AGAIN = 2

    # Picks and rebases leave the checkout behind the branch's DEPS and
    # patches, so the rebuild always syncs first.
    REBUILD = (
        'The branch changed: run `pnpm run sync`, rebuild, then run '
        '`publish --built`.'
    )

    @dataclass(frozen=True)
    class Ready:
        """A branch that passed every check, and the push it is ready for."""

        head: str
        # GitHub's tip to push over, with a lease ('' for a new branch).
        expected: str
        new: bool

    def __init__(self, run: Run, builds: bool = True):
        self.target_run = run
        self.branch = run.branch
        # Whether the run builds the branch, and so rebuilds and presubmits it
        # whenever `publish` changes it: all but a channel bump's lower
        # channels, which their pull requests' CI covers.
        self.builds = builds
        self._brave = repository.brave
        self._notes: list[str] = []

    @classmethod
    def record_start(cls, run: Run, commit: str) -> None:
        """Records the commit `prepare` reset the branch to, for a new run."""
        publish = cls(run)
        for name in (
            'synced',
            'base-synced',
            'rebuild-needed',
            'regen-needed',
            'presubmit-passed',
            REVIEW,
        ):
            publish._state(name).unlink(missing_ok=True)
        publish._state('start').write_text(f'{commit}\n', encoding='utf-8')

    def run(
        self, *, built: bool, rebase: bool = True, allow_new: bool = False
    ) -> int:
        """Publishes the branch. Without `rebase`, for an autofix run, the
        base isn't caught up with and nothing is regenerated: only what
        landed on GitHub is picked, and only fixups, pinned subjects and the
        tooling `sync_tooling.py` picked are pushed (any commit with
        `allow_new`), squashed in place onto the branch's fork point, so that
        no `brockit rebase` is left to do.
        """
        ready = self.ready(built=built, rebase=rebase, allow_new=allow_new)
        if isinstance(ready, int):
            return ready
        return self.push(ready)

    def ready(
        self, *, built: bool, rebase: bool = True, allow_new: bool = False
    ) -> int | Publish.Ready:
        """Brings the branch up to date and checks it, without pushing.

        Returns the push it is ready for, or an exit status to stop with: 0
        when there is nothing to push.
        """
        try:
            return self._ready(built=built, rebase=rebase, allow_new=allow_new)
        finally:
            self._flush_notes()

    def push(self, ready: Publish.Ready) -> int:
        """Pushes a branch `ready` found ready."""
        try:
            return self._finish(ready)
        finally:
            self._flush_notes()

    def _flush_notes(self) -> None:
        if self._notes:
            self.target_run.append_report(
                self.target_run.title(f'publish {self.target_run.argument}'),
                '\n'.join(f'- {note}' for note in self._notes),
            )
            self._notes = []

    def _own_fixes(self, remote: str, start: str) -> list[tuple[str, str]]:
        """`(sha, subject)` of the run's own commits, those GitHub's `remote`
        has no copy of, other than the tooling `sync_tooling.py` picked."""
        own = self._brave.run_git(
            'log',
            '--reverse',
            '--right-only',
            '--cherry-pick',
            '--format=%H%x00%s',
            f'{remote}...HEAD',
        )
        picked = self.picked_tooling(start)
        commits = (line.split('\x00', 1) for line in own.splitlines())
        return [(sha, subject) for sha, subject in commits if sha not in picked]

    def _refused(
        self, fixes: list[tuple[str, str]], remote: str, allow_new: bool
    ) -> bool:
        """Whether `fixes` include any that a push without a rebase can't
        carry."""
        brave = self._brave
        refused = [
            subject
            for _, subject in fixes
            if not allow_new and not squashes_into_branch(subject)
        ]
        merges = brave.run_git('rev-list', '--merges', f'{remote}..HEAD')
        if not refused and not merges:
            return False
        self._note(
            'Not pushing: without a rebase, only fixups, pinned-subject '
            "commits and the tooling `sync_tooling.py` picked go "
            '(`--allow-new` for a fix with no commit to fix up), and no '
            'merges. Refused:'
        )
        self._notes += [f'  - `{subject}`' for subject in refused]
        self._notes += [f'  - merge {sha[:12]}' for sha in merges.split()]
        return True

    def _not_ready(self) -> str | None:
        """Why the checkout can't be published from, if it can't."""
        if self._brave.current_branch() != self.branch:
            return f'Check out {self.branch} first.'
        if stopped := self._in_progress():
            return f'A {stopped} is in progress; finish it first.'
        if self._brave.run_git('status', '--porcelain', '--untracked-files=no'):
            return 'Tracked files have changes; commit them first.'
        return None

    def picked_tooling(self, tip: str) -> set[str]:
        """The commits `sync_tooling.py` picked onto `tip` this run, from the
        newer branches: they go with the fixups."""
        marker = self._state('synced-head')
        if not marker.exists():
            return set()
        synced = marker.read_text(encoding='utf-8').strip()
        try:
            self._brave.run_git('merge-base', '--is-ancestor', tip, synced)
            self._brave.run_git('merge-base', '--is-ancestor', synced, 'HEAD')
        except subprocess.CalledProcessError:
            return set()
        return set(self._brave.run_git('rev-list', f'{tip}..{synced}').split())

    def _ready(
        self, *, built: bool, rebase: bool, allow_new: bool
    ) -> int | Publish.Ready:
        brave = self._brave
        if reason := self._not_ready():
            print(reason)
            return 1
        rebuild = self._state('rebuild-needed')
        if rebuild.exists():
            if not built and self.builds:
                print(self.REBUILD)
                return self.AGAIN
            rebuild.unlink()

        self._refresh_origin()
        remote = self._origin_tip(self.branch)
        new = remote is None
        if new:
            expected = ''
        elif not (start := self._state('start')).exists():
            print(
                f'Run `autolift.py prepare {self.target_run.argument}` first.'
            )
            return 1
        else:
            synced = self._state('synced')
            expected = (
                (synced if synced.exists() else start)
                .read_text(encoding='utf-8')
                .strip()
            )

        if not rebase:
            if new:
                print(
                    f'{self.branch} is not on GitHub: publish it with a rebase.'
                )
                return 1
            start_commit = self._state('start').read_text(encoding='utf-8')
            fixes = self._own_fixes(remote, start_commit.strip())
            if not fixes:
                # Nothing of its own to push: no pick, no rebuild, no push.
                self._note(
                    'The autofix run committed no fixes: nothing to publish.'
                )
                return 0
            if self._refused(fixes, remote, allow_new):
                return 1

        # Set before changing anything, so that a pick or rebase that stops,
        # and is finished by hand, still asks for a sync and rebuild.
        head = brave.run_git('rev-parse', 'HEAD')
        rebuild.touch()
        if not new and remote != expected:
            if returncode := self._pick_landed(expected, remote):
                return returncode
            expected = remote
        if rebase:
            self._sync_base()
            if returncode := self._rebase():
                return returncode
        if brave.run_git('rev-parse', 'HEAD') != head:
            if self.builds:
                self._note(self.REBUILD)
                return self.AGAIN
            head = brave.run_git('rev-parse', 'HEAD')
            self._note(
                f'{self.branch} changed; a lower channel isn\'t built or '
                'checked, so its CI is left to cover it.'
            )
        if not rebase:
            if returncode := self._squash_in_place():
                return returncode
            # Squashing without conflicts leaves the tree as it was built.
            head = brave.run_git('rev-parse', 'HEAD')
        rebuild.unlink()

        if not new and head == expected:
            self._note(
                f'{self.branch} is unchanged since the run started; nothing '
                'pushed.'
            )
            return 0
        # A branch the run doesn't build is left to the CI, presubmit too.
        if self.builds and not self._presubmit(head):
            return 1
        return self.Ready(head=head, expected=expected, new=new)

    def _finish(self, ready: Publish.Ready) -> int:
        if reason := self._not_ready():
            print(reason)
            return 1
        if self._brave.run_git('rev-parse', 'HEAD') != ready.head:
            print(f'{self.branch} moved since it was found ready.')
            return 1
        if self.target_run.dry_run:
            over = f'over {ready.expected[:12]}' if ready.expected else 'new'
            self._note(
                f'Dry run: {self.branch} ({ready.head[:12]}) is ready to push '
                f'({over}); nothing pushed, and no pull request opened.'
            )
            self._note_for_review(ready.expected)
            return 0
        if ready.new:
            return self._push_new()
        if not self._push(ready.expected):
            return self.AGAIN
        # A later publish in the same run builds on this push.
        self._state('synced').write_text(f'{ready.head}\n', encoding='utf-8')
        self._note(f'Pushed {self.branch} over {ready.expected[:12]}.')
        self._note_for_review(ready.expected)
        return 0

    def _presubmit(self, head: str) -> bool:
        """Whether the presubmit passes against the upstream: over every
        commit the push carries, the picked ones included. Runs once per
        `head`."""
        passed = self._state('presubmit-passed')
        if (
            passed.exists()
            and passed.read_text(encoding='utf-8').strip() == head
        ):
            return True
        upstream = self._brave.run_git(
            'rev-parse', '--abbrev-ref', '@{upstream}'
        )
        log = self._state('presubmit.log')
        with log.open('w', encoding='utf-8') as output:
            returncode = subprocess.run(
                ['pnpm', 'run', 'presubmit', '--base', upstream],
                cwd=self._brave.root,
                stdout=output,
                stderr=subprocess.STDOUT,
                check=False,
            ).returncode
        if returncode:
            self._note(
                f'Not pushing: the presubmit against {upstream} has errors '
                f'(see {log}). Fix them as in step 7, then run `publish` '
                'again.'
            )
            return False
        passed.write_text(f'{head}\n', encoding='utf-8')
        return True

    def _note(self, message: str) -> None:
        print(message)
        self._notes.append(message)

    def _state(self, name: str) -> Path:
        return self.target_run.state / name

    def _brockit(self, *args: str) -> int:
        return subprocess.run(
            [_BROCKIT, *args],
            cwd=self._brave.root,
            check=False,
        ).returncode

    def _rebase_needed(
        self, rebase_args: list[str], onto: str = '@{upstream}'
    ) -> bool | None:
        """Whether `brockit rebase` would change the branch, by its
        `--dry-run`; None when that fails.

        A channel's own Brockit can predate `--dry-run` (cr157's master), and
        argparse's usage error exits 2, as `_REBASE_NEEDED` does: then the
        rebase is needed when the branch lacks `onto`, as a channel's single
        bump leaves nothing else to squash.
        """
        result = subprocess.run(
            [_BROCKIT, *rebase_args, '--dry-run'],
            cwd=self._brave.root,
            check=False,
            capture_output=True,
            text=True,
        )
        sys.stdout.write(result.stdout)
        sys.stdout.write(result.stderr)
        if 'unrecognized arguments: --dry-run' in result.stderr:
            self._note(
                'This Brockit has no `rebase --dry-run`: rebasing when the '
                f'branch lacks `{onto}`.'
            )
            try:
                self._brave.run_git('merge-base', '--is-ancestor', onto, 'HEAD')
            except subprocess.CalledProcessError:
                return True
            return False
        if result.returncode not in (0, _REBASE_NEEDED):
            return None
        return result.returncode == _REBASE_NEEDED

    def _in_progress(self) -> str | None:
        """A rebase or cherry-pick left stopped, if any."""
        if self._brave.is_rebase_in_progress():
            return 'rebase'
        try:
            self._brave.run_git(
                'rev-parse', '--verify', '--quiet', 'CHERRY_PICK_HEAD'
            )
        except subprocess.CalledProcessError:
            return None
        return 'cherry-pick'

    def _git_cache(self) -> tuple[str, str] | None:
        """(cache dir, mirrored URL) when `origin` fetches from a git cache.

        CI clones from a `git cache` mirror under `GIT_CACHE_PATH`: `origin`
        fetches from the mirror's directory, and pushes to GitHub.
        """
        cache_dir = os.environ.get('GIT_CACHE_PATH')
        fetch_url = self._brave.run_git('remote', 'get-url', 'origin')
        if not cache_dir or not Path(fetch_url).is_dir():
            return None
        return cache_dir, self._brave.run_git(
            'remote', 'get-url', '--push', 'origin'
        )

    def _refresh_origin(self) -> None:
        """Brings the git cache, if there is one, up to GitHub's branches.

        The mirror is only as recent as the job's start, which a long run
        outlives. Without a cache, `origin` is GitHub already.
        """
        if cache := self._git_cache():
            cache_dir, url = cache
            self._brave.run_git(
                'cache',
                'populate',
                '--cache-dir',
                cache_dir,
                url,
                '--reset-fetch-config',
                '--no-fetch-tags',
            )

    def _origin_tip(self, branch: str) -> str | None:
        """Fetches `origin/<branch>`, and returns its tip (None if it has none).

        As recent as `origin` is: `_refresh_origin()` first for GitHub's.
        """
        output = self._brave.run_git(
            'ls-remote', '--heads', 'origin', f'refs/heads/{branch}'
        )
        if not output:
            return None
        self._brave.run_git('fetch', 'origin', branch)
        return output.split()[0]

    def _landed_to_pick(
        self, expected: str, remote: str
    ) -> tuple[list[str], list[str]]:
        """The commits that landed on `remote` since `expected`, oldest first:
        those to pick, and those the branch already has.

        A commit is already here when git sees another with the same change
        on HEAD's side (`--cherry-pick`), which a pick of it earlier is, even
        with a fixup on top. A commit without a change is always picked: git
        takes all of those for the same, so one that rewords, reassigns or
        marks a commit (`amend!`, `reassign!`, `drop!`) would count as here
        whenever the branch has any other.
        """
        brave = self._brave
        landed = brave.run_git(
            'rev-list', '--reverse', f'{expected}..{remote}'
        ).split()
        new = set(
            brave.run_git(
                'rev-list',
                '--cherry-pick',
                '--right-only',
                f'HEAD...{remote}',
                f'^{expected}',
            ).split()
        )
        picks, already = [], []
        for commit in landed:
            changes = brave.run_git(
                'diff-tree', '--no-commit-id', '--name-only', '-r', commit
            )
            (picks if commit in new or not changes else already).append(commit)
        return picks, already

    def _describe(self, commits: list[str]) -> str:
        """`<hash> <subject>` of each of `commits`, in their order."""
        if not commits:
            return ''
        return self._brave.run_git(
            'log', '--no-walk=unsorted', '--format=%h %s', *commits
        )

    def _pick_landed(self, expected: str, remote: str) -> int | None:
        """Cherry-picks what landed on origin's branch since `expected`.

        Returns an exit status to stop with, or None once picked.
        """
        brave = self._brave
        try:
            brave.run_git('merge-base', '--is-ancestor', expected, remote)
        except subprocess.CalledProcessError:
            self._note(
                f'{self.branch} on GitHub was rewritten: {remote[:12]} no '
                f'longer contains {expected[:12]}. Not pushing.'
            )
            return 1
        # Recorded before picking: once the picks are done, `remote` is the
        # lease. Not before the check, or a rerun would push over a rewrite.
        self._state('synced').write_text(f'{remote}\n', encoding='utf-8')
        picks, already = self._landed_to_pick(expected, remote)
        self._note(f'Picked what landed on GitHub since {expected[:12]}:')
        self._notes += [
            f'  - `{line}`' for line in self._describe(picks).splitlines()
        ]
        if already:
            self._note('Not picked, already on the branch:')
            self._notes += [
                f'  - `{line}`' for line in self._describe(already).splitlines()
            ]
        try:
            if picks:
                # Brockit's `reassign!`/`drop!` markers are empty to begin
                # with, and `--empty=drop` only drops a pick that became so.
                brave.run_git(
                    'cherry-pick', '--allow-empty', '--empty=drop', *picks
                )
        except subprocess.CalledProcessError:
            self._note(
                'A cherry-pick conflicts. Resolve it, `git add` the files, '
                'run `git cherry-pick --continue`, and run publish again.'
            )
            return 1
        return None

    def _sync_base(self) -> None:
        """Moves the upstream to the base's latest tip, once per run.

        Only once: on a long run, master moves on between every two rounds,
        and following it each time would never get to the push. A base whose
        Chromium version moved had a lift of its own, which `_rebase` follows
        with a regen.
        """
        synced = self._state('base-synced')
        if synced.exists():
            return
        upstream = self._brave.run_git(
            'rev-parse', '--abbrev-ref', '@{upstream}'
        )
        base = upstream.removeprefix('origin/')
        before = self._brave.run_git('rev-parse', upstream)
        version = Version.from_git(upstream)
        after = self._origin_tip(base)
        if after is None:
            self._note(f'{base} is gone from GitHub; staying on {upstream}.')
            synced.write_text('gone\n', encoding='utf-8')
            return
        synced.write_text(f'{after}\n', encoding='utf-8')
        if before == after:
            return
        self._note(f'{upstream} moved: {before[:12]}..{after[:12]}.')
        if (lifted := Version.from_git(upstream)) != version:
            self._note(
                f'{upstream} had a lift of its own ({version}..{lifted}): '
                'rebasing without the regen changes, and regenerating them.'
            )
            self._state('regen-needed').touch()

    def _rebase(self) -> int:
        """Rebases if that would change the branch, and regenerates if asked.

        The rebase happens if the base moved, or anything is left to squash:
        picked fixups, or the minor bump the run's lift added. Returns an exit
        status to stop with, or 0.
        """
        regen = self._state('regen-needed')
        rebase_args = ['rebase', '--squash-minor-bumps']
        if regen.exists():
            rebase_args.append('--discard-regen-changes')
        needed = self._rebase_needed(rebase_args)
        if needed is None:
            self._note('`brockit rebase --dry-run` failed; not pushing.')
            return 1
        if needed:
            if mismatch := chromium_mismatch():
                self._note(f'{mismatch}: ran `pnpm run sync` first.')
                if returncode := sync_chromium(self.target_run):
                    return returncode
            self._note(f'Ran `brockit {" ".join(rebase_args)}`.')
            if returncode := self._brockit(*rebase_args):
                self._note(
                    'The rebase stopped. Finish it with `brockit rebase '
                    '--continue`, and run publish again.'
                )
                return returncode
        if regen.exists():
            self._note('Ran `brockit regen`.')
            if returncode := self._brockit('regen', '--infra-mode'):
                self._note('`brockit regen` failed; not pushing.')
                return returncode
            regen.unlink()
        return 0

    def _squash_in_place(self) -> int:
        """Squashes the run's fixups and repeated pinned subjects into their
        commits, rebasing onto the branch's own fork point rather than the
        base's tip. A branch `brockit rebase` would still change fails the
        Gerrit upload, its repeats sharing a Change-Id. Returns an exit status
        to stop with, or 0."""
        fork = self._brave.run_git('merge-base', '@{upstream}', 'HEAD')
        rebase_args = ['rebase', '--squash-minor-bumps', f'--to-ref={fork}']
        needed = self._rebase_needed(rebase_args, onto=fork)
        if needed is None:
            self._note('`brockit rebase --dry-run` failed; not pushing.')
            return 1
        if not needed:
            return 0
        self._note(
            f'Ran `brockit {" ".join(rebase_args)}`, to squash what the run '
            'committed without catching up with the base.'
        )
        if returncode := self._brockit(*rebase_args):
            self._note(
                'The squash stopped. Finish it with `brockit rebase '
                '--continue`, rebuild, and run publish again with `--built`.'
            )
            return returncode
        return 0

    def _push(self, expected: str) -> bool:
        """Force-pushes HEAD over `expected` ('' for none), if still there.

        Returns False, without pushing, if origin's branch moved on.
        """
        # A fetch right before the push makes sure nothing landed since the
        # last pick; the lease covers the moment between the two.
        self._refresh_origin()
        if (tip := self._origin_tip(self.branch) or '') != expected:
            self._note(
                f'{self.branch} moved on GitHub to '
                f'{tip[:12] or "a new branch"} just before the push. Not '
                'pushing; run publish again to pick it.'
            )
            return False
        # No --set-upstream: the upstream must stay the base, which is also
        # the base of the pull request.
        self._brave.run_git(
            'push',
            f'--force-with-lease=refs/heads/{self.branch}:{expected}',
            'origin',
            f'HEAD:refs/heads/{self.branch}',
        )
        return True

    def _push_new(self) -> int:
        """Pushes a new milestone, and opens its version issue and PR."""
        upstream = self._brave.run_git(
            'rev-parse', '--abbrev-ref', '@{upstream}'
        )
        ahead = self._brave.run_git('rev-list', '--count', f'{upstream}..HEAD')
        if not int(ahead):
            print(f'{self.branch} has no commits on top of {upstream}.')
            return 1
        if not self._push(''):
            return self.AGAIN
        self._state('synced').write_text(
            f'{self._brave.run_git("rev-parse", "HEAD")}\n', encoding='utf-8'
        )
        self._note(f'Pushed the new {self.branch}.')
        self._note_for_review('')
        return self.open_pull_request()

    def open_pull_request(self) -> int:
        """Opens the branch's version issue and pull request, with
        `brockit update-version-issue`, unless they are open already, or the
        run is a dry run."""
        if self.target_run.dry_run:
            return 0
        return self._brockit('update-version-issue')

    # Groups of `pinned_commits.PINNED_GROUPS` whose commits Brockit writes
    # itself.
    # Conflict-resolved patches aren't among them: they hold the agent's
    # resolutions.
    _BROCKIT_GROUPS = frozenset({'version', 'plaster_reruns', 'gnrt'})

    def _note_for_review(self, pushed_over: str) -> None:
        """Notes the pushed commits whose content the run changed, as URLs,
        as `_to_review` finds them since the push's `pushed_over`, and
        records them since the run's start for the `Outcome`.

        A squashed-in fixup counts; a commit only rebased doesn't, nor does
        a new one, which the Gerrit upload flags as a new CL.
        """
        url = self._commit_url_base()
        review = [
            f'  - [{subject}]({url}{sha})'
            for sha, subject in self._to_review(pushed_over)
        ]
        if review:
            self._notes.append(f'To review ({len(review)}):')
            self._notes.extend(review)
        else:
            self._notes.append('Nothing to review: no commit changed.')
        # Against the run's start, so that a later push in the same run keeps
        # what an earlier one pushed.
        start = self._state('start')
        since = (
            start.read_text(encoding='utf-8').strip() if start.exists() else ''
        )
        self._state(REVIEW).write_text(
            json.dumps(
                [
                    {
                        'branch': self.branch,
                        'commit': {'sha': sha, 'subject': subject},
                        'url': f'{url}{sha}',
                    }
                    for sha, subject in self._to_review(since)
                ]
            )
            + '\n',
            encoding='utf-8',
        )

    def _to_review(self, pushed_over: str) -> list[tuple[str, str]]:
        """`(sha, subject)` of the commits since the upstream whose content
        changed from `pushed_over`'s ('' for none), but those Brockit writes.

        Commits pair up by Change-Id, which rebases keep, or by subject
        without one; a group sharing one (pinned commits left unsquashed)
        counts as one. Content is `content_fingerprint`'s, which a rebase
        alone doesn't change. A commit with no counterpart is new, which the
        Gerrit upload flags as a new CL.
        """
        if not pushed_over:
            return []
        upstream = self._brave.run_git(
            'rev-parse', '--abbrev-ref', '@{upstream}'
        )
        before = self._diffs_by_change(f'{upstream}..{pushed_over}')
        after = self._diffs_by_change(f'{upstream}..HEAD')
        return [
            (sha, subject)
            for key, (sha, subject, diff) in after.items()
            if key in before
            and not self._written_by_brockit(subject)
            and content_fingerprint(diff) != content_fingerprint(before[key][2])
        ]

    def session_commits(self, since: str = '') -> list[tuple[str, str, str]]:
        """`(sha, subject, diff)` of the commits since the upstream that the
        run made or changed since its start (or `since`), paired as
        `_to_review` pairs them, oldest first, but those Brockit writes: what
        the run wrote."""
        if not since:
            start = self._state('start')
            since = (
                start.read_text(encoding='utf-8').strip()
                if start.exists()
                else ''
            )
        upstream = self._brave.run_git(
            'rev-parse', '--abbrev-ref', '@{upstream}'
        )
        before = self._diffs_by_change(f'{upstream}..{since}') if since else {}
        return [
            (sha, subject, diff)
            for key, (sha, subject, diff) in self._diffs_by_change(
                f'{upstream}..HEAD'
            ).items()
            if not self._written_by_brockit(subject)
            and (
                key not in before
                or content_fingerprint(diff)
                != content_fingerprint(before[key][2])
            )
        ]

    def _diffs_by_change(
        self, revision_range: str
    ) -> dict[str, tuple[str, str, str]]:
        """`{Change-Id or subject: (sha, subject, diff)}` of the commits of
        `revision_range`, oldest first, without context lines: the first
        commit of each key, with the diffs of all its commits."""
        output = self._brave.run_git(
            'log',
            '--reverse',
            '-p',
            '-U0',
            '--no-color',
            '--no-renames',
            '--format=%x00%H%x00%s%x00%(trailers:key=Change-Id,valueonly,'
            'separator=%x2C)%x00',
            revision_range,
            no_trim=True,
        )
        found: dict[str, tuple[str, str, str]] = {}
        fields = output.split('\x00')[1:]
        for index in range(0, len(fields) - 3, 4):
            sha, subject, change_ids, diff = fields[index : index + 4]
            key = change_ids.split(',')[0].strip() or subject
            if key in found:
                first_sha, first_subject, diffs = found[key]
                found[key] = (first_sha, first_subject, diffs + diff)
            else:
                found[key] = (sha, subject, diff)
        return found

    @classmethod
    def _written_by_brockit(cls, subject: str) -> bool:
        return pinned_commits.get_pinned_group_for_subject(
            subject
        ) in cls._BROCKIT_GROUPS or pinned_commits.is_recyclable(subject)

    def _commit_url_base(self) -> str:
        """`https://github.com/<owner>/<repo>/commit/`, from the push URL."""
        url = self._brave.run_git('remote', 'get-url', '--push', 'origin')
        match = re.search(r'github\.com[:/]([^/]+/[^/]+?)(?:\.git)?/?$', url)
        repo = match.group(1) if match else 'brave/brave-core'
        return f'https://github.com/{repo}/commit/'


@dataclass(frozen=True)
class Channel:
    """A Brave release channel, and its branch in a channel bump."""

    # `nightly`, `beta` or `release`.
    name: str
    # `master`, or the channel's `1.<minor>.x`.
    branch: str
    # The Chromium tag the channel is on.
    version: Version
    run: Run
    # What the run does on the channel's branch: `lift` it, `rebase` a bump
    # on GitHub onto the channel, or `none`, for one left as it is, which
    # lower channels still pick fixes from.
    action: str = 'lift'

    @property
    def active(self) -> bool:
        return self.action != 'none'


class ChannelBump:
    """A minor bump of Brave's release channels to a Chromium tag.

    The channels are master (nightly) and, from master's Brave version
    `1.<minor>`, the `1.<minor - 1>.x` (beta) and `1.<minor - 2>.x` (release)
    branches. Each one on the tag's milestone M<N>, and behind the tag, gets
    a branch off it (`cr<N>.x` off master, `cr<N>.x-on-<channel>` off the
    others), upstream the channel, lifted to the tag and published with a
    pull request against the channel. The highest channel goes first, and the
    lower ones pick its fixes. The branch names repeat from one bump of M<N>
    to the next: an earlier bump's branch left on GitHub is pushed over.

    The channels don't carry this tooling, so it runs from a copy in
    `.autolift/tooling/cr/`, which checking out a channel leaves alone.
    """

    NAMES = ('nightly', 'beta', 'release')
    TOOLING = Path('tooling') / 'cr'

    # Commits each channel's own lift makes, which no channel picks from
    # another, and tooling and tracker commits, which channels don't take.
    _NOT_PICKED = frozenset(
        {
            'version',
            'plaster_reruns',
            'conflict',
            'gnrt',
            'lit_mangler',
            'codehealth_tracker',
            'lift_updates',
        }
    )

    def __init__(self, tag: Version, skip: Sequence[str] = ()):
        self.tag = tag
        # Channels the bump leaves alone, by name (`beta`) or branch
        # (`1.101.x`): a tag meant only for some of them.
        self.skip = tuple(skip)

    def skips(self, channel: Channel) -> bool:
        return channel.name in self.skip or channel.branch in self.skip

    def unknown_skips(self, channels: list[Channel]) -> list[str]:
        """The `skip` entries no channel answers to: likely a typo, which
        would bump the channel it meant."""
        return [
            name
            for name in self.skip
            if not any(name in (c.name, c.branch) for c in channels)
        ]

    @classmethod
    def of_run(cls, run: Run) -> ChannelBump | None:
        """The bump a channel branch's run is for, as `prepare` or `autofix`
        recorded it."""
        path = _RUN_ROOT / run.name / 'channels.json'
        if not path.exists():
            return None
        return cls(Version(json.loads(path.read_text(encoding='utf-8'))['tag']))

    def _run(self, channel: str) -> Run:
        return Run.bump(self.tag.major, channel)

    @property
    def _shared(self) -> Run:
        """Any channel's run, for what they all share: the report and logs."""
        return self._run('master')

    @property
    def directory(self) -> Path:
        return self._shared.directory

    def append_report(self, title: str, body: str) -> Path:
        return self._shared.append_report(title, body)

    @staticmethod
    def channel_branches() -> list[str]:
        """The channels' branches, highest first, from origin/master's Brave
        version."""
        version = load_package_file('origin/master')['version']
        major, minor = map(int, version.split('.')[:2])
        return ['master', f'{major}.{minor - 1}.x', f'{major}.{minor - 2}.x']

    def channels(self) -> list[Channel]:
        """Every channel on GitHub, highest first, fetched."""
        brave = repository.brave
        brave.run_git('fetch', 'origin', 'master')
        named = [
            (name, branch)
            for name, branch in zip(self.NAMES, self.channel_branches())
            if _remote_branch_exists(branch)
        ]
        brave.run_git('fetch', 'origin', *(branch for _, branch in named))
        return [
            Channel(
                name,
                branch,
                Version.from_git(f'origin/{branch}'),
                self._run(branch),
            )
            for name, branch in named
        ]

    def on_github(self, channel: Channel) -> str | None:
        """The tip of `channel`'s bump branch on GitHub, fetched, if there is
        one: this bump's, or an earlier one's of the milestone."""
        output = repository.brave.run_git(
            'ls-remote', '--heads', 'origin', f'refs/heads/{channel.run.branch}'
        )
        if not output:
            return None
        repository.brave.run_git('fetch', 'origin', channel.run.branch)
        return output.split()[0]

    def published(self, channel: Channel) -> bool:
        """Whether `channel`'s bump to the tag is on GitHub, rather than an
        earlier bump's, or none."""
        return bool(self.on_github(channel)) and (
            Version.from_git(f'origin/{channel.run.branch}') == self.tag
        )

    def bumped(self, channels: list[Channel]) -> list[Channel]:
        """The channels on the tag's milestone, and behind it, but those the
        bump skips."""
        return [
            channel
            for channel in channels
            if channel.version.major == self.tag.major
            and channel.version < self.tag
            and not self.skips(channel)
        ]

    def published_bumps(self) -> list[Channel]:
        """The bumped channels whose bump to the tag is on GitHub, highest
        first: those an autofix run has the CI of."""
        return [c for c in self.bumped(self.channels()) if self.published(c)]

    def skip_error(self, channels: list[Channel]) -> str | None:
        """Why the `skip` entries can't be taken: one no channel answers to."""
        if unknown := self.unknown_skips(channels):
            names = ', '.join(f'{c.name} ({c.branch})' for c in channels)
            return (
                f'- No channel answers to --skip-channel {", ".join(unknown)}:'
                f' the channels are {names}.'
            )
        return None

    def recorded(self) -> list[Channel]:
        """The channels `prepare` or `autofix` set the run's branches up
        for, highest first."""
        path = self.directory / 'channels.json'
        if not path.exists():
            return []
        recorded = json.loads(path.read_text(encoding='utf-8'))
        if recorded['tag'] != str(self.tag):
            return []
        return [
            Channel(
                entry['name'],
                entry['branch'],
                Version(entry['version']),
                self._run(entry['branch']),
                entry.get('action', 'lift'),
            )
            for entry in recorded['channels']
        ]

    def active(self) -> list[Channel]:
        """The recorded channels the run works on, highest first."""
        return [channel for channel in self.recorded() if channel.active]

    def _record(self, channels: list[Channel]) -> None:
        recorded = {
            'tag': str(self.tag),
            'channels': [
                {
                    'name': channel.name,
                    'branch': channel.branch,
                    'version': str(channel.version),
                    'action': channel.action,
                }
                for channel in channels
            ],
        }
        (self.directory / 'channels.json').write_text(
            json.dumps(recorded, indent=2) + '\n', encoding='utf-8'
        )

    @classmethod
    def stage_tooling(cls) -> Path:
        """Copies this tooling to `.autolift/tooling/cr/`, unless it runs from
        there already, and returns where."""
        source = Path(__file__).resolve().parent.parent
        target = _RUN_ROOT / cls.TOOLING
        if source != target.resolve():
            shutil.rmtree(target, ignore_errors=True)
            shutil.copytree(
                source, target, ignore=shutil.ignore_patterns('__pycache__')
            )
        return target

    @staticmethod
    def exclude_run_directory() -> None:
        """Keeps `.autolift/` out of `git status` on the channels, whose
        `.gitignore` doesn't list it, through the repository's own exclude
        file rather than a tracked one."""
        path = Path(
            repository.brave.run_git(
                'rev-parse',
                '--path-format=absolute',
                '--git-path',
                'info/exclude',
            )
        )
        entry = '/.autolift/'
        text = path.read_text(encoding='utf-8') if path.exists() else ''
        if entry in text.splitlines():
            return
        path.parent.mkdir(parents=True, exist_ok=True)
        separator = '\n' if text and not text.endswith('\n') else ''
        path.write_text(f'{text}{separator}{entry}\n', encoding='utf-8')

    def _refuse_to_reset(self, force: bool) -> str | None:
        brave = repository.brave
        if brave.is_rebase_in_progress():
            return 'A rebase is in progress; finish or abort it first.'
        if not force and brave.run_git(
            'status', '--porcelain', '--untracked-files=no'
        ):
            return (
                'Tracked files have changes, and checking out the channel '
                'bump branches would discard them. Commit or stash them '
                'first.'
            )
        return None

    def _check_out(self, channels: list[Channel], starts: list[str]) -> None:
        """Points each channel's branch at its start, upstream the channel,
        and checks out the highest one the run works on."""
        brave = repository.brave
        pairs = list(zip(channels, starts))
        # Checked out first, so that the others can be moved.
        first = next(
            i for i, (channel, _) in enumerate(pairs) if channel.active
        )
        pairs.insert(0, pairs.pop(first))
        for index, (channel, start) in enumerate(pairs):
            branch = channel.run.branch
            if index == 0:
                brave.run_git('checkout', '-B', branch, start)
            else:
                brave.run_git('branch', '--force', branch, start)
            brave.run_git(
                'branch', f'--set-upstream-to=origin/{channel.branch}', branch
            )
        self._record(channels)

    def _local_commits(self, channel: Channel) -> int:
        """Commits a local bump branch has on top of its channel."""
        brave = repository.brave
        try:
            brave.run_git(
                'rev-parse',
                '--verify',
                '--quiet',
                f'refs/heads/{channel.run.branch}',
            )
        except subprocess.CalledProcessError:
            return 0
        return int(
            brave.run_git(
                'rev-list',
                '--count',
                f'origin/{channel.branch}..{channel.run.branch}',
            )
        )

    def _channel_lines(
        self, channels: list[Channel], bumped: list[Channel]
    ) -> list[str]:
        return [f'- Channel bump to {self.tag}.'] + [
            f'- {channel.name} ({channel.branch}) is on {channel.version}'
            + (
                '.'
                if channel in bumped
                else (
                    ': skipped (--skip-channel).'
                    if self.skips(channel)
                    else ': not bumped.'
                )
            )
            for channel in channels
        ]

    def plan(self) -> tuple[list[Channel], list[str]]:
        """The channels on the tag's milestone and behind it, each with what
        the run does on it, and the lines saying why; none when no channel is.
        Changes nothing but what it fetches."""
        channels = self.channels()
        if error := self.skip_error(channels):
            return [], [error]
        bumped = self.bumped(channels)
        lines = self._channel_lines(channels, bumped)
        if not bumped:
            lines.append(
                f'- No channel is on M{self.tag.major} behind {self.tag}: '
                'nothing to bump.'
            )
            return [], lines
        plan = []
        for channel in bumped:
            if not self.published(channel):
                plan.append(channel)
                continue
            # A bump on GitHub is rebased onto its channel when a `cr<N>`
            # rerun would rebase: it conflicts, is far behind, or stale.
            behind, conflicts, reason = self._rebase_check(channel)
            branch = channel.run.branch
            if reason:
                lines.append(
                    f'- {branch} is on GitHub at {self.tag}, and left as it '
                    f'is: {reason}.'
                )
                plan.append(dataclasses.replace(channel, action='none'))
                continue
            why = (
                f'it conflicts with it in {", ".join(conflicts)}'
                if conflicts
                else f'{behind} commit(s) behind it'
            )
            lines.append(
                f'- {branch} is on GitHub at {self.tag}: rebase it onto '
                f'origin/{channel.branch} ({why}), with no lift.'
            )
            plan.append(dataclasses.replace(channel, action='rebase'))
        if not any(channel.active for channel in plan):
            lines.append(
                "- Not worth a lift run: every channel's bump to "
                f'{self.tag} is on GitHub already, and none needs a rebase. '
                'No rebase: carry on with an autofix run of the CI.'
            )
        return plan, lines

    def prepare(self, force: bool, dry_run: bool = False) -> int:
        """`prepare TAG`: sets the bump's branches up off their channels."""
        brave = repository.brave
        if reason := self._refuse_to_reset(force):
            print(reason)
            return 1
        lines = self._dry_run_lines(dry_run)
        plan, plan_lines = self.plan()
        lines += plan_lines
        if not plan:
            return self._prepared(lines, 1)
        active = [channel for channel in plan if channel.active]
        if not active:
            return self._prepared(lines, NOT_WORTH_A_RUN)
        if not force:
            for channel in plan:
                unpushed = (
                    self._local_commits(channel)
                    if channel.action == 'lift'
                    else _unpushed_commits(channel.run.branch)
                )
                if unpushed:
                    print(
                        f'Local {channel.run.branch} has {unpushed} '
                        'commit(s) that resetting it would drop. Pass '
                        '--force.'
                    )
                    return 1
        tooling = self.stage_tooling()
        self.exclude_run_directory()
        # A bump on GitHub starts from GitHub's copy; a new one from its
        # channel.
        starts = [
            brave.run_git(
                'rev-parse',
                f'origin/{c.branch}'
                if c.action == 'lift'
                else f'origin/{c.run.branch}',
            )
            for c in plan
        ]
        self._check_out(plan, starts)
        # A stopped run's lift is not this run's to continue.
        for channel, start in zip(plan, starts):
            channel.run.lift_stopped_file.unlink(missing_ok=True)
            if channel.action != 'lift':
                channel.run.lift_target_file.write_text(
                    'none\n', encoding='utf-8'
                )
                Publish.record_start(channel.run, start)
                continue
            channel.run.lift_target_file.write_text(
                f'{self.tag}\n', encoding='utf-8'
            )
            lines.append(
                f'- {channel.run.branch} created from origin/{channel.branch} '
                f'({start[:12]}), upstream origin/{channel.branch}.'
            )
            # An earlier bump's branch is what `publish` pushes over.
            if stale := self.on_github(channel):
                lines.append(
                    f'  - origin/{channel.run.branch} has an earlier bump, to '
                    f'{Version.from_git(f"origin/{channel.run.branch}")}: '
                    '`publish` pushes over it.'
                )
            Publish.record_start(channel.run, stale or start)
        verb = 'lift' if active[0].action == 'lift' else 'rebase'
        lines += [
            f'- Tooling copied to `{tooling}`: run '
            f'`vpython3 {tooling}/autolift/autolift.py` from here on.',
            f'- Checked out {active[0].run.branch}: {verb} it first.',
        ]
        return self._prepared(lines, 0)

    def _rebase_check(
        self, channel: Channel
    ) -> tuple[int, list[str], str | None]:
        """How far a bump on GitHub is behind its channel, the files it
        conflicts with it in, and why a rebase isn't worth it (None when it
        is), by `not_worth_a_run`'s rules for a run without a lift."""
        brave = repository.brave
        bump, base = f'origin/{channel.run.branch}', f'origin/{channel.branch}'
        behind = int(brave.run_git('rev-list', '--count', f'{bump}..{base}'))
        conflicts = merge_conflicts(base, bump) if behind else []
        reason = not_worth_a_run(
            False, behind, _since_rebase(base, bump), conflicts
        )
        return behind, conflicts, reason

    def _prepared(self, lines: list[str], status: int) -> int:
        summary = '\n'.join(lines)
        print(summary)
        self.append_report(f'prepare {self.tag}', summary)
        return status

    def _dry_run_lines(self, dry_run: bool) -> list[str]:
        line = self._shared.set_dry_run(dry_run)
        return [line.rstrip('\n')] if line else []

    def autofix(self, dry_run: bool = False) -> int:
        """`autofix TAG`: the bump's branches as GitHub has them."""
        brave = repository.brave
        if reason := self._refuse_to_reset(force=False):
            print(reason)
            return 1
        if error := self.skip_error(self.channels()):
            print(error)
            return 1
        published = self.published_bumps()
        if not published:
            print(
                f'No channel bump to {self.tag} is on GitHub: there is no CI '
                'to fix.'
            )
            return 1
        for channel in published:
            if unpushed := _unpushed_commits(channel.run.branch):
                print(
                    f'Local {channel.run.branch} has {unpushed} commit(s) that '
                    f'origin/{channel.run.branch} lacks, and resetting it '
                    'would drop them. Push or drop them first.'
                )
                return 1
        tooling = self.stage_tooling()
        self.exclude_run_directory()
        starts = [
            brave.run_git('rev-parse', f'origin/{c.run.branch}')
            for c in published
        ]
        self._check_out(published, starts)
        lines = self._dry_run_lines(dry_run)
        for channel, start in zip(published, starts):
            Publish.record_start(channel.run, start)
            channel.run.lift_target_file.write_text('none\n', encoding='utf-8')
            lines.append(
                f'- Autofix run: {channel.run.branch} reset to '
                f'origin/{channel.run.branch} ({start[:12]}), upstream '
                f'origin/{channel.branch}.'
            )
        lines += [
            '- No lift, no rebase; fixes go out with `publish '
            f'{self.tag} --no-rebase`.',
            f'- Tooling copied to `{tooling}`: run '
            f'`vpython3 {tooling}/autolift/autolift.py` from here on.',
        ]
        # The checkout was synced to whatever branch was checked out before.
        lines.append(f'- Synced to {published[0].run.branch}.')
        summary = '\n'.join(lines)
        print(summary)
        self.append_report(f'autofix {self.tag}', summary)
        return sync_chromium(published[0].run)

    def ci_failures(self) -> int:
        """`ci-failures TAG`: of each of the bump's pull requests, checking
        out each branch for its leads."""
        brave = repository.brave
        channels = self.recorded()
        if not channels:
            print(f'Run `autolift.py autofix {self.tag}` first.')
            return 1
        if brave.run_git('status', '--porcelain', '--untracked-files=no'):
            print('Tracked files have changes; commit or stash them first.')
            return 1
        start = brave.current_branch()
        statuses = []
        try:
            for channel in channels:
                run = channel.run
                brave.run_git('checkout', run.branch)
                status, summary = PullRequestFailures(run).report(
                    self.directory / f'ci-failures-{channel.branch}.md'
                )
                print(f'{run.branch}:\n{summary}')
                run.append_report(run.title(f'ci-failures {self.tag}'), summary)
                statuses.append(status)
        finally:
            brave.run_git('checkout', start)
        for status in (CI_CREDENTIALS, CI_FAILED, CI_PENDING):
            if status in statuses:
                return status
        return 0

    def publish(self, *, built: bool, rebase: bool, allow_new: bool) -> int:
        """`publish TAG`: brings every branch up to date and checks it, then
        pushes them all, highest channel first. `built` is for the branch
        checked out, which a branch that changed is left as."""
        brave = repository.brave
        channels = self.recorded()
        if not channels:
            print(f'Run `autolift.py prepare {self.tag}` first.')
            return 1
        if brave.run_git('status', '--porcelain', '--untracked-files=no'):
            print('Tracked files have changes; commit them first.')
            return 1
        current = brave.current_branch()
        ready = []
        # A channel left as it is publishes only what the run committed on
        # top of GitHub's copy, which `prepare` reset it to, and isn't rebased.
        published = [
            index
            for index, channel in enumerate(channels)
            if channel.active
            or brave.run_git(
                'rev-list',
                f'origin/{channel.run.branch}..{channel.run.branch}',
            )
        ]
        if not published:
            print('Nothing to publish: every channel is as GitHub has it.')
            return 0
        first = published[0]
        for index in published:
            channel = channels[index]
            run = channel.run
            rebases = rebase and channel.active
            hopped = brave.current_branch() != run.branch
            if hopped:
                brave.run_git('checkout', run.branch)
            # A bump builds and checks only the highest channel it works on
            # (see `_CHANNEL_STEPS`). An autofix run does a lower one only for
            # a fix of its own: one picked from a higher channel is left to
            # the CI, presubmit included.
            builds = bool(
                index == first
                or (not rebases and self.own_fixes(channels[:index]))
            )
            # The checkout is still synced to the other channel's branch,
            # which the checks read (cr157: the plaster check failed on a beta
            # yaml against master's patched `json5`).
            if hopped and builds and (returncode := sync_chromium(run)):
                return returncode
            publish = Publish(run, builds=builds)
            result = publish.ready(
                built=built and run.branch == current,
                rebase=rebases,
                allow_new=allow_new,
            )
            if isinstance(result, int):
                if result:
                    print(
                        f'Stopped on {run.branch}, which is checked out: '
                        'nothing is pushed until every branch is ready.'
                    )
                    return result
                continue
            ready.append((publish, result, rebases))
        for publish, result, rebases in ready:
            brave.run_git('checkout', publish.branch)
            if returncode := publish.push(result):
                return returncode
            # Pushed over an earlier bump, whose pull request may be merged
            # and closed: Brockit opens one unless one is open already.
            if rebases and not result.new:
                if returncode := publish.open_pull_request():
                    return returncode
        if brave.current_branch() != channels[first].run.branch:
            brave.run_git('checkout', channels[first].run.branch)
        return 0

    @staticmethod
    def sequence(channels: list[Channel]) -> list[tuple[int, Run | None]]:
        """The run's steps in order, each with the branch it is taken on, or
        None for the run's own: every channel's the run works on, highest
        first, with the review right after the highest one's lift, so that
        its picks are built and checked with the rest."""
        steps: list[tuple[int, Run | None]] = [(1, None)]
        active = [channel for channel in channels if channel.active]
        for index, channel in enumerate(active):
            numbers = _CHANNEL_STEPS if index == 0 else _LOWER_CHANNEL_STEPS
            for number in numbers:
                steps.append((number, channel.run))
                if index == 0 and number == 2:
                    # Step 8 is an autofix run's, for a channel bump.
                    steps.append((9, None))
        return steps + [(10, None), (11, None), (12, None)]

    @classmethod
    def next_step(
        cls, channels: list[Channel], report: str
    ) -> tuple[int, Run | None] | None:
        """The first step the run still has to take, or None once all are."""
        recorded: dict[str | None, dict[int, str]] = {}
        for number, run in cls.sequence(channels):
            branch = run.branch if run else None
            if branch not in recorded:
                recorded[branch] = run_steps(report, branch)
            if number not in recorded[branch]:
                return number, run
        return None

    def status(self) -> str:
        """`status TAG`: where the run is, on every branch, and what next."""
        brave = repository.brave
        current = brave.current_branch()
        lines = [
            f'Channel bump to {self.tag}: on {current} at '
            + brave.run_git('log', '-1', '--format=%h %s')
        ]
        report_path = self.directory / 'report.md'
        report = (
            report_path.read_text(encoding='utf-8')
            if report_path.exists()
            else ''
        )
        if self._shared.dry_run:
            lines.append(DRY_RUN_STATUS)
        run = Run.of_branch(current)
        if run is not None and run.channel:
            lines += [f'- In progress: {op}' for op in _in_progress(run)]
        if uncommitted := len(
            brave.run_git('status', '--porcelain').splitlines()
        ):
            lines.append(f'- {uncommitted} uncommitted change(s).')
        lines += [f'- Build running: {build}' for build in _running_builds()]
        if not _RUN_START.search(report):
            lines.append("- `prepare` hasn't run: start at step 1.")
            return '\n'.join(lines)
        if reason := run_not_worth_it(report):
            lines.append(
                'Next: autofix.md, read in full, carrying on from where the '
                'report leaves it; `prepare` found nothing worth a lift run '
                f'({reason}).'
            )
            return '\n'.join(lines)
        channels = self.recorded()
        for channel in channels:
            branch = channel.run.branch
            ahead = brave.run_git(
                'rev-list', '--count', f'origin/{channel.branch}..{branch}'
            )
            lines.append(
                f'- {branch} ({channel.name}, {channel.action}): {ahead} '
                f'commit(s) on origin/{channel.branch}.'
            )
            lines += [
                f'  - Step {number} {state}: {STEPS[number]}'
                for number, state in sorted(run_steps(report, branch).items())
            ]
        lines += [
            f'- Step {number} {state}: {STEPS[number]}'
            for number, state in sorted(run_steps(report).items())
        ]
        lines += [f'- Log: {log}' for log in self._shared.latest_logs()]
        upcoming = self.next_step(channels, report)
        if upcoming is None:
            lines.append('Next: nothing; every step is recorded.')
        else:
            number, on = upcoming
            where = f', on {on.branch}' if on else ''
            lines.append(f'Next: step {number}, {STEPS[number]}{where}.')
        return '\n'.join(lines)

    @staticmethod
    def own_fixes(higher: list[Channel]) -> list[str]:
        """The subjects of the checked-out branch's commits since GitHub's
        copy that no `higher` channel's bump branch has an equivalent of (as
        `git cherry` finds them): fixes of its own, rather than picks."""
        brave = repository.brave
        branch = brave.current_branch()
        own: dict[str, str] | None = None
        for channel in higher:
            output = brave.run_git(
                'cherry', '-v', channel.run.branch, 'HEAD', f'origin/{branch}'
            )
            lacking = {
                sha: subject
                for mark, sha, subject in (
                    line.split(' ', 2) for line in output.splitlines()
                )
                if mark == '+'
            }
            own = (
                lacking
                if own is None
                else {
                    sha: subject
                    for sha, subject in own.items()
                    if sha in lacking
                }
            )
        return list((own or {}).values())

    def higher(self, run: Run) -> list[Channel]:
        """The bump's channels above `run`'s, highest first."""
        channels = self.recorded()
        index = next(
            (i for i, c in enumerate(channels) if c.branch == run.channel), 0
        )
        return channels[:index]

    def higher_refs(self, run: Run) -> list[str]:
        """Nearest first: each higher channel's bump branch, when the run has
        one, then the channel itself."""
        branches = self.channel_branches()
        bumps = {channel.branch for channel in self.recorded()}
        refs = []
        for branch in reversed(branches[: branches.index(run.channel)]):
            if branch in bumps:
                refs.append(self._run(branch).branch)
            refs.append(f'origin/{branch}')
        return refs

    @classmethod
    def picked(cls, subject: str) -> bool:
        """Whether a lower channel picks a commit with `subject` from a
        higher one's bump."""
        return not (
            pinned_commits.get_pinned_group_for_subject(subject)
            in cls._NOT_PICKED
            or pinned_commits.is_recyclable(subject)
        )

    def picks(self, higher: list[Channel]) -> list[tuple[str, str]]:
        """`(sha, subject)` of the fixes the `higher` channels' bump branches
        made that the checked-out branch lacks: neither the same change (as
        `git cherry` finds it) nor the same subject is on it. Highest channel
        first, oldest first on each, and once each: a fix a channel in
        between left out, as it didn't apply there, is still one for this
        channel to try."""
        brave = repository.brave
        have = set(
            brave.run_git(
                'log', '--format=%s', '@{upstream}..HEAD'
            ).splitlines()
        )
        picks = []
        for channel in higher:
            # `+ <sha> <subject>` for a change HEAD lacks, `-` for one it has.
            output = brave.run_git(
                'cherry',
                '-v',
                'HEAD',
                channel.run.branch,
                f'origin/{channel.branch}',
            )
            for line in output.splitlines():
                mark, sha, subject = line.split(' ', 2)
                if mark != '+' or not self.picked(subject):
                    continue
                # Every channel disables its own failing tests under the same
                # subject, so only the change tells a higher one's apart.
                by_change = (
                    pinned_commits.get_pinned_group_for_subject(subject)
                    == 'disable_tests'
                )
                if by_change or subject not in have:
                    have.add(subject)
                    picks.append((sha, subject))
        return picks

    @staticmethod
    def trial(
        picks: list[tuple[str, str]],
    ) -> tuple[list[tuple[str, str]], ...]:
        """Sorts `picks` by how `git cherry-pick` would take them onto HEAD,
        in order, without touching the tree: `(clean, conflicting, empty)`.

        A fix that conflicts, or changes nothing, may concern something the
        channel never had (cr157: a revert of a backport only master had),
        so it is for the agent to look at rather than to pick.
        """
        brave = repository.brave
        head = brave.run_git('rev-parse', 'HEAD')
        clean, conflicting, empty = [], [], []
        for sha, subject in picks:
            try:
                tree = brave.run_git(
                    'merge-tree',
                    '--write-tree',
                    '--no-messages',
                    f'--merge-base={sha}^',
                    head,
                    sha,
                ).splitlines()[0]
            except subprocess.CalledProcessError as error:
                if error.returncode != 1:
                    raise
                conflicting.append((sha, subject))
                continue
            if tree == brave.run_git('rev-parse', f'{head}^{{tree}}'):
                empty.append((sha, subject))
                continue
            # A commit nothing refers to, for the next fix to be tried on.
            head = brave.run_git('commit-tree', tree, '-p', head, '-m', subject)
            clean.append((sha, subject))
        return clean, conflicting, empty


def _cmd_channel_picks(args: argparse.Namespace) -> int:
    brave = repository.brave
    run = Run.current()
    if run is None or not run.channel:
        print('Check out a channel bump branch first.')
        return 1
    bump = ChannelBump.of_run(run)
    if bump is None:
        print('Run `autolift.py prepare <tag>` first.')
        return 1
    higher = bump.higher(run)
    if not higher:
        print(f'{run.branch} is the highest channel bump: nothing to pick.')
        return 0
    picks, conflicting, empty = bump.trial(bump.picks(higher))
    sources = ', '.join(channel.run.branch for channel in higher)
    lines = [f'- {len(picks)} fix(es) to pick from {sources}:'] + [
        f'  - `{sha[:12]} {subject}`' for sha, subject in picks
    ]
    if conflicting:
        lines.append(
            f'- {len(conflicting)} fix(es) that conflict here, left out: this '
            'channel may lack what they change (a backport it never got). '
            'Pick one with `git cherry-pick` only once the channel needs it:'
        )
        lines += [f'  - `{sha[:12]} {subject}`' for sha, subject in conflicting]
    if empty:
        lines.append(
            f'- {len(empty)} fix(es) that would change nothing here, left out:'
        )
        lines += [f'  - `{sha[:12]} {subject}`' for sha, subject in empty]
    if args.dry_run or not picks:
        print('\n'.join(lines))
        if not args.dry_run and (conflicting or empty):
            run.append_report(run.title('channel-picks'), '\n'.join(lines))
        return 0
    conflict = False
    try:
        brave.run_git('cherry-pick', *(sha for sha, _ in picks))
    except subprocess.CalledProcessError:
        conflict = True
        lines.append(
            '- A cherry-pick conflicts. Resolve it, `git add` the files, and '
            'run `git cherry-pick --continue`, which picks the rest.'
        )
    summary = '\n'.join(lines)
    print(summary)
    run.append_report(run.title('channel-picks'), summary)
    return int(conflict)


def _cmd_publish(args: argparse.Namespace) -> int:
    options = {
        'built': args.built,
        'rebase': args.rebase,
        'allow_new': args.allow_new,
    }
    run = (
        Run.bump(args.target.major, 'master')
        if isinstance(args.target, Version)
        else Run.cr(args.target)
    )
    # A dry run that went well is published as it is, without redoing it.
    if args.end_dry_run and run.dry_run:
        run.set_dry_run(False)
        run.append_report(
            run.title(f'publish {args.target}'),
            '- Dry run ended: publishing for real.',
        )
    if isinstance(args.target, Version):
        return ChannelBump(args.target).publish(**options)
    return Publish(run).run(**options)


# How many of a logged command's last lines it prints.
_LOGGED_TAIL_LINES = 15


@contextlib.contextmanager
def _output_to(log: Path) -> Iterator[None]:
    """Sends this process's output, and its subprocesses', to `log`."""
    log.parent.mkdir(parents=True, exist_ok=True)
    sys.stdout.flush()
    sys.stderr.flush()
    saved = os.dup(1), os.dup(2)
    try:
        with log.open('wb') as file:
            os.dup2(file.fileno(), 1)
            os.dup2(file.fileno(), 2)
            try:
                yield
            finally:
                sys.stdout.flush()
                sys.stderr.flush()
                os.dup2(saved[0], 1)
                os.dup2(saved[1], 2)
    finally:
        os.close(saved[0])
        os.close(saved[1])


def _cmd_publish_logged(args: argparse.Namespace) -> int:
    """`publish`, with its output in the run's `publish.log`: the agent runs
    it as a bare command, which the job's permission rule for it matches,
    without a redirect or a chained command."""
    run = (
        Run.bump(args.target.major, 'master')
        if isinstance(args.target, Version)
        else Run.cr(args.target)
    )
    log = run.log('publish')
    with _output_to(log):
        returncode = _cmd_publish(args)
    tail = log.read_bytes().decode('utf-8', errors='replace').splitlines()
    print(f'`publish` exited {returncode}; its output is in {log}. It ends:')
    print('\n'.join(tail[-_LOGGED_TAIL_LINES:]))
    return returncode


_AUTOSQUASH = re.compile(r'(?:fixup|amend|squash)! ')


def squashes_into_branch(subject: str) -> bool:
    """Whether the next `brockit rebase` folds a commit with `subject` into
    one already on the branch: a fixup, or a pinned subject such as
    `IWYU fixes.`."""
    return bool(
        _AUTOSQUASH.match(subject)
        or pinned_commits.get_pinned_group_for_subject(subject)
    )


# `ci-failures`' exit statuses, besides 0 when every check passed.
CI_FAILED = 2
CI_PENDING = 3
CI_NO_PULL_REQUEST = 4
# A CI system rejected the credentials, so its checks can't be read.
CI_CREDENTIALS = 5

# A failed test's name as CI reports it: TeamCity prefixes the binary
# (`unit_tests: Suite.Test`), and parameterised tests carry an instantiation
# prefix and a parameter suffix (`All/Suite.Test/0`).
_FAILED_TEST_NAME = re.compile(
    r'(?:(?P<binary>\w+): )?(?:\w+/)?(?P<suite>\w+)\.(?P<test>\w+)(?:/\w+)?'
)
# A Java test as CI reports it: `<package>.<Class>: <method>`.
_FAILED_JAVA_TEST_NAME = re.compile(
    r'(?:(?P<binary>\w+): )?(?:\w+\.)+(?P<suite>\w+): (?P<test>\w+)'
)


def _parse_failed_test(name: str) -> re.Match | None:
    name = name.strip()
    match = _FAILED_TEST_NAME.fullmatch(name)
    return match or _FAILED_JAVA_TEST_NAME.fullmatch(name)


@dataclass(frozen=True)
class TestLeads:
    """Where to look before fixing or filtering a test that failed on CI."""

    # As CI reports it.
    name: str
    binary: str | None
    suite: str
    # `<line>: <text>` of the tracker's headings and tasks naming the suite.
    tracker: tuple[str, ...]
    # `<file>:<line>: <entry>` of filter entries naming the suite, or whose
    # pattern matches the test.
    filters: tuple[str, ...]
    # `<file>:<line>: <entry> (base `<class>`)` of filter entries naming a
    # base class of the suite's fixture.
    inherited: tuple[str, ...] = ()
    # `<file>:<line>: <entry> (`<old>` in <hash>)` of filter entries naming a
    # fixture the commit adding the suite removed.
    renamed: tuple[str, ...] = ()
    # `<hash> <subject>` of the commits that changed filters naming the suite.
    history: tuple[str, ...] = ()

    @property
    def any(self) -> bool:
        return bool(
            self.tracker
            or self.filters
            or self.inherited
            or self.renamed
            or self.history
        )


# A gtest pattern or test name quoted in the tracker, e.g.
# `ActorTaskListBubble*`, `-Suite*.*`, `-All/Suite.Test/*` or, for a test and
# its parameters, `Test/*`.
_QUOTED_TEST_PATTERN = re.compile(
    r'`-?(?:(?P<prefix>[\w*]+)/)?(?P<suite>[\w*]+)'
    r'(?:\.(?P<test>[\w*]+)(?:/[\w*]+)?)?`'
)


class _SuiteNamed:
    """Whether tracker text names a failed test: by its suite's name, or by a
    quoted gtest pattern matching it (`ActorTaskListBubble*`, `-Suite*.Test`).
    """

    def __init__(self, suite: str, test: str) -> None:
        self._suite = suite
        self._test = test
        self._word = re.compile(rf'\b{re.escape(suite)}\b')

    def _matches(self, quoted: re.Match) -> bool:
        if quoted['test']:
            return fnmatch.fnmatchcase(
                self._suite, quoted['suite']
            ) and fnmatch.fnmatchcase(self._test, quoted['test'])
        if not quoted['suite'].strip('*'):
            # A suite of only wildcards names no suite: `Name/*` is a test and
            # its parameters, and `*` or `*/*` name nothing.
            name = quoted['prefix'] or ''
            return bool(name.strip('*')) and fnmatch.fnmatchcase(
                self._test, name
            )
        return '*' in quoted['suite'] and fnmatch.fnmatchcase(
            self._suite, quoted['suite']
        )

    def search(self, text: str) -> bool:
        return bool(self._word.search(text)) or any(
            self._matches(quoted)
            for quoted in _QUOTED_TEST_PATTERN.finditer(text)
        )


def _tracker_mentions(tracker: str, suite: str, test: str) -> tuple[str, ...]:
    """The tracker's `###` headings, with the tasks under them, that name
    the failed `suite.test`, as `<line>: <text>`. A task's wrapped lines count
    as part of it."""
    word = _SuiteNamed(suite, test)
    lines = tracker.splitlines()
    mentions = []
    heading: tuple[int, str] | None = None
    heading_named = False
    for number, line in enumerate(lines, 1):
        if line.startswith('#'):
            heading = (number, line) if line.startswith('### ') else None
            heading_named = bool(heading and word.search(line))
            if heading_named:
                mentions.append(f'{number}: {line}')
            continue
        if not line.lstrip().startswith('- ['):
            continue
        task = [line]
        for wrapped in lines[number:]:
            if (
                not wrapped[:1].isspace()
                or not wrapped.strip()
                or wrapped.lstrip().startswith('- ')
            ):
                break
            task.append(wrapped)
        if heading_named or word.search(' '.join(task)):
            if (
                heading
                and not heading_named
                and not any(m.startswith(f'{heading[0]}:') for m in mentions)
            ):
                mentions.append(f'{heading[0]}: {heading[1]}')
            mentions.append(f'{number}: {line.strip()}')
    return tuple(mentions)


def test_leads(
    names: Sequence[str],
    tracker: str,
    filters: Sequence[test_filters.FilterFile],
    ancestors: Mapping[str, Sequence[str]] | None = None,
    renames: Mapping[str, Sequence[tuple[str, str]]] | None = None,
) -> list[TestLeads]:
    """The tracker items and filter entries concerning each of `names`, the
    failed tests CI reported. `ancestors` maps each suite to its fixture's
    base classes, and `renames` each suite new in the range to the
    `(fixture, commit)` pairs of the fixtures the commits adding it
    removed."""
    ancestors = ancestors or {}
    renames = renames or {}
    entries = [
        entry
        for file in filters
        for group in file.groups
        for entry in group.entries
    ]

    def on_fixture(fixture: str) -> list[str]:
        return [
            f'{entry.where}: {entry.text}'
            for entry in entries
            if entry.names_fixture(fixture)
        ]

    leads = []
    for name in dict.fromkeys(names):
        match = _parse_failed_test(name)
        if not match:
            continue
        suite = match['suite']
        direct = tuple(
            f'{entry.where}: {entry.text}'
            for entry in entries
            if suite in entry.pattern
            or entry.matches(f'{suite}.{match["test"]}')
        )
        inherited = [
            f'{entry} (base `{base}`)'
            for base in ancestors.get(suite, ())
            for entry in on_fixture(base)
            if entry not in direct
        ]
        renamed = [
            f'{entry} (`{old}` in {commit[:12]})'
            for old, commit in renames.get(suite, ())
            for entry in on_fixture(old)
            if entry not in direct
        ]
        leads.append(
            TestLeads(
                name=name,
                binary=match['binary'],
                suite=suite,
                tracker=_tracker_mentions(tracker, suite, match['test']),
                filters=direct,
                inherited=tuple(dict.fromkeys(inherited)),
                renamed=tuple(dict.fromkeys(renamed)),
            )
        )
    return leads


_TEST_SOURCES = ('*.cc', '*.h', '*.mm')
_NESTED_TEMPLATE_ARGS = re.compile(r'<[^<>]*>')
_TRAILING_NAME = re.compile(r'(\w+)\s*$')


def fixture_bases(fixture: str, sources: Sequence[str]) -> tuple[str, ...]:
    """The base classes `fixture` derives from in `sources`, unqualified and
    without template arguments: `class X : public ns::Y<T>, public Z {`
    gives `('Y', 'Z')`."""
    head = re.compile(
        rf'\b(?:class|struct)\s+{re.escape(fixture)}\s*(?:final\s*)?:'
        r'([^{;]*)\{'
    )
    bases = []
    for text in sources:
        for match in head.finditer(text):
            listed = match[1]
            while (stripped := _NESTED_TEMPLATE_ARGS.sub('', listed)) != listed:
                listed = stripped
            for part in listed.split(','):
                if name := _TRAILING_NAME.search(part):
                    bases.append(name[1])
    return tuple(dict.fromkeys(bases))


def _has_tag(tag: str) -> bool:
    """Whether the Chromium checkout has `tag`: a maintenance branch's base
    tag may never have been fetched."""
    try:
        repository.chromium.run_git(
            'rev-parse', '--verify', '--quiet', f'refs/tags/{tag}^{{commit}}'
        )
    except subprocess.CalledProcessError:
        return False
    return True


def _defining_sources(ref: str, fixtures: Sequence[str]) -> list[str]:
    """The text, at `ref`, of the Chromium sources defining any of
    `fixtures`."""
    pattern = (
        r'(class|struct)[[:space:]]+('
        + '|'.join(fixtures)
        + r')([^[:alnum:]_]|$)'
    )
    try:
        listed = repository.chromium.run_git(
            'grep', '-l', '-E', pattern, ref, '--', *_TEST_SOURCES
        )
    except subprocess.CalledProcessError:
        return []
    return [
        repository.chromium.run_git('show', path, no_trim=True)
        for path in listed.splitlines()
    ]


def _fixture_ancestors(
    ref: str, suites: Sequence[str], depth: int = 3
) -> dict[str, tuple[str, ...]]:
    """Each suite's fixture's base classes at `ref`, up to `depth` levels."""
    bases: dict[str, tuple[str, ...]] = {}
    pending = list(dict.fromkeys(suites))
    for _ in range(depth):
        if not pending:
            break
        sources = _defining_sources(ref, pending)
        for fixture in pending:
            bases[fixture] = fixture_bases(fixture, sources)
        pending = list(
            dict.fromkeys(
                base
                for fixture in pending
                for base in bases[fixture]
                if base not in bases
            )
        )
    ancestors = {}
    for suite in suites:
        found: dict[str, None] = {}
        stack = list(bases.get(suite, ()))
        while stack:
            base = stack.pop(0)
            if base not in found and base != suite:
                found[base] = None
                stack += bases.get(base, ())
        ancestors[suite] = tuple(found)
    return ancestors


# A name where a fixture goes: `class X`, `TEST_F(X,`,
# `IN_PROC_BROWSER_TEST_P(X,` or `INSTANTIATE_TEST_SUITE_P(Prefix, X,`.
_FIXTURE_NAME = re.compile(
    r'\b(?:class|struct)\s+(\w+)'
    r'|\bINSTANTIATE_\w+\(\s*\w*\s*,\s*(\w+)'
    r'|\b\w*TEST\w*\(\s*(\w+)\s*,'
)


def _fixture_names(line: str) -> set[str]:
    return {
        name for match in _FIXTURE_NAME.findall(line) for name in match if name
    }


def fixture_renames(
    suites: Sequence[str], diffs: Mapping[str, str]
) -> dict[str, tuple[tuple[str, str], ...]]:
    """For each of `suites`, the fixtures that a commit in `diffs` (commit to
    its `-U0` diff) adding the suite also removed."""
    renames: dict[str, list[tuple[str, str]]] = {}
    for commit, diff in diffs.items():
        added: set[str] = set()
        removed: set[str] = set()
        for line in diff.splitlines():
            if line.startswith(('+++', '---')):
                continue
            if line.startswith('+'):
                added.update(_fixture_names(line))
            elif line.startswith('-'):
                removed.update(_fixture_names(line))
        for suite in suites:
            if suite in added:
                renames.setdefault(suite, []).extend(
                    (old, commit) for old in sorted(removed - added)
                )
    return {suite: tuple(pairs) for suite, pairs in renames.items()}


def _fixture_renames(
    old: str, new: str, suites: Sequence[str]
) -> dict[str, tuple[tuple[str, str], ...]]:
    """`fixture_renames` for the suites that don't exist at `old`, over the
    commits in `old..new` adding them."""
    alternation = '(' + '|'.join(suites) + ')'
    try:
        present = set(
            repository.chromium.run_git(
                'grep',
                '-h',
                '-o',
                '-w',
                '-E',
                alternation,
                old,
                '--',
                *_TEST_SOURCES,
            ).splitlines()
        )
    except subprocess.CalledProcessError:
        present = set()
    new_suites = [suite for suite in suites if suite not in present]
    if not new_suites:
        return {}
    commits = repository.chromium.run_git(
        'log',
        '--format=%H',
        '-E',
        f'-G({"|".join(new_suites)})',
        f'{old}..{new}',
        '--',
        *_TEST_SOURCES,
    ).splitlines()
    diffs = {
        commit: repository.chromium.run_git(
            'show', '--format=', '-U0', commit, '--', *_TEST_SOURCES
        )
        for commit in commits
    }
    return fixture_renames(new_suites, diffs)


def _filters_history(suite: str) -> tuple[str, ...]:
    return tuple(
        repository.brave.run_git(
            'log', '-3', '--format=%h %s', f'-S{suite}', '--', 'test/filters'
        ).splitlines()
    )


def _leads_markdown(leads: list[TestLeads], tracker_name: str) -> str:
    lines = ['## Leads for the failed tests', '']
    for lead in leads:
        if not lead.any:
            continue
        lines += [f'### `{lead.name}`', '']
        lines += [f'- {tracker_name}:{entry}' for entry in lead.tracker]
        lines += [f'- Filter `{entry}`' for entry in lead.filters]
        lines += [
            f'- Filter on a base class: {entry}' for entry in lead.inherited
        ]
        lines += [
            f'- Filter on a fixture renamed into it: {entry}'
            for entry in lead.renamed
        ]
        lines += [f'- Filter history: `{entry}`' for entry in lead.history]
        lines.append('')
    if len(lines) == 2:
        lines.append(
            f'No failed test is named in {tracker_name} or the test filters.'
        )
    return '\n'.join(lines) + '\n'


def _collect_leads(milestone: int, found: list) -> list[TestLeads]:
    """`test_leads` for every test that failed in `found`."""
    brave = repository.brave.root
    tracker_path = brave / 'tools' / 'cr' / 'codehealth' / f'M{milestone}.md'
    tracker = (
        tracker_path.read_bytes().decode('utf-8')
        if tracker_path.exists()
        else ''
    )
    filters = [
        file for file in test_filters.FilterFile.all() if not file.generated
    ]
    names = [
        test.name
        for check in found
        for build in check.builds
        for test in build.tests
    ]
    suites = list(
        dict.fromkeys(
            match['suite']
            for name in names
            if (match := _parse_failed_test(name))
        )
    )
    if not suites:
        return []
    old, new = (
        str(Version.from_git('@{upstream}')),
        str(Version.from_git('HEAD')),
    )
    ancestors = _fixture_ancestors(new, suites) if _has_tag(new) else {}
    renames = (
        _fixture_renames(old, new, suites)
        if old != new and _has_tag(old) and _has_tag(new)
        else {}
    )
    return [
        dataclasses.replace(lead, history=_filters_history(lead.suite))
        for lead in test_leads(names, tracker, filters, ancestors, renames)
    ]


def _cmd_ci_failures(args: argparse.Namespace) -> int:
    if isinstance(args.target, Version):
        return ChannelBump(args.target).ci_failures()
    run = Run.cr(args.target)
    status, summary = PullRequestFailures(run).report(
        run.directory / 'ci-failures.md'
    )
    print(summary)
    run.append_report(f'ci-failures {run.milestone}', summary)
    return status


# How many of the commits a pull request's checks ran on, which `origin` lacks,
# a report names.
_CHECKED_COMMITS = 10


def _checked_commit_lines(
    branch: str, checks: ci_github.PullRequestChecks
) -> list[str]:
    """What to say of the commit the checks of `branch`'s pull request ran on
    when it isn't HEAD: whether this run's branch has it, and the commits it
    adds over `origin/<branch>`, which the git cache can lag behind GitHub by
    (teammates' pushes). It is fetched from the pull request when the checkout
    lacks it."""
    brave = repository.brave

    def git_ok(*cmd: str) -> bool:
        try:
            brave.run_git(*cmd)
        except subprocess.CalledProcessError:
            return False
        return True

    head = brave.run_git('rev-parse', 'HEAD')
    if head == checks.head:
        return []
    said = f'The checks ran on {checks.head[:12]}, not HEAD ({head[:12]})'
    has_commit = f'{checks.head}^{{commit}}'
    if not git_ok('cat-file', '-e', has_commit):
        git_ok('fetch', '-q', 'origin', f'refs/pull/{checks.number}/head')
        if not git_ok('cat-file', '-e', has_commit):
            return [
                f"- {said}, and the checkout doesn't have it: fetching "
                f'refs/pull/{checks.number}/head did not bring it.'
            ]
    lines = [
        f'- {said}: this run\'s branch '
        + (
            'has it.'
            if git_ok('merge-base', '--is-ancestor', checks.head, 'HEAD')
            else "doesn't have it."
        )
    ]
    try:
        added = brave.run_git(
            'log',
            '--format=%h %s',
            f'--max-count={_CHECKED_COMMITS + 1}',
            f'origin/{branch}..{checks.head}',
        ).splitlines()
    except subprocess.CalledProcessError:
        return lines
    if added:
        lines.append(f'  - It adds over origin/{branch}:')
        lines += [f'    - {commit}' for commit in added[:_CHECKED_COMMITS]]
        if len(added) > _CHECKED_COMMITS:
            lines.append('    - ...')
    return lines


class PullRequestFailures:
    """What failed in the CI of a run's pull request."""

    def __init__(self, run: Run):
        self.run = run

    def report(self, output: Path) -> tuple[int, str]:
        """`ci-failures`' exit status, and its summary, with the details
        written to `output`. The leads are read from the checkout, which must
        be on the run's branch."""
        run = self.run
        if not ci_github.has_pull_request(run.branch):
            return (
                CI_NO_PULL_REQUEST,
                f'- {run.branch} has no pull request yet: there is no CI to '
                'read.',
            )
        try:
            found = ci_report.of(run.branch)
        except ci_failures.CredentialsError as error:
            return (
                CI_CREDENTIALS,
                f'- The CI rejected its credentials, so no check can be read: '
                f'{error}\n'
                '- Stop the run: nothing it does fixes this. Someone has to '
                'replace the token.',
            )
        checks = found.checks
        leads = _collect_leads(run.milestone, list(found.failed))
        text = found.markdown()
        if leads:
            text += '\n' + _leads_markdown(leads, f'M{run.milestone}.md')
        output.write_text(text, encoding='utf-8', newline='')
        lines = [
            f'- PR {checks.number} at {checks.head[:12]}: {found.counts()} '
            f'Details in {output}.'
        ]
        lines += _checked_commit_lines(run.branch, checks)
        lines += [f'- {line}' for line in found.summary()]
        if leads:
            named = [lead.name for lead in leads if lead.any]
            lines.append(
                f'- {len(leads)} failed test(s), {len(named)} named in the '
                'tracker or the test filters (see "Leads" in the details)'
                + (f': {", ".join(named)}' if named else '')
                + '.'
            )
        lines += [f'- Pending: {check.name}' for check in found.pending]
        status = (
            CI_FAILED if found.failed else CI_PENDING if found.pending else 0
        )
        return status, '\n'.join(lines)


def _cmd_advise(args: argparse.Namespace) -> int:
    if args.skip_channel and not isinstance(args.target, Version):
        print('--skip-channel is for a channel bump, given a tag.')
        return 1
    # Before anything is decided, so that an expired token fails the run here
    # whatever it would do, rather than in the middle of an agent's work.
    try:
        notes = ci_systems.check_credentials()
    except ci_failures.CredentialsError as error:
        print(f'The CI rejected its credentials: {error}', file=sys.stderr)
        return CI_CREDENTIALS
    advice = Advice.of(
        args.target,
        autofix=args.autofix,
        resume=args.resume,
        skip=args.skip_channel,
    )
    if advice is None:
        return 1
    advice = dataclasses.replace(
        advice, reasons=(*advice.reasons, *(f'- {note}.' for note in notes))
    )
    print('\n'.join([*advice.reasons, f'- Advice: {advice.action}.']))
    advice.write(args.json_output)
    return 0


def _and_list(items: list[str]) -> str:
    """`a`, `a and b`, `a, b and c`."""
    return ' and '.join(filter(None, [', '.join(items[:-1]), items[-1]]))


@dataclass(frozen=True)
class Advice:
    """What a CI run does, decided mechanically before any agent starts, and
    what the agent is told: `advise`, so that a run with nothing to do starts
    none.

    `action` is `lift` or `rebase` for a run that does either (on any channel,
    for a channel bump), `autofix` for one that only fixes what failed in the
    CI, `resume` for one carrying on with a stopped run, and `none` for one with
    nothing to do, which has no prompt. Reads and fetches only.
    """

    action: str
    reasons: tuple[str, ...]
    prompt: str | None = None
    # The skill's files the run must read in full, which the prompt names.
    reads: tuple[str, ...] = ()

    _SKILL_DIR = 'tools/cr/autolift'
    # The channels don't carry the tooling: a resumed channel bump reads the
    # copy its `prepare` or `autofix` made.
    _STAGED_SKILL_DIR = '.autolift/tooling/cr/autolift'

    _UNATTENDED = (
        '\n\nThis is an unattended CI run: there is no human to ask, so make '
        'the calls the document describes and record them in the report. '
        "End it with `vpython3 {script} outcome --complete '<summary>'` once "
        'everything it had to do is done and published (or there was '
        "nothing to publish), or `--incomplete '<why>'` when it stops short "
        'of that, for whatever reason. A run that records neither counts as '
        'incomplete, and CI then stops.'
    )

    # By (channel bump, kind of run), with the skill's files as `skill`,
    # `autofix` and `bump`.
    _PROMPTS = {
        (False, 'lift'): (
            'Lift cr{target} by following {skill} from step 1 to the end. '
            'The milestone N is {target}.'
        ),
        (False, 'resume'): (
            'Resume the lift of cr{target}, which an earlier run of {skill} '
            'stopped before it finished: follow its "Resuming a run" section '
            'to carry on where that run stopped. The milestone N is {target}.'
        ),
        (False, 'autofix'): (
            "Fix what fails in the CI of cr{target}'s pull request by "
            'following {autofix}. The milestone N is {target}.'
        ),
        (False, 'resume autofix'): (
            'Resume the autofix run of cr{target}, which an earlier run of '
            '{autofix} stopped before it finished: carry on where the report '
            'says that run stopped. The milestone N is {target}.'
        ),
        (True, 'lift'): (
            "Bump Brave's release channels to Chromium {target} by following "
            '{bump}. The tag is {target}.'
        ),
        (True, 'resume'): (
            'Resume the channel bump to Chromium {target}, which an earlier '
            'run of {bump} stopped before it finished: follow the "Resuming a '
            'run" section of {skill} to carry on where that run stopped. The '
            'tag is {target}.'
        ),
        (True, 'autofix'): (
            'Fix what fails in the CI of the pull requests of the channel bump '
            'to Chromium {target} by following the "Autofix run of a tag" part '
            'of {bump}, for each channel. The tag is {target}.'
        ),
        (True, 'resume autofix'): (
            'Resume the autofix run of the channel bump to Chromium {target}, '
            'which an earlier run of {bump} stopped before it finished: carry '
            'on where the report says that run stopped. The tag is {target}.'
        ),
    }

    @classmethod
    def of(
        cls,
        target: int | Version,
        autofix: bool,
        resume: bool,
        skip: Sequence[str] = (),
    ) -> Advice | None:
        """The advice for a run of `target`, a milestone or a channel bump's
        tag, leaving out the channels in `skip`; None, having said why, when
        it can't be told."""
        if resume:
            kind = 'resume autofix' if autofix else 'resume'
            return cls._told(
                'resume',
                ['- Carry on with the stopped run.'],
                target,
                kind,
                skip,
            )
        if isinstance(target, Version):
            return cls._of_bump(ChannelBump(target, skip), autofix)
        return cls._of_cr(target, autofix)

    @classmethod
    def _told(
        cls,
        action: str,
        reasons: list[str],
        target: int | Version,
        kind: str,
        skip: Sequence[str] = (),
    ) -> Advice:
        bump = isinstance(target, Version)
        root = (
            cls._STAGED_SKILL_DIR
            if bump and kind.startswith('resume')
            else cls._SKILL_DIR
        )
        files = {
            'skill': f'{root}/SKILL.md',
            'autofix': f'{root}/autofix.md',
            'bump': f'{root}/channel_bump.md',
            'commits': f'{root.rsplit("/", 1)[0]}/commit_messages.md',
        }
        reads = [files['skill'], files['commits']]
        if bump:
            reads.append(files['bump'])
        # A lift of cr<N> fixes its pull request's CI as autofix.md says, at
        # step 8.
        if kind.endswith('autofix') or not bump:
            reads.append(files['autofix'])
        flags = ' '.join(f'--skip-channel {name}' for name in skip)
        prompt = (
            cls._PROMPTS[(bump, kind)].format(target=target, **files)
            + (
                f' Leave the {_and_list(list(skip))} channel(s) out of it: '
                f'pass `{flags}` to every `prepare {target}` and '
                f'`autofix {target}`.'
                if skip
                else ''
            )
            + f' Before starting, read {_and_list(reads)} yourself, each in '
            'full with the Read tool.'
            + cls._UNATTENDED.format(script=f'{root}/autolift.py')
        )
        return cls(action, tuple(reasons), prompt, tuple(reads))

    @classmethod
    def _of_cr(cls, milestone: int, autofix: bool) -> Advice | None:
        reasons: list[str] = []
        if not autofix:
            plan = RunPlan.fetched(milestone)
            if (verdict := plan.verdict()) is None:
                return None
            action, why = verdict
            reasons = [*filter(None, plan.summary.splitlines()), f'- {why}']
            if action != 'none':
                return cls._told(action, reasons, milestone, 'lift')
        branch = f'cr{milestone}'
        if not _remote_branch_exists(branch):
            reasons.append(f'- {branch} is not on GitHub: no CI to fix.')
            return cls('none', tuple(reasons))
        return cls._of_checks([branch], reasons, milestone)

    @classmethod
    def _of_bump(cls, bump: ChannelBump, autofix: bool) -> Advice:
        reasons: list[str] = []
        if autofix:
            if error := bump.skip_error(bump.channels()):
                return cls('none', (error,))
            published = bump.published_bumps()
        else:
            plan, reasons = bump.plan()
            if not plan:
                return cls('none', tuple(reasons))
            if active := [c for c in plan if c.active]:
                lifts = any(c.action == 'lift' for c in active)
                action = 'lift' if lifts else 'rebase'
                return cls._told(action, reasons, bump.tag, 'lift', bump.skip)
            # With none to lift or rebase, every one is on GitHub.
            published = plan
        if not published:
            reasons.append(
                f'- No channel bump to {bump.tag} is on GitHub: no CI to fix.'
            )
            return cls('none', tuple(reasons))
        return cls._of_checks(
            [c.run.branch for c in published], reasons, bump.tag, bump.skip
        )

    @classmethod
    def _of_checks(
        cls,
        branches: list[str],
        reasons: list[str],
        target: int | Version,
        skip: Sequence[str] = (),
    ) -> Advice:
        """`autofix` when a check of any of `branches`' pull requests failed,
        and `none` otherwise: a pending check is for a later run."""
        reasons = list(reasons)
        failed = False
        for branch in branches:
            checks = ci_github.pr_checks(branch)
            failures = checks.in_state(ci_github.State.FAILURE)
            pending = checks.in_state(ci_github.State.PENDING)
            reasons.append(
                f'- {branch}: PR {checks.number} at {checks.head[:12]}, '
                f'{len(failures)} failed, {len(pending)} pending of '
                f'{len(checks.checks)} checks.'
            )
            reasons += [f'  - Failed: {check.name}' for check in failures]
            failed = failed or bool(failures)
        if failed:
            return cls._told('autofix', reasons, target, 'autofix', skip)
        reasons.append('- Nothing failed: pending checks are for a later run.')
        return cls('none', tuple(reasons))

    def write(self, path: Path) -> None:
        advice = {
            'action': self.action,
            'prompt': self.prompt,
            'reads': list(self.reads),
            'reasons': list(self.reasons),
        }
        path.write_text(json.dumps(advice, indent=2) + '\n', encoding='utf-8')


@dataclass(frozen=True)
class Run:
    """The branch a run works on, and where it keeps its report, logs and
    state.

    A `cr<N>` run keeps them all in `.autolift/cr<N>/`. A channel bump of M<N>
    works on one branch per channel, `cr<N>.x` off master and
    `cr<N>.x-on-<channel>` off the others, with one report and its logs in
    `.autolift/cr<N>.x/`, logs named after their channel, and each branch's
    state in a directory of its own there.
    """

    branch: str
    milestone: int
    # The run directory's name: `cr<N>`, or `cr<N>.x` for a channel bump.
    name: str
    # The channel a channel bump's branch is off (`master`, `1.100.x`).
    channel: str | None = None

    _BUMP_BRANCH = re.compile(r'cr(\d+)\.x(?:-on-(\d+\.\d+\.x))?')

    @classmethod
    def cr(cls, milestone: int) -> Run:
        return cls(f'cr{milestone}', milestone, f'cr{milestone}')

    @classmethod
    def bump(cls, milestone: int, channel: str) -> Run:
        name = f'cr{milestone}.x'
        branch = name if channel == 'master' else f'{name}-on-{channel}'
        return cls(branch, milestone, name, channel)

    @classmethod
    def of_branch(cls, branch: str) -> Run | None:
        """The run of `branch`, if it is a `cr<N>` or channel bump branch."""
        if match := re.fullmatch(r'cr(\d+)', branch):
            return cls.cr(int(match[1]))
        if match := cls._BUMP_BRANCH.fullmatch(branch):
            return cls.bump(int(match[1]), match[2] or 'master')
        return None

    @classmethod
    def current(cls) -> Run | None:
        return cls.of_branch(repository.brave.current_branch())

    @staticmethod
    def target(value: str) -> int | Version:
        """A command's target, as argparse reads it: a milestone, for a
        `cr<N>` run, or a Chromium tag, for a channel bump."""
        if value.isdigit():
            return int(value)
        if tag := Version.from_value(value):
            return tag
        raise argparse.ArgumentTypeError(
            f'expected a milestone (159) or a Chromium tag (157.0.8103.38), '
            f'got {value!r}'
        )

    @property
    def argument(self) -> str:
        """The run's `prepare` and `publish` argument: the milestone, or the
        channel bump's tag, once `prepare` or `autofix` recorded it."""
        if self.channel is None:
            return str(self.milestone)
        bump = ChannelBump.of_run(self)
        return str(bump.tag) if bump else '<tag>'

    @property
    def directory(self) -> Path:
        """The run's report and logs."""
        directory = _RUN_ROOT / self.name
        directory.mkdir(parents=True, exist_ok=True)
        return directory

    @property
    def state(self) -> Path:
        """The branch's own state: the run's directory, for a `cr<N>` run."""
        if self.channel is None:
            return self.directory
        state = self.directory / self.channel
        state.mkdir(exist_ok=True)
        return state

    @property
    def dry_run(self) -> bool:
        """Whether `prepare` or `autofix` started a dry run: all the work,
        but nothing written to GitHub (no push, pull request or issue)."""
        return (self.directory / 'dry-run').exists()

    def set_dry_run(self, dry_run: bool) -> str:
        """Records whether the run is a dry run, and returns the report line
        saying so, '' for one that isn't."""
        marker = self.directory / 'dry-run'
        if not dry_run:
            marker.unlink(missing_ok=True)
            return ''
        marker.touch()
        return (
            '- Dry run: `lift` writes no issue, and `publish` pushes nothing '
            'and opens no pull request.\n'
        )

    @property
    def lift_target_file(self) -> Path:
        """Where `prepare` records the `--to` value for `lift`, or `none`."""
        return self.state / 'lift-target'

    @property
    def lift_stopped_file(self) -> Path:
        """Where `lift` marks a lift Brockit asked to rerun with
        `--continue`."""
        return self.state / 'lift-stopped'

    @property
    def lift_ranges_file(self) -> Path:
        """Where the run's first `lift` records its bump and branch ranges."""
        return self.state / 'lift-ranges.json'

    def log(self, name: str) -> Path:
        """A log in the run's directory, which CI follows: one per channel."""
        suffix = f'-{self.channel}' if self.channel else ''
        return self.directory / f'{name}{suffix}.log'

    def latest_logs(self) -> list[str]:
        """The run's three latest logs, with when they were last written."""
        logs = sorted(
            self.directory.glob('*.log'),
            key=lambda path: path.stat().st_mtime,
            reverse=True,
        )
        return [
            f'{path.name} '
            f'({datetime.fromtimestamp(path.stat().st_mtime):%H:%M})'
            for path in logs[:3]
        ]

    def title(self, title: str) -> str:
        """A report heading, naming the branch for a channel bump."""
        return f'{title} on {self.branch}' if self.channel else title

    def append_report(self, title: str, body: str) -> Path:
        """Appends a section to the run's `report.md`, and returns its path."""
        report = self.directory / 'report.md'
        stamp = datetime.now().strftime('%Y-%m-%d %H:%M')
        with report.open('a', encoding='utf-8', newline='') as file:
            file.write(f'## {title} ({stamp})\n\n{body.rstrip()}\n\n')
        return report


# The steps of SKILL.md's Procedure.
STEPS = {
    1: 'Reset and rebase',
    2: 'Lift',
    3: 'Linux build',
    4: 'Linux tests',
    5: 'Lit mangler snapshot',
    6: 'Android',
    7: 'Presubmit',
    8: 'Pull request CI',
    9: 'Code health review',
    10: 'Update this document',
    11: 'Wrap up',
    12: 'Publish',
}
# A maintenance run without a lift (SKILL.md's "Maintenance run without a
# lift"): step 2 is skipped, and so is everything only a lift needs.
_NO_LIFT_STEPS = (1, 2, 3, 4, 11, 12)
# A channel bump (channel_bump.md): the steps each channel's
# branch takes, recorded on it. Only the highest channel is built, tested
# and checked; the lower ones are lifted, and take its fixes. No Android
# build: the pull requests' CI builds it, and autofix fixes what fails there.
_CHANNEL_STEPS = (2, 3, 4, 5, 7)
_LOWER_CHANNEL_STEPS = (2,)

DRY_RUN_STATUS = (
    '- Dry run: nothing goes to GitHub (no push, pull request, issue or CI '
    'rerun).'
)

_RUN_START = re.compile(r'^## prepare \S+ \(', re.M)
# `## Step 3 done: Linux build (…)`, or `… Linux build on <branch> (…)`.
_STEP_HEADING = re.compile(
    r'^## Step (\d+) (done|skipped)\b[^\n]*?(?: on (\S+))? \(\d', re.M
)


def _current_run(report: str) -> str:
    """The report from the last `prepare` section on."""
    starts = list(_RUN_START.finditer(report))
    return report[starts[-1].start() :] if starts else report


def run_steps(report: str, branch: str | None = None) -> dict[int, str]:
    """The steps the report's current run recorded, as `done` or `skipped`:
    the `## Step <n>` headings after the last `prepare` section. With
    `branch`, those recorded on one channel bump branch; without, the
    others."""
    return {
        int(match.group(1)): match.group(2)
        for match in _STEP_HEADING.finditer(_current_run(report))
        if match.group(3) == branch
    }


def run_not_worth_it(report: str) -> str | None:
    """Why the current run's `prepare` found it not worth a lift run, if it
    did."""
    match = re.search(
        r'Not worth a lift run: ([^\n]*?)\. No rebase', _current_run(report)
    )
    return match.group(1) if match else None


def next_step(steps: dict[int, str], lift: bool) -> int | None:
    """The first step the run still has to take, or None once all are."""
    sequence = STEPS if lift else _NO_LIFT_STEPS
    return next((n for n in sequence if n not in steps), None)


def _cmd_step(args: argparse.Namespace) -> int:
    run = Run.current()
    if run is None:
        print('Check out a cr<N> or channel bump branch first.')
        return 1
    if args.number not in STEPS:
        print(
            f'There is no step {args.number}; the steps are 1 to {len(STEPS)}.'
        )
        return 1
    status = 'skipped' if args.skipped is not None else 'done'
    note = args.skipped if args.skipped is not None else args.done
    title = f'Step {args.number} {status}: {STEPS[args.number]}'
    if args.number in _CHANNEL_STEPS:
        title = run.title(title)
    report = run.append_report(title, note)
    print(f'Recorded "{title}" in {report}.')
    return 0


# How the agent says the run ended, in the run's directory, for CI to read,
# with each branch's commits to review, which `publish` writes in its state.
# Both in the JSONPB form of the recipe's `Outcome` message.
OUTCOME = 'outcome.json'
REVIEW = 'review.json'
_NO_OUTCOME = 'The agent recorded no outcome: the run stopped before its end.'


def _run_directory(target: int | Version) -> Path:
    """Where a run of `target` keeps its report, logs and outcome."""
    if isinstance(target, Version):
        return _RUN_ROOT / f'cr{target.major}.x'
    return _RUN_ROOT / f'cr{target}'


def unfinished(run: Run) -> list[str]:
    """What keeps the checked-out branch from being a finished run's: work
    left in progress or uncommitted, or commits GitHub's branch lacks other
    than the picked tooling, which `publish` doesn't push alone."""
    brave = repository.brave
    found = [f'{operation} in progress' for operation in _in_progress(run)]
    if brave.run_git('status', '--porcelain', '--untracked-files=no'):
        found.append('uncommitted changes to tracked files')
    if run.dry_run:
        return found
    # The push URL is GitHub's, whichever mirror `origin` fetches from.
    github = brave.run_git('remote', 'get-url', '--push', 'origin')
    tip = brave.run_git(
        'ls-remote', '--heads', github, f'refs/heads/{run.branch}'
    ).split()[:1]
    if not tip:
        found.append(f'{run.branch} is not on GitHub')
        return found
    brave.run_git('fetch', '-q', github, f'refs/heads/{run.branch}')
    unpushed = set(
        brave.run_git('rev-list', f'{tip[0]}..HEAD').split()
    ) - Publish(run).picked_tooling(tip[0])
    if unpushed:
        found.append(f'{len(unpushed)} commit(s) GitHub\'s {run.branch} lacks')
    return found


def _cmd_outcome(args: argparse.Namespace) -> int:
    if args.json_output:
        if args.target is None:
            print('Pass the milestone or the tag of the run to read.')
            return 1
        directory = _run_directory(args.target)
        try:
            outcome = json.loads(
                (directory / OUTCOME).read_text(encoding='utf-8')
            )
        except FileNotFoundError:
            outcome = {'complete': False, 'summary': _NO_OUTCOME}
        # A channel bump keeps each branch's state in a directory of its own.
        reviews = [directory / REVIEW, *sorted(directory.glob(f'*/{REVIEW}'))]
        outcome['review'] = [
            commit
            for path in reviews
            if path.exists()
            for commit in json.loads(path.read_text(encoding='utf-8'))
        ]
        args.json_output.write_text(json.dumps(outcome), encoding='utf-8')
        state = 'complete' if outcome['complete'] else 'incomplete'
        print(f'The run is {state}: {outcome["summary"]}')
        return 0
    run = Run.current()
    if run is None:
        print('Check out a cr<N> or channel bump branch first.')
        return 1
    complete = args.complete is not None
    if complete and (problems := unfinished(run)):
        print(
            f'Not complete: {"; ".join(problems)}. Finish the run, or record '
            'it with `--incomplete`.'
        )
        return 1
    summary = args.complete if complete else args.incomplete
    (run.directory / OUTCOME).write_text(
        json.dumps({'complete': complete, 'summary': summary}) + '\n',
        encoding='utf-8',
    )
    state = 'complete' if complete else 'incomplete'
    report = run.append_report(f'Outcome: {state}', summary)
    print(f'Recorded the run as {state} in {report}.')
    return 0


@dataclass(frozen=True)
class RunStatus:
    """Where a run is: what `status` gathers for a starting or resumed run."""

    milestone: int
    branch: str
    head: str
    # `(behind, ahead)` of origin/cr<N>, or None when it doesn't exist yet.
    origin: tuple[int, int] | None
    # Operations left in progress: a rebase, a cherry-pick, a `brockit lift`.
    in_progress: list[str]
    uncommitted: int
    builds: list[str]
    # Whether the report has a `prepare` section.
    prepared: bool
    # Why `prepare` found the run not worth a lift, making it an autofix run.
    not_worth_it: str | None
    # `prepare`'s `--to` for `lift`, `none`, or None when not recorded.
    lift_target: str | None
    steps: dict[int, str]
    logs: list[str]
    dry_run: bool = False


def format_status(status: RunStatus) -> str:
    """The status, ending with the step to carry on with."""
    lines = [
        f'Run of cr{status.milestone}: on {status.branch} at {status.head}'
    ]
    if status.dry_run:
        lines.append(DRY_RUN_STATUS)
    if status.branch != f'cr{status.milestone}':
        lines.append(f'- Not on cr{status.milestone}.')
    if status.origin is None:
        lines.append(f'- origin/cr{status.milestone} doesn\'t exist yet.')
    else:
        behind, ahead = status.origin
        lines.append(
            f'- {ahead} commit(s) ahead of origin/cr{status.milestone}, '
            f'{behind} behind.'
        )
    lines += [f'- In progress: {op}' for op in status.in_progress]
    if status.uncommitted:
        lines.append(f'- {status.uncommitted} uncommitted change(s).')
    lines += [f'- Build running: {build}' for build in status.builds]
    if not status.prepared:
        lines.append('- `prepare` hasn\'t run: start at step 1.')
        return '\n'.join(lines)
    if status.not_worth_it:
        lines.append(
            'Next: autofix.md, read in full, carrying on from where the '
            'report leaves it; `prepare` found nothing worth a lift run '
            f'({status.not_worth_it}).'
        )
        return '\n'.join(lines)
    lift = status.lift_target != 'none'
    if status.lift_target is None:
        lines.append('- Lift target: not recorded (an older `prepare`).')
    elif lift:
        lines.append(f'- Lift target: {status.lift_target}')
    else:
        lines.append('- No lift needed: a maintenance run without a lift.')
    for number, state in sorted(status.steps.items()):
        lines.append(f'- Step {number} {state}: {STEPS[number]}')
    lines += [f'- Log: {log}' for log in status.logs]
    upcoming = next_step(status.steps, lift)
    if status.in_progress:
        lines.append(
            'Next: finish or redo what is in progress, then '
            + (f'step {upcoming}.' if upcoming else 'wrap up.')
        )
    elif upcoming is None:
        lines.append('Next: nothing; every step is recorded.')
    else:
        lines.append(f'Next: step {upcoming}, {STEPS[upcoming]}.')
    return '\n'.join(lines)


def _in_progress(run: Run) -> list[str]:
    brave = repository.brave
    git_dir = Path(brave.run_git('rev-parse', '--absolute-git-dir'))
    found = []
    if brave.is_rebase_in_progress():
        found.append('a rebase (`brockit.py rebase --continue`)')
    if (git_dir / 'CHERRY_PICK_HEAD').exists():
        found.append('a cherry-pick (`git cherry-pick --continue`)')
    if (git_dir / 'REVERT_HEAD').exists():
        found.append('a revert')
    if run.lift_stopped_file.exists():
        found.append('a `brockit lift` (`autolift.py lift --continue`)')
    return found


def _running_builds() -> list[str]:
    """Builds running in this checkout; another checkout's don't matter."""
    result = subprocess.run(
        ['pgrep', '-af', 'siso|autoninja'],
        capture_output=True,
        text=True,
        check=False,
    )
    src = str(repository.chromium.root.resolve())
    return [line for line in result.stdout.splitlines() if src in line]


def _cmd_status(args: argparse.Namespace) -> int:
    brave = repository.brave
    target = args.target
    if target is None and (run := Run.current()):
        if not run.channel:
            target = run.milestone
        elif bump := ChannelBump.of_run(run):
            target = bump.tag
    if target is None:
        print(
            'Not on a cr<N> branch, or a prepared channel bump branch: pass '
            'the milestone or the tag.'
        )
        return 1
    if isinstance(target, Version):
        print(ChannelBump(target).status())
        return 0
    run = Run.cr(target)
    milestone = run.milestone
    branch = brave.current_branch()
    origin = None
    if _remote_branch_exists(run.branch):
        behind, ahead = brave.run_git(
            'rev-list',
            '--left-right',
            '--count',
            f'origin/{run.branch}...HEAD',
        ).split()
        origin = (int(behind), int(ahead))
    target_file = run.lift_target_file
    report = run.directory / 'report.md'
    report_text = report.read_text(encoding='utf-8') if report.exists() else ''
    status = RunStatus(
        milestone=milestone,
        branch=branch,
        head=brave.run_git('log', '-1', '--format=%h %s'),
        origin=origin,
        in_progress=_in_progress(run),
        uncommitted=len(brave.run_git('status', '--porcelain').splitlines()),
        builds=_running_builds(),
        prepared=bool(_RUN_START.search(report_text)),
        not_worth_it=run_not_worth_it(report_text),
        lift_target=(
            target_file.read_text(encoding='utf-8').strip()
            if target_file.exists()
            else None
        ),
        steps=run_steps(report_text),
        logs=run.latest_logs(),
        dry_run=run.dry_run,
    )
    print(format_status(status))
    return 0


@dataclass(frozen=True)
class LiftSummary:
    """What a `brockit lift` log says needs doing."""

    bump_range: str | None
    branch_range: str | None
    # (section title, items) for each "(action needed)" section.
    sections: list[tuple[str, list[str]]]
    # ❌ checks and 🔥 errors.
    flags: list[str]
    done: bool
    # Whether Brockit asked to be rerun with `--continue`.
    resumable: bool = False
    # The last line of the traceback Brockit crashed with.
    crash: str | None = None

    @property
    def needs_attention(self) -> bool:
        return bool(self.sections or self.flags or not self.done)


def summarize_lift(log: str) -> LiftSummary:
    """Parses a `brockit lift` log into what needs attention."""
    bump_range = branch_range = None
    sections: list[tuple[str, list[str]]] = []
    flags: list[str] = []
    items: list[str] | None = None
    resumable = in_traceback = False
    crash = None
    for raw in strip_ansi(log).splitlines():
        # A traceback's frames are indented, and the exception line that ends
        # it isn't; a chained exception starts another traceback.
        if raw.startswith('Traceback (most recent call last):'):
            in_traceback = True
            continue
        if in_traceback and raw and not raw[0].isspace():
            crash, in_traceback = raw.strip(), False
            continue
        line = _LOG_SOURCE.sub('', _LOG_TIME.sub('', raw)).strip()
        if 'Changes for this bump' in line and (m := _LIFT_RANGE.search(line)):
            bump_range = m.group(1)
        if 'Changes since base version' in line and (
            m := _LIFT_RANGE.search(line)
        ):
            branch_range = m.group(1)
        if line.startswith('👋'):
            # "Address all sections with (action needed) above, and then rerun
            # 🚀Brockit! with --continue"
            resumable = '--continue' in line
            items = None
            continue
        if '(action needed)' in line:
            title = line.split('(action needed)')[0].lstrip('* ').strip()
            items = []
            sections.append((title, items))
            continue
        if '❌' in line:
            flags.append(line.split('❌', 1)[1].strip())
        if '🔥🔥' in line:
            flags.append(line.split('🔥🔥', 1)[1].strip())
        if items is None:
            continue
        if line.startswith('✘'):
            items.append(line.lstrip('✘ ').strip())
        elif line.startswith('(renamed to') and items:
            items[-1] += f' {line}'
        elif line.startswith('* '):
            items = None
    return LiftSummary(
        bump_range,
        branch_range,
        sections,
        flags,
        '💥 Done!' in log,
        resumable,
        crash,
    )


def _brockit_kept_continuation() -> bool:
    """Whether Brockit's `lift --continue` has a continuation to resume."""
    return (repository.brave.root / '.version_upgrade').exists()


def _package_range() -> str | None:
    """`<upstream tag>..<HEAD tag>` from `package.json`, if they differ."""
    old = Version.from_git('@{upstream}')
    new = Version.from_git('HEAD')
    return None if old == new else f'{old}..{new}'


def with_package_range(
    summary: LiftSummary, package_range: str | None
) -> LiftSummary:
    """Fills the bump range when Brockit didn't print it (a new major)."""
    return dataclasses.replace(
        summary, bump_range=summary.bump_range or package_range
    )


def with_recorded_ranges(
    summary: LiftSummary, recorded: dict[str, str | None]
) -> LiftSummary:
    """Fills the ranges Brockit doesn't print on `--continue`."""
    return dataclasses.replace(
        summary,
        bump_range=summary.bump_range or recorded.get('bump_range'),
        branch_range=summary.branch_range or recorded.get('branch_range'),
    )


def format_lift_summary(
    summary: LiftSummary, returncode: int, log: Path
) -> str:
    lines = [
        f'- Bump range: {summary.bump_range or "not printed"}',
        f'- Branch range: {summary.branch_range or "not printed"}',
        f'- Brockit exit status: {returncode}',
        f'- Log: `{log}`',
    ]
    for title, items in summary.sections:
        lines.append(f'- {title} (action needed):')
        lines += [f'  - `{item}`' for item in items]
    lines += [f'- ❌ {flag}' for flag in summary.flags]
    if summary.crash:
        lines.append(f'- Brockit crashed: `{summary.crash}`')
    if summary.done and not summary.needs_attention:
        lines.append('- Finished with nothing left to do.')
    elif summary.resumable:
        lines.append(
            '- Brockit asked to continue: address the above, then run '
            '`autolift.py lift --continue`.'
        )
    elif not summary.done:
        lines.append(
            '- Stopped before finishing, without asking to continue: '
            '`autolift.py lift --continue` has nothing to resume. Check '
            '`git log` for the commits Brockit made, and see the end of the '
            'log.'
        )
    return '\n'.join(lines)


def _cmd_lift(args: argparse.Namespace) -> int:
    run = Run.current()
    if run is None:
        print('Check out a cr<N> or channel bump branch first.')
        return 1
    milestone = run.milestone
    target_file = run.lift_target_file
    if not target_file.exists():
        print(f'Run `autolift.py prepare {run.argument}` first.')
        return 1
    lift_to = target_file.read_text(encoding='utf-8').strip()
    if lift_to == 'none':
        print(
            f'No lift for this run: cr{milestone + 1} exists, and no beta or '
            f'stable release of M{milestone} is newer than cr{milestone}.'
        )
        return 1
    stopped = run.lift_stopped_file
    if args.continue_ and not stopped.exists():
        print(
            'The last `autolift.py lift` didn\'t ask to continue: there is no '
            'lift to resume.'
        )
        return 1
    name = 'lift-continue' if args.continue_ else 'lift'
    stamp = datetime.now().strftime('%Y%m%d-%H%M%S')
    log = run.log(f'{name}-{stamp}')
    cmd = [_BROCKIT, 'lift', '--infra-mode']
    # Brockit continues to the tag the lift started with.
    if args.continue_:
        cmd.append('--continue')
    else:
        # A dry run's lift writes no version issue.
        cmd += [*([] if run.dry_run else ['--with-github']), f'--to={lift_to}']
    with log.open('wb') as file:
        returncode = subprocess.run(
            cmd,
            cwd=repository.brave.root,
            stdout=file,
            stderr=subprocess.STDOUT,
            check=False,
        ).returncode
    summary = summarize_lift(log.read_bytes().decode('utf-8', errors='replace'))
    # Brockit can stop on an error in `--continue` (a patch whose hunk count
    # changed) without saying so, keeping its continuation for the rerun.
    if (
        not summary.resumable
        and not summary.done
        and _brockit_kept_continuation()
    ):
        summary = dataclasses.replace(summary, resumable=True)
    if summary.resumable:
        stopped.touch()
    else:
        stopped.unlink(missing_ok=True)
    ranges_file = run.lift_ranges_file
    if args.continue_ and ranges_file.exists():
        summary = with_recorded_ranges(
            summary, json.loads(ranges_file.read_text(encoding='utf-8'))
        )
    elif not args.continue_:
        summary = with_package_range(summary, _package_range())
        ranges_file.write_text(
            json.dumps(
                {
                    'bump_range': summary.bump_range,
                    'branch_range': summary.branch_range,
                }
            ),
            encoding='utf-8',
        )
    text = format_lift_summary(summary, returncode, log)
    if summary.bump_range and FixSources.is_minor(summary.bump_range):
        text += '\n' + FixSources(run).listing(summary.bump_range)
    report = run.append_report(run.title(f'brockit {" ".join(cmd[2:])}'), text)
    print(text)
    print(f'Appended to {report}.')
    # Brockit can exit 0 with work left (e.g. a failed plaster check), so the
    # log decides too.
    if returncode:
        return returncode
    return 2 if summary.needs_attention else 0


def _cmd_build_summary(args: argparse.Namespace) -> int:
    log = args.log.read_bytes().decode('utf-8', errors='replace')
    summary = summarize_build(log)
    print(f'Status: {summary.status or "unknown (no final status line)"}')
    print(f'Failed steps ({len(summary.failed_steps)}):')
    for step in summary.failed_steps:
        print(f'  {step}')
    print(f'Distinct errors ({len(summary.errors)}):')
    for count, error in summary.errors[: args.limit]:
        print(f'  {count:4d}x {error}')
    if len(summary.errors) > args.limit:
        print(f'  ... {len(summary.errors) - args.limit} more')
    if summary.no_effect_args:
        print(
            'GN build args with no effect (upstream may have removed them): '
            + ', '.join(summary.no_effect_args)
        )
    if summary.environment_errors:
        print(
            'Environment problem, not the code: the build environment (remote '
            'execution or its credentials) failed. Record it in the report and '
            'stop; nothing in the tree fixes it.'
        )
    if summary.output:
        print(f'Build output ({len(summary.output)} lines, setup omitted):')
        for line in summary.output:
            print(f'  {line}')
    return 0


def _lacks_tag(revision: str) -> bool:
    """Whether `revision` is a Chromium version the checkout has no tag of. The
    git cache can lack the newest tag of a base."""
    if Version.from_value(revision) is None:
        return False
    try:
        repository.chromium.run_git(
            'rev-parse', '--verify', '--quiet', f'refs/tags/{revision}^{{}}'
        )
    except subprocess.CalledProcessError:
        return True
    return False


def _newest_tag_before(version: str) -> str | None:
    """The newest Chromium tag older than `version` that the checkout has."""
    limit = Version(version)
    older = [
        tag
        for name in repository.chromium.run_git(
            'tag', '--list', '[0-9]*.[0-9]*.[0-9]*.[0-9]*'
        ).split()
        if (tag := Version.from_value(name)) is not None and tag < limit
    ]
    return str(max(older)) if older else None


def _cmd_culprits(args: argparse.Namespace) -> int:
    old, new = _split_range(args.range)
    revision_range = args.range
    if _lacks_tag(new):
        print(
            f"culprits: the checkout has no tag {new}, so what it lists can't "
            f'reach it. The newest older tag it has is '
            f'{_newest_tag_before(new) or "none"}.',
            file=sys.stderr,
        )
        return 1
    if _lacks_tag(old):
        fallback = _newest_tag_before(old)
        if fallback is None:
            print(
                f'culprits: the checkout has no tag {old}, nor an older one.',
                file=sys.stderr,
            )
            return 1
        print(
            f'culprits: the checkout has no tag {old}, so the range starts at '
            f'{fallback}, the newest older tag it has. It may list commits '
            f'of the bumps between them too.',
            file=sys.stderr,
        )
        revision_range = f'{fallback}..{new}'
    cmd = ['log', '--format=%H %s', revision_range]
    if args.symbol:
        cmd.append(f'-S{args.symbol}')
    if args.paths:
        try:
            pathspecs = [
                chromium_pathspec(
                    path, Path.cwd(), repository.chromium.root.resolve()
                )
                for path in args.paths
            ]
        except ValueError as error:
            print(f'culprits: {error}', file=sys.stderr)
            return 1
        cmd += ['--', *pathspecs]
    try:
        output = repository.chromium.run_git(*cmd)
    except subprocess.CalledProcessError as error:
        lines = (error.stderr or '').strip().splitlines()
        print(
            f'culprits: {lines[0] if lines else error}',
            file=sys.stderr,
        )
        return 1
    if output:
        print(output)
    return 0


def _log(repo: repository.Repository, *cmd: str) -> list[tuple[str, str, str]]:
    """(hash, subject, message) for each commit `git log` lists."""
    output = repo.run_git(
        'log', '--format=%H%x00%s%x00%B%x01', *cmd, no_trim=True
    )
    return [
        tuple(entry.strip('\n').split('\x00', 2))
        for entry in output.split('\x01')
        if entry.strip()
    ]


def _chromium_origins(commit: str) -> list[str]:
    """Cherry-pick origins of a Chromium commit, if the checkout has it."""
    try:
        message = repository.chromium.run_git(
            'log', '-1', '--format=%B', commit
        )
    except subprocess.CalledProcessError:
        return []
    return cherry_pick_origins(message)


def _newer_branches(milestone: int) -> list[str]:
    """The `cr<M>` branches on origin with M > milestone, fetched."""
    output = repository.brave.run_git(
        'ls-remote', '--heads', 'origin', 'refs/heads/cr*'
    )
    majors = sorted(
        int(major) for major in re.findall(r'refs/heads/cr(\d+)$', output, re.M)
    )
    branches = [f'cr{major}' for major in majors if major > milestone]
    if branches:
        repository.brave.run_git('fetch', 'origin', *branches)
    return branches


def _fixes_on(ref: str, since: str) -> list[Commit]:
    """Commits on `ref` that `since` lacks, with culprits."""
    fixes = []
    for sha, subject, body in _log(repository.brave, f'{since}..{ref}'):
        culprits = parse_culprit_hashes(body)
        if not culprits:
            continue
        upstream = list(culprits)
        for culprit in culprits:
            upstream += _chromium_origins(culprit)
        fixes.append(
            Commit(
                sha,
                subject,
                upstream,
                change_ids=Commit.culprit_change_ids(body),
            )
        )
    return fixes


def _cherry_picks(
    revision_range: str, paths: list[str], *, with_files: bool = False
) -> list[Commit]:
    """The upstream cherry-picks in a release branch range, with origins and
    Change-Ids, and with the files each changed if *with_files*. A commit
    without a cherry-pick trailer counts by its Change-Id alone."""
    _split_range(revision_range)
    files: dict[str, tuple[str, ...]] = {}
    if with_files:
        output = repository.chromium.run_git(
            'log', '--format=%x01%H', '--name-only', revision_range
        )
        for entry in output.split('\x01'):
            if entry.strip():
                sha, *changed = entry.split()
                files[sha] = tuple(changed)
    picks = []
    for sha, subject, body in _log(
        repository.chromium,
        revision_range,
        *(['--', *paths] if paths else []),
    ):
        origins = cherry_pick_origins(body)
        change_ids = Commit.change_ids_in(body)
        if origins or change_ids:
            picks.append(
                Commit(sha, subject, origins, files.get(sha, ()), change_ids)
            )
    return picks


class FixSources:
    """Where a run looks for fixes made already, nearest first.

    The newer `cr<M>` branches on origin, which lifted past what a minor
    bump cherry-picks, and master once it is past the run's milestone, for
    the `cr<M>` branches merged into it and gone from origin. A channel
    bump's lower channel also has the higher channels' bump branches, and
    the higher channels themselves, for what they have that wasn't uplifted.
    """

    def __init__(self, run: Run):
        self.run = run

    @property
    def since(self) -> str:
        """What the run has: a fix on a source past it is the source's own."""
        return 'HEAD' if self.run.channel else f'origin/{self.run.branch}'

    def since_on(self, ref: str) -> str:
        """Where `ref`'s own fixes start: `since`, or for a newer `cr<M>`
        branch, its milestone's first bump, found as `brockit rebase` finds
        it. Past `since`, that branch also holds copies of the run's commits
        from before their last rewrite."""
        if re.fullmatch(r'origin/cr\d+', ref):
            return previous_version_commit(ref, major=True)
        return self.since

    def refs(self) -> list[str]:
        refs = []
        if self.run.channel and (bump := ChannelBump.of_run(self.run)):
            refs += bump.higher_refs(self.run)
        if 'origin/master' not in refs and self._master_is_newer():
            refs.append('origin/master')
        return refs + [
            f'origin/{branch}' for branch in _newer_branches(self.run.milestone)
        ]

    def _master_is_newer(self) -> bool:
        repository.brave.run_git('fetch', 'origin', 'master')
        return Version.from_git('origin/master').major > self.run.milestone

    def subjects(self) -> set[str]:
        """The subjects of the run's branch since it forked, as `picked`
        reads it: a fix picked as it is keeps its subject."""
        return {
            subject for _, subject, _ in _log(repository.brave, self._fork())
        }

    def _fork(self) -> str:
        fork = (
            repository.brave.run_git('merge-base', 'HEAD', 'origin/master')
            if self.run.channel
            else '@{upstream}'
        )
        return f'{fork}..HEAD'

    @staticmethod
    def is_minor(revision_range: str) -> bool:
        """Whether a bump range stays on one milestone: its changes are then
        cherry-picks the newer branches have lifted past."""
        old, new = _split_range(revision_range)
        return Version(old).major == Version(new).major

    def listing(self, revision_range: str) -> str:
        """The newer branches' fixes for the cherry-picks in a minor bump,
        matched through the culprits both cite, with the files each
        touches: what `lift` reports, to pick before fixing anything."""
        matches = _find_next_fixes(self.run, revision_range, [])
        search = (
            '- For a failure no culprit explains (a crate, the toolchain), '
            'search the newer branches by what failed: `next-fixes '
            f'{revision_range} <path>... [--text <name>]`.'
        )
        if not matches:
            return (
                "- No newer branch has a fix for this bump's cherry-picks.\n"
                + search
            )
        picked = self.picked()
        lines = [
            f'- Fixes on newer branches for this bump\'s cherry-picks '
            f'({len(matches)}): pick the one for an item with `pick-fix '
            '<fix> <cherry-pick>` before fixing it.'
        ]
        for match in matches:
            pick, fix = match.cherry_pick, match.fix
            done = _same_commit([pick.sha, *pick.identities()], list(picked))
            files = repository.brave.run_git(
                'show', '--name-only', '--format=', fix.sha
            ).split()
            lines.append(
                f'  - {match.branch} `{fix.sha[:12]} {fix.subject}` for '
                f'`{pick.sha[:12]} {pick.subject}`'
                + (
                    f' (already on {self.run.branch})'
                    if done
                    else self._fit(fix)
                )
            )
            lines += [f'    - `{path}`' for path in files]
        return '\n'.join([*lines, search])

    @staticmethod
    def _fit(fix: Commit) -> str:
        """How the fix would apply to HEAD: a note when it would conflict or
        change nothing, which a fix for what this branch never had does
        (cr157: a revert of a backport only master had)."""
        _, conflicting, empty = ChannelBump.trial([(fix.sha, fix.subject)])
        if conflicting:
            return ' (conflicts here)'
        if empty:
            return ' (changes nothing here)'
        return ''

    def picked(self) -> set[str]:
        """The culprits the run's branch cites since it forked, by hash and
        Change-Id: from its upstream, or for a channel, from master, uplifts
        included."""
        return {
            name
            for _, _, body in _log(repository.brave, self._fork())
            for name in (
                *parse_culprit_hashes(body),
                *Commit.culprit_change_ids(body),
            )
        }


def _find_next_fixes(
    run: Run, revision_range: str, paths: list[str]
) -> list[NextFix]:
    cherry_picks = _cherry_picks(revision_range, paths)
    sources = FixSources(run)
    branches = {
        ref: _fixes_on(ref, sources.since_on(ref)) for ref in sources.refs()
    }
    return match_next_fixes(cherry_picks, branches)


_CR_PREFIX = re.compile(r'\[cr(\d+)\]')


def _fix_pathspecs(paths: list[str]) -> list[str]:
    """Brave pathspecs for what a fix of `paths` touches: the Brave files
    themselves, or for a Chromium path, its `chromium_src` shadow, its yaml
    and its patch."""
    specs = []
    for path in paths:
        path = path.strip('/').removeprefix('./').removeprefix('brave/')
        specs += [
            f':(glob)**/{path}',
            f':(glob)**/{path}/**',
            f':(glob)**/{path}.yaml',
            f':(glob)patches/{path.replace("/", "-")}.patch',
        ]
    return specs


@dataclass(frozen=True)
class FoundFix:
    """A fix on a newer branch citing no culprit, found by path or text."""

    branch: str
    fix: Commit
    done: bool


def _search_next_fixes(
    run: Run, paths: list[str], text: str | None
) -> list[FoundFix]:
    """The newer branches' fixes that cite no culprit, touching `paths` or
    mentioning `text` in their message or diff, nearest branch first: for
    breakage no upstream change caused (cr158.x: a crate's missing licence
    failing `gnrt vendor`), which a culprit can't match."""
    brave = repository.brave
    sources = FixSources(run)
    have = sources.subjects()
    found: list[FoundFix] = []
    seen: set[str] = set()
    for ref in sources.refs():
        span = f'{sources.since_on(ref)}..{ref}'
        hits: list[tuple[str, str, str]] = []
        if paths:
            hits += _log(brave, span, '--', *_fix_pathspecs(paths))
        if text:
            hits += _log(brave, '-i', '--fixed-strings', f'--grep={text}', span)
            hits += _log(brave, f'-G{re.escape(text)}', span)
        for sha, subject, body in hits:
            if sha in seen or parse_culprit_hashes(body):
                continue
            seen.add(sha)
            # A newer `cr<M>` branch's own commits carry its prefix; a higher
            # channel's bump branch has none.
            prefix = _CR_PREFIX.search(subject)
            if ref.startswith('origin/') and not (
                prefix and int(prefix[1]) > run.milestone
            ):
                continue
            if not ChannelBump.picked(subject):
                continue
            found.append(
                FoundFix(ref, Commit(sha, subject, []), subject in have)
            )
    return found


def _cmd_next_tracker(args: argparse.Namespace) -> int:
    run = Run.current()
    if run is None:
        print('Check out a cr<N> or channel bump branch first.')
        return 1
    sources = FixSources(run)
    cherry_picks = _cherry_picks(args.range, [], with_files=True)
    for branch in _newer_branches(run.milestone):
        major = branch.removeprefix('cr')
        # A branch from before the trackers moved keeps its at the old path.
        for path in (
            f'tools/cr/codehealth/M{major}.md',
            f'tools/cr/M{major}_codehealth.md',
        ):
            try:
                tracker = repository.brave.run_git(
                    'show', f'origin/{branch}:{path}', no_trim=True
                )
                break
            except subprocess.CalledProcessError:
                continue
        else:
            print(f'origin/{branch} has no M{major} tracker.')
            continue
        matches = TrackerMatch.find(cherry_picks, tracker)
        print(
            f'origin/{branch}:{path}: {len(matches)} item(s) concern this bump.'
        )
        for match in matches:
            print(f'  {match.title} ({match.state})')
            for line in match.lines:
                print(f'    in: {line}')
            for pick in match.cited:
                print(f'    cites {pick.sha} {pick.subject}')
            for file, pick in match.named:
                print(f'    names {file}: changed by {pick.sha} {pick.subject}')
            if match.ticked:
                ref = f'origin/{branch}'
                fixes = match.fixes(sources.since_on(ref), ref)
                if match.fixed_in:
                    for fix in fixes:
                        print(f'    fix on origin/{branch}: {fix}')
                else:
                    # No recorded subject: the commits that changed a file the
                    # item names, most recent first, to be checked by hand.
                    for fix in fixes[:_CANDIDATES]:
                        print(f'    candidate on origin/{branch}: {fix}')
                    if len(fixes) > _CANDIDATES:
                        print(f'    ... {len(fixes) - _CANDIDATES} more')
                if not fixes:
                    print(f'    no fix found on origin/{branch}')
    return 0


def _cmd_next_fixes(args: argparse.Namespace) -> int:
    run = Run.current()
    if run is None:
        print('Check out a cr<N> or channel bump branch first.')
        return 1
    picked = FixSources(run).picked()
    matches = _find_next_fixes(run, args.range, args.paths)
    print(
        f"By culprit: {len(matches)} fix(es) on newer branches cite this "
        "bump's cherry-picks."
    )
    for match in matches:
        pick = match.cherry_pick
        done = _same_commit([pick.sha, *pick.identities()], list(picked))
        print(f'{pick.sha} {pick.subject}')
        print(f'  cherry-picked from {", ".join(pick.upstream)}')
        print(
            f'  {match.branch} {match.fix.sha[:12]} {match.fix.subject}'
            + (f' (already on {run.branch})' if done else '')
        )
        if not done:
            print(f'  pick it: autolift.py pick-fix {match.fix.sha} {pick.sha}')
    if not (args.paths or args.text):
        print(
            'For a failure no culprit explains, search by what failed: '
            'next-fixes <range> <path>... [--text <name>].'
        )
        return 0
    found = _search_next_fixes(run, args.paths, args.text)
    searched = ' or '.join(
        part
        for part in (
            ', '.join(args.paths) if args.paths else '',
            f'"{args.text}"' if args.text else '',
        )
        if part
    )
    print(
        f'By path or text, citing no culprit: {len(found)} fix(es) on newer '
        f'branches for {searched}. Check that one does what this branch '
        'needs before picking it.'
    )
    for hit in found:
        print(
            f'  {hit.branch} {hit.fix.sha[:12]} {hit.fix.subject}'
            + (
                f' (already on {run.branch})'
                if hit.done
                else FixSources._fit(hit.fix)
            )
        )
        if not hit.done:
            print(f'    pick it: autolift.py pick-fix {hit.fix.sha}')
    if not (matches or found):
        print('No newer branch has a fix for it: fix it here.')
    return 0


# The knowledge bases' matcher, beside this tooling, staged copies included.
_KNOWLEDGE_BASE = (
    Path(__file__).resolve().parents[1]
    / 'codehealth'
    / 'scripts'
    / 'knowledge_base.py'
)


def _cmd_rules(args: argparse.Namespace) -> int:
    run = Run.current()
    if run is None:
        print('Check out a cr<N> or channel bump branch first.')
        return 1
    commits = Publish(run).session_commits(args.since)
    if not commits:
        print(
            f'No commit on {run.branch} that this run wrote: nothing to check.'
        )
        return 0
    found = 0
    for sha, subject, diff in commits:
        result = subprocess.run(
            [sys.executable, str(_KNOWLEDGE_BASE), 'match', '-'],
            input=diff,
            cwd=repository.brave.root,
            capture_output=True,
            text=True,
            check=False,
        )
        if result.returncode:
            print(f'knowledge_base.py failed on {sha[:12]}:\n{result.stderr}')
            return 1
        matches = json.loads(result.stdout)
        # Upstream's language-wide rules match any file of their language by
        # path alone: hundreds for one C++ change, most about other code.
        broad = [
            m
            for m in matches
            if m['name'].startswith('general/') and not m['targeted']
        ]
        if not args.all:
            matches = [m for m in matches if m not in broad]
        print(
            f'{sha[:12]} {subject}: {len(matches)} rule(s)'
            + (
                f', and {len(broad)} language-wide one(s) matched by path '
                'alone (--all lists them)'
                if broad and not args.all
                else ''
            )
        )
        for match in matches:
            # Targeted: a group found the lines the rule is about.
            where = 'lines' if match['targeted'] else 'files'
            print(
                f'  - {match["severity"]} {match["name"]} ({where}): '
                f'{match["file"]}'
            )
            for path, lines in match['files'].items():
                print(f'    - {path}: {len(lines)} line(s)')
        found += len(matches)
    print(
        f'{found} rule(s) to check over {len(commits)} commit(s): read each '
        "rule, and fix what a commit breaks as a fixup of it, or say in the "
        'report why the rule is wrong for it.'
    )
    return 0


def _cmd_pick_fix(args: argparse.Namespace) -> int:
    brave = repository.brave
    if Run.current() is None:
        print('Check out a cr<N> or channel bump branch first.')
        return 1
    # Without a culprit, the commit is a fix that cites none, as next-tracker
    # or next-fixes' search lists it, and is picked as it is.
    if args.culprit:
        culprit = repository.chromium.run_git('rev-parse', args.culprit)
        _, _, message = _log(brave, '-1', args.commit)[0]
        fix_upstream = list(parse_culprit_hashes(message))
        for hash_ in list(fix_upstream):
            fix_upstream += _chromium_origins(hash_)
        fix_upstream += Commit.culprit_change_ids(message)
        culprit_message = repository.chromium.run_git(
            'log', '-1', '--format=%B', culprit
        )
        origins = [
            culprit,
            *cherry_pick_origins(culprit_message),
            *Commit.change_ids_in(culprit_message),
        ]
        if not _same_commit(origins, fix_upstream):
            print(
                f'{args.commit} cites neither {culprit}, nor the commits it '
                'was cherry-picked from, nor its Change-Id; it is not the fix '
                'for this culprit.'
            )
            return 1
    # The message stays as it is, `[cr<M>]` prefix and culprits included.
    try:
        brave.run_git('cherry-pick', args.commit)
    except subprocess.CalledProcessError:
        print(
            'The cherry-pick conflicts. Resolve it, `git add` the files, '
            'and run `git cherry-pick --continue`.'
        )
        return 1
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    subparsers = parser.add_subparsers(dest='command', required=True)

    target = {
        'type': Run.target,
        'help': 'A milestone (e.g. 158), or the Chromium tag of a channel '
        'bump (e.g. 157.0.8103.38).',
    }
    dry_run = {
        'action': 'store_true',
        'help': 'Start a dry run: all the work, but `lift` writes no issue, '
        'and `publish` pushes nothing and opens no pull request.',
    }
    skip_channel = {
        'action': 'append',
        'default': [],
        'metavar': 'CHANNEL',
        'help': 'For a channel bump: leave this channel alone, by name '
        '(nightly, beta, release) or branch (1.101.x). Repeat for more.',
    }
    prepare = subparsers.add_parser(
        'prepare',
        help='Reset cr<N>, set its base as upstream, and start the rebase; '
        "or set a channel bump's branches up.",
    )
    prepare.add_argument('target', **target)
    prepare.add_argument(
        '--no-rebase',
        action='store_true',
        help='Stop before running brockit rebase.',
    )
    prepare.add_argument(
        '--always',
        action='store_true',
        help='Run even with no lift and only a few base commits to rebase '
        'over, which otherwise stops the run.',
    )
    prepare.add_argument(
        '--force',
        action='store_true',
        help='Reset even if tracked files have changes, or the local branch '
        'has commits origin lacks (discards them).',
    )
    prepare.add_argument('--dry-run', **dry_run)
    prepare.add_argument('--skip-channel', **skip_channel)
    prepare.set_defaults(func=_cmd_prepare)

    plan = subparsers.add_parser(
        'plan',
        help='Say whether a run of cr<N> would lift, rebase, or neither.',
    )
    plan.add_argument('target', metavar='milestone', type=int, help='e.g. 158')
    plan.set_defaults(func=_cmd_plan)

    advise = subparsers.add_parser(
        'advise',
        help='Say what a CI run of cr<N>, or of a channel bump, does, and what '
        'its agent is told: no agent, when it has nothing to do.',
    )
    advise.add_argument('target', **target)
    advise.add_argument(
        '--autofix',
        action='store_true',
        help='Only fix what fails in the CI of the pull requests.',
    )
    advise.add_argument(
        '--resume', action='store_true', help='Carry on with a stopped run.'
    )
    advise.add_argument('--skip-channel', **skip_channel)
    advise.add_argument(
        '--json-output',
        type=Path,
        required=True,
        help='Where to write the advice: its action, prompt and reasons.',
    )
    advise.set_defaults(func=_cmd_advise)

    lift = subparsers.add_parser(
        'lift',
        help='Run brockit lift for the current cr<N> branch, and summarise it.',
    )
    lift.add_argument(
        '--continue',
        dest='continue_',
        action='store_true',
        help='Pass --continue, after handling action items.',
    )
    lift.set_defaults(func=_cmd_lift)

    publish = subparsers.add_parser(
        'publish',
        help="Push cr<N>, or a channel bump's branches, picking what landed "
        'on GitHub meanwhile first.',
    )
    publish.add_argument('target', **target)
    publish.add_argument(
        '--built',
        action='store_true',
        help='The branch was rebuilt after publish last changed it.',
    )
    publish.add_argument(
        '--no-rebase',
        dest='rebase',
        action='store_false',
        help='For an autofix run: only pick what landed, without catching up '
        'with the base or rebasing, and push only fixups.',
    )
    publish.add_argument(
        '--allow-new',
        action='store_true',
        help='With --no-rebase, also push commits that are not fixups or '
        'pinned subjects.',
    )
    publish.add_argument(
        '--end-dry-run',
        action='store_true',
        help='End the dry run `prepare` or `autofix` started, and publish for '
        'real.',
    )
    publish.set_defaults(func=_cmd_publish_logged)

    autofix = subparsers.add_parser(
        'autofix',
        help='Start an autofix run: cr<N>, or the channel bump branches, as '
        'on GitHub, no lift or rebase.',
    )
    autofix.add_argument('target', **target)
    autofix.add_argument('--dry-run', **dry_run)
    autofix.add_argument('--skip-channel', **skip_channel)
    autofix.set_defaults(func=_cmd_autofix)

    ci_failures_parser = subparsers.add_parser(
        'ci-failures',
        help="Report what failed in the checks of cr<N>'s pull request, or "
        "of each channel bump's.",
    )
    ci_failures_parser.add_argument('target', **target)
    ci_failures_parser.set_defaults(func=_cmd_ci_failures)

    channel_picks = subparsers.add_parser(
        'channel-picks',
        help="Pick the next higher channel bump's fixes this one lacks.",
    )
    channel_picks.add_argument(
        '--dry-run', action='store_true', help='Only list them.'
    )
    channel_picks.set_defaults(func=_cmd_channel_picks)

    summary = subparsers.add_parser(
        'build-summary', help='Summarise a build log.'
    )
    summary.add_argument('log', type=Path)
    summary.add_argument(
        '--limit',
        type=int,
        default=60,
        help='Maximum number of distinct errors to print.',
    )
    summary.set_defaults(func=_cmd_build_summary)

    culprits = subparsers.add_parser(
        'culprits', help='List upstream commits in a range touching paths.'
    )
    culprits.add_argument('range', help='e.g. 158.0.8117.1..158.0.8127.2')
    culprits.add_argument(
        '--symbol', help='Only commits adding or removing this string.'
    )
    culprits.add_argument(
        'paths', nargs='*', help='Chromium-relative paths, e.g. net/http/x.cc'
    )
    culprits.set_defaults(func=_cmd_culprits)

    next_fixes = subparsers.add_parser(
        'next-fixes',
        help='List fixes on newer cr branches for changes this bump picked.',
    )
    next_fixes.add_argument('range', help='e.g. 158.0.8127.2..158.0.8127.4')
    next_fixes.add_argument(
        'paths',
        nargs='*',
        help='What failed: Chromium-relative paths (net/http/x.cc), whose '
        'shadows, yamls and patches count too, or Brave files '
        '(third_party/rust/chromium_crates_io/vendor/crunchy-v0_2).',
    )
    next_fixes.add_argument(
        '--text',
        help='A name in the failure (a crate, a symbol, a feature), looked '
        "for in the fixes' messages and diffs.",
    )
    next_fixes.set_defaults(func=_cmd_next_fixes)

    next_tracker = subparsers.add_parser(
        'next-tracker',
        help="List newer branches' tracker items citing this bump's changes.",
    )
    next_tracker.add_argument('range', help='e.g. 158.0.8127.2..158.0.8127.4')
    next_tracker.set_defaults(func=_cmd_next_tracker)

    rules = subparsers.add_parser(
        'rules',
        help="List the knowledge bases' review rules each commit the run "
        'wrote on this branch needs.',
    )
    rules.add_argument(
        '--since',
        default='',
        help="The commit to compare with, instead of the run's start: "
        'commits it lacks, or changed since it, are checked.',
    )
    rules.add_argument(
        '--all',
        action='store_true',
        help="Also list upstream's language-wide rules that match a file by "
        'path alone.',
    )
    rules.set_defaults(func=_cmd_rules)

    pick_fix = subparsers.add_parser(
        'pick-fix',
        help="Cherry-pick a newer branch's fix, citing this branch's culprit.",
    )
    pick_fix.add_argument(
        'commit', help='The fix, as next-fixes or next-tracker lists it.'
    )
    pick_fix.add_argument(
        'culprit',
        nargs='?',
        help="The cherry-pick in this branch's bump range the fix is for. "
        "Leave it out for a fix that cites no culprit: a ticked tracker "
        "item's, or one next-fixes found by path or text.",
    )
    pick_fix.set_defaults(func=_cmd_pick_fix)

    status = subparsers.add_parser(
        'status',
        help='Where the run is: git state, builds, steps done, and the next.',
    )
    status.add_argument(
        'target',
        type=Run.target,
        nargs='?',
        help="A milestone or a channel bump's tag; by default, the branch's.",
    )
    status.set_defaults(func=_cmd_status)

    step = subparsers.add_parser(
        'step', help='Record a finished or skipped step in the report.'
    )
    step.add_argument('number', type=int, help=f'The step, 1 to {len(STEPS)}.')
    outcome = step.add_mutually_exclusive_group(required=True)
    outcome.add_argument('--done', metavar='OUTCOME', help='What it found.')
    outcome.add_argument('--skipped', metavar='WHY', help='Why it was skipped.')
    step.set_defaults(func=_cmd_step)

    outcome_parser = subparsers.add_parser(
        'outcome',
        help='Record how the run ended, or read it for CI: a run with no '
        'outcome is incomplete.',
    )
    outcome_parser.add_argument(
        'target', type=Run.target, nargs='?', help=target['help']
    )
    ended = outcome_parser.add_mutually_exclusive_group(required=True)
    ended.add_argument(
        '--complete',
        metavar='SUMMARY',
        help='Everything the run had to do is done and published.',
    )
    ended.add_argument(
        '--incomplete',
        metavar='WHY',
        help='The run stopped short of that, for whatever reason.',
    )
    ended.add_argument(
        '--json-output',
        type=Path,
        help="Where to write the recorded outcome of TARGET's run.",
    )
    outcome_parser.set_defaults(func=_cmd_outcome)

    args = parser.parse_args()
    return args.func(args)


if __name__ == '__main__':
    sys.exit(main())
