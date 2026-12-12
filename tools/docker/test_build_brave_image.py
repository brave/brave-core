# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Verify the portable image builder and the Dockerfile's runtime command."""

import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import re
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

    def executable(self, path, status=0):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(f"#!/bin/sh\nexit {status}\n")
        path.chmod(0o755)
        return str(path)

    def test_explicit_executable_is_preferred_over_docker_on_path(self):
        self.executable(self.path_directory / "docker", status=7)
        explicit = self.executable(
            self.root / "custom directory" / "docker-command"
        )
        selected, _ = builder.docker_connection(explicit)
        self.assertEqual(selected, explicit)

    def test_omitted_option_uses_docker_from_path(self):
        expected = self.executable(self.path_directory / "docker")
        selected, _ = builder.docker_connection()
        self.assertEqual(selected, expected)

    def test_invalid_explicit_executable_does_not_fall_back(self):
        self.executable(self.path_directory / "docker")
        with self.assertRaises(RuntimeError):
            builder.docker_binary(str(self.root / "missing"))

    def test_missing_path_command_reports_an_error(self):
        with self.assertRaisesRegex(
            RuntimeError, "not found or is not executable"
        ):
            builder.docker_binary()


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

    def test_builder_runs_with_only_its_documented_support_files(self):
        with tempfile.TemporaryDirectory() as directory:
            for name in (
                "build_brave_image.py",
                "create_container.py",
                "Dockerfile",
                ".dockerignore",
            ):
                shutil.copyfile(builder.SUPPORT / name, Path(directory) / name)
            result = subprocess.run(
                [
                    sys.executable,
                    "-I",
                    str(Path(directory) / "build_brave_image.py"),
                    "--help",
                ],
                text=True,
                capture_output=True,
                check=True,
            )
        self.assertIn("--git-cache-path", result.stdout)

    def test_credential_mounts_follow_image_configuration(self):
        self.assertEqual(
            builder.credential_mounts(self.image(), "/host/cert", "/host/key"),
            [
                "--mount",
                "type=bind,source=/host/cert,"
                "target=/custom/certificate,readonly",
                "--mount",
                "type=bind,source=/host/key,target=/custom/key,readonly",
            ],
        )
        with self.assertRaises(RuntimeError):
            builder.credential_mounts(
                {"Config": {"Env": []}}, "/host/cert", "/host/key"
            )

    def test_failed_compile_retains_container_and_does_not_publish(self):
        container = {"Id": "image-container", "State": {"Running": True}}
        published = []
        removed = []

        def assert_owned():
            name = "brave-image-" + hashlib.sha256(b"master").hexdigest()[:16]
            with self.assertRaisesRegex(RuntimeError, "already running"):
                with builder.image_lock(["docker"], {}, name):
                    self.fail("Image lifecycle ran without exclusive ownership")

        objects = iter([None, self.image(), container])

        def inspect(*_args):
            assert_owned()
            return next(objects)

        def run(command, **_kwargs):
            assert_owned()
            if "/usr/local/bin/brave-build" in command:
                raise subprocess.CalledProcessError(7, command)
            arguments = command[1:]
            while arguments[0] in ("--host", "--context"):
                arguments = arguments[2:]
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
        for name in (
            "CODEX_THREAD_ID",
            "CODEX_SESSION_ID",
            "CODEX_CI",
            "CLAUDECODE",
            "CLAUDE_CODE_REMOTE",
            "CURSOR_AGENT",
            "GEMINI_CLI",
        ):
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
        result = subprocess.run(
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
        for topic in (
            "Requirements:",
            "Builds and image tags:",
            "Credentials and Docker selection:",
            "Failure recovery and output:",
            "Container layout and further builds:",
            "Examples:",
            "BRAVE_RBE_CERT",
            "BRAVE_RBE_KEY",
            "DOCKER_HOST",
            "DOCKER_CONTEXT",
            "--git-cache-path",
        ):
            self.assertIn(topic, result.stdout)
        self.assertEqual(list(self.cwd.iterdir()), [])


class ImageCommandTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        self.dockerfile = (builder.SUPPORT / "Dockerfile").read_text()
        environment = re.search(
            r"^ENV LANG=.*?(?=\n\n)", self.dockerfile, re.M | re.S
        ).group()
        self.environment = dict(
            item.split("=", 1)
            for item in environment[4:].replace("\\\n", "").split()
        )
        for setting in ("RBE_tls_client_auth_cert", "RBE_tls_client_auth_key"):
            credential = self.root / setting
            credential.touch()
            self.environment[setting] = str(credential)
        pnpm = self.root / "pnpm"
        pnpm.write_text(
            "#!/usr/bin/env python3\nimport json, os, sys\n"
            "print(json.dumps({'args': sys.argv[1:], 'cwd': os.getcwd(), "
            "'helper': os.environ['SISO_CREDENTIAL_HELPER']}))\n"
            "sys.exit(int(os.environ.get('TEST_BUILD_EXIT', '0')))\n"
        )
        pnpm.chmod(0o755)
        self.environment = {
            **os.environ,
            **self.environment,
            "PATH": str(self.root) + os.pathsep + os.environ.get("PATH", ""),
        }

    def command(self, *arguments, **overrides):
        script = re.search(
            r"<<'BUILD'[^\n]*\n(.*?)\nBUILD", self.dockerfile, re.S
        ).group(1)
        return subprocess.run(
            ["bash", "-c", script, "brave-build", *arguments],
            cwd=self.root,
            env={**self.environment, **overrides},
            text=True,
            capture_output=True,
            check=False,
        )

    def test_build_command_keeps_args_directory_credentials_and_status(self):
        arguments = ["Static", "--target_os", "win", "-C", "output with spaces"]
        result = self.command(*arguments, TEST_BUILD_EXIT="7")
        self.assertEqual(result.returncode, 7)
        self.assertEqual(
            json.loads(result.stdout),
            {
                "args": ["run", "build", *arguments],
                "cwd": str(self.root.resolve()),
                "helper": "mTLS",
            },
        )

    def test_missing_credential_prevents_compilation(self):
        result = self.command(
            RBE_tls_client_auth_key=str(self.root / "missing-key")
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(result.stdout, "")


if __name__ == "__main__":
    unittest.main()
