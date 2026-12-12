#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import json
import os
import subprocess
import unittest
from unittest import mock

import _boot  # noqa: F401  -- adds parent tools/cr to sys.path
from ci import failures, teamcity  # noqa: E402  -- after _boot
from ci.failures import Kind  # noqa: E402  -- after _boot

_LOG = '\n'.join(
    [
        '[Step 1/3] gn gen out/android_Static',
        '[Step 1/3] Run gn clean before switching from ninja to siso in out',
        '[Step 1/3] Process exited with code 1',
        '[Step 3/3] cleanup',
    ]
)


class FakeCli:
    """Answers `teamcity api` paths from a table, and records each call."""

    def __init__(self, responses: dict[str, object]) -> None:
        self.responses = responses
        self.calls: list[tuple[list[str], dict]] = []
        self.inputs: list[str | None] = []

    def __call__(self, cmd, **kwargs):
        self.calls.append((cmd, kwargs['env']))
        self.inputs.append(kwargs.get('input'))
        if cmd[1] == 'api':
            path = cmd[-1]
            for prefix, response in self.responses.items():
                if path.startswith(prefix):
                    out = (
                        response
                        if isinstance(response, str)
                        else json.dumps(response)
                    )
                    return subprocess.CompletedProcess(cmd, 0, out, '')
            raise AssertionError(f'unexpected path {path}')
        return subprocess.CompletedProcess(cmd, 0, 'queued', '')


# A build with no failed tests.
_NO_TESTS = {'/app/rest/testOccurrences': {}}


def _builds(*builds):
    return {'build': list(builds)}


def _log_messages(
    build: int, lines: list[str], *, step: int = 1, errors: tuple[int, ...] = ()
) -> dict[str, object]:
    """`FakeCli` answers for a build log of `lines`, the `n`th line message
    `n`, as the build log viewer's endpoint gives it: the errors (the failed
    step's block, from message `step`, its exit line and the messages in
    `errors`), and a page of every message, which the client cuts to the
    ids it asked for."""
    messages = [
        {'id': index, 'text': text} for index, text in enumerate(lines, 1)
    ]
    failed = [
        message
        for message in messages
        if message['id'] in errors
        or (
            (match := teamcity._EXIT_CODE.search(message['text']))
            and match[1] != '0'
        )
    ]
    block = {
        'id': step,
        'blockType': 'teamcity-build-step-type',
        'text': lines[step - 1],
    }
    prefix = f'/app/messages?buildId={build}&expandAll=true&filter='
    return {
        f'{prefix}err': {'messages': [block, *failed]},
        f'{prefix}all&messageId=': {'messages': messages},
    }


def _url(build: int) -> str:
    return f'https://teamcity.brave.com:443/buildConfiguration/X/{build}'


class BuildIdTest(unittest.TestCase):
    def test_build_configuration_url(self):
        self.assertEqual(
            teamcity._build_id(
                'https://teamcity.brave.com:443/buildConfiguration/'
                'BraveBrowser_Android_Aggregate/753605'
            ),
            753605,
        )

    def test_view_log_url(self):
        self.assertEqual(
            teamcity._build_id('https://tc/viewLog.html?buildId=12&tab=log'),
            12,
        )

    def test_rejects_other_urls(self):
        with self.assertRaises(ValueError):
            teamcity._build_id('https://ci.brave.com/job/x/1/')


class FailedStepLogTest(unittest.TestCase):
    def test_reads_the_end_of_the_failed_step_only(self):
        lines = (
            ['Step 1/3: build']
            + [f'spew {i}' for i in range(200)]
            + [
                'error: it broke',
                'Process exited with code 1',
                'Step 3/3: cleanup',
                'Process exited with code 0',
            ]
        )
        cli = FakeCli({**_log_messages(7, lines), **_NO_TESTS})
        tail = (
            teamcity.TeamCityCi(run=cli).failed_step_log(_url(7)).splitlines()
        )
        self.assertEqual(len(tail), failures.LOG_TAIL_LINES)
        self.assertEqual(
            tail[-2:], ['error: it broke', 'Process exited with code 1']
        )
        # One page, ending at the exit line, and no whole log.
        paths = [cmd[-1] for cmd, _ in cli.calls]
        self.assertEqual(
            len([path for path in paths if '/app/messages' in path]), 2
        )
        paths = [path for path in paths if '/app/messages' in path]
        self.assertIn('&messageId=104&count=100', paths[1])
        self.assertFalse(any('downloadBuildLog' in path for path in paths))

    def test_stays_within_the_step(self):
        lines = [
            'Step 1/2: setup',
            'Step 2/2: lint',
            'Process exited with code 2',
        ]
        cli = FakeCli({**_log_messages(7, lines, step=2), **_NO_TESTS})
        self.assertEqual(
            teamcity.TeamCityCi(run=cli).failed_step_log(_url(7)),
            'Step 2/2: lint\nProcess exited with code 2',
        )

    def test_drops_the_colours(self):
        """TeamCity turns the escape character into a space."""
        lines = [
            'Step 1/1: storybook',
            '\x1b[38;2;241;97;97m[tsl] ERROR in x.ts(1,2)\x1b[39m',
            ' [38;2;241;97;97m=> Failed to build the preview [39m',
            'Process exited with code 1',
        ]
        cli = FakeCli({**_log_messages(7, lines), **_NO_TESTS})
        self.assertEqual(
            teamcity.TeamCityCi(run=cli).failed_step_log(_url(7)),
            'Step 1/1: storybook\n[tsl] ERROR in x.ts(1,2)\n'
            '=> Failed to build the preview\nProcess exited with code 1',
        )

    def test_failed_tests_whole_output_without_a_failed_step(self):
        output = '\n'.join(
            ['[ RUN      ] Suite.Slow', 'RunLoop::Run() timed out']
            + [f'    #{i} frame' for i in range(100)]
        )
        cli = FakeCli(
            {
                **_log_messages(7, ['Step 1/1: test', 'done']),
                '/app/rest/testOccurrences?locator=build:(id:7)': {
                    'testOccurrence': [
                        {'name': 'unit: Suite.Slow', 'details': output},
                        {'name': 'unit: Suite.Bare'},
                    ]
                },
            }
        )
        self.assertEqual(
            teamcity.TeamCityCi(run=cli).failed_step_log(_url(7)),
            f'unit: Suite.Slow:\n{output}\n\nunit: Suite.Bare:',
        )
        (path,) = [cmd[-1] for cmd, _ in cli.calls if 'testOcc' in cmd[-1]]
        self.assertIn('muted:false', path)

    def test_failed_tests_follow_the_end_of_a_failed_step(self):
        lines = (
            ['Step 1/1: test']
            + [f'spew {i}' for i in range(100)]
            + ['Process exited with code 1']
        )
        output = '\n'.join(
            ['[ RUN      ] Suite.Test']
            + [f'    noise {i}' for i in range(100)]
            + ['ui_test.cc:12: Failure', 'Expected: 1', 'Which is: 2']
            + [f'    more noise {i}' for i in range(100)]
        )
        tests = [
            {'name': f'unit: Suite.Test{i}', 'details': output}
            for i in range(failures.LOG_TAIL_LINES)
        ]
        cli = FakeCli(
            {
                **_log_messages(7, lines),
                '/app/rest/testOccurrences?locator=build:(id:7)': {
                    'testOccurrence': tests
                },
            }
        )
        log = teamcity.TeamCityCi(run=cli).failed_step_log(_url(7))
        self.assertIn('Process exited with code 1\n\nFailed tests:', log)
        # The assertion is kept, though the step's tail is far from it.
        self.assertIn('ui_test.cc:12: Failure', log)
        self.assertNotIn('noise 50', log)
        self.assertEqual(teamcity._HISTORY_TESTS, log.count('unit: Suite.Test'))
        self.assertIn(
            f'[... {len(tests) - teamcity._HISTORY_TESTS} more failed tests]',
            log,
        )

    def test_nothing_without_a_failed_step_or_test(self):
        cli = FakeCli(
            {
                **_log_messages(7, ['Step 1/1: build', 'done']),
                '/app/rest/testOccurrences': {},
            }
        )
        self.assertEqual(
            teamcity.TeamCityCi(run=cli).failed_step_log(_url(7)), ''
        )


class CliTest(unittest.TestCase):
    def test_a_failure_says_what_the_cli_said(self):
        def run(cmd, **kwargs):
            raise subprocess.CalledProcessError(
                1, cmd, output='', stderr='Error: 502 Bad Gateway\n'
            )

        with self.assertRaisesRegex(
            teamcity.TeamCityError, r'exited with 1: Error: 502 Bad Gateway'
        ):
            teamcity.TeamCityCi(run=run).full_log(_url(7))

    def test_a_rejected_token_is_a_credentials_error(self):
        def run(cmd, **kwargs):
            raise subprocess.CalledProcessError(
                1,
                cmd,
                output='',
                stderr='Error: Could not authenticate with provided token\n',
            )

        with self.assertRaisesRegex(
            teamcity.TeamCityCredentialsError,
            r'TEAMCITY_TOKEN.*expired',
        ) as raised:
            teamcity.TeamCityCi(run=run).full_log(_url(7))
        self.assertIsInstance(raised.exception, failures.CredentialsError)
        self.assertIsInstance(raised.exception, teamcity.TeamCityError)

    def _check(self, error=None):
        calls = []

        def run(cmd, **_):
            calls.append(cmd)
            if error:
                raise error(cmd)
            return subprocess.CompletedProcess(cmd, 0, '{"username": "x"}', '')

        return teamcity.TeamCityCi(run=run).check_credentials(), calls

    def test_checking_the_token_asks_who_it_is(self):
        why, calls = self._check()
        self.assertEqual('', why)
        self.assertIn('/app/rest/users/current', calls[0][-1])

    def test_checking_a_rejected_token_raises(self):
        def rejected(cmd):
            return subprocess.CalledProcessError(
                1, cmd, output='', stderr='Could not authenticate\n'
            )

        with self.assertRaises(teamcity.TeamCityCredentialsError):
            self._check(rejected)

    def test_checking_says_why_the_server_would_not_answer(self):
        def down(cmd):
            return subprocess.CalledProcessError(
                1, cmd, output='', stderr='Error: 502 Bad Gateway\n'
            )

        why, _ = self._check(down)
        self.assertIn('502 Bad Gateway', why)

    def test_calls_time_out(self):
        timeouts = []

        def run(cmd, **kwargs):
            timeouts.append(kwargs['timeout'])
            raise subprocess.TimeoutExpired(cmd, kwargs['timeout'])

        ci = teamcity.TeamCityCi(run=run)
        with self.assertRaisesRegex(teamcity.TeamCityError, 'took over'):
            ci.full_log(_url(7))
        with self.assertRaises(teamcity.TeamCityError):
            ci.failed_step_log(_url(7))
        # A whole log takes longer than any other call.
        self.assertGreater(timeouts[0], timeouts[1])


class FailedBuildsTest(unittest.TestCase):
    def test_reads_problems_tests_and_the_failed_step(self):
        cli = FakeCli(
            {
                '/app/rest/builds?locator=snapshotDependency:(to:(id:10)': (
                    _builds(
                        {
                            'id': 11,
                            'buildTypeId': 'Android_Build',
                            'statusText': 'Exit code 1',
                            'webUrl': 'https://tc/11',
                        },
                        {
                            'id': 12,
                            'buildTypeId': 'Android_Test',
                            'statusText': 'Tests failed: 1',
                            'webUrl': 'https://tc/12',
                        },
                        {
                            'id': 13,
                            'buildTypeId': 'Android_Upload',
                            'statusText': 'Snapshot dependency failed',
                            'webUrl': 'https://tc/13',
                        },
                    )
                ),
                '/app/rest/problemOccurrences?locator=build:(id:11)': {
                    'problemOccurrence': [
                        {
                            'type': 'TC_EXIT_CODE',
                            'details': 'Process exited with code 1',
                        }
                    ]
                },
                '/app/rest/problemOccurrences?locator=build:(id:12)': {
                    'problemOccurrence': [{'type': 'TC_FAILED_TESTS_bt1'}]
                },
                '/app/rest/problemOccurrences?locator=build:(id:13)': {
                    'problemOccurrence': [
                        {'type': 'TC_FAILED_SNAPSHOT_DEPENDENCY_ERROR'}
                    ]
                },
                '/app/rest/testOccurrences?locator=build:(id:11)': {},
                '/app/rest/testOccurrences?locator=build:(id:12)': {
                    'testOccurrence': [
                        {
                            'name': 'unit: Suite.Flaky',
                            'status': 'FAILURE',
                            'details': 'Expected 1',
                            'newFailure': False,
                            'firstFailed': {
                                'build': {'id': 5, 'webUrl': 'https://tc/5'}
                            },
                            'invocations': {'count': 2, 'failed': 2},
                        },
                        {
                            'name': 'unit: Suite.New',
                            'status': 'FAILURE',
                            'newFailure': True,
                        },
                    ]
                },
                **_log_messages(11, _LOG.splitlines()),
            }
        )
        builds = teamcity.TeamCityCi(run=cli).failed_builds(_url(10))

        self.assertEqual(
            [b.name for b in builds], ['Android_Build', 'Android_Test']
        )
        build, test = builds
        self.assertEqual(build.kind, Kind.INFRA)
        self.assertEqual(build.problems, ('Process exited with code 1',))
        self.assertTrue(build.log_tail.endswith('Process exited with code 1'))
        self.assertNotIn('cleanup', build.log_tail)

        self.assertEqual(test.kind, Kind.TESTS)
        self.assertEqual(test.problems, ())
        self.assertEqual(test.log_tail, '')
        flaky, new = test.tests
        self.assertEqual(flaky.status, 'FAILURE, 2 of 2 runs')
        self.assertEqual(flaky.known, 'failing since build 5 https://tc/5')
        self.assertEqual(new.known, '')

        # Muted tests don't count; reads can't write.
        paths = [cmd[-1] for cmd, _ in cli.calls]
        self.assertTrue(
            all('muted:false' in p for p in paths if 'testOccurrences' in p)
        )
        self.assertTrue(all(env['TEAMCITY_RO'] == '1' for _, env in cli.calls))

    def test_a_fatal_line_above_the_failed_step_leads_the_tail(self):
        """It is one of the build's errors, which come without the log."""
        fatal = (
            'F1108 13:30:24.969724   11708 glog.go:261] log: exiting: '
            'There is not enough space on the disk.'
        )
        lines = (
            ['Step 1/2: build', fatal]
            + ['I1108 spew'] * 200
            + ['Process exited with code 1']
        )
        cli = FakeCli(
            {
                '/app/rest/builds?locator=': {},
                '/app/rest/builds/id:30': {'id': 30, 'buildTypeId': 'Build'},
                '/app/rest/problemOccurrences': {
                    'problemOccurrence': [{'type': 'TC_EXIT_CODE'}]
                },
                '/app/rest/testOccurrences': {},
                **_log_messages(30, lines, errors=(2,)),
            }
        )
        [build] = teamcity.TeamCityCi(run=cli).failed_builds(_url(30))
        self.assertTrue(build.log_tail.startswith(f'{fatal}\n[...]\n'))
        self.assertEqual(build.kind, Kind.INFRA)

    def test_a_log_that_cannot_be_read_keeps_the_rest_of_the_build(self):
        def run(cmd, **kwargs):
            if '/app/messages' in cmd[-1]:
                raise subprocess.TimeoutExpired(cmd, kwargs['timeout'])
            return FakeCli(
                {
                    '/app/rest/builds?locator=': {},
                    '/app/rest/builds/id:31': {
                        'id': 31,
                        'buildTypeId': 'Build',
                    },
                    '/app/rest/problemOccurrences': {
                        'problemOccurrence': [
                            {
                                'type': 'TC_EXIT_CODE',
                                'details': 'Process exited with code 1',
                            }
                        ]
                    },
                    '/app/rest/testOccurrences': {},
                }
            )(cmd, **kwargs)

        [build] = teamcity.TeamCityCi(run=run).failed_builds(_url(31))
        self.assertEqual(build.problems, ('Process exited with code 1',))
        self.assertTrue(
            build.log_tail.startswith(
                "(The failed step's log could not be read: "
            )
        )

    def test_full_log(self):
        cli = FakeCli({'/downloadBuildLog.html?buildId=7&plain=true': _LOG})
        self.assertEqual(teamcity.TeamCityCi(run=cli).full_log(_url(7)), _LOG)
        self.assertEqual(cli.calls[0][1]['TEAMCITY_RO'], '1')

    def test_full_log_drops_the_times_but_keeps_the_severity(self):
        log = (
            "Build 'Brave Browser / android / test'\n"
            '[15:13:02]i: Changed build status to failed\n'
            '[15:24:21]W: Build was removed from the queue\n'
        )
        cli = FakeCli({'/downloadBuildLog.html?buildId=7&plain=true': log})
        ci = teamcity.TeamCityCi(run=cli)
        self.assertEqual(
            ci.full_log(_url(7), timestamps=False),
            "Build 'Brave Browser / android / test'\n"
            'i: Changed build status to failed\n'
            'W: Build was removed from the queue\n',
        )
        self.assertEqual(ci.full_log(_url(7)), log)

    def test_a_build_without_failed_dependencies_is_read_itself(self):
        cli = FakeCli(
            {
                '/app/rest/builds?locator=': {},
                '/app/rest/builds/id:20': {
                    'id': 20,
                    'buildTypeId': 'Lint',
                    'statusText': 'Tests failed: 1',
                },
                '/app/rest/problemOccurrences': {},
                '/app/rest/testOccurrences': {
                    'testOccurrence': [{'name': 'T', 'status': 'FAILURE'}]
                },
            }
        )
        (build,) = teamcity.TeamCityCi(run=cli).failed_builds(_url(20))
        self.assertEqual(build.name, 'Lint')
        self.assertEqual(build.kind, Kind.TESTS)

    def test_reads_a_chain_that_failed_to_start(self):
        """TeamCity's default filter hides builds that failed to start, and
        with them a chain whose first build couldn't check out."""
        cli = FakeCli(
            {
                '/app/rest/builds?locator=snapshotDependency:(to:(id:40)': (
                    _builds(
                        {
                            'id': 41,
                            'buildTypeId': 'Mac_Init',
                            'statusText': 'Error while applying patch',
                            'failedToStart': True,
                        },
                        {
                            'id': 42,
                            'buildTypeId': 'Mac_Build',
                            'statusText': 'Snapshot dependency failed to start',
                            'failedToStart': True,
                        },
                    )
                ),
                '/app/rest/problemOccurrences?locator=build:(id:41)': {
                    'problemOccurrence': [
                        {
                            'type': 'UPDATE_SOURCES',
                            'details': 'Failed to perform checkout on agent',
                        }
                    ]
                },
                '/app/rest/problemOccurrences?locator=build:(id:42)': {
                    'problemOccurrence': [{'type': 'SNAPSHOT_DEPENDENCY_ERROR'}]
                },
                '/app/rest/testOccurrences': {},
                **_log_messages(
                    41, ['git checkout', 'Process exited with code 128']
                ),
            }
        )
        (build,) = teamcity.TeamCityCi(run=cli).failed_builds(_url(40))
        self.assertEqual(build.name, 'Mac_Init')
        self.assertEqual(build.kind, Kind.INFRA)
        self.assertEqual(
            build.problems, ('Failed to perform checkout on agent',)
        )
        (chain,) = [
            cmd[-1] for cmd, _ in cli.calls if 'snapshotDependency' in cmd[-1]
        ]
        self.assertIn('defaultFilter:false', chain)

    def test_an_aggregate_left_with_nothing_is_reported_itself(self):
        cli = FakeCli(
            {
                '/app/rest/builds?locator=': {},
                '/app/rest/builds/id:50': {
                    'id': 50,
                    'buildTypeId': 'Mac_Aggregate',
                    'statusText': 'Build chain finished (failed: 4)',
                    'failedToStart': True,
                },
                '/app/rest/problemOccurrences': {
                    'problemOccurrence': [
                        {
                            'type': 'SNAPSHOT_DEPENDENCY_ERROR',
                            'details': 'Snapshot dependency "build" failed',
                        }
                    ]
                },
                '/app/rest/testOccurrences': {},
            }
        )
        (build,) = teamcity.TeamCityCi(run=cli).failed_builds(_url(50))
        self.assertEqual(build.name, 'Mac_Aggregate')
        self.assertEqual(build.summary, 'Build chain finished (failed: 4)')
        self.assertEqual(
            build.problems, ('Snapshot dependency "build" failed',)
        )
        self.assertEqual(build.kind, Kind.INFRA)
        self.assertFalse(
            any('/app/messages' in cmd[-1] for cmd, _ in cli.calls)
        )

    def test_reads_a_failed_tests_history_on_the_branch(self):
        def run(config, revision, status):
            return {
                'status': status,
                'build': {
                    'buildTypeId': config,
                    'revisions': {
                        'revision': [
                            {
                                'version': 'c1' * 20,
                                'vcs-root-instance': {
                                    'name': 'https://github.com/brave/teamcity'
                                },
                            },
                            {
                                'version': revision * 40,
                                'vcs-root-instance': {
                                    'name': 'https://github.com/brave/brave-core'
                                },
                            },
                        ]
                    },
                },
            }

        cli = FakeCli(
            {
                '/app/rest/builds?locator=': {},
                '/app/rest/builds/id:30': {
                    'id': 30,
                    'buildTypeId': 'Linux_Test',
                    'branchName': 'cr158',
                },
                '/app/rest/problemOccurrences': {},
                '/app/rest/testOccurrences?locator=build:': {
                    'testOccurrence': [
                        {
                            'name': 'brave_browser_tests: Suite.Mocha',
                            'status': 'FAILURE',
                            'test': {'id': '77'},
                            'details': (
                                '[1:1:0:INFO:CONSOLE:58] "   failed: Page t\n'
                                'AssertionError: no", source: x.js (58)'
                            ),
                        }
                    ]
                },
                '/app/rest/testOccurrences?locator=test:(id:77)': {
                    'testOccurrence': [
                        run('Linux_Test', 'a', 'FAILURE'),
                        run('Linux_Test', 'a', 'SUCCESS'),
                        run('Linux_Test', 'b', 'SUCCESS'),
                        run('Mac_Test', 'b', 'SUCCESS'),
                    ]
                },
            }
        )
        (build,) = teamcity.TeamCityCi(run=cli).failed_builds(_url(30))
        (test,) = build.tests
        self.assertEqual(test.mocha, ('Page t\nAssertionError: no',))
        self.assertEqual(
            test.history,
            (
                '`Linux_Test` on `cr158`: failed 1 of 3, on `aaaaaaaaaa` '
                '(1 of 2)',
                '`Mac_Test` on `cr158`: failed 0 of 1',
            ),
        )
        (history_path,) = [
            cmd[-1] for cmd, _ in cli.calls if 'locator=test:' in cmd[-1]
        ]
        self.assertIn('branch:(name:($base64:Y3IxNTg%3D))', history_path)

    def _history_on(self, base_runs):
        """The history lines of a failed test of a `cr158` build, read with
        `cr157` as the base branch, whose runs of the test are `base_runs`."""

        def run(status):
            core = 'https://github.com/brave/brave-core'
            return {
                'status': status,
                'build': {
                    'buildTypeId': 'Mac_Test',
                    'revisions': {
                        'revision': [
                            {
                                'version': 'a' * 40,
                                'vcs-root-instance': {'name': core},
                            }
                        ]
                    },
                },
            }

        cli = FakeCli(
            {
                '/app/rest/builds?locator=': {},
                '/app/rest/builds/id:30': {
                    'id': 30,
                    'buildTypeId': 'Mac_Test',
                    'branchName': 'cr158',
                },
                '/app/rest/problemOccurrences': {},
                '/app/rest/testOccurrences?locator=build:': {
                    'testOccurrence': [
                        {
                            'name': 'unit_tests: Suite.Flaky',
                            'status': 'FAILURE',
                            'test': {'id': '77'},
                        }
                    ]
                },
                # The base's runs, found by its branch.
                (
                    '/app/rest/testOccurrences?locator=test:(id:77),'
                    'branch:(name:($base64:Y3IxNTc%3D))'
                ): {'testOccurrence': [run(s) for s in base_runs]},
                '/app/rest/testOccurrences?locator=test:(id:77)': {
                    'testOccurrence': [run('FAILURE'), run('SUCCESS')]
                },
            }
        )
        (build,) = teamcity.TeamCityCi(run=cli).failed_builds(
            _url(30), base='cr157'
        )
        return build.tests[0].history

    def test_reads_a_failed_tests_history_on_the_base_too(self):
        self.assertEqual(
            (
                '`Mac_Test` on `cr158`: failed 1 of 2, on `aaaaaaaaaa` (1 of 2)',
                '`Mac_Test` on `cr157`: failed 3 of 4, on `aaaaaaaaaa` (3 of 4)',
            ),
            self._history_on(['FAILURE', 'FAILURE', 'FAILURE', 'SUCCESS']),
        )

    def test_says_when_the_base_has_no_runs_of_a_test(self):
        self.assertEqual(
            (
                '`Mac_Test` on `cr158`: failed 1 of 2, on `aaaaaaaaaa` (1 of 2)',
                'no runs on `cr157`',
            ),
            self._history_on([]),
        )

    def test_names_dependencies_and_the_previous_build(self):
        cli = FakeCli(
            {
                '/app/rest/builds?locator=snapshotDependency:': {},
                '/app/rest/builds/id:41': {
                    'id': 41,
                    'buildTypeId': 'Ios_Test',
                    'branchName': 'cr159',
                    'statusText': 'Exit code 2',
                    'snapshot-dependencies': {
                        'build': [
                            {
                                'id': 40,
                                'buildTypeId': 'Ios_Build',
                                'status': 'SUCCESS',
                                'state': 'finished',
                                'webUrl': 'https://tc/40',
                            },
                            {
                                'id': 39,
                                'buildTypeId': 'Ios_Lint',
                                'status': 'SUCCESS',
                                'state': 'running',
                                'webUrl': 'https://tc/39',
                            },
                        ]
                    },
                },
                '/app/rest/problemOccurrences': {
                    'problemOccurrence': [{'type': 'TC_EXIT_CODE'}]
                },
                '/app/rest/testOccurrences': {},
                **_log_messages(41, _LOG.splitlines()),
                '/app/rest/builds?locator=buildType:(id:Ios_Test)': _builds(
                    {'id': 41, 'status': 'FAILURE'},
                    {
                        'id': 30,
                        'status': 'SUCCESS',
                        'statusText': 'Tests passed: 4600',
                        'webUrl': 'https://tc/30',
                        'revisions': {
                            'revision': [
                                {
                                    'version': '91c8e6a12f' + '0' * 30,
                                    'vcs-root-instance': {
                                        'name': 'https://github.com/brave/brave-core'
                                    },
                                }
                            ]
                        },
                    },
                ),
            }
        )
        (build,) = teamcity.TeamCityCi(run=cli).failed_builds(_url(41))
        self.assertEqual(
            build.dependencies,
            (
                '`Ios_Build` 40: SUCCESS (https://tc/40)',
                '`Ios_Lint` 39: running (https://tc/39)',
            ),
        )
        self.assertEqual(
            build.previous,
            '`Ios_Test` 30 on `cr159`: SUCCESS, Tests passed: 4600, at '
            '`91c8e6a12f` (https://tc/30)',
        )
        (previous_path,) = [
            cmd[-1] for cmd, _ in cli.calls if 'buildType:' in cmd[-1]
        ]
        self.assertIn('branch:(name:($base64:Y3IxNTk%3D))', previous_path)
        self.assertIn('untilBuild:(id:41)', previous_path)

    def test_no_previous_build_on_the_branch(self):
        cli = FakeCli(
            {
                '/app/rest/builds?locator=snapshotDependency:': {},
                '/app/rest/builds/id:41': {
                    'id': 41,
                    'buildTypeId': 'Ios_Test',
                    'branchName': 'cr159',
                },
                '/app/rest/problemOccurrences': {},
                '/app/rest/testOccurrences': {},
                '/app/rest/builds?locator=buildType:': _builds({'id': 41}),
            }
        )
        (build,) = teamcity.TeamCityCi(run=cli).failed_builds(_url(41))
        self.assertEqual(build.previous, '')
        self.assertEqual(build.dependencies, ())


class RerunTest(unittest.TestCase):
    def test_restarts_with_writes_allowed(self):
        cli = FakeCli({})
        with mock.patch.dict(os.environ):
            os.environ.pop('TEAMCITY_RO', None)
            self.assertEqual(
                teamcity.TeamCityCi(run=cli).rerun(_url(10)), 'queued'
            )
        self.assertEqual(len(cli.calls), 1)
        cmd, env = cli.calls[0]
        self.assertEqual(cmd, ['teamcity', 'run', 'restart', '10'])
        self.assertNotIn('TEAMCITY_RO', env)

    def test_keeps_a_read_only_environment_read_only(self):
        cli = FakeCli({})
        with mock.patch.dict(os.environ, {'TEAMCITY_RO': '1'}):
            teamcity.TeamCityCi(run=cli).rerun(_url(10))
        self.assertEqual(len(cli.calls), 1)
        _, env = cli.calls[0]
        self.assertEqual(env['TEAMCITY_RO'], '1')

    _REVISIONS = {
        'revision': [
            {
                'version': 'abc',
                'vcsBranchName': 'refs/heads/cr160',
                'vcs-root-instance': {'id': '53'},
            }
        ]
    }

    def _rerun_with(self, **kwargs) -> tuple[FakeCli, str]:
        cli = FakeCli(
            {
                '/app/rest/builds/id:10': {
                    'buildTypeId': 'Linux_Aggregate',
                    'branchName': 'cr160',
                    'revisions': self._REVISIONS,
                },
                '/app/rest/buildQueue': {'webUrl': 'https://tc/b/11'},
            }
        )
        with mock.patch.dict(os.environ):
            os.environ.pop('TEAMCITY_RO', None)
            said = teamcity.TeamCityCi(run=cli).rerun(_url(10), **kwargs)
        return cli, said

    def _queued(self, cli: FakeCli) -> dict:
        (cmd, env), stdin = cli.calls[-1], cli.inputs[-1]
        self.assertEqual(cmd[1], 'api')
        self.assertIn('POST', cmd)
        self.assertEqual(cmd[-1], '/app/rest/buildQueue')
        self.assertNotIn('TEAMCITY_RO', env)
        return json.loads(stdin)

    def test_queues_a_new_workspace_for_wipe_workspace(self):
        cli, said = self._rerun_with(wipe_workspace=True)
        self.assertEqual(
            self._queued(cli),
            {
                'buildType': {'id': 'Linux_Aggregate'},
                'branchName': 'cr160',
                'revisions': self._REVISIONS,
                'properties': {
                    'property': [
                        {
                            'name': 'reverse.dep.*_Init.env.new_workspace',
                            'value': 'true',
                        }
                    ]
                },
            },
        )
        self.assertEqual(
            said,
            'Queued Linux_Aggregate again with new_workspace: https://tc/b/11',
        )

    def test_queues_rm_src_out_for_remove_src_out(self):
        cli, _ = self._rerun_with(remove_src_out=True)
        self.assertEqual(
            self._queued(cli)['properties'],
            {
                'property': [
                    {
                        'name': 'reverse.dep.*_Init.env.rm_src_out',
                        'value': 'true',
                    }
                ]
            },
        )

    def test_sets_both_parameters_together(self):
        cli, said = self._rerun_with(wipe_workspace=True, remove_src_out=True)
        names = [p['name'] for p in self._queued(cli)['properties']['property']]
        self.assertEqual(
            names,
            [
                'reverse.dep.*_Init.env.new_workspace',
                'reverse.dep.*_Init.env.rm_src_out',
            ],
        )
        self.assertIn('new_workspace and rm_src_out', said)


if __name__ == '__main__':
    unittest.main()
