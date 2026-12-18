#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Verify the portable image builder."""

import contextlib
import io
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import build_brave_image as builder


class DockerSelectionTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        self.path_directory = self.root / "path"
        self.path_directory.mkdir()
        self.enterContext(
            patch.dict(os.environ, {"PATH": str(self.path_directory)})
        )

    def test_invalid_explicit_executable_does_not_fall_back(self):
        docker = self.path_directory / "docker"
        docker.write_text("#!/bin/sh\nexit 0\n")
        docker.chmod(0o755)
        with self.assertRaises(RuntimeError):
            builder.docker_binary(str(self.root / "missing"))


class PlatformSelectionTests(unittest.TestCase):
    def test_no_platform_or_history_defaults_to_linux_x64(self):
        self.assertEqual(builder.selected_platforms(), [("linux", "x64")])
        self.assertEqual(
            builder.selected_platforms(None, {}), [("linux", "x64")]
        )

    def test_explicit_platforms_override_history(self):
        self.assertEqual(
            builder.selected_platforms(
                [("win", "x64"), ("android", "arm64"), ("win", "x64")],
                {"last_platforms": [["linux", "x64"]]},
            ),
            [("win", "x64"), ("android", "arm64")],
        )

    def test_saved_platforms_are_reused(self):
        self.assertEqual(
            builder.selected_platforms(
                None, {"last_platforms": [["win", "x64"]]}
            ),
            [("win", "x64")],
        )
        self.assertEqual(
            builder.selected_platforms(
                None,
                {
                    "last_build": {
                        "target_os": "android",
                        "target_arch": "arm64",
                    }
                },
            ),
            [("android", "arm64")],
        )


class ImageBuildTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp()).resolve()
        self.addCleanup(shutil.rmtree, self.root)
        self.enterContext(
            patch.object(builder.Path, "home", return_value=self.root)
        )

    def image(self):
        return {
            "Config": {
                "Env": [
                    "RBE_tls_client_auth_cert=/custom/certificate",
                    "RBE_tls_client_auth_key=/custom/key",
                ]
            }
        }

    def test_image_without_credential_paths_is_rejected(self):
        with self.assertRaises(RuntimeError):
            builder.credential_mounts(
                {"Config": {"Env": []}}, "/host/cert", "/host/key"
            )

    def test_failed_compile_retains_container_and_does_not_publish(self):
        container = {"Id": "image-container", "State": {"Running": True}}
        created = []
        published = []
        removed = []

        def inspect(_docker, _env, kind, _name):
            if kind == "image":
                return self.image()
            return container if created else None

        def run(command, **_kwargs):
            if "/usr/local/bin/brave-build" in command:
                raise subprocess.CalledProcessError(7, command)
            arguments = command[1:]
            while arguments[0] in ("--host", "--context"):
                arguments = arguments[2:]
            if arguments[0] == "create":
                created.append(arguments[-1])
            if arguments[0] == "commit":
                published.append(arguments[-1])
            if arguments[0] in ("stop", "rm"):
                removed.append(arguments[-1])
            return subprocess.CompletedProcess(command, 0)

        with (
            patch.object(
                builder, "resolve_reference", return_value=("branch", "commit")
            ),
            patch.object(
                builder, "credentials", return_value=("/host/cert", "/host/key")
            ),
            patch.object(
                builder, "docker_connection", return_value=("docker", {})
            ),
            patch.object(builder, "inspect", side_effect=inspect),
            patch.object(builder, "verify_checkout"),
            patch.object(
                builder.subprocess, "check_output", return_value="default\n"
            ),
            patch.object(builder.subprocess, "run", side_effect=run),
            contextlib.redirect_stdout(io.StringIO()),
            contextlib.redirect_stderr(io.StringIO()),
            self.assertRaises(subprocess.CalledProcessError),
        ):
            builder.build_image("master")
        self.assertEqual(published, [])
        self.assertEqual(removed, [])

    def test_retained_old_container_is_rejected_before_changes(self):
        old = {"Config": {"Labels": {"io.brave.checkout.format": "5"}}}
        with (
            patch.object(
                builder, "resolve_reference", return_value=("branch", "commit")
            ),
            patch.object(
                builder, "credentials", return_value=("/host/cert", "/host/key")
            ),
            patch.object(
                builder, "docker_connection", return_value=("docker", {})
            ),
            patch.object(builder, "inspect", return_value=old),
            patch.object(
                builder.subprocess, "check_output", return_value="default\n"
            ),
            patch.object(builder.subprocess, "run") as run,
        ):
            with self.assertRaisesRegex(RuntimeError, "retained for migration"):
                builder.build_image("master")
        run.assert_not_called()

    def test_surviving_exec_stops_recovery_before_modifying_container(self):
        container = {
            "Id": "retained-container",
            "ExecIDs": ["surviving-exec"],
            "State": {"Running": True},
        }
        with (
            patch.object(
                builder, "resolve_reference", return_value=("branch", "commit")
            ),
            patch.object(
                builder, "credentials", return_value=("/host/cert", "/host/key")
            ),
            patch.object(
                builder, "docker_connection", return_value=("docker", {})
            ),
            patch.object(builder, "inspect", return_value=container),
            patch.object(
                builder.subprocess, "check_output", return_value="daemon\n"
            ),
            patch.object(builder.subprocess, "run") as run,
        ):
            with self.assertRaisesRegex(
                RuntimeError, "active Docker exec sessions"
            ):
                builder.build_image("master")
        run.assert_not_called()


class ImageLoggingTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        self.portable = self.root / "portable"
        self.portable.mkdir()
        for name in (
            "build_brave_image.py",
            "create_container.py",
            "Dockerfile",
            ".dockerignore",
        ):
            shutil.copyfile(builder.SUPPORT / name, self.portable / name)
        self.cwd = self.root / "working-directory"
        self.cwd.mkdir()
        self.environment = dict(os.environ)
        for name in builder.AGENT_VARIABLES:
            self.environment.pop(name, None)

    def run_build(self, agent_value, status=0):
        harness = '''import importlib.util, subprocess, sys
spec = importlib.util.spec_from_file_location("image_builder", sys.argv[1])
builder = importlib.util.module_from_spec(spec)
spec.loader.exec_module(builder)
status = int(sys.argv[2])
def build_image(*args, **kwargs):
    print("python stdout")
    print("python stderr", file=sys.stderr)
    subprocess.run([sys.executable, "-c",
                    "import os; "
                    "os.write(1, b'child stdout' + bytes([10])); "
                    "os.write(2, b'child stderr' + bytes([10]))"], check=True)
    if status:
        raise subprocess.CalledProcessError(status, ["fake-build"])
builder.build_image = build_image
sys.argv = ["build_brave_image.py", "master"]
sys.exit(builder.main())
'''
        return subprocess.run(
            [
                sys.executable,
                "-I",
                "-c",
                harness,
                str(self.portable / "build_brave_image.py"),
                str(status),
            ],
            cwd=self.cwd,
            env={**self.environment, "CODEX_CI": agent_value},
            text=True,
            capture_output=True,
            check=False,
        )

    def test_agent_logs_python_and_child_output_in_cwd_and_preserves_status(
        self,
    ):
        for status, expected in ((0, 0), (7, 7), (-15, 143)):
            with self.subTest(status=status):
                result = self.run_build("1", status)
                self.assertEqual(result.returncode, expected)
                lines = result.stdout.splitlines()
                self.assertEqual(len(lines), 2)
                self.assertTrue(lines[0].startswith("Log: "))
                self.assertEqual(lines[1], f"Exit code: {expected}")
                self.assertEqual(result.stderr, "")
                path = Path(lines[0][len("Log: ") :])
                self.assertEqual(path.parent.resolve(), self.cwd.resolve())
                output = path.read_text(encoding="utf-8")
                for marker in (
                    "python stdout",
                    "python stderr",
                    "child stdout",
                    "child stderr",
                    f"Exit code: {expected}",
                ):
                    self.assertIn(marker, output)
                if status:
                    self.assertIn("Error:", output)

    def test_non_agent_streams_output_without_creating_a_log(self):
        for agent_value in ("", "0", "false", "no"):
            with self.subTest(agent_value=agent_value):
                result = self.run_build(agent_value, 7)
                self.assertEqual(result.returncode, 7)
                self.assertIn("python stdout", result.stdout)
                self.assertIn("child stdout", result.stdout)
                self.assertIn("python stderr", result.stderr)
                self.assertIn("child stderr", result.stderr)
                self.assertIn("Error:", result.stderr)
                self.assertEqual(list(self.cwd.iterdir()), [])

    def test_help_does_not_create_an_agent_log(self):
        subprocess.run(
            [
                sys.executable,
                "-I",
                str(self.portable / "build_brave_image.py"),
                "--help",
            ],
            cwd=self.cwd,
            env={**self.environment, "CODEX_CI": "1"},
            text=True,
            capture_output=True,
            check=True,
        )
        self.assertEqual(list(self.cwd.iterdir()), [])


if __name__ == "__main__":
    unittest.main()
