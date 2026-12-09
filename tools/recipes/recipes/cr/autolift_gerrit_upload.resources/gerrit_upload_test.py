#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

from __future__ import annotations

import contextlib
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

import gerrit_upload
from gerrit_upload import ChainCommit, Change, PatchSet, Uploaded


def _change_id(n: int) -> str:
    return f'I{n:040x}'


class SubjectHashtagsTest(unittest.TestCase):
    def test_every_leading_tag_is_a_hashtag(self):
        self.assertEqual(
            gerrit_upload.subject_hashtags('[cr160][WIP][Android] Fix it'),
            ['cr160', 'WIP', 'Android'],
        )

    def test_tags_after_the_subject_start_are_not_tags(self):
        self.assertEqual(
            gerrit_upload.subject_hashtags('[cr160] Fix [the] thing'), ['cr160']
        )
        self.assertEqual(gerrit_upload.subject_hashtags('No tags'), [])

    def test_spaces_and_commas_make_a_tag_a_valid_hashtag(self):
        self.assertEqual(
            gerrit_upload.subject_hashtags('[cr160][Profile picker, new] Fix'),
            ['cr160', 'Profile-picker-new'],
        )

    def test_a_repeated_tag_counts_once(self):
        self.assertEqual(
            gerrit_upload.subject_hashtags('[cr160][cr160] Fix'), ['cr160']
        )


class ChainProblemsTest(unittest.TestCase):
    def test_a_chain_of_one_change_id_each_is_fine(self):
        self.assertEqual(
            gerrit_upload.chain_problems(
                [
                    ChainCommit('a' * 40, 'A', (_change_id(1),)),
                    ChainCommit('b' * 40, 'B', (_change_id(2),)),
                ]
            ),
            [],
        )

    def test_missing_several_and_shared_change_ids(self):
        self.assertEqual(
            gerrit_upload.chain_problems(
                [
                    ChainCommit('a' * 40, 'A', ()),
                    ChainCommit('b' * 40, 'B', (_change_id(1), _change_id(2))),
                    ChainCommit('c' * 40, 'C', (_change_id(1),)),
                ]
            ),
            [
                f'{"a" * 12} (A) has no Change-Id.',
                f'{"b" * 12} (B) has 2 Change-Ids.',
                f'{"c" * 12} (C) has the Change-Id of {"b" * 12} (B): '
                f'{_change_id(1)}.',
            ],
        )


class ToReviewTest(unittest.TestCase):
    def _uploaded(self, kind: str, new: bool = False) -> Uploaded:
        return Uploaded(
            ChainCommit('a' * 40, 'A', (_change_id(1),)),
            PatchSet(1, 2, kind, 'url'),
            new,
        )

    def test_a_new_cl_a_rework_and_a_new_message_are_for_review(self):
        self.assertTrue(self._uploaded('', new=True).to_review)
        self.assertTrue(self._uploaded('REWORK').to_review)
        self.assertTrue(self._uploaded('NO_CODE_CHANGE').to_review)

    def test_a_rebase_that_changes_nothing_is_not(self):
        for kind in (
            'TRIVIAL_REBASE',
            'MERGE_FIRST_PARENT_UPDATE',
            'NO_CHANGE',
        ):
            with self.subTest(kind):
                self.assertFalse(self._uploaded(kind).to_review)

    def test_a_kind_gerrit_did_not_give_is_for_review(self):
        self.assertTrue(self._uploaded('').to_review)


class PushTest(unittest.TestCase):
    """How a push is told to have gone."""

    def _push(self, error: BaseException | None) -> str:
        with mock.patch.object(gerrit_upload, '_git', side_effect=error):
            return gerrit_upload._push(
                Path('.'),
                gerrit_upload.Gerrit('ssh://gerrit.example.com/project'),
                'a' * 40,
                ['-o', 'topic=cr160'],
            )

    def test_a_push_that_went_through(self):
        with mock.patch.object(gerrit_upload, '_git') as git:
            outcome = gerrit_upload._push(
                Path('.'),
                gerrit_upload.Gerrit('ssh://gerrit.example.com/project'),
                'a' * 40,
                ['-o', 'topic=cr160'],
            )
        self.assertEqual(gerrit_upload.PUSHED, outcome)
        self.assertEqual(
            (
                'push',
                'ssh://gerrit.example.com/project',
                '-o',
                'topic=cr160',
                f'{"a" * 40}:refs/for/master',
            ),
            git.call_args.args[1:],
        )
        self.assertEqual(
            gerrit_upload.PUSH_TIMEOUT_SECONDS, git.call_args.kwargs['timeout']
        )

    def test_gerrit_timing_out_by_what_it_says_or_by_our_clock(self):
        for error in (
            subprocess.TimeoutExpired('git', 270),
            subprocess.CalledProcessError(
                1, 'git', stderr='remote: error: Timeout while validating'
            ),
            subprocess.CalledProcessError(1, 'git', stderr='request timed out'),
        ):
            with self.subTest(error):
                self.assertEqual(gerrit_upload.TIMED_OUT, self._push(error))

    def test_nothing_new_is_not_a_failure(self):
        for stderr in (
            'no new changes',
            # A push that timed out can still create its CLs afterwards.
            '! [remote rejected] refs/for/master '
            '(commit(s) already exists (as current patchset))',
        ):
            with self.subTest(stderr):
                error = subprocess.CalledProcessError(1, 'git', stderr=stderr)
                self.assertEqual(gerrit_upload.UNCHANGED, self._push(error))

    def test_any_other_rejection_is_one(self):
        error = subprocess.CalledProcessError(1, 'git', stderr=' denied \n')
        with self.assertRaisesRegex(gerrit_upload.PushFailed, '^denied$'):
            self._push(error)


class GerritTest(unittest.TestCase):
    def test_ssh_command_quotes_its_arguments(self):
        gerrit = gerrit_upload.Gerrit(
            'ssh://bot@gerrit.example.com:29418/brave-browser/brave-core.git'
        )
        self.assertEqual(gerrit.project, 'brave-browser/brave-core')
        self.assertEqual(
            gerrit.ssh_argv('review', '--message', "It's gone", '12,3'),
            [
                'ssh',
                '-o',
                'BatchMode=yes',
                '-p',
                '29418',
                'bot@gerrit.example.com',
                'gerrit',
                'review',
                '--message',
                "'It'\"'\"'s gone'",
                '12,3',
            ],
        )

    def test_queries_are_read_page_by_page(self):
        gerrit = gerrit_upload.Gerrit('ssh://gerrit.example.com/project')
        row = (
            '{{"id": "{id}", "number": {n}, "status": "NEW", '
            '"currentPatchSet": {{"number": 2}}}}'
        )
        pages = [
            row.format(id=_change_id(1), n=1)
            + '\n{"type": "stats", "moreChanges": true}\n',
            row.format(id=_change_id(2), n=2)
            + '\n{"type": "stats", "moreChanges": false}\n',
        ]
        with mock.patch.object(gerrit, '_ssh', side_effect=pages) as ssh:
            changes = gerrit.open_changes('cr160')
        self.assertEqual(
            changes,
            [
                Change(_change_id(1), 1, 2, 'NEW'),
                Change(_change_id(2), 2, 2, 'NEW'),
            ],
        )
        self.assertIn('--start=1', ssh.call_args_list[1].args)
        self.assertIn(
            'project:project branch:master topic:cr160 status:open',
            ssh.call_args_list[0].args,
        )

    def test_a_cl_has_its_commit_topic_and_hashtags(self):
        gerrit = gerrit_upload.Gerrit('ssh://gerrit.example.com/project')
        row = json.dumps(
            {
                'id': _change_id(1),
                'number': 7,
                'status': 'NEW',
                'topic': 'cr159',
                'hashtags': ['cr159', 'Android'],
                'currentPatchSet': {'number': 3, 'revision': 'a' * 40},
            }
        )
        stats = '{"type": "stats", "moreChanges": false}\n'
        with mock.patch.object(gerrit, '_ssh', return_value=f'{row}\n{stats}'):
            changes = gerrit.changes_with_ids([_change_id(1)])
        self.assertEqual(
            changes,
            {
                _change_id(1): Change(
                    _change_id(1),
                    7,
                    3,
                    'NEW',
                    sha='a' * 40,
                    topic='cr159',
                    hashtags=('cr159', 'Android'),
                )
            },
        )

    def test_abandoned_changes_are_found_by_change_id_in_chunks(self):
        """Whatever their topic: a CL can move between chains."""
        gerrit = gerrit_upload.Gerrit('ssh://gerrit.example.com/project')
        stats = '{"type": "stats", "moreChanges": false}\n'
        ids = [_change_id(n) for n in range(52)]
        with (
            mock.patch.object(gerrit_upload, 'CHANGE_IDS_PER_QUERY', 50),
            mock.patch.object(gerrit, '_ssh', return_value=stats) as ssh,
        ):
            self.assertEqual(gerrit.abandoned_changes(reversed(ids)), [])
        queries = [call.args[-1] for call in ssh.call_args_list]
        self.assertEqual(len(queries), 2)
        self.assertTrue(
            queries[0].startswith(
                'project:project branch:master status:abandoned '
                f'(change:{ids[0]} OR change:{ids[1]} OR'
            )
        )
        self.assertTrue(
            queries[1].endswith(f'(change:{ids[50]} OR change:{ids[51]})')
        )

    def test_changes_are_found_in_any_state(self):
        gerrit = gerrit_upload.Gerrit('ssh://gerrit.example.com/project')
        row = (
            f'{{"id": "{_change_id(1)}", "number": 1, "status": "MERGED", '
            '"currentPatchSet": {"number": 2}}\n'
            '{"type": "stats", "moreChanges": false}\n'
        )
        with mock.patch.object(gerrit, '_ssh', return_value=row) as ssh:
            found = gerrit.changes_with_ids([_change_id(1), _change_id(2)])
        self.assertEqual(set(found), {_change_id(1)})
        self.assertEqual(
            ssh.call_args.args[-1],
            'project:project branch:master '
            f'(change:{_change_id(1)} OR change:{_change_id(2)})',
        )

    def test_a_topic_is_set_by_the_change_number(self):
        gerrit = gerrit_upload.Gerrit('ssh://gerrit.example.com/project')
        with mock.patch.object(gerrit, '_ssh') as ssh:
            gerrit.set_topic(42, 'cr160')
        ssh.assert_called_once_with('set-topic', '42', '--topic', 'cr160')

    def test_patch_sets_are_queried_by_commit(self):
        gerrit = gerrit_upload.Gerrit('ssh://gerrit.example.com/project')
        stats = '{"type": "stats", "moreChanges": false}\n'
        with mock.patch.object(gerrit, '_ssh', return_value=stats) as ssh:
            self.assertFalse(gerrit.has_patch_set('a' * 40))
        self.assertIn(f'project:project commit:{"a" * 40}', ssh.call_args.args)

    _CL = 'https://gerrit.example.com/c/project/+/42'

    def _patch_sets(
        self, shas: list[str], patch_sets: list[tuple[int, str, str]]
    ):
        gerrit = gerrit_upload.Gerrit('ssh://gerrit.example.com/project')
        row = json.dumps(
            {
                'id': _change_id(1),
                'number': 42,
                'url': self._CL,
                'patchSets': [
                    {'number': number, 'revision': revision, 'kind': kind}
                    for number, revision, kind in patch_sets
                ],
            }
        )
        stats = '{"type": "stats", "moreChanges": false}\n'
        with mock.patch.object(
            gerrit, '_ssh', return_value=f'{row}\n{stats}'
        ) as ssh:
            found = gerrit.patch_sets(shas)
        self.assertIn('--patch-sets', ssh.call_args.args)
        return found, ssh

    def test_a_patch_set_has_its_kind_and_what_changed_since_the_one_before(
        self,
    ):
        found, _ = self._patch_sets(
            ['c' * 40],
            [
                (1, 'a' * 40, 'REWORK'),
                (2, 'b' * 40, 'REWORK'),
                (3, 'c' * 40, 'TRIVIAL_REBASE'),
            ],
        )
        self.assertEqual(
            found,
            {'c' * 40: PatchSet(42, 3, 'TRIVIAL_REBASE', f'{self._CL}/2..3')},
        )

    def test_a_new_cls_patch_set_links_to_the_cl(self):
        found, _ = self._patch_sets(['a' * 40], [(1, 'a' * 40, 'REWORK')])
        self.assertEqual(found, {'a' * 40: PatchSet(42, 1, 'REWORK', self._CL)})

    def test_no_patch_set_for_a_commit_gerrit_lacks(self):
        found, _ = self._patch_sets(['d' * 40], [(1, 'a' * 40, 'REWORK')])
        self.assertEqual(found, {})

    def test_patch_sets_are_asked_for_in_one_query_a_few_commits_at_a_time(
        self,
    ):
        _, ssh = self._patch_sets(['b' * 40, 'a' * 40], [])
        self.assertEqual(
            ssh.call_args.args[-1],
            f'project:project (commit:{"a" * 40} OR commit:{"b" * 40})',
        )


class GerritRestTest(unittest.TestCase):
    def _call(self, method: str, *args) -> mock.Mock:
        rest = gerrit_upload.GerritRest(
            'https://gerrit.example.com/',
            'brave-browser/brave-core',
            'bot',
            'secret',
        )
        with mock.patch.object(
            gerrit_upload.urllib.request, 'urlopen'
        ) as urlopen:
            getattr(rest, method)(*args)
        urlopen.assert_called_once()
        return urlopen.call_args.args[0]

    def test_hashtags_are_added_and_removed_in_one_call(self):
        request = self._call(
            'set_hashtags', 42, {'Android'}, {'trivial-rebase'}
        )
        self.assertEqual(
            'https://gerrit.example.com/a/changes/'
            'brave-browser%2Fbrave-core~42/hashtags',
            request.full_url,
        )
        self.assertEqual('POST', request.get_method())
        self.assertEqual(
            {'add': ['Android'], 'remove': ['trivial-rebase']},
            json.loads(request.data),
        )

    def test_a_topic_is_put(self):
        request = self._call('set_topic', 42, 'cr160')
        self.assertTrue(request.full_url.endswith('~42/topic'))
        self.assertEqual('PUT', request.get_method())
        self.assertEqual({'topic': 'cr160'}, json.loads(request.data))

    def test_it_logs_in_with_the_users_password(self):
        request = self._call('set_topic', 42, 'cr160')
        # base64 of `bot:secret`.
        self.assertEqual(
            'Basic Ym90OnNlY3JldA==', request.get_header('Authorization')
        )


class _FakeRest:
    """What the upload asks REST for."""

    def __init__(self, fails: bool = False):
        self.hashtags: dict[int, tuple[set[str], set[str]]] = {}
        self.topics: dict[int, str] = {}
        self._fails = fails

    def set_hashtags(self, number: int, add, remove) -> None:
        if self._fails:
            raise gerrit_upload.urllib.error.URLError('401 Unauthorized')
        self.hashtags[number] = (set(add), set(remove))

    def set_topic(self, number: int, topic: str) -> None:
        self.topics[number] = topic


class _FakeGerrit(gerrit_upload.Gerrit):
    """A bare repository for the pushes, and lists for the CLs."""

    def __init__(
        self,
        url: str,
        open_changes: list[Change] = (),
        abandoned: list[Change] = (),
        patch_sets: set[str] = frozenset(),
        changes: list[Change] = (),
        kinds: dict[str, str] | None = None,
    ):
        super().__init__(url)
        self._open = list(open_changes)
        self._abandoned = list(abandoned)
        self._changes_list = list(changes)
        self._patch_sets = set(patch_sets)
        # The kind of the patch set a commit becomes, `REWORK` otherwise.
        self._kinds = kinds or {}
        self._numbers: dict[str, int] = {}
        self.abandoned: list[int] = []
        self.restored: list[int] = []
        self.topics: dict[int, str] = {}

    def open_changes(self, topic: str) -> list[Change]:
        return self._open

    def changes_with_ids(self, change_ids) -> dict[str, Change]:
        change_ids = set(change_ids)
        return {
            c.change_id: c
            for c in [*self._open, *self._abandoned, *self._changes_list]
            if c.change_id in change_ids
        }

    def has_patch_set(self, sha: str) -> bool:
        return sha in self._patch_sets

    def patch_sets(self, shas) -> dict[str, PatchSet]:
        found = {}
        for sha in shas:
            change = self._numbers.setdefault(sha, 500 + len(self._numbers))
            found[sha] = PatchSet(
                change,
                2,
                self._kinds.get(sha, 'REWORK'),
                f'https://cl/{change}',
            )
        return found

    def abandon(self, change: Change, message: str) -> None:
        self.abandoned.append(change.number)

    def restore(self, change: Change, message: str) -> None:
        self.restored.append(change.number)

    def set_topic(self, number: int, topic: str) -> None:
        self.topics[number] = topic


class UploadTest(unittest.TestCase):
    """`cr160`'s own commits on top of a base, as autolift leaves the
    checkout, uploaded to a bare repository standing in for Gerrit."""

    def setUp(self):
        self.attempts: list[tuple[int, str]] = []
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        self.root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        stack.enter_context(
            mock.patch.dict(
                os.environ,
                {
                    'GIT_CONFIG_GLOBAL': os.devnull,
                    'GIT_CONFIG_NOSYSTEM': '1',
                    'GIT_AUTHOR_NAME': 'A',
                    'GIT_AUTHOR_EMAIL': 'a@b.c',
                    'GIT_COMMITTER_NAME': 'A',
                    'GIT_COMMITTER_EMAIL': 'a@b.c',
                },
            )
        )
        self.dir = self.root / 'brave'
        self.origin = self.root / 'origin.git'
        self.gerrit_dir = self.root / 'gerrit.git'
        for bare in (self.origin, self.gerrit_dir):
            self._git(self.root, 'init', '-q', '--bare', str(bare))
        # Gerrit takes the push options of `refs/for/` pushes.
        self._git(
            self.gerrit_dir, 'config', 'receive.advertisePushOptions', 'true'
        )
        self.dir.mkdir()
        self._git(self.dir, 'init', '-q', '-b', 'master')
        self._git(self.dir, 'remote', 'add', 'origin', str(self.origin))
        self.base = self._commit('Base')
        self._git(self.dir, 'checkout', '-q', '-b', 'cr160')
        self.chain = [
            self._commit('[cr160][Android] Fix 1', change_id=_change_id(1)),
            self._commit('[cr160] Fix 2', change_id=_change_id(2)),
        ]
        self._publish()
        # What the last `_upload` pushed, as it did.
        self.uploaded: list[Uploaded] = []

    def _publish(self) -> None:
        self._git(self.dir, 'push', '-q', '-f', 'origin', 'master', 'cr160')
        self._git(self.dir, 'fetch', '-q', 'origin')

    def _extend(self, count: int) -> None:
        """Puts `count` more commits on the chain, with CLs 3 and up."""
        for n in range(3, 3 + count):
            self.chain.append(
                self._commit(f'[cr160] Fix {n}', change_id=_change_id(n))
            )
        self._publish()

    def _git(self, cwd: Path, *args: str) -> str:
        return subprocess.run(
            ['git', '-C', str(cwd), *args],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()

    def _commit(self, subject: str, change_id: str | None = None) -> str:
        message = subject + (f'\n\nChange-Id: {change_id}' if change_id else '')
        self._git(self.dir, 'commit', '-q', '--allow-empty', '-m', message)
        return self._git(self.dir, 'rev-parse', 'HEAD')

    def _mirror_master(self, sha: str) -> None:
        """What `gerrit/mirror_brave_core` does before the upload."""
        self._git(
            self.dir,
            'push',
            '-q',
            str(self.gerrit_dir),
            f'{sha}:refs/heads/master',
        )

    def _gerrit_ref(self, ref: str) -> str | None:
        output = self._git(
            self.gerrit_dir, 'for-each-ref', '--format=%(objectname)', ref
        )
        return output or None

    def _upload(
        self,
        gerrit: _FakeGerrit,
        dry_run: bool = False,
        start: str | None = None,
        ccs: tuple[str, ...] = (),
        rest: _FakeRest | None = None,
    ) -> tuple[int, str]:
        lines: list[str] = []
        self.uploaded.clear()
        status = gerrit_upload.upload(
            cwd=self.dir,
            gerrit=gerrit,
            branch='cr160',
            start=start or self.base,
            head='origin/cr160',
            dry_run=dry_run,
            log=lines.append,
            uploaded=self.uploaded,
            ccs=ccs,
            rest=rest,
        )
        return status, '\n'.join(lines)

    def _pushed_tips(self, run) -> list[str]:
        """The commits `run` pushed, in order, including the pushes that timed
        out, by their position on the chain (1 for the first)."""
        tips = []
        real = gerrit_upload._push

        def push(cwd, gerrit, sha, options):
            tips.append(self.chain.index(sha) + 1)
            return real(cwd, gerrit, sha, options)

        with mock.patch.object(gerrit_upload, '_push', side_effect=push):
            run()
        return tips

    def _current(self, commit: str, n: int, **kwargs) -> Change:
        """The CL of chain commit `n` on Gerrit, at `commit`."""
        kwargs.setdefault('topic', 'cr160')
        return Change(_change_id(n), 10 + n, 1, 'NEW', sha=commit, **kwargs)

    def test_ccs_go_with_the_push(self):
        self._mirror_master(self.base)

        status, text = self._upload(
            _FakeGerrit(str(self.gerrit_dir)), ccs=('cdesouza', 'erogul')
        )

        self.assertEqual(status, 0, msg=text)
        self.assertEqual(self._gerrit_ref('refs/for/master'), self.chain[-1])
        _, text = self._upload(
            _FakeGerrit(str(self.gerrit_dir)),
            dry_run=True,
            ccs=('cdesouza', 'erogul'),
        )
        self.assertIn('-o cc=cdesouza -o cc=erogul', text)

    def test_pushes_all_the_changed_cls_at_once_first(self):
        self._extend(3)
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(str(self.gerrit_dir))

        tips = self._pushed_tips(lambda: self._upload(gerrit))

        self.assertEqual([5], tips)
        self.assertEqual(self._gerrit_ref('refs/for/master'), self.chain[-1])

    def test_the_push_has_the_topic_and_no_hashtags(self):
        """A push of many commits has one set of options: hashtags are for
        after."""
        self._mirror_master(self.base)
        with mock.patch.object(
            gerrit_upload, '_git', wraps=gerrit_upload._git
        ) as git:
            self._upload(_FakeGerrit(str(self.gerrit_dir)), ccs=('cdesouza',))
        (push,) = [
            c.args[1:] for c in git.call_args_list if c.args[1] == 'push'
        ]
        self.assertIn('topic=cr160', push)
        self.assertIn('cc=cdesouza', push)
        self.assertFalse([a for a in push if a.startswith('hashtag=')])

    def _times_out_over(self, limit: int):
        """A `_push` that times out when it has more than `limit` commits
        Gerrit has no patch set of yet, as `git push` of them would."""
        pushed: set[str] = set()
        real = gerrit_upload._push

        def push(cwd, gerrit, sha, options):
            new = [
                commit
                for commit in self._git(
                    self.dir, 'rev-list', sha, f'^{self.base}'
                ).split()
                if commit not in pushed
            ]
            if len(new) > limit:
                self.attempts.append((self.chain.index(sha) + 1, 'timed out'))
                return gerrit_upload.TIMED_OUT
            self.attempts.append((self.chain.index(sha) + 1, 'pushed'))
            pushed.update(new)
            return real(cwd, gerrit, sha, options)

        return mock.patch.object(gerrit_upload, '_push', side_effect=push)

    def test_backs_off_by_halves_and_keeps_the_batch_that_worked(self):
        self._extend(3)
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(str(self.gerrit_dir))

        with self._times_out_over(2):
            status, text = self._upload(gerrit)

        self.assertEqual(status, 0, msg=text)
        # All five, then three, then two, which worked: the rest in twos.
        self.assertEqual(
            [
                (5, 'timed out'),
                (3, 'timed out'),
                (2, 'pushed'),
                (4, 'pushed'),
                (5, 'pushed'),
            ],
            self.attempts,
        )
        self.assertIn('backing off to 3 CLs a push', text)
        self.assertIn('backing off to 2 CLs a push', text)
        self.assertEqual(self._gerrit_ref('refs/for/master'), self.chain[-1])

    def test_gives_up_when_one_cl_alone_times_out(self):
        self._mirror_master(self.base)

        with self._times_out_over(0):
            status, text = self._upload(_FakeGerrit(str(self.gerrit_dir)))

        self.assertEqual(status, 1)
        self.assertEqual([(2, 'timed out'), (1, 'timed out')], self.attempts)
        self.assertIn(f'timed out on {self.chain[0][:12]}', text)
        self.assertEqual(self.uploaded, [])

    def test_only_the_changed_cls_are_pushed(self):
        """CL 1 is at its commit, so only CL 2 has a new patch set."""
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir),
            changes=[
                self._current(self.chain[0], 1),
                self._current('f' * 40, 2),
            ],
        )

        tips = self._pushed_tips(lambda: self._upload(gerrit))

        self.assertEqual([2], tips)
        self.assertEqual([c.commit.sha for c in self.uploaded], [self.chain[1]])

    def test_nothing_is_pushed_when_no_cl_changed(self):
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir),
            changes=[
                self._current(self.chain[0], 1, hashtags=('cr160', 'Android')),
                self._current(self.chain[1], 2, hashtags=('cr160',)),
            ],
        )

        tips = self._pushed_tips(
            lambda: self.assertEqual(
                0, self._upload(gerrit, rest=_FakeRest())[0]
            )
        )

        self.assertEqual(tips, [])
        self.assertEqual(self.uploaded, [])
        self.assertIsNone(self._gerrit_ref('refs/for/master'))

    def test_tells_what_has_something_to_review_without_being_told(self):
        """Gerrit says a CL's new patch set is a rebase of what was there."""
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir),
            changes=[self._current('f' * 40, 1)],
            kinds={self.chain[0]: 'TRIVIAL_REBASE', self.chain[1]: 'REWORK'},
        )

        status, text = self._upload(gerrit)

        self.assertEqual(status, 0, msg=text)
        self.assertEqual(
            [(u.commit.sha, u.new, u.to_review) for u in self.uploaded],
            [(self.chain[0], False, False), (self.chain[1], True, True)],
        )
        self.assertIn('nothing to review', text)
        self.assertIn('Pushed 2: 1 new, 0 to review, 1 rebased only.', text)
        links = gerrit_upload.links(self.uploaded)
        self.assertEqual(
            [link['commit']['sha'] for link in links['review']],
            [self.chain[1]],
        )
        self.assertEqual(
            [link['commit']['sha'] for link in links['created']],
            [self.chain[1]],
        )
        self.assertEqual(
            links['review'][0],
            {
                'commit': {'sha': self.chain[1], 'subject': '[cr160] Fix 2'},
                'change': 501,
                'patch_set': 2,
                'url': 'https://cl/501',
            },
        )

    def test_gives_each_cl_its_hashtags_after_the_pushes(self):
        """The subject's tags, and `trivial-rebase` for a rebase alone."""
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir),
            changes=[self._current('f' * 40, 1, hashtags=('Old',))],
            kinds={self.chain[0]: 'TRIVIAL_REBASE'},
        )
        rest = _FakeRest()

        status, text = self._upload(gerrit, rest=rest)

        self.assertEqual(status, 0, msg=text)
        # CL 1 is at 500, CL 2 at 501: new numbers by commit.
        self.assertEqual(
            {
                500: ({'cr160', 'Android', 'trivial-rebase'}, set()),
                501: ({'cr160'}, set()),
            },
            rest.hashtags,
        )
        self.assertIn('CL 500: +Android, +cr160, +trivial-rebase', text)

    def test_a_cl_reworked_loses_its_trivial_rebase_hashtag(self):
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir),
            changes=[
                self._current(
                    'f' * 40,
                    1,
                    hashtags=('cr160', 'Android', 'trivial-rebase'),
                )
            ],
        )
        rest = _FakeRest()

        self._upload(gerrit, rest=rest)

        self.assertEqual(({'cr160'}, set()), rest.hashtags[501])
        self.assertEqual((set(), {'trivial-rebase'}), rest.hashtags[500])

    def test_an_unchanged_cl_that_lacks_a_hashtag_gets_it(self):
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir),
            changes=[
                self._current(self.chain[0], 1, hashtags=('cr160',)),
                self._current(self.chain[1], 2, hashtags=('cr160',)),
            ],
        )
        rest = _FakeRest()

        status, text = self._upload(gerrit, rest=rest)

        self.assertEqual(status, 0, msg=text)
        self.assertEqual({11: ({'Android'}, set())}, rest.hashtags)

    def test_an_unchanged_cl_in_another_topic_moves_to_this_one(self):
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir),
            changes=[
                self._current(
                    self.chain[0],
                    1,
                    topic='cr159',
                    hashtags=('cr160', 'Android'),
                ),
                self._current(self.chain[1], 2, hashtags=('cr160',)),
            ],
        )

        status, text = self._upload(gerrit)

        self.assertEqual(status, 0, msg=text)
        self.assertEqual({11: 'cr160'}, gerrit.topics)

    def test_without_rest_credentials_the_hashtags_are_left_and_said(self):
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(str(self.gerrit_dir))

        status, text = self._upload(gerrit)

        self.assertEqual(status, 0, msg=text)
        self.assertIn('2 CLs need hashtags', text)
        self.assertIn('--rest-password-file', text)

    def test_a_cl_not_updated_fails_the_upload_after_the_rest(self):
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(str(self.gerrit_dir))

        status, text = self._upload(gerrit, rest=_FakeRest(fails=True))

        self.assertEqual(status, 1)
        self.assertIn('CL 500: not updated', text)
        self.assertIn('CL 501: not updated', text)
        self.assertIn('2 CLs were pushed, but not given their metadata', text)
        # What it pushed is still there to review.
        self.assertEqual(len(self.uploaded), 2)

    def test_a_dry_run_says_what_it_would_push_and_pushes_nothing(self):
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir), changes=[self._current(self.chain[0], 1)]
        )
        rest = _FakeRest()

        status, text = self._upload(gerrit, dry_run=True, rest=rest)

        self.assertEqual(status, 0, msg=text)
        self.assertEqual(self.uploaded, [])
        self.assertIn('Would push 1 CLs up to', text)
        self.assertIn('topic=cr160', text)
        self.assertIsNone(self._gerrit_ref('refs/for/master'))
        self.assertEqual(({}, {}), (rest.hashtags, rest.topics))
        self.assertEqual({}, gerrit.topics)

    def test_an_abandoned_cl_is_restored_then_gets_its_new_patch_set(self):
        """A commit picked from `cr159` keeps its Change-Id, and its CL, which
        `cr159` abandoned: not one of the topic's CLs yet, so the push updates
        it, and moves it to the topic."""
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir),
            abandoned=[
                Change(
                    _change_id(2),
                    22,
                    4,
                    'ABANDONED',
                    sha='e' * 40,
                    topic='cr159',
                )
            ],
        )

        status, text = self._upload(gerrit)

        self.assertEqual(status, 0, msg=text)
        self.assertEqual(gerrit.restored, [22])
        self.assertEqual(gerrit.abandoned, [])
        self.assertEqual(self._gerrit_ref('refs/for/master'), self.chain[-1])

    def test_abandons_the_open_cls_whose_commit_left_the_chain(self):
        self._mirror_master(self.base)
        gerrit = _FakeGerrit(
            str(self.gerrit_dir),
            open_changes=[
                Change(_change_id(1), 11, 1, 'NEW'),
                Change(_change_id(3), 13, 2, 'NEW'),
            ],
            abandoned=[
                Change(_change_id(2), 12, 3, 'ABANDONED'),
                Change(_change_id(4), 14, 1, 'ABANDONED'),
            ],
        )

        status, text = self._upload(gerrit)

        self.assertEqual(status, 0, msg=text)
        # Only the mirror moves Gerrit's branches.
        self.assertEqual(self._gerrit_ref('refs/heads/master'), self.base)
        self.assertIsNone(self._gerrit_ref('refs/heads/cr160'))
        self.assertEqual(gerrit.restored, [12])
        self.assertEqual(gerrit.abandoned, [13])

    def test_a_base_gerrit_has_as_patch_sets_is_not_uploaded_again(self):
        """`cr160` on `cr159`, whose chain Gerrit has as CLs."""
        self._mirror_master(self.base)
        self._git(self.dir, 'checkout', '-q', '-b', 'cr159', self.base)
        cr159 = self._commit('cr159 fix', change_id=_change_id(9))
        self._git(self.dir, 'checkout', '-q', 'cr160')
        self._git(self.dir, 'rebase', '-q', cr159)
        self._git(self.dir, 'push', '-q', '-f', 'origin', 'cr160')
        self._git(self.dir, 'fetch', '-q', 'origin')
        gerrit = _FakeGerrit(str(self.gerrit_dir), patch_sets={cr159})

        status, text = self._upload(gerrit, start=cr159)

        self.assertEqual(status, 0, msg=text)
        self.assertIn('2 commits on', text)

    def test_follows_a_gerrit_master_ahead_of_the_checkout(self):
        """The mirror may have brought commits the checkout hasn't fetched."""
        other = self.root / 'other'
        self._git(self.root, 'clone', '-q', str(self.origin), str(other))
        self._git(other, 'commit', '-q', '--allow-empty', '-m', 'Newer')
        self._git(
            other, 'push', '-q', str(self.gerrit_dir), 'HEAD:refs/heads/master'
        )
        gerrit = _FakeGerrit(str(self.gerrit_dir))

        status, text = self._upload(gerrit)

        self.assertEqual(status, 0, msg=text)
        self.assertEqual(self._gerrit_ref('refs/for/master'), self.chain[-1])

    def test_refuses_a_start_gerrit_does_not_have(self):
        gerrit = _FakeGerrit(str(self.gerrit_dir))

        status, text = self._upload(gerrit)

        self.assertEqual(status, 1)
        self.assertIn('Upload the base first.', text)
        self.assertIsNone(self._gerrit_ref('refs/for/master'))

    def test_refuses_a_start_off_the_branch(self):
        self._mirror_master(self.base)
        self._git(self.dir, 'checkout', '-q', '-b', 'elsewhere', self.base)
        elsewhere = self._commit('Elsewhere')

        status, text = self._upload(
            _FakeGerrit(str(self.gerrit_dir)), start=elsewhere
        )

        self.assertEqual(status, 1)
        self.assertIn('is not on origin/cr160', text)

    def test_refuses_a_chain_without_change_ids(self):
        self._mirror_master(self.base)
        self._git(self.dir, 'checkout', '-q', 'cr160')
        self._commit('No Change-Id')
        self._publish()
        gerrit = _FakeGerrit(
            str(self.gerrit_dir), [Change(_change_id(3), 13, 1, 'NEW')]
        )

        status, text = self._upload(gerrit)

        self.assertEqual(status, 1)
        self.assertIn('(No Change-Id) has no Change-Id.', text)
        self.assertIsNone(self._gerrit_ref('refs/for/master'))
        self.assertEqual(gerrit.abandoned, [])

    def test_a_rejected_push_stops_the_upload(self):
        self._mirror_master(self.base)
        real_git = gerrit_upload._git

        def git(cwd, *args, **kwargs):
            if args[0] == 'push':
                raise subprocess.CalledProcessError(1, 'git', stderr='denied')
            return real_git(cwd, *args, **kwargs)

        with mock.patch.object(gerrit_upload, '_git', side_effect=git):
            status, text = self._upload(_FakeGerrit(str(self.gerrit_dir)))

        self.assertEqual(status, 1)
        self.assertIn('The push to Gerrit failed:\ndenied', text)
        self.assertEqual(self.uploaded, [])


class MainTest(unittest.TestCase):
    def test_the_json_output_has_the_links_whatever_failed_after_the_push(self):
        uploaded = [
            Uploaded(
                ChainCommit('a' * 40, '[cr160] Fix', (_change_id(1),)),
                PatchSet(42, 2, 'REWORK', 'https://cl/42/1..2'),
                new=False,
            )
        ]

        def upload(**kwargs):
            kwargs['uploaded'].extend(uploaded)
            return 1

        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / 'out.json'
            argv = [
                'gerrit_upload.py',
                '--url',
                'ssh://gerrit.example.com/project',
                '--branch',
                'cr160',
                '--start',
                'a',
                '--head',
                'b',
                '--json-output',
                str(output),
            ]
            with (
                mock.patch.object(gerrit_upload.sys, 'argv', argv),
                mock.patch.object(gerrit_upload, 'upload', side_effect=upload),
            ):
                self.assertEqual(1, gerrit_upload.main())
            written = json.loads(output.read_text(encoding='utf-8'))

        self.assertEqual([42], [link['change'] for link in written['review']])
        self.assertEqual([], written['created'])

    def test_rest_credentials_come_from_a_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            secret = Path(tmp) / 'secret'
            secret.write_text('s3cret\n', encoding='utf-8')
            argv = [
                'gerrit_upload.py',
                '--url',
                'ssh://gerrit.example.com/project',
                '--branch',
                'cr160',
                '--start',
                'a',
                '--head',
                'b',
                '--rest-url',
                'https://gerrit.example.com',
                '--rest-user',
                'bot',
                '--rest-password-file',
                str(secret),
            ]
            with (
                mock.patch.object(gerrit_upload.sys, 'argv', argv),
                mock.patch.object(
                    gerrit_upload, 'upload', return_value=0
                ) as upload,
                contextlib.redirect_stdout(io.StringIO()),
            ):
                gerrit_upload.main()
        rest = upload.call_args.kwargs['rest']
        self.assertEqual('Basic ' + 'Ym90OnMzY3JldA==', rest._authorization)


if __name__ == '__main__':
    unittest.main()
