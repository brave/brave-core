#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import itertools
import unittest
from unittest import mock

import chromiumdash


def _reply(body, status=200):
    reply = mock.MagicMock(status_code=status)
    reply.json.return_value = body
    if status >= 400:
        reply.raise_for_status.side_effect = chromiumdash.requests.HTTPError(
            f'{status}', response=reply
        )
    return reply


class _ChromiumDashTest(unittest.TestCase):
    def _call(self, function, answers):
        """The result of `function`, with ChromiumDash giving `answers` in
        turn, then what `function` raised, and the requests and sleeps made."""
        with (
            mock.patch.object(
                chromiumdash.requests, 'get', side_effect=answers
            ) as get,
            mock.patch.object(chromiumdash.time, 'sleep') as sleep,
        ):
            try:
                result = function()
            except chromiumdash.ChromiumDashError as e:
                result = e
        return result, get, [c.args[0] for c in sleep.call_args_list]


class LatestReleaseTest(_ChromiumDashTest):
    def _release(self, *answers):
        return self._call(
            lambda: chromiumdash.latest_release('beta', 'Linux'),
            itertools.chain(answers, itertools.repeat(_reply([]))),
        )

    def test_the_version_of_the_release(self):
        version, get, sleeps = self._release(
            _reply([{'version': '158.0.8127.4'}])
        )
        self.assertEqual('158.0.8127.4', version)
        self.assertEqual(
            'https://chromiumdash.appspot.com/fetch_releases'
            '?channel=beta&platform=Linux&num=1',
            get.call_args.args[0],
        )
        self.assertEqual([], sleeps)

    def test_transient_failures_are_retried_with_a_backoff(self):
        version, get, sleeps = self._release(
            chromiumdash.requests.ConnectionError('reset'),
            _reply([], status=503),
            _reply([]),
            _reply([{'version': '158.0.8127.4'}]),
        )
        self.assertEqual('158.0.8127.4', version)
        self.assertEqual(4, get.call_count)
        self.assertEqual([5, 10, 20], sleeps)

    def test_gives_up_after_a_minute(self):
        error, get, sleeps = self._release(
            *[chromiumdash.requests.Timeout('slow')] * 5
        )
        self.assertIsInstance(error, chromiumdash.ChromiumDashError)
        self.assertIn('slow', str(error))
        self.assertEqual(5, get.call_count)
        self.assertEqual(60, sum(sleeps))

    def test_a_client_error_is_not_retried(self):
        error, get, sleeps = self._release(_reply([], status=404))
        self.assertIsInstance(error, chromiumdash.ChromiumDashError)
        self.assertEqual(1, get.call_count)
        self.assertEqual([], sleeps)


class MilestoneBranchTest(_ChromiumDashTest):
    def _branch(self, *answers):
        return self._call(
            lambda: chromiumdash.milestone_branch(159),
            itertools.chain(answers, itertools.repeat(_reply([]))),
        )

    def test_a_branched_milestone(self):
        branch, get, _ = self._branch(_reply([{'chromium_branch': '8154'}]))
        self.assertEqual(8154, branch)
        self.assertEqual(
            'https://chromiumdash.appspot.com/fetch_milestones?mstone=159',
            get.call_args.args[0],
        )

    def test_a_milestone_not_branched_yet(self):
        branch, _, _ = self._branch(_reply([{'chromium_branch': None}]))
        self.assertIsNone(branch)

    def test_an_empty_reply_is_retried_then_unknown(self):
        error, get, sleeps = self._branch()
        self.assertIsInstance(error, chromiumdash.ChromiumDashError)
        self.assertEqual(5, get.call_count)
        self.assertEqual(60, sum(sleeps))


if __name__ == '__main__':
    unittest.main()
