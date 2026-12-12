# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Builds on Brave's CI systems, by URL: what failed, the log, a rerun, and
a job's recent runs.

A URL is a check's link, or a build a report lists. Each system's client is
made once, on first use.
"""

from __future__ import annotations

import functools
import urllib.parse

from ci import failures
from ci.actions import ActionsCi
from ci.failures import FailedBuild
from ci.jenkins import JenkinsCi, JobBuild
from ci.teamcity import TeamCityCi
from exceptions import BadOutcomeException, InvalidInputException

_JENKINS_HOST = 'ci.brave.com'
_JENKINS_URL = f'https://{_JENKINS_HOST}'
_TEAMCITY_HOST = 'teamcity.brave.com'

_CLIENTS = {
    'jenkins': JenkinsCi.from_config,
    'teamcity': TeamCityCi,
    'actions': ActionsCi,
}


class Unsupported(ValueError):
    """A URL no system here reads, or an option its system lacks."""


def name(url: str) -> str:
    """`jenkins`, `teamcity` or `actions` (a GitHub Actions job) for the
    systems this package reads, otherwise the URL's host."""
    parsed = urllib.parse.urlparse(url)
    host = parsed.hostname or ''
    if host == 'github.com' and '/actions/runs/' in parsed.path:
        return 'actions'
    return {_JENKINS_HOST: 'jenkins', _TEAMCITY_HOST: 'teamcity'}.get(
        host, host
    )


@functools.cache
def _client(system: str) -> JenkinsCi | TeamCityCi | ActionsCi:
    return _CLIENTS[system]()


def _for(url: str) -> JenkinsCi | TeamCityCi | ActionsCi:
    system = name(url)
    if system not in _CLIENTS:
        raise Unsupported(
            f'Not a Jenkins, TeamCity or GitHub Actions build: {url}'
        )
    return _client(system)


def check_credentials() -> list[str]:
    """Checks that Jenkins and TeamCity accept their credentials, which the
    runs read their checks with.

    Returns:
        A line for each system whose credentials couldn't be checked for
        another reason (no config, the CLI missing, the server down).

    Raises:
        failures.CredentialsError: If a system rejects its credentials.
    """
    notes = []
    for system, check in (
        ('Jenkins', lambda: _client('jenkins').check_credentials(_JENKINS_URL)),
        ('TeamCity', lambda: _client('teamcity').check_credentials()),
    ):
        try:
            why = check()
        except failures.CredentialsError:
            raise
        except (
            OSError,
            ValueError,
            BadOutcomeException,
            InvalidInputException,
        ) as e:
            why = str(e)
        if why:
            notes.append(f'{system} credentials not checked: {why}')
    return notes


def failed_builds(url: str, base: str = '') -> list[FailedBuild]:
    """What failed in the build at `url`. On TeamCity, with the history of
    each failed test on the `base` branch too."""
    client = _for(url)
    if isinstance(client, TeamCityCi):
        return client.failed_builds(url, base=base)
    return client.failed_builds(url)


def full_log(url: str, *, timestamps: bool = True) -> str:
    """The whole log of the build at `url`, without its lines' timestamps if
    asked: they cost context, and only tell when what happened."""
    return _for(url).full_log(url, timestamps=timestamps)


def failed_step_log(url: str) -> str:
    """The end of the failed step of the build at `url`, without the whole
    log. TeamCity only: Jenkins and GitHub Actions logs are read whole."""
    client = _for(url)
    if not isinstance(client, TeamCityCi):
        raise Unsupported('--failed-step is for TeamCity only.')
    return client.failed_step_log(url)


def builds(url: str, count: int) -> list[JobBuild]:
    """The newest `count` runs of the job at `url` (the job's link or a
    run's), newest first. Jenkins only."""
    client = _for(url)
    if not isinstance(client, JenkinsCi):
        raise Unsupported('Listing a job\'s runs is for Jenkins only.')
    return client.builds(url, count)


def test_log(url: str, pattern: str) -> str:
    """The whole output of each failed test of the build at `url` whose name
    matches the glob `pattern`, without the whole log. Jenkins only: on
    TeamCity, `failed_step_log` writes every failed test's output."""
    client = _for(url)
    if not isinstance(client, JenkinsCi):
        raise Unsupported('--test is for Jenkins only.')
    return client.test_log(url, pattern)


def rerun(
    url: str, *, wipe_workspace: bool = False, remove_src_out: bool = False
) -> str:
    """Queues the build at `url` again, and says so. For TeamCity, an
    aggregate reruns its failed dependencies; for GitHub Actions, the job
    reruns with the jobs that depend on it. Jenkins and TeamCity can wipe
    the workspace, or remove `src/out`, first."""
    client = _for(url)
    if isinstance(client, (JenkinsCi, TeamCityCi)):
        return client.rerun(
            url, wipe_workspace=wipe_workspace, remove_src_out=remove_src_out
        )
    if wipe_workspace or remove_src_out:
        raise Unsupported(
            '--wipe-workspace and --remove-src-out are for Jenkins and '
            'TeamCity only.'
        )
    return client.rerun(url)
