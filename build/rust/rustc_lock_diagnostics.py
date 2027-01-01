# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Runs rustc on Windows. When rustc fails to delete its temporary directory
because another process holds a file in it (os error 32), prints who holds it.

TODO(https://github.com/brave/brave-browser/issues/48920): Remove once the
cause of these sharing violations is known.
"""

from ctypes import Structure, byref, create_unicode_buffer
from ctypes.wintypes import BOOL, DWORD, FILETIME, LPCWSTR, ULONG, WCHAR
from os import walk
from os.path import exists, join

import ctypes
import re
import subprocess
import sys


def main(rustc_cmd):
    rustc = subprocess.run(rustc_cmd, stderr=subprocess.PIPE, check=False)
    sys.stderr.buffer.write(rustc.stderr)
    sys.stderr.flush()
    match = re.search(rb'\(os error 32\) at path "(.+?)"', rustc.stderr)
    if rustc.returncode and match:
        # rustc prints the path Debug-formatted, with escaped backslashes.
        path = match.group(1).decode('utf-8', 'replace').replace('\\\\', '\\')
        try:
            _print_lock_holders(path)
            subprocess.run(
                ['fltmc.exe', 'filters'], stdout=sys.stderr, check=False
            )
        except Exception as e:
            print(f'NOTE: lock diagnostics failed: {e!r}', file=sys.stderr)
    # Preserve NTSTATUS exit codes such as 0xC0000005, which exceed the range
    # that sys.exit() accepts.
    result = rustc.returncode
    return result - 2**32 if result >= 2**31 else result


def _print_lock_holders(path):
    files = [
        join(root, name) for root, _, names in walk(path) for name in names
    ]
    print(f'NOTE: {path} exists={exists(path)} files={files}', file=sys.stderr)
    holders = _get_processes_using(files) if files else []
    for holder in holders:
        print(
            f'NOTE: held open by pid={holder.dwProcessId} '
            f'app="{holder.strAppName}" '
            f'service="{holder.strServiceShortName}"',
            file=sys.stderr,
        )
    if not holders:
        print(
            'NOTE: no process holds these files open anymore. Kernel-mode '
            'filesystem filters can also hold files:',
            file=sys.stderr,
        )
    sys.stderr.flush()


def _get_processes_using(paths):
    restart_manager = ctypes.windll.rstrtmgr
    session = DWORD(0)
    session_key = create_unicode_buffer(33)
    _check(restart_manager.RmStartSession(byref(session), 0, session_key))
    try:
        files = (LPCWSTR * len(paths))(*paths)
        _check(
            restart_manager.RmRegisterResources(
                session, len(paths), files, 0, None, 0, None
            )
        )
        infos = (_RM_PROCESS_INFO * 64)()
        needed, count, reasons = DWORD(0), DWORD(len(infos)), DWORD(0)
        _check(
            restart_manager.RmGetList(
                session, byref(needed), byref(count), infos, byref(reasons)
            )
        )
        result = infos[: count.value]
    finally:
        restart_manager.RmEndSession(session)
    return result


def _check(error):
    if error:
        raise ctypes.WinError(error)


class _RM_PROCESS_INFO(Structure):
    _fields_ = [
        ('dwProcessId', DWORD),
        ('ProcessStartTime', FILETIME),
        ('strAppName', WCHAR * 256),
        ('strServiceShortName', WCHAR * 64),
        ('ApplicationType', DWORD),
        ('AppStatus', ULONG),
        ('TSSessionId', DWORD),
        ('bRestartable', BOOL),
    ]


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
