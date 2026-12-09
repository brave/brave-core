# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Requests to ChromiumDash, which fails now and then.

Every request is tried again after each of `RETRY_DELAYS` seconds, a minute in
all, before giving up with a `ChromiumDashError`. A client error (4xx) isn't
tried again, as it would answer the same.
"""

from __future__ import annotations

from collections.abc import Callable
import logging
import time
from typing import Any, TypeVar

import requests

_LATEST_RELEASE = (
    'https://chromiumdash.appspot.com/fetch_releases'
    '?channel={channel}&platform={platform}&num=1'
)
_MILESTONE = (
    'https://chromiumdash.appspot.com/fetch_milestones?mstone={milestone}'
)

# The seconds to wait before each new attempt at a request.
RETRY_DELAYS = (5, 10, 20, 25)

_T = TypeVar('_T')


class ChromiumDashError(Exception):
    """A request ChromiumDash didn't answer, or a reply with no answer in it."""


def _get(url: str, parse: Callable[[Any], _T]) -> _T:
    """`parse` of the JSON at `url`. A reply `parse` can't make sense of (it
    raises a `ValueError` or a `LookupError`) is tried again like a failed
    request.

    Raises:
        ChromiumDashError: If no attempt got an answer.
    """
    for delay in (*RETRY_DELAYS, None):
        try:
            response = requests.get(url, timeout=10)
            response.raise_for_status()
            return parse(response.json())
        except (requests.RequestException, ValueError, LookupError) as e:
            status = getattr(getattr(e, 'response', None), 'status_code', 0)
            if delay is None or 400 <= status < 500:
                raise ChromiumDashError(f'{url}: {e}') from e
            logging.warning(
                'ChromiumDash failed for %s (%s); retrying in %d s.',
                url,
                e,
                delay,
            )
            time.sleep(delay)
    raise AssertionError('unreachable')


def latest_release(channel: str, platform: str) -> str:
    """The version of the latest `channel` release for `platform`, e.g.
    `158.0.8127.4`.

    Raises:
        ChromiumDashError: If ChromiumDash has none to give.
    """
    return _get(
        _LATEST_RELEASE.format(channel=channel, platform=platform),
        lambda reply: str(reply[0]['version']),
    )


def milestone_branch(milestone: int) -> int | None:
    """The build number Chromium branched `milestone` at, or None while it
    hasn't branched.

    Raises:
        ChromiumDashError: If ChromiumDash can't say.
    """

    def branch(reply: Any) -> int | None:
        build = reply[0]['chromium_branch']
        return int(build) if build else None

    return _get(_MILESTONE.format(milestone=milestone), branch)
