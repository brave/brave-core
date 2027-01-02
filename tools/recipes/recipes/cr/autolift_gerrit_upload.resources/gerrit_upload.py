#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Uploads a `cr<N>` branch's own commits to Gerrit as a relation chain of CLs.

Run after autolift has published `cr<N>` to GitHub and brave-core has been
mirrored into Gerrit, in the checkout the lift ran in. The chain is
`<start>..<head>`, the branch's own commits, `<start>` being where brockit finds
they start; what is below it is the base, `master` or `cr<N-1>`, which Gerrit
has already: in its `master`, or as `cr<N-1>`'s own chain. The upload:

1. checks that every commit of the chain has exactly one Change-Id, and that no
   two share one;
2. checks that Gerrit has `<start>`, in its `master` or as a patch set of a CL,
   as pushing `<head>` would otherwise upload the base's commits as part of the
   chain;
3. restores the abandoned CLs, of any topic, whose Change-Id is in the chain,
   as Gerrit takes no new patch sets on them;
4. compares each commit with the current patch set of its CL, to push only
   the ones that differ (a new CL, or a new patch set), to `refs/for/master`
   with topic `cr<N>` and the `--cc` users CC'd on its CLs. Gerrit rejects a
   push it can't validate within its `receive.timeout` of 4 minutes, so it
   pushes them all at once first, and each time it times out, in batches of
   half as many commits, oldest first, each batch as big as the last that
   worked;
5. asks Gerrit what each pushed commit became, as one query, and tells a rework
   from a rebase that changes nothing to review;
6. updates the CLs' metadata, which a push of many commits can't give each:
   the topic `cr<N>`, a hashtag for each tag of the commit's subject
   (`[cr160][Android] Fix` has `cr160` and `Android`), and `trivial-rebase`,
   which only the CLs whose new patch set is a rebase have. It takes REST
   credentials for the hashtags; without them it only moves the topics;
7. abandons the open CLs of the topic whose Change-Id left the chain. A CL that
   moved to another chain is in that chain's topic by then;
8. with `--json-output`, writes the links of the CLs the push created, whose
   Change-Ids Gerrit had no CL of, and of the CLs with something to review: the
   new ones, and those whose new patch set Gerrit says is a rework or a change
   of message, not a rebase.

It uses only the standard library, git and ssh, and changes nothing in the
checkout:

    vpython3 gerrit_upload.py --url ssh://<user>@<host>/<project> \\
        --branch cr160 --start <sha> --head origin/cr160 [--dry-run] \\
        [--rest-url https://<host> --rest-user <user> \\
         --rest-password-file <file>]
"""

from __future__ import annotations

import argparse
import base64
from collections.abc import Callable, Iterable
from dataclasses import dataclass
import json
from pathlib import Path
import re
import shlex
import subprocess
import sys
from urllib.parse import quote, urlsplit
import urllib.request

TARGET = 'master'

# Change-Ids and commits per query: each adds a term to the command line.
CHANGE_IDS_PER_QUERY = 50

# How long a push may take: a little over Gerrit's 4-minute `receive.timeout`,
# which says so itself when it comes first.
PUSH_TIMEOUT_SECONDS = 270

# The kinds of patch set (Gerrit's `kind`) with something to review. The
# others, a rebase that changes nothing in the commit (`TRIVIAL_REBASE`,
# `MERGE_FIRST_PARENT_UPDATE`) or a new commit with the same tree and message
# (`NO_CHANGE`), have nothing.
REVIEW_KINDS = frozenset({'REWORK', 'NO_CODE_CHANGE'})

# The hashtag of a CL whose current patch set is a rebase alone.
TRIVIAL_REBASE_HASHTAG = 'trivial-rebase'

_LEADING_TAG = re.compile(r'\s*\[([^\[\]]+)\]')
_TIMED_OUT = re.compile(r'time[sd]?[ -]?out', re.IGNORECASE)
# What Gerrit says of a push whose commits are patch sets already, including
# those a push that timed out went on to create after we gave up on it.
_ALREADY_THERE = re.compile(
    r'no new changes|commit\(s\) already exists', re.IGNORECASE
)


def _say(message: str) -> None:
    print(message, flush=True)


def subject_hashtags(subject: str) -> list[str]:
    """The tags a commit subject opens with, as Gerrit hashtags: `[cr160]
    [Android] Fix` has `cr160` and `Android`."""
    tags: list[str] = []
    rest = subject
    while match := _LEADING_TAG.match(rest):
        tag = re.sub(r'[\s,]+', '-', match[1].strip())
        if tag and tag not in tags:
            tags.append(tag)
        rest = rest[match.end() :]
    return tags


@dataclass(frozen=True)
class ChainCommit:
    sha: str
    subject: str
    change_ids: tuple[str, ...]

    @property
    def hashtags(self) -> list[str]:
        return subject_hashtags(self.subject)


@dataclass(frozen=True)
class Change:
    """A CL on Gerrit."""

    change_id: str
    number: int
    patch_set: int
    status: str
    # The commit of its current patch set, its topic and its hashtags.
    sha: str = ''
    topic: str = ''
    hashtags: tuple[str, ...] = ()

    @property
    def revision(self) -> str:
        """The `<change>,<patch set>` that `gerrit review` takes."""
        return f'{self.number},{self.patch_set}'


@dataclass(frozen=True)
class PatchSet:
    """A patch set of a CL, as Gerrit describes it."""

    change: int
    number: int
    # Gerrit's `kind`: `REWORK`, `TRIVIAL_REBASE`, ... Empty for a CL's first
    # patch set, and where Gerrit gives none.
    kind: str
    # The CL, showing what changed since its patch set before, if any.
    url: str


@dataclass(frozen=True)
class Uploaded:
    """A commit the upload pushed, and the patch set it became."""

    commit: ChainCommit
    patch_set: PatchSet
    # Whether its CL was created by the push.
    new: bool

    @property
    def to_review(self) -> bool:
        """Whether there is something to review in it: a new CL, or a patch set
        that isn't a rebase alone. One of a kind Gerrit didn't say is."""
        kind = self.patch_set.kind
        return self.new or not kind or kind in REVIEW_KINDS


def _git(cwd: Path, *args: str, timeout: float | None = None) -> str:
    return subprocess.run(
        ['git', '-C', str(cwd), *args],
        check=True,
        capture_output=True,
        text=True,
        timeout=timeout,
    ).stdout.strip()


def _succeeds(cwd: Path, *args: str) -> bool:
    return (
        subprocess.run(
            ['git', '-C', str(cwd), *args], capture_output=True, check=False
        ).returncode
        == 0
    )


def chain_commits(cwd: Path, start: str, head: str) -> list[ChainCommit]:
    """The commits from `start` to `head`, oldest first, with the Change-Ids
    of their trailers, as git parses them: quoted ones aren't trailers."""
    log = _git(
        cwd,
        'log',
        '--reverse',
        '--format=%H%x00%s%x00'
        '%(trailers:key=Change-Id,valueonly,separator=%x2C)%x1e',
        f'{start}..{head}',
    )
    commits = []
    for record in filter(None, (r.strip() for r in log.split('\x1e'))):
        sha, subject, change_ids = record.split('\x00')
        commits.append(
            ChainCommit(
                sha, subject, tuple(filter(None, change_ids.split(',')))
            )
        )
    return commits


def _name(commit: ChainCommit) -> str:
    return f'{commit.sha[:12]} ({commit.subject})'


def chain_problems(commits: list[ChainCommit]) -> list[str]:
    """Why the chain can't go to Gerrit, if it can't: a commit without a
    Change-Id, with several, or with one another commit has too."""
    problems = []
    seen: dict[str, ChainCommit] = {}
    for commit in commits:
        if not commit.change_ids:
            problems.append(f'{_name(commit)} has no Change-Id.')
            continue
        if len(commit.change_ids) > 1:
            problems.append(
                f'{_name(commit)} has {len(commit.change_ids)} Change-Ids.'
            )
        change_id = commit.change_ids[0]
        if other := seen.get(change_id):
            problems.append(
                f'{_name(commit)} has the Change-Id of {_name(other)}: '
                f'{change_id}.'
            )
        else:
            seen[change_id] = commit
    return problems


class Gerrit:
    """A Gerrit project, reached over SSH: `git push` and `gerrit`
    commands, with the user's SSH key."""

    def __init__(self, url: str):
        self.url = url
        parts = urlsplit(url)
        self._host = parts.hostname or ''
        self._user = parts.username
        self._port = parts.port or 29418
        self.project = parts.path.strip('/').removesuffix('.git')

    def ssh_argv(self, *args: str) -> list[str]:
        """The command running `gerrit <args>`, quoted for the server's
        shell-like parsing of the command line."""
        destination = f'{self._user}@{self._host}' if self._user else self._host
        return [
            'ssh',
            '-o',
            'BatchMode=yes',
            '-p',
            str(self._port),
            destination,
            'gerrit',
            *map(shlex.quote, args),
        ]

    def _ssh(self, *args: str) -> str:
        return subprocess.run(
            self.ssh_argv(*args), check=True, capture_output=True, text=True
        ).stdout

    def _query(self, query: str, *options: str) -> list[dict]:
        """The CLs `query` finds, with their current patch set (and what
        `options` add), page by page."""
        rows: list[dict] = []
        while True:
            more = False
            for line in self._ssh(
                'query',
                '--format=JSON',
                '--current-patch-set',
                *options,
                f'--start={len(rows)}',
                f'project:{self.project} {query}',
            ).splitlines():
                row = json.loads(line)
                if row.get('type') == 'stats':
                    more = bool(row.get('moreChanges'))
                else:
                    rows.append(row)
            if not more:
                return rows

    def _changes(self, query: str) -> list[Change]:
        return [
            Change(
                change_id=row['id'],
                number=int(row['number']),
                patch_set=int(row['currentPatchSet']['number']),
                status=row['status'],
                sha=row['currentPatchSet'].get('revision', ''),
                topic=row.get('topic', ''),
                hashtags=tuple(row.get('hashtags') or ()),
            )
            for row in self._query(f'branch:{TARGET} {query}')
        ]

    def open_changes(self, topic: str) -> list[Change]:
        """The open CLs of `topic`."""
        return self._changes(f'topic:{topic} status:open')

    def _changes_with_ids(
        self, change_ids: Iterable[str], terms: str = ''
    ) -> list[Change]:
        """The CLs with any of `change_ids` that `terms` also match, whatever
        their topic, a few queries' worth at a time."""
        change_ids = sorted(change_ids)
        changes = []
        for start in range(0, len(change_ids), CHANGE_IDS_PER_QUERY):
            ids = change_ids[start : start + CHANGE_IDS_PER_QUERY]
            changes += self._changes(
                f'{terms} '.lstrip()
                + f'({" OR ".join(f"change:{change_id}" for change_id in ids)})'
            )
        return changes

    def abandoned_changes(self, change_ids: Iterable[str]) -> list[Change]:
        """The abandoned CLs with any of `change_ids`, whatever their topic."""
        return self._changes_with_ids(change_ids, 'status:abandoned')

    def changes_with_ids(self, change_ids: Iterable[str]) -> dict[str, Change]:
        """The CLs with any of `change_ids`, in any state, by Change-Id."""
        return {
            change.change_id: change
            for change in self._changes_with_ids(change_ids)
        }

    def has_patch_set(self, sha: str) -> bool:
        """Whether `sha` is a patch set of a CL, current or not."""
        return bool(self._query(f'commit:{sha}'))

    def patch_sets(self, shas: Iterable[str]) -> dict[str, PatchSet]:
        """The patch set each of `shas` is, by commit, with the URL showing
        what changed since the patch set before it; those that are none are
        left out. A few queries' worth at a time."""
        wanted = sorted(set(shas))
        found: dict[str, PatchSet] = {}
        for start in range(0, len(wanted), CHANGE_IDS_PER_QUERY):
            batch = wanted[start : start + CHANGE_IDS_PER_QUERY]
            query = f'({" OR ".join(f"commit:{sha}" for sha in batch)})'
            for row in self._query(query, '--patch-sets'):
                for patch_set in row.get('patchSets', []):
                    sha = patch_set.get('revision')
                    if sha not in batch:
                        continue
                    number = int(patch_set['number'])
                    url = row['url']
                    if number > 1:
                        url += f'/{number - 1}..{number}'
                    found[sha] = PatchSet(
                        int(row['number']),
                        number,
                        patch_set.get('kind', ''),
                        url,
                    )
        return found

    def abandon(self, change: Change, message: str) -> None:
        self._ssh('review', '--abandon', '--message', message, change.revision)

    def restore(self, change: Change, message: str) -> None:
        self._ssh('review', '--restore', '--message', message, change.revision)

    def set_topic(self, number: int, topic: str) -> None:
        self._ssh('set-topic', str(number), '--topic', topic)

    def branch_tip(self, cwd: Path, branch: str) -> str | None:
        """The commit `branch` is at on Gerrit, or None if it has none."""
        output = _git(cwd, 'ls-remote', self.url, f'refs/heads/{branch}')
        return output.split()[0] if output else None


class GerritRest:
    """Gerrit's REST API, for what its SSH commands can't do: a CL's
    hashtags. Authenticated with an HTTP password or token."""

    def __init__(self, base_url: str, project: str, user: str, password: str):
        self._base = base_url.rstrip('/')
        self._project = project
        self._authorization = 'Basic ' + base64.b64encode(
            f'{user}:{password}'.encode()
        ).decode('ascii')

    def _send(self, path: str, body: dict, method: str = 'POST') -> None:
        request = urllib.request.Request(
            f'{self._base}/a/changes/{quote(self._project, safe="")}~{path}',
            data=json.dumps(body).encode(),
            method=method,
            headers={
                'Authorization': self._authorization,
                'Content-Type': 'application/json; charset=UTF-8',
            },
        )
        with urllib.request.urlopen(request, timeout=60) as response:
            response.read()

    def set_hashtags(
        self, number: int, add: Iterable[str], remove: Iterable[str]
    ) -> None:
        self._send(
            f'{number}/hashtags', {'add': list(add), 'remove': list(remove)}
        )

    def set_topic(self, number: int, topic: str) -> None:
        self._send(f'{number}/topic', {'topic': topic}, method='PUT')


def _on_gerrit(cwd: Path, gerrit: Gerrit, sha: str) -> bool:
    """Whether Gerrit has `sha`: in its `master`, which may be ahead of the
    checkout's, or as a patch set."""
    if tip := gerrit.branch_tip(cwd, TARGET):
        if not _succeeds(cwd, 'cat-file', '-e', f'{tip}^{{commit}}'):
            # Only into FETCH_HEAD: no branch of the checkout moves.
            _git(
                cwd,
                'fetch',
                '--no-tags',
                '--quiet',
                gerrit.url,
                f'refs/heads/{TARGET}',
            )
        if _succeeds(cwd, 'merge-base', '--is-ancestor', sha, tip):
            return True
    return gerrit.has_patch_set(sha)


# What a push came to.
PUSHED = 'pushed'
TIMED_OUT = 'timed out'
UNCHANGED = 'no new changes'


class PushFailed(Exception):
    """Gerrit refused a push, for another reason than taking too long."""


def _push(cwd: Path, gerrit: Gerrit, sha: str, options: list[str]) -> str:
    """Pushes `sha` and the commits below it Gerrit has no patch set of, to
    `refs/for/master`, and says how it went: `PUSHED`, `TIMED_OUT` or
    `UNCHANGED` (every one is a patch set already).

    Raises:
        PushFailed: If Gerrit refused it otherwise, with what it said.
    """
    try:
        _git(
            cwd,
            'push',
            gerrit.url,
            *options,
            f'{sha}:refs/for/{TARGET}',
            timeout=PUSH_TIMEOUT_SECONDS,
        )
    except subprocess.TimeoutExpired:
        return TIMED_OUT
    except subprocess.CalledProcessError as e:
        if _ALREADY_THERE.search(e.stderr):
            return UNCHANGED
        if _TIMED_OUT.search(e.stderr):
            return TIMED_OUT
        raise PushFailed(e.stderr.strip()) from e
    return PUSHED


def push_in_batches(
    cwd: Path,
    gerrit: Gerrit,
    commits: list[ChainCommit],
    options: list[str],
    log: Callable[[str], None],
) -> bool:
    """Pushes `commits`, oldest first, all at once; and each time Gerrit times
    out, in batches half as big, for as long as it takes, the rest in batches
    as big as the last that worked.

    Returns whether every commit was pushed.
    """
    size, done = len(commits), 0
    while done < len(commits):
        batch = commits[done : done + size]
        tip = batch[-1]
        log(
            f'Pushing {len(batch)} of {len(commits)} CLs, the {done + 1}th to '
            f'the {done + len(batch)}th, up to {_name(tip)}.'
        )
        try:
            outcome = _push(cwd, gerrit, tip.sha, options)
        except PushFailed as e:
            log(f'The push to Gerrit failed:\n{e}')
            return False
        if outcome == TIMED_OUT:
            if size == 1:
                log(f'Gerrit timed out on {_name(tip)} alone.')
                return False
            size = (size + 1) // 2
            log(f'Gerrit timed out: backing off to {size} CLs a push.')
            continue
        if outcome == UNCHANGED:
            log('    Gerrit has these patch sets already.')
        done += len(batch)
    return True


def _update_metadata(
    commits: list[ChainCommit],
    states: dict[str, Change],
    uploaded: dict[str, Uploaded],
    *,
    branch: str,
    gerrit: Gerrit,
    rest: GerritRest | None,
    log: Callable[[str], None],
) -> int:
    """Gives each CL of the chain its topic and hashtags: `commits`' tags,
    and `trivial-rebase` for a CL whose new patch set is a rebase alone, which
    a CL that gets one that isn't loses.

    `states` is what Gerrit had of them before the push, and `uploaded` what
    the push made of its commits. A CL it can't update is said so of, and the
    rest go on: the return value is how many failed.
    """
    unset = failed = 0
    for commit in commits:
        change = states.get(commit.change_ids[0])
        pushed = uploaded.get(commit.sha)
        if pushed:
            number = pushed.patch_set.change
            # What the push gave it: its topic, no more hashtags than before.
            topic = branch
            current = set(change.hashtags) if change else set()
        elif change:
            number, topic, current = (
                change.number,
                change.topic,
                set(change.hashtags),
            )
        else:
            continue
        add = set(commit.hashtags)
        remove: set[str] = set()
        if pushed:
            (remove if pushed.to_review else add).add(TRIVIAL_REBASE_HASHTAG)
        add -= current
        remove &= current
        try:
            if topic != branch:
                log(f'CL {number}: topic {branch}.')
                (rest or gerrit).set_topic(number, branch)
            if add or remove:
                if rest is None:
                    unset += 1
                    continue
                log(
                    f'CL {number}: '
                    + ', '.join(
                        [
                            *(f'+{tag}' for tag in sorted(add)),
                            *(f'-{tag}' for tag in sorted(remove)),
                        ]
                    )
                )
                rest.set_hashtags(number, add, remove)
        except (OSError, subprocess.CalledProcessError) as e:
            failed += 1
            log(f'CL {number}: not updated: {e}')
    if unset:
        log(
            f'{unset} CLs need hashtags, which takes REST credentials '
            '(--rest-url, --rest-user and --rest-password-file).'
        )
    return failed


def upload(
    *,
    cwd: Path,
    gerrit: Gerrit,
    branch: str,
    start: str,
    head: str,
    dry_run: bool = False,
    log: Callable[[str], None] = _say,
    uploaded: list[Uploaded] | None = None,
    ccs: Iterable[str] = (),
    rest: GerritRest | None = None,
) -> int:
    """Uploads `start..head` as `branch`'s chain, as the module says.

    With `dry_run`, it only reads Gerrit, and says what it would change.
    Returns the exit status: 1 when it refused to upload. What the pushes
    became goes in `uploaded`.
    """
    head_sha = _git(cwd, 'rev-parse', head)
    start_sha = _git(cwd, 'rev-parse', start)
    if not _succeeds(cwd, 'merge-base', '--is-ancestor', start_sha, head_sha):
        log(f'Not uploading {branch}: {start_sha[:12]} is not on {head}.')
        return 1
    commits = chain_commits(cwd, start_sha, head_sha)
    if problems := chain_problems(commits):
        log(f'Not uploading {branch}: its Change-Ids are not in order.')
        for problem in problems:
            log(f'    {problem}')
        return 1
    log(f'{branch}: {len(commits)} commits on {start_sha[:12]}.')

    if not _on_gerrit(cwd, gerrit, start_sha):
        log(
            f'Not uploading {branch}: Gerrit has no {start_sha[:12]}, where '
            'its own commits start, so the push would upload its base too. '
            'Upload the base first.'
        )
        return 1

    chain_ids = {commit.change_ids[0] for commit in commits}
    # Before the push, which moves CLs from other chains to this topic, and
    # creates the CLs of the Change-Ids Gerrit doesn't know.
    open_changes = gerrit.open_changes(branch)
    changes = gerrit.changes_with_ids(chain_ids)
    for change in changes.values():
        if change.status == 'ABANDONED':
            log(f'Restoring {change.number}: its commit is on {branch}.')
            if not dry_run:
                gerrit.restore(change, f'The commit is on {branch}.')

    # What each commit needs: a push if it isn't its CL's current patch set.
    to_push = [
        commit
        for commit in commits
        if (change := changes.get(commit.change_ids[0])) is None
        or change.sha != commit.sha
    ]
    new = {c.sha for c in to_push if c.change_ids[0] not in changes}
    log(
        f'{len(to_push)} to push ({len(new)} new CLs), '
        f'{len(commits) - len(to_push)} already Gerrit\'s.'
    )

    options = ['-o', f'topic={branch}', '-o', 'notify=NONE']
    for cc in ccs:
        options += ['-o', f'cc={cc}']
    if dry_run:
        if to_push:
            log(
                f'Would push {len(to_push)} CLs up to {_name(to_push[-1])} '
                f'at once, in halves if Gerrit timed out: `git push '
                f'{gerrit.url} {shlex.join(options)} '
                f'{to_push[-1].sha}:refs/for/{TARGET}`.'
            )
    elif to_push and not push_in_batches(cwd, gerrit, to_push, options, log):
        return 1

    if not dry_run:
        patch_sets = gerrit.patch_sets(c.sha for c in to_push)
        results = {
            commit.sha: Uploaded(
                commit, patch_sets[commit.sha], new=commit.sha in new
            )
            for commit in to_push
            if commit.sha in patch_sets
        }
        for commit in to_push:
            result = results.get(commit.sha)
            if result is None:
                log(f'{_name(commit)} has no patch set, though it was pushed.')
                continue
            patch_set = result.patch_set
            log(
                f'CL {patch_set.change}, patch set {patch_set.number} '
                f'({patch_set.kind or "no kind"}'
                f'{"" if result.to_review else ", nothing to review"}): '
                f'{_name(commit)} {patch_set.url}'
            )
            if uploaded is not None:
                uploaded.append(result)
        if results:
            log(
                f'Pushed {len(results)}: '
                f'{sum(u.new for u in results.values())} new, '
                f'{sum(u.to_review and not u.new for u in results.values())} '
                f'to review, '
                f'{sum(not u.to_review for u in results.values())} '
                'rebased only.'
            )
        not_updated = _update_metadata(
            commits,
            changes,
            results,
            branch=branch,
            gerrit=gerrit,
            rest=rest,
            log=log,
        )
    else:
        not_updated = 0

    for change in open_changes:
        if change.change_id not in chain_ids:
            log(f'Abandoning {change.number}: its commit left {branch}.')
            if not dry_run:
                gerrit.abandon(
                    change, f"The commit is no longer on GitHub's {branch}."
                )
    if not_updated:
        log(f'{not_updated} CLs were pushed, but not given their metadata.')
        return 1
    return 0


def _link(upload_: Uploaded) -> dict:
    """The CL and patch set of a commit, with a link to what changed in it."""
    return {
        'commit': {
            'sha': upload_.commit.sha,
            'subject': upload_.commit.subject,
        },
        'change': upload_.patch_set.change,
        'patch_set': upload_.patch_set.number,
        'url': upload_.patch_set.url,
    }


def links(uploaded: list[Uploaded]) -> dict[str, list[dict]]:
    """What the upload wrote for review: the CLs with something to look at,
    and those it created."""
    return {
        'review': [_link(u) for u in uploaded if u.to_review],
        'created': [_link(u) for u in uploaded if u.new],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        '--url', required=True, help='ssh://<user>@<host>/<project>'
    )
    parser.add_argument('--branch', required=True, help='e.g. cr160')
    parser.add_argument(
        '--start', required=True, help="Where the branch's own commits start."
    )
    parser.add_argument('--head', required=True, help='e.g. origin/cr160')
    parser.add_argument(
        '--dry-run',
        action='store_true',
        help='Only read Gerrit, and say what would change.',
    )
    parser.add_argument(
        '--cc',
        action='append',
        default=[],
        help='A Gerrit user to CC on the chain\'s CLs; repeat for more.',
    )
    parser.add_argument(
        '--rest-url', help="Gerrit's HTTP URL, e.g. https://<host>."
    )
    parser.add_argument('--rest-user', help='The user of the REST API.')
    parser.add_argument(
        '--rest-password-file',
        type=Path,
        help="A file with the user's HTTP password or token.",
    )
    parser.add_argument(
        '--json-output',
        type=Path,
        help='Where to write, once uploaded, the CLs and links of the CLs '
        'with something to review (`review`), and of those the push created '
        '(`created`).',
    )
    args = parser.parse_args()
    gerrit = Gerrit(args.url)
    rest = None
    if args.rest_url and args.rest_user and args.rest_password_file:
        rest = GerritRest(
            args.rest_url,
            gerrit.project,
            args.rest_user,
            args.rest_password_file.read_text(encoding='utf-8').strip(),
        )
    uploaded: list[Uploaded] = []
    returncode = upload(
        cwd=Path.cwd(),
        gerrit=gerrit,
        branch=args.branch,
        start=args.start,
        head=args.head,
        dry_run=args.dry_run,
        uploaded=uploaded,
        ccs=args.cc,
        rest=rest,
    )
    if args.json_output:
        # What was pushed is on Gerrit, whatever failed after it.
        args.json_output.write_text(
            json.dumps(links(uploaded)), encoding='utf-8'
        )
    return returncode


if __name__ == '__main__':
    sys.exit(main())
