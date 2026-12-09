#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests for `jenkins.JenkinsCi` and the `--watch` machinery.

The file is split in two layers:

* `FromConfigTest` exercises the pure `~/.jenkins.json` reader, pointing
  `jenkins.JENKINS_CONFIG_FILE` at a temp file. No network involved.

* `TriggerTest` drives `JenkinsCi.trigger` with a mocked `requests.Session`,
  asserting that every job URL is triggered with the right
  `buildWithParameters` URL, `CHROMIUM_TAG` parameter, auth, and CSRF crumb, and
  that a per-job failure surfaces as a `BadOutcomeException`.

The remaining classes unit-test the watch helpers (`_WatchedJob`,
`_ElapsedClock`, `_poll_job`, the cell renderers, and the watch loop).
"""

from __future__ import annotations

import contextlib
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

from rich.console import Console
from rich.spinner import Spinner
from rich.text import Text

import _boot  # noqa: F401  -- adds parent tools/cr to sys.path
from ci import failures, jenkins  # noqa: E402  -- after _boot

# Two job URLs shaped like the frozen toolchain data (a view-scoped job path
# with a trailing slash). Using two proves `trigger` fans out over the list.
JOB_URLS = (
    'https://ci.brave.com/view/toolchains/job/job-linux/',
    'https://ci.brave.com/view/toolchains/job/job-win/',
)

# A valid Jenkins config: only username/token are required now (the server root
# is derived from the job URLs).
VALID_CONFIG = {'username': 'alice', 'token': 'secret-token'}


class FromConfigTest(unittest.TestCase):
    """Tests for `JenkinsCi.from_config`."""

    def setUp(self):
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        tmp = stack.enter_context(tempfile.TemporaryDirectory())
        self.config_path = Path(tmp) / '.jenkins.json'
        patcher = patch.object(jenkins, 'JENKINS_CONFIG_FILE', self.config_path)
        patcher.start()
        self.addCleanup(patcher.stop)

    def _write(self, data) -> None:
        self.config_path.write_text(
            json.dumps(data), encoding='utf-8', newline=''
        )

    def test_reads_credentials(self):
        self._write({'username': 'bob', 'token': 'tok'})
        launcher = jenkins.JenkinsCi.from_config()
        # pylint: disable=protected-access
        self.assertEqual(launcher._username, 'bob')
        self.assertEqual(launcher._token, 'tok')

    def test_missing_file_raises(self):
        with self.assertRaises(jenkins.InvalidInputException):
            jenkins.JenkinsCi.from_config()

    def test_missing_field_raises(self):
        self._write({'username': 'bob'})
        with self.assertRaises(jenkins.InvalidInputException):
            jenkins.JenkinsCi.from_config()

    def test_empty_field_raises(self):
        """A present-but-empty field is treated as missing."""
        self._write({'username': '', 'token': 'tok'})
        with self.assertRaises(jenkins.InvalidInputException):
            jenkins.JenkinsCi.from_config()

    def test_invalid_json_raises(self):
        self.config_path.write_text(
            '{not valid json', encoding='utf-8', newline=''
        )
        with self.assertRaises(jenkins.InvalidInputException):
            jenkins.JenkinsCi.from_config()


class ServerRootTest(unittest.TestCase):
    """The crumb/auth server root is derived from the job URLs."""

    def test_scheme_and_host_only(self):
        # pylint: disable=protected-access
        self.assertEqual(
            jenkins.JenkinsCi._server_root(JOB_URLS), 'https://ci.brave.com'
        )


class TriggerTest(unittest.TestCase):
    """End-to-end tests for `JenkinsCi.trigger`."""

    @staticmethod
    def _make_session() -> MagicMock:
        """Builds a `requests.Session` mock whose crumb GET and build POST both
        succeed."""
        session = MagicMock()

        crumb_resp = MagicMock()
        crumb_resp.json.return_value = {
            'crumbRequestField': 'Jenkins-Crumb',
            'crumb': 'deadbeef',
        }
        crumb_resp.raise_for_status.return_value = None
        session.get.return_value = crumb_resp

        post_resp = MagicMock()
        post_resp.headers = {'Location': 'https://ci.brave.com/queue/item/1/'}
        post_resp.raise_for_status.return_value = None
        session.post.return_value = post_resp

        return session

    def _trigger(self, session, **kwargs):
        with patch('ci.jenkins.requests.Session', return_value=session):
            jenkins.JenkinsCi('alice', 'secret-token').trigger(
                JOB_URLS, params={'CHROMIUM_TAG': '150.0.7850.1'}, **kwargs
            )

    def test_triggers_all_jobs(self):
        session = self._make_session()
        self._trigger(session)

        # Basic-auth credentials come straight from the launcher.
        self.assertEqual(session.auth, ('alice', 'secret-token'))

        # One POST per job URL, each at the right buildWithParameters URL.
        self.assertEqual(session.post.call_count, len(JOB_URLS))
        posted_urls = {call.args[0] for call in session.post.call_args_list}
        self.assertEqual(
            posted_urls, {f'{url}buildWithParameters' for url in JOB_URLS}
        )

        # Every call carries the CHROMIUM_TAG param and the crumb header.
        for call in session.post.call_args_list:
            self.assertEqual(
                call.kwargs['params'], {'CHROMIUM_TAG': '150.0.7850.1'}
            )
            self.assertEqual(
                call.kwargs['headers'], {'Jenkins-Crumb': 'deadbeef'}
            )

    def test_crumb_fetched_from_derived_root(self):
        session = self._make_session()
        self._trigger(session)
        self.assertEqual(
            session.get.call_args.args[0],
            'https://ci.brave.com/crumbIssuer/api/json',
        )

    def test_missing_crumb_issuer_proceeds_without_header(self):
        """When the crumb issuer is unavailable, the builds are still triggered
        with no crumb header (API-token auth is crumb-exempt)."""
        session = self._make_session()
        session.get.side_effect = jenkins.requests.RequestException('no crumb')
        self._trigger(session)

        self.assertEqual(session.post.call_count, len(JOB_URLS))
        for call in session.post.call_args_list:
            self.assertEqual(call.kwargs['headers'], {})

    def test_job_failure_raises_bad_outcome(self):
        """A non-2xx response from any job trigger surfaces as a
        `BadOutcomeException`."""
        session = self._make_session()
        failing = MagicMock()
        failing.raise_for_status.side_effect = jenkins.requests.HTTPError(
            '403 Forbidden'
        )
        session.post.return_value = failing

        with self.assertRaises(jenkins.BadOutcomeException):
            self._trigger(session)

    def test_single_job_trigger(self):
        """A single-URL toolchain (Xcode/Windows) triggers exactly one job."""
        session = self._make_session()
        with patch('ci.jenkins.requests.Session', return_value=session):
            jenkins.JenkinsCi('alice', 'secret-token').trigger(
                (JOB_URLS[0],), params={'CHROMIUM_TAG': '150.0.7850.1'}
            )
        self.assertEqual(session.post.call_count, 1)

    def test_no_properties_omits_the_param(self):
        session = self._make_session()
        self._trigger(session)
        for call in session.post.call_args_list:
            self.assertNotIn('PROPERTIES', call.kwargs['params'])

    def test_properties_rendered_as_json(self):
        session = self._make_session()
        self._trigger(session, properties={'a': 1, 'b': 'x'})
        # Neither URL in JOB_URLS is a Windows job, so the JSON is verbatim.
        for call in session.post.call_args_list:
            self.assertEqual(
                call.kwargs['params']['PROPERTIES'], '{"a": 1, "b": "x"}'
            )

    def test_properties_escaped_only_for_windows_jobs(self):
        """Windows jobs escape every quote; other jobs keep the JSON as-is."""
        win_infix = (
            'https://ci.brave.com/view/toolchains/job/'
            'brave-browser-rust-toolchain-aux-build-windows-x64/'
        )
        # The hermetic Windows toolchain job's own naming: `windows` leads the
        # job name rather than appearing as an infix.
        win_leading = (
            'https://ci.brave.com/view/toolchains/job/'
            'windows-hermetic-toolchain-build/'
        )
        linux = (
            'https://ci.brave.com/view/toolchains/job/'
            'brave-browser-rust-toolchain-aux-build-linux-x64/'
        )
        session = self._make_session()
        with patch('ci.jenkins.requests.Session', return_value=session):
            jenkins.JenkinsCi('alice', 'secret-token').trigger(
                (win_infix, win_leading, linux),
                params={'CHROMIUM_TAG': '150.0.7850.1'},
                properties={'k': 'v'},
            )

        by_url = {
            call.args[0]: call.kwargs['params']['PROPERTIES']
            for call in session.post.call_args_list
        }
        self.assertEqual(
            by_url[f'{win_infix}buildWithParameters'], '{\\"k\\": \\"v\\"}'
        )
        self.assertEqual(
            by_url[f'{win_leading}buildWithParameters'], '{\\"k\\": \\"v\\"}'
        )
        self.assertEqual(by_url[f'{linux}buildWithParameters'], '{"k": "v"}')


def _json_response(payload):
    """A response mock whose `.json()` yields `payload` and which is 2xx."""
    resp = MagicMock()
    resp.json.return_value = payload
    resp.raise_for_status.return_value = None
    return resp


def _dispatching_session(routes):
    """A session mock whose `.get` dispatches by first matching URL substring.

    `routes` is an ordered list of `(substring, payload)` pairs; a payload that
    is an `Exception` is raised (to simulate a failed/absent endpoint),
    otherwise it is returned as a JSON response.
    """
    session = MagicMock()

    def _get(url, timeout=None):  # pylint: disable=unused-argument
        for needle, payload in routes:
            if needle in url:
                if isinstance(payload, Exception):
                    raise payload
                return _json_response(payload)
        raise jenkins.requests.RequestException(f'unexpected GET {url}')

    session.get.side_effect = _get
    return session


class WatchedJobTest(unittest.TestCase):
    """Tests for the `_WatchedJob` helpers."""

    def _job(self, **kwargs):
        defaults = {'url': JOB_URLS[0], 'queue_url': 'q/'}
        defaults.update(kwargs)
        return jenkins._WatchedJob(**defaults)

    def test_name_parsed_from_url(self):
        self.assertEqual(self._job().name, 'job-linux')

    def test_bot_is_job_name(self):
        self.assertEqual(self._job().bot, 'job-linux')

    def test_bot_prefers_display_name(self):
        self.assertEqual(self._job(display_name='Linux x64').bot, 'Linux x64')

    def test_is_terminal(self):
        self.assertTrue(self._job(state='SUCCESS').is_terminal)
        self.assertTrue(self._job(state='FAILURE').is_terminal)
        self.assertFalse(self._job(state='RUNNING').is_terminal)
        self.assertFalse(self._job(state='QUEUED').is_terminal)

    def test_link_prefers_build_url(self):
        job = self._job(build_url='https://ci.brave.com/job/x/5/')
        self.assertEqual(job.link, 'https://ci.brave.com/job/x/5/')

    def test_link_falls_back_to_job_url(self):
        self.assertEqual(self._job().link, JOB_URLS[0])


class FormatDurationTest(unittest.TestCase):
    """Tests for `jenkins._format_duration`."""

    def test_empty_for_missing(self):
        self.assertEqual(jenkins._format_duration(None), '')
        self.assertEqual(jenkins._format_duration(0), '')

    def test_seconds_only(self):
        self.assertEqual(jenkins._format_duration(5000), '5s')

    def test_minutes_and_seconds_zero_padded(self):
        self.assertEqual(jenkins._format_duration(62000), '1m02s')
        self.assertEqual(jenkins._format_duration(100000), '1m40s')


class StateCellTest(unittest.TestCase):
    """Tests for `JenkinsCi._state_cell`."""

    def test_running_is_animated_spinner(self):
        self.assertIsInstance(jenkins.JenkinsCi._state_cell('RUNNING'), Spinner)

    def test_other_states_are_static_markup(self):
        cell = jenkins.JenkinsCi._state_cell('SUCCESS')
        self.assertIsInstance(cell, str)
        self.assertIn('SUCCESS', cell)


class LinkCellTest(unittest.TestCase):
    """The Build column renders URLs as styled, clickable hyperlinks."""

    def test_wraps_url_in_link_style(self):
        url = 'https://ci.brave.com/job/x/5/'
        cell = jenkins.JenkinsCi._link_cell(url)
        self.assertIsInstance(cell, Text)
        self.assertEqual(cell.plain, url)
        self.assertIn(f'link {url}', cell.style)
        self.assertIn('underline', cell.style)


class DimCellTest(unittest.TestCase):
    """`_dim_cell` mutes finished, non-successful rows except the State cell."""

    def test_passes_through_when_not_dim(self):
        self.assertEqual(jenkins.JenkinsCi._dim_cell('build', False), 'build')

    def test_wraps_string_in_dim(self):
        cell = jenkins.JenkinsCi._dim_cell('build', True)
        self.assertIsInstance(cell, Text)
        self.assertEqual(cell.plain, 'build')
        self.assertIn('dim', [span.style for span in cell.spans])

    def test_dims_existing_text_preserving_base_style(self):
        link = jenkins.JenkinsCi._link_cell('https://ci.brave.com/x/')
        cell = jenkins.JenkinsCi._dim_cell(link, True)
        self.assertIn('link https://ci.brave.com/x/', cell.style)
        self.assertIn('dim', [span.style for span in cell.spans])


class RenderTableDimTest(unittest.TestCase):
    """Finished rows render dim (whatever the outcome); running ones do not."""

    DIM = '\x1b[2m'  # SGR code Rich emits for the `dim` style.

    def _render(self, state):
        job = jenkins._WatchedJob(
            url=JOB_URLS[0],
            queue_url='',
            build_url='https://ci.brave.com/job/x/5/',
            state=state,
            stage='(done)',
            elapsed='5m00s',
        )
        table = jenkins.JenkinsCi('u', 't')._render_table(
            'Rust toolchain', [job]
        )
        console = Console(force_terminal=True, width=200)
        with console.capture() as capture:
            console.print(table)
        return capture.get()

    def test_failure_row_is_dimmed(self):
        self.assertIn(self.DIM, self._render('FAILURE'))

    def test_aborted_row_is_dimmed(self):
        self.assertIn(self.DIM, self._render('ABORTED'))

    def test_success_row_is_dimmed(self):
        # A finished pipeline is dimmed regardless of outcome, so attention
        # stays on the ones still in flight.
        self.assertIn(self.DIM, self._render('SUCCESS'))

    def test_running_row_is_not_dimmed(self):
        self.assertNotIn(self.DIM, self._render('RUNNING'))


class ElapsedClockTest(unittest.TestCase):
    """`_ElapsedClock` ticks forward from its anchor on each render."""

    @patch('ci.jenkins.time.monotonic')
    def test_ticks_from_anchor(self, monotonic):
        clock = jenkins._ElapsedClock(base_millis=60000, anchor=100.0)
        monotonic.return_value = 130.0  # 30s past the anchor
        self.assertEqual(clock.__rich__().plain, '1m30s')

    @patch('ci.jenkins.time.monotonic')
    def test_uses_base_when_no_time_passed(self, monotonic):
        clock = jenkins._ElapsedClock(base_millis=5000, anchor=100.0)
        monotonic.return_value = 100.0
        self.assertEqual(clock.__rich__().plain, '5s')


class ElapsedCellTest(unittest.TestCase):
    """The Elapsed cell is a live clock only while RUNNING with a duration."""

    def _job(self, **kwargs):
        defaults = {'url': JOB_URLS[0], 'queue_url': ''}
        defaults.update(kwargs)
        return jenkins._WatchedJob(**defaults)

    def test_running_with_anchor_is_clock(self):
        job = self._job(
            state='RUNNING',
            duration_millis=1000,
            elapsed_anchor=10.0,
            elapsed='1s',
        )
        self.assertIsInstance(
            jenkins.JenkinsCi._elapsed_cell(job), jenkins._ElapsedClock
        )

    def test_running_without_duration_is_static(self):
        """A RUNNING build whose duration hasn't resolved yet shows a dash, not
        a clock anchored to nothing."""
        self.assertEqual(
            jenkins.JenkinsCi._elapsed_cell(self._job(state='RUNNING')), '—'
        )

    def test_terminal_shows_static_server_value(self):
        job = self._job(
            state='SUCCESS',
            duration_millis=100000,
            elapsed_anchor=10.0,
            elapsed='1m40s',
        )
        self.assertEqual(jenkins.JenkinsCi._elapsed_cell(job), '1m40s')


class ResolveDisplayNameTest(unittest.TestCase):
    """Tests for `JenkinsCi._resolve_display_name`."""

    def _job(self):
        return jenkins._WatchedJob(url=JOB_URLS[0], queue_url='')

    def test_sets_display_name_when_distinct_from_job_name(self):
        job = self._job()
        session = _dispatching_session(
            [
                (
                    '/job/job-linux/api/json',
                    {
                        'name': 'job-linux',
                        'displayName': 'Linux x64',
                    },
                )
            ]
        )

        jenkins.JenkinsCi('u', 't')._resolve_display_name(session, job)

        self.assertEqual(job.display_name, 'Linux x64')
        self.assertEqual(job.bot, 'Linux x64')

    def test_leaves_none_when_display_name_equals_job_name(self):
        """Jenkins echoes the job name as `displayName` when none is set; that
        must not be treated as a real display name."""
        job = self._job()
        session = _dispatching_session(
            [
                (
                    'api/json',
                    {
                        'name': 'job-linux',
                        'displayName': 'job-linux',
                    },
                )
            ]
        )

        jenkins.JenkinsCi('u', 't')._resolve_display_name(session, job)

        self.assertIsNone(job.display_name)
        self.assertEqual(job.bot, 'job-linux')

    def test_leaves_none_on_request_failure(self):
        job = self._job()
        session = _dispatching_session(
            [('api/json', jenkins.requests.RequestException('boom'))]
        )

        jenkins.JenkinsCi('u', 't')._resolve_display_name(session, job)

        self.assertIsNone(job.display_name)


class PollJobTest(unittest.TestCase):
    """Drives the `_poll_job` state machine through its transitions."""

    QUEUE_URL = 'https://ci.brave.com/queue/item/1/'
    BUILD_URL = 'https://ci.brave.com/job/x/5/'

    def _job(self, **kwargs):
        defaults = {'url': JOB_URLS[0], 'queue_url': self.QUEUE_URL}
        defaults.update(kwargs)
        return jenkins._WatchedJob(**defaults)

    def test_still_queued_records_reason(self):
        job = self._job()
        session = _dispatching_session(
            [
                (
                    'queue/item',
                    {
                        'cancelled': False,
                        'executable': None,
                        'why': 'Waiting for next available executor',
                    },
                )
            ]
        )

        jenkins.JenkinsCi('u', 't')._poll_job(session, job)

        self.assertEqual(job.state, 'QUEUED')
        self.assertEqual(job.stage, 'Waiting for next available executor')
        self.assertIsNone(job.build_url)

    def test_cancelled_queue_item(self):
        job = self._job()
        session = _dispatching_session([('queue/item', {'cancelled': True})])

        jenkins.JenkinsCi('u', 't')._poll_job(session, job)

        self.assertEqual(job.state, 'CANCELLED')

    def test_dequeue_then_running_stage(self):
        """Once an executor picks the job up, the build is resolved and the
        running stage is read from wfapi in the same poll."""
        job = self._job()
        session = _dispatching_session(
            [
                ('queue/item', {'executable': {'url': self.BUILD_URL}}),
                (
                    'wfapi/describe',
                    {
                        'status': 'IN_PROGRESS',
                        'durationMillis': 62000,
                        'stages': [
                            {'name': 'env', 'status': 'SUCCESS'},
                            {'name': 'build', 'status': 'IN_PROGRESS'},
                        ],
                    },
                ),
            ]
        )

        jenkins.JenkinsCi('u', 't')._poll_job(session, job)

        self.assertEqual(job.build_url, self.BUILD_URL)
        self.assertEqual(job.state, 'RUNNING')
        self.assertEqual(job.stage, 'build')
        self.assertEqual(job.elapsed, '1m02s')
        self.assertEqual(job.duration_millis, 62000)
        self.assertIsNotNone(job.elapsed_anchor)

    def test_running_to_success(self):
        job = self._job(build_url=self.BUILD_URL, state='RUNNING')
        session = _dispatching_session(
            [
                (
                    'wfapi/describe',
                    {
                        'status': 'SUCCESS',
                        'durationMillis': 100000,
                        'stages': [{'name': 's3-upload', 'status': 'SUCCESS'}],
                    },
                )
            ]
        )

        jenkins.JenkinsCi('u', 't')._poll_job(session, job)

        self.assertEqual(job.state, 'SUCCESS')
        self.assertEqual(job.stage, '(done)')
        self.assertEqual(job.elapsed, '1m40s')

    def test_falls_back_to_build_api_without_stage_view(self):
        """When wfapi is unavailable, state/result come from the plain build
        API instead."""
        job = self._job(build_url=self.BUILD_URL, state='RUNNING')
        session = _dispatching_session(
            [
                (
                    'wfapi/describe',
                    jenkins.requests.HTTPError('404 no stage view'),
                ),
                (
                    'api/json',
                    {'building': False, 'result': 'FAILURE', 'duration': 50000},
                ),
            ]
        )

        jenkins.JenkinsCi('u', 't')._poll_job(session, job)

        self.assertEqual(job.state, 'FAILURE')
        self.assertEqual(job.stage, '(done)')
        self.assertEqual(job.elapsed, '50s')

    def test_terminal_job_is_not_repolled(self):
        job = self._job(state='SUCCESS')
        session = _dispatching_session([])

        jenkins.JenkinsCi('u', 't')._poll_job(session, job)

        session.get.assert_not_called()

    def test_missing_queue_url_marks_unknown(self):
        job = self._job(queue_url='')
        session = _dispatching_session([])

        jenkins.JenkinsCi('u', 't')._poll_job(session, job)

        self.assertEqual(job.state, 'UNKNOWN')
        session.get.assert_not_called()


class WatchLoopTest(unittest.TestCase):
    """Smoke test for `trigger(watch=True)`: triggers all jobs, then polls
    until every pipeline reaches a terminal state."""

    @patch('ci.jenkins.time.sleep')
    @patch('ci.jenkins.Live')
    @patch('ci.jenkins.requests.Session')
    def test_watch_polls_until_all_terminal(self, session_cls, live_cls, sleep):
        # Every build is already SUCCESS on the first poll, so the loop should
        # break before ever sleeping.
        def _get(url, timeout=None):  # pylint: disable=unused-argument
            if 'crumbIssuer' in url:
                return _json_response(
                    {'crumbRequestField': 'Jenkins-Crumb', 'crumb': 'x'}
                )
            if 'queue/item' in url:
                return _json_response(
                    {'executable': {'url': 'https://ci.brave.com/job/x/5/'}}
                )
            if 'wfapi/describe' in url:
                return _json_response(
                    {
                        'status': 'SUCCESS',
                        'durationMillis': 1000,
                        'stages': [{'name': 'build', 'status': 'SUCCESS'}],
                    }
                )
            raise jenkins.requests.RequestException(url)

        post_resp = MagicMock()
        post_resp.headers = {'Location': 'https://ci.brave.com/queue/item/1/'}
        post_resp.raise_for_status.return_value = None
        session = MagicMock()
        session.post.return_value = post_resp
        session.get.side_effect = _get
        session_cls.return_value = session

        succeeded = jenkins.JenkinsCi('alice', 'secret-token').trigger(
            JOB_URLS,
            params={'CHROMIUM_TAG': '150.0.7850.1'},
            watch=True,
            title='Rust toolchain',
        )

        self.assertEqual(session.post.call_count, len(JOB_URLS))
        live_cls.assert_called()
        sleep.assert_not_called()
        # Every pipeline was SUCCESS, so the watch reports success.
        self.assertTrue(succeeded)

    @patch('ci.jenkins.time.sleep')
    @patch('ci.jenkins.Live')
    @patch('ci.jenkins.requests.Session')
    def test_watch_returns_false_when_a_pipeline_fails(
        self, session_cls, live_cls, sleep
    ):
        del live_cls, sleep

        def _get(url, timeout=None):  # pylint: disable=unused-argument
            if 'crumbIssuer' in url:
                return _json_response(
                    {'crumbRequestField': 'Jenkins-Crumb', 'crumb': 'x'}
                )
            if 'queue/item' in url:
                return _json_response(
                    {'executable': {'url': 'https://ci.brave.com/job/x/5/'}}
                )
            if 'wfapi/describe' in url:
                return _json_response(
                    {
                        'status': 'FAILED',
                        'durationMillis': 1000,
                        'stages': [{'name': 'build', 'status': 'FAILED'}],
                    }
                )
            raise jenkins.requests.RequestException(url)

        post_resp = MagicMock()
        post_resp.headers = {'Location': 'https://ci.brave.com/queue/item/1/'}
        post_resp.raise_for_status.return_value = None
        session = MagicMock()
        session.post.return_value = post_resp
        session.get.side_effect = _get
        session_cls.return_value = session

        succeeded = jenkins.JenkinsCi('alice', 'secret-token').trigger(
            JOB_URLS, params={'CHROMIUM_TAG': '150.0.7850.1'}, watch=True
        )
        self.assertFalse(succeeded)

    def test_non_watch_trigger_reports_success(self):
        session = TriggerTest._make_session()
        with patch('ci.jenkins.requests.Session', return_value=session):
            succeeded = jenkins.JenkinsCi('alice', 'secret-token').trigger(
                JOB_URLS, params={'CHROMIUM_TAG': '150.0.7850.1'}
            )
        self.assertTrue(succeeded)


_JOB = 'https://ci.brave.com/job/brave-core-build-pr-windows-x64/job/PR-1'
_RUN = f'{_JOB}/84'
_TEST_REPORT = (
    'testReport/api/json?tree=suites[cases[className,name,status,age,'
    'failedSince,errorDetails,errorStackTrace]]'
)
_JOB_BUILDS = (
    'api/json?tree=builds[number,result,'
    'actions[remoteUrls,lastBuiltRevision[SHA1]]]{0,30}'
)


def _json_session(responses: dict[str, object]) -> MagicMock:
    """A session whose GETs answer from `responses`, keyed by URL suffix
    after the run's URL; anything else is a 404."""

    def get(url, **_):
        response = MagicMock()
        for suffix, body in responses.items():
            if url == f'{_RUN}/{suffix}':
                response.json.return_value = body
                return response
        response.raise_for_status.side_effect = jenkins.requests.HTTPError(url)
        return response

    session = MagicMock()
    session.get.side_effect = get
    return session


class FailedBuildsTest(unittest.TestCase):
    def _failed_builds(self, responses):
        session = _json_session(responses)
        with patch('ci.jenkins.requests.Session', return_value=session):
            return jenkins.JenkinsCi('u', 't').failed_builds(_RUN)

    def test_first_failed_stage_and_unstable_tests(self):
        builds = self._failed_builds(
            {
                'wfapi/describe': {
                    'stages': [
                        {'id': '1', 'name': 'init', 'status': 'SUCCESS'},
                        {'id': '2', 'name': 'build', 'status': 'FAILED'},
                        {'id': '3', 'name': 'test-unit', 'status': 'FAILED'},
                        {
                            'id': '4',
                            'name': 'test-browser',
                            'status': 'UNSTABLE',
                        },
                    ]
                },
                'execution/node/2/wfapi/describe': {
                    'error': {'message': 'script returned exit code 1'},
                    'stageFlowNodes': [
                        {'id': '20', 'status': 'SUCCESS'},
                        {'id': '21', 'status': 'FAILED'},
                    ],
                },
                'execution/node/21/wfapi/log': {
                    'text': '<span>error: a &amp; b</span>\nFAILED: x.o'
                },
                _TEST_REPORT: {
                    'suites': [
                        {
                            'cases': [
                                {
                                    'className': 'Suite',
                                    'name': 'Old',
                                    'status': 'FAILED',
                                    'age': 34,
                                    'failedSince': 50,
                                    'errorDetails': 'Expected 1',
                                },
                                {
                                    'className': 'Suite',
                                    'name': 'New',
                                    'status': 'REGRESSION',
                                    'age': 1,
                                },
                                {
                                    'className': 'Suite',
                                    'name': 'Fine',
                                    'status': 'PASSED',
                                },
                            ]
                        }
                    ]
                },
            }
        )
        self.assertEqual(len(builds), 2)
        build, tests = builds[0], builds[1]
        # Later stages fail only because `build` did.
        self.assertEqual(build.name, 'build')
        self.assertEqual(build.kind, failures.Kind.BUILD)
        self.assertEqual(build.summary, 'script returned exit code 1')
        self.assertEqual(build.log_tail, 'error: a & b\nFAILED: x.o')

        self.assertEqual(tests.name, 'test-browser')
        self.assertEqual(tests.kind, failures.Kind.TESTS)
        self.assertEqual(
            [(t.name, t.status, t.known) for t in tests.tests],
            [
                ('Suite.Old', 'FAILED', 'failing for 34 builds, since #50'),
                ('Suite.New', 'REGRESSION', ''),
            ],
        )
        self.assertEqual(tests.tests[0].details, 'Expected 1')

    def test_history_names_the_last_run_that_reported_the_test(self):
        def revisions(brave_core):
            return [
                None,
                {
                    'remoteUrls': ['https://github.com/brave/devops'],
                    'lastBuiltRevision': {'SHA1': 'd' * 40},
                },
                {
                    'remoteUrls': ['git@github.com:brave/brave-core.git'],
                    'lastBuiltRevision': {'SHA1': brave_core * 40},
                },
            ]

        responses = {
            f'{_RUN}/wfapi/describe': {
                'stages': [{'id': '4', 'name': 'test', 'status': 'UNSTABLE'}]
            },
            f'{_RUN}/{_TEST_REPORT}': {
                'suites': [
                    {
                        'cases': [
                            {
                                'className': 'Suite',
                                'name': 'New',
                                'status': 'FAILED',
                                'age': 1,
                                'failedSince': 84,
                            },
                            {
                                'className': 'Suite',
                                'name': 'Other',
                                'status': 'FAILED',
                                'age': 1,
                            },
                            {
                                'className': 'org.chromium.chrome.JavaTest',
                                'name': 'testA',
                                'status': 'FAILED',
                            },
                        ]
                    }
                ]
            },
            f'{_JOB}/{_JOB_BUILDS}': {
                'builds': [
                    {'number': 85, 'result': None, 'actions': []},
                    {
                        'number': 83,
                        'result': 'NOT_BUILT',
                        'actions': revisions('c'),
                    },
                    {
                        'number': 82,
                        'result': 'ABORTED',
                        'actions': revisions('b'),
                    },
                    {
                        'number': 81,
                        'result': 'SUCCESS',
                        'actions': revisions('a'),
                    },
                ]
            },
            f'{_JOB}/82/testReport/(root)/Suite/api/json'
            '?tree=child[name,status]': {
                'child': [{'name': 'Other', 'status': 'FAILED'}]
            },
            f'{_JOB}/81/testReport/(root)/Suite/api/json'
            '?tree=child[name,status]': {
                'child': [
                    {'name': 'New', 'status': 'PASSED'},
                    {'name': 'Other', 'status': 'PASSED'},
                ]
            },
        }
        requested = []

        def get(url, **_):
            requested.append(url)
            response = MagicMock()
            if url in responses:
                response.json.return_value = responses[url]
            else:
                response.raise_for_status.side_effect = (
                    jenkins.requests.HTTPError(url)
                )
            return response

        session = MagicMock()
        session.get.side_effect = get
        with patch('ci.jenkins.requests.Session', return_value=session):
            builds = jenkins.JenkinsCi('u', 't').failed_builds(_RUN)
        self.assertEqual(len(builds), 1)
        build = builds[0]
        self.assertEqual(
            [(t.name, t.known, t.history) for t in build.tests],
            [
                (
                    'Suite.New',
                    '',
                    (
                        f'last ran in #81 (SUCCESS) on `{"a" * 10}`: PASSED; '
                        'not in #83 (NOT_BUILT), #82 (ABORTED)',
                    ),
                ),
                (
                    'Suite.Other',
                    '',
                    (
                        f'last ran in #82 (ABORTED) on `{"b" * 10}`: FAILED; '
                        'not in #83 (NOT_BUILT)',
                    ),
                ),
                (
                    'org.chromium.chrome.JavaTest.testA',
                    '',
                    ("not in the job's 3 earlier runs",),
                ),
            ],
        )
        # Each run's class report is read once, whichever tests share it.
        self.assertEqual(
            requested.count(
                f'{_JOB}/81/testReport/(root)/Suite/api/json'
                '?tree=child[name,status]'
            ),
            1,
        )
        self.assertIn(
            f'{_JOB}/83/testReport/org.chromium.chrome/JavaTest/api/json'
            '?tree=child[name,status]',
            requested,
        )

    def test_a_fatal_line_only_the_console_has_leads_the_tail(self):
        fatal = (
            'F1108 13:30:24.969724   11708 glog.go:261] log: exiting: '
            'There is not enough space on the disk.'
        )
        session = _json_session(
            {
                'wfapi/describe': {
                    'stages': [{'id': '2', 'name': 'build', 'status': 'FAILED'}]
                },
                'execution/node/2/wfapi/describe': {
                    'stageFlowNodes': [{'id': '21', 'status': 'FAILED'}],
                },
                'execution/node/21/wfapi/log': {'text': 'I1108 spew'},
            }
        )
        json_get = session.get.side_effect

        def get(url, **kwargs):
            if url == f'{_RUN}/logText/progressiveText?start=0':
                response = MagicMock()
                response.text = f'[2026-11-08T13:30:25.238Z] {fatal}\nspew\n'
                return response
            return json_get(url, **kwargs)

        session.get.side_effect = get
        session.head.return_value.headers = {'X-Text-Size': '1000'}
        with patch('ci.jenkins.requests.Session', return_value=session):
            builds = jenkins.JenkinsCi('u', 't').failed_builds(_RUN)
        self.assertEqual(len(builds), 1)
        build = builds[0]
        self.assertEqual(build.log_tail, f'{fatal}\n[...]\nI1108 spew')
        self.assertEqual(build.kind, failures.Kind.INFRA)

    def test_full_log(self):
        session = MagicMock()
        session.get.return_value.text = (
            '[2026-11-08T14:30:44.281Z] \x1b[8mha:////abc=\x1b[0m'
            '[Pipeline] sh\n[2026-11-08T14:31:34.913Z] Finished: FAILURE\n'
        )
        with patch('ci.jenkins.requests.Session', return_value=session):
            ci = jenkins.JenkinsCi('u', 't')
            log = ci.full_log(_RUN, timestamps=False)
            stamped = ci.full_log(_RUN)
        session.get.assert_called_with(f'{_RUN}/consoleText', timeout=120)
        self.assertEqual(log, '[Pipeline] sh\nFinished: FAILURE\n')
        self.assertEqual(
            stamped,
            '[2026-11-08T14:30:44.281Z] [Pipeline] sh\n'
            '[2026-11-08T14:31:34.913Z] Finished: FAILURE\n',
        )

    def test_a_stage_s_tail_has_no_timestamps(self):
        builds = self._failed_builds(
            {
                'wfapi/describe': {
                    'stages': [{'id': '2', 'name': 'build', 'status': 'FAILED'}]
                },
                'execution/node/2/wfapi/describe': {
                    'stageFlowNodes': [{'id': '21', 'status': 'FAILED'}],
                },
                'execution/node/21/wfapi/log': {
                    'text': '14:30:33 [2026-11-08T14:30:33.600Z] Program '
                    'autoninja exited with error code 1.\n'
                    '14:30:33 [2026-11-08T14:30:33.600Z] '
                },
            }
        )
        self.assertEqual(
            builds[0].log_tail, 'Program autoninja exited with error code 1.'
        )

    def test_full_log_of_a_test_report_is_its_run_s(self):
        session = MagicMock()
        session.get.return_value.text = ''
        with patch('ci.jenkins.requests.Session', return_value=session):
            jenkins.JenkinsCi('u', 't').full_log(f'{_RUN}/testReport/')
        session.get.assert_called_once_with(f'{_RUN}/consoleText', timeout=120)

    def _test_log(self, pattern):
        output = '\n'.join(f'line {i}' for i in range(100))
        session = _json_session(
            {
                _TEST_REPORT: {
                    'suites': [
                        {
                            'cases': [
                                {
                                    'className': 'Suite',
                                    'name': 'A',
                                    'status': 'FAILED',
                                    'errorDetails': 'Expected 1',
                                    'errorStackTrace': output,
                                },
                                {
                                    'className': 'Other',
                                    'name': 'B',
                                    'status': 'REGRESSION',
                                },
                                {
                                    'className': 'Suite',
                                    'name': 'Fine',
                                    'status': 'PASSED',
                                },
                            ]
                        }
                    ]
                }
            }
        )
        with patch('ci.jenkins.requests.Session', return_value=session):
            return jenkins.JenkinsCi('u', 't').test_log(
                f'{_RUN}/testReport/', pattern
            )

    def test_test_log_is_the_matching_tests_whole_output(self):
        output = '\n'.join(f'line {i}' for i in range(100))
        self.assertEqual(
            self._test_log('Suite.*'), f'Suite.A:\nExpected 1\n{output}'
        )

    def test_test_log_without_a_match_raises(self):
        with self.assertRaises(jenkins.BadOutcomeException) as caught:
            self._test_log('Suite.Fine')
        self.assertIn('2 failed', str(caught.exception))

    def test_unreadable_full_log_raises(self):
        session = MagicMock()
        session.get.return_value.raise_for_status.side_effect = (
            jenkins.requests.HTTPError('404')
        )
        with patch('ci.jenkins.requests.Session', return_value=session):
            with self.assertRaises(jenkins.BadOutcomeException):
                jenkins.JenkinsCi('u', 't').full_log(_RUN)

    def test_unreadable_run_raises(self):
        with self.assertRaises(jenkins.BadOutcomeException):
            self._failed_builds({})

    def _aborted_session(self, stages):
        session = _json_session(
            {
                'wfapi/describe': {'stages': stages},
                'api/json?tree=result,actions[_class,causes[shortDescription]]': {
                    'result': 'ABORTED',
                    'actions': [
                        {
                            '_class': 'hudson.model.CauseAction',
                            'causes': [{'shortDescription': 'Branch event'}],
                        },
                        {
                            '_class': 'jenkins.model.InterruptedBuildAction',
                            'causes': [
                                {
                                    'shortDescription': 'Timeout has been exceeded'
                                }
                            ],
                        },
                    ],
                },
            }
        )
        json_get = session.get.side_effect
        log = f'{_RUN}/logText/progressiveText'

        def get(url, **kwargs):
            if url == f'{log}?start={100_000 - jenkins._CONSOLE_TAIL_BYTES}':
                response = MagicMock()
                response.text = (
                    'cut line\n\x1b[8mha:////abc=\x1b[0m[Pipeline] sleep\n'
                    'Finished: ABORTED\n'
                )
                return response
            return json_get(url, **kwargs)

        session.get.side_effect = get
        session.head.return_value.headers = {'X-Text-Size': '100000'}
        return session

    def test_an_aborted_run_is_infra(self):
        session = self._aborted_session(
            [
                {'id': '1', 'name': 'env', 'status': 'SUCCESS'},
                {'id': '2', 'name': 'start-node', 'status': 'ABORTED'},
                {'id': '3', 'name': 'build', 'status': 'ABORTED'},
            ]
        )
        with patch('ci.jenkins.requests.Session', return_value=session):
            builds = jenkins.JenkinsCi('u', 't').failed_builds(_RUN)
        self.assertEqual(len(builds), 1)
        build = builds[0]
        self.assertEqual(build.name, 'start-node')
        self.assertEqual(build.kind, failures.Kind.INFRA)
        self.assertEqual(build.summary, 'Timeout has been exceeded')
        self.assertEqual(build.problems, ('Timeout has been exceeded',))
        self.assertEqual(build.log_tail, '[Pipeline] sleep\nFinished: ABORTED')

    def test_an_aborted_run_without_stages(self):
        session = self._aborted_session([])
        with patch('ci.jenkins.requests.Session', return_value=session):
            builds = jenkins.JenkinsCi('u', 't').failed_builds(_RUN)
        self.assertEqual(len(builds), 1)
        build = builds[0]
        self.assertEqual(build.name, 'pipeline')

    def test_a_run_that_was_not_aborted_has_no_failed_builds(self):
        builds = self._failed_builds(
            {
                'wfapi/describe': {'stages': []},
                'api/json?tree=result,actions[_class,causes[shortDescription]]': {
                    'result': 'SUCCESS'
                },
            }
        )
        self.assertEqual(builds, [])


class RerunTest(unittest.TestCase):
    def _rerun(self, **kwargs) -> tuple[MagicMock, str]:
        session = MagicMock()
        session.get.return_value.json.return_value = {
            'crumbRequestField': 'Jenkins-Crumb',
            'crumb': 'c',
        }
        with patch('ci.jenkins.requests.Session', return_value=session):
            said = jenkins.JenkinsCi('u', 't').rerun(f'{_RUN}/', **kwargs)
        return session, said

    def test_queues_the_job_again(self):
        session, said = self._rerun()
        self.assertEqual(
            said,
            'Queued https://ci.brave.com/job/brave-core-build-pr-windows-x64/'
            'job/PR-1 again.',
        )
        session.post.assert_called_once_with(
            'https://ci.brave.com/job/brave-core-build-pr-windows-x64/job/'
            'PR-1/buildWithParameters',
            params={},
            headers={'Jenkins-Crumb': 'c'},
            timeout=30,
        )

    def test_wipes_the_workspace_when_asked(self):
        session, _ = self._rerun(wipe_workspace=True)
        self.assertEqual(
            session.post.call_args.kwargs['params'], {'WIPE_WORKSPACE': 'true'}
        )

    def test_removes_src_out_when_asked(self):
        session, _ = self._rerun(remove_src_out=True)
        self.assertEqual(
            session.post.call_args.kwargs['params'], {'RM_SRC_OUT': 'true'}
        )

    def test_wipes_and_removes_src_out_together(self):
        session, _ = self._rerun(wipe_workspace=True, remove_src_out=True)
        self.assertEqual(
            session.post.call_args.kwargs['params'],
            {'WIPE_WORKSPACE': 'true', 'RM_SRC_OUT': 'true'},
        )


class BuildsTest(unittest.TestCase):
    """Tests for `JenkinsCi.builds`."""

    _JOB = 'https://ci.brave.com/job/brave-chromium-mirrors-sync/'

    def _builds(self, url, payload):
        session = _dispatching_session([('/api/json', payload)])
        launcher = jenkins.JenkinsCi('alice', 'tok')
        with patch.object(launcher, '_session', return_value=session):
            found = launcher.builds(url, 2)
        return found, session.get.call_args.args[0]

    def test_lists_the_job_s_runs_from_a_run_s_link(self):
        found, url = self._builds(
            f'{self._JOB}8299/',
            {
                'allBuilds': [
                    {
                        'number': 8300,
                        'url': f'{self._JOB}8300/',
                        'result': None,
                        'timestamp': 1763911260000,
                        'duration': 0,
                    },
                    {
                        'number': 8299,
                        'url': f'{self._JOB}8299/',
                        'result': 'ABORTED',
                        'timestamp': 1763910000000,
                        'duration': 1308000,
                    },
                ]
            },
        )
        self.assertTrue(url.startswith(f'{self._JOB}api/json?'))
        self.assertIn('{0,2}', url)
        self.assertEqual(
            [(b.number, b.result, b.duration) for b in found],
            [(8300, '', ''), (8299, 'ABORTED', '21m48s')],
        )
        self.assertEqual(found[1].started.tzinfo, jenkins.datetime.timezone.utc)

    def test_fails_when_the_job_cannot_be_read(self):
        with self.assertRaises(jenkins.BadOutcomeException):
            self._builds(self._JOB, jenkins.requests.RequestException('down'))


def _failing_response(status: int, reason: str) -> MagicMock:
    """A response whose `raise_for_status` raises as a real one with
    `status` does."""
    response = MagicMock(status_code=status, reason=reason)
    response.raise_for_status.side_effect = jenkins.requests.HTTPError(
        f'{status} {reason}', response=response
    )
    return response


class UnreadableTest(unittest.TestCase):
    """What the client says when Jenkins won't answer."""

    def _session(self, response=None, error=None) -> MagicMock:
        session = MagicMock()
        if error is not None:
            session.get.side_effect = error
        else:
            session.get.return_value = response
            session.post.return_value = response
        return session

    def _call(self, session, method, *args):
        with patch('ci.jenkins.requests.Session', return_value=session):
            return getattr(jenkins.JenkinsCi('u', 't'), method)(*args)

    def test_refused_credentials_name_the_config_file(self):
        session = self._session(_failing_response(401, 'Unauthorized'))
        for method in ('failed_builds', 'full_log', 'rerun'):
            with self.subTest(method):
                with self.assertRaisesRegex(
                    jenkins.JenkinsCredentialsError,
                    r'refused the credentials in .*\.jenkins\.json '
                    r'\(401 Unauthorized.*expired or been revoked',
                ):
                    self._call(session, method, f'{_RUN}/')

    def test_checking_credentials_asks_who_they_are(self):
        session = self._session(MagicMock())
        self.assertEqual(
            '', self._call(session, 'check_credentials', 'https://ci.test')
        )
        session.get.assert_called_once_with(
            'https://ci.test/me/api/json', timeout=15
        )

    def test_checking_refused_credentials_raises(self):
        session = self._session(_failing_response(401, 'Unauthorized'))
        with self.assertRaises(jenkins.JenkinsCredentialsError):
            self._call(session, 'check_credentials', 'https://ci.test')

    def test_checking_credentials_says_why_a_server_would_not_answer(self):
        session = self._session(_failing_response(503, 'Service Unavailable'))
        self.assertEqual(
            'HTTP 503 Service Unavailable',
            self._call(session, 'check_credentials', 'https://ci.test'),
        )

    def test_forbidden_is_a_credentials_problem_too(self):
        session = self._session(_failing_response(403, 'Forbidden'))
        with self.assertRaisesRegex(
            jenkins.JenkinsCredentialsError, r'403 Forbidden.*permission'
        ):
            self._call(session, 'failed_builds', f'{_RUN}/')

    def test_a_missing_build_says_its_status(self):
        session = self._session(_failing_response(404, 'Not Found'))
        with self.assertRaisesRegex(
            jenkins.BadOutcomeException, r'wfapi/describe: HTTP 404 Not Found$'
        ):
            self._call(session, 'failed_builds', f'{_RUN}/')

    def test_a_timeout_says_so(self):
        session = self._session(error=jenkins.requests.Timeout('slow'))
        with self.assertRaisesRegex(
            jenkins.BadOutcomeException, r'wfapi/describe: timed out$'
        ):
            self._call(session, 'failed_builds', f'{_RUN}/')


if __name__ == '__main__':
    unittest.main()
