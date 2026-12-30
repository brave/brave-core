#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Verify bootstrap startup and cached Windows SDK mount recovery."""

import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

import create_container as container_tools


class ContainerEntrypointTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp()).resolve()
        self.addCleanup(shutil.rmtree, self.root)
        dockerfile = (
            Path(__file__).with_name("Dockerfile").read_text(encoding="utf-8")
        )
        self.script = (
            re.search(
                r"<<'ENTRYPOINT'[^\n]*\n(.*?)\nENTRYPOINT", dockerfile, re.S
            )
            .group(1)
            .replace("/workspace/src", str(self.root))
        )
        self.sdk = self.root / "third_party/depot_tools/win_toolchain/vs_files"
        self.backing = Path(str(self.sdk) + ".ciopfs")
        self.bin = self.root / "bin"
        self.bin.mkdir()
        self.calls = self.root / "mount-calls"
        mountpoint = self.bin / "mountpoint"
        mountpoint.write_text(
            '#!/bin/sh\ntest -e "$2/.mounted"\n', encoding="utf-8"
        )
        mountpoint.chmod(0o755)
        self.environment = {
            **os.environ,
            "PATH": str(self.bin) + os.pathsep + os.environ.get("PATH", ""),
        }

    def cached_sdk(self, failure=0):
        self.backing.mkdir(parents=True)
        (self.backing / "header.h").write_text("cached SDK\n", encoding="utf-8")
        ciopfs = self.root / "build/ciopfs"
        ciopfs.parent.mkdir()
        ciopfs.write_text(
            f"#!{sys.executable}\n"
            "import json, pathlib, shutil, sys\n"
            f"pathlib.Path({str(self.calls)!r}).write_text("
            "json.dumps(sys.argv[1:]), encoding='utf-8')\n"
            f"if {failure}: sys.exit({failure})\n"
            "source, target = map(pathlib.Path, sys.argv[3:])\n"
            "shutil.copyfile(source / 'header.h', target / 'header.h')\n"
            "(target / '.mounted').touch()\n",
            encoding="utf-8",
        )
        ciopfs.chmod(0o755)

    def start(self, *command):
        return subprocess.run(
            ["bash", "-c", self.script, "entrypoint", *command],
            cwd=self.root,
            env=self.environment,
            capture_output=True,
            text=True,
            check=False,
        )

    def test_start_without_cached_sdk_does_not_mount(self):
        result = self.start("true")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(self.sdk.exists())
        self.assertFalse(self.calls.exists())

    def test_cached_sdk_is_recovered_before_requested_command(self):
        self.cached_sdk()
        result = self.start("cat", str(self.sdk / "header.h"))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "cached SDK\n")

    def test_existing_mount_is_preserved_without_invoking_helper(self):
        self.cached_sdk(failure=19)
        self.sdk.mkdir()
        (self.sdk / ".mounted").touch()
        result = self.start("true")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(self.calls.exists())

    def test_mount_failure_prevents_requested_command(self):
        self.cached_sdk(failure=19)
        marker = self.root / "command-ran"
        result = self.start("touch", str(marker))
        self.assertEqual(result.returncode, 19, result.stderr)
        self.assertFalse(marker.exists())


class WindowsSdkCheckTests(unittest.TestCase):
    """create_container.py's wait for the entrypoint's SDK mount."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp()).resolve()
        self.addCleanup(shutil.rmtree, self.root)
        self.sdk = self.root / "vs_files"
        bin_dir = self.root / "bin"
        bin_dir.mkdir()
        mountpoint = bin_dir / "mountpoint"
        mountpoint.write_text(
            '#!/bin/sh\ntest -e "$2/.mounted"\n', encoding="utf-8"
        )
        mountpoint.chmod(0o755)
        self.environment = {
            **os.environ,
            "PATH": str(bin_dir) + os.pathsep + os.environ.get("PATH", ""),
        }

    def check(self, seconds):
        return subprocess.run(
            [
                "bash",
                "-c",
                container_tools.WINDOWS_SDK_CHECK,
                "check",
                str(self.sdk),
                str(seconds),
            ],
            env=self.environment,
            capture_output=True,
            text=True,
            check=False,
        )

    def test_containers_without_the_cached_sdk_do_not_wait(self):
        self.assertEqual(self.check(30).returncode, 0)

    def test_waits_until_the_sdk_is_mounted(self):
        (self.sdk.parent / "vs_files.ciopfs").mkdir()
        self.sdk.mkdir()
        with subprocess.Popen(
            ["sh", "-c", f"sleep 2; touch {self.sdk}/.mounted"]
        ) as mount:
            result = self.check(30)
            mount.wait()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_fails_when_the_sdk_is_never_mounted(self):
        (self.sdk.parent / "vs_files.ciopfs").mkdir()
        result = self.check(1)
        self.assertEqual(result.returncode, 1)
        self.assertIn("isn't mounted", result.stderr)


if __name__ == "__main__":
    unittest.main()
