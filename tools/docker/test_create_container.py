# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Verify SSH configuration discovery and lifetime credential mounts."""

import contextlib
import io
import json
import os
import shutil
from pathlib import Path
import subprocess
import tempfile
import time
import unittest
from unittest.mock import patch

import create_container as container_tools


@contextlib.contextmanager
def running_agent(socket):
    """Keep an isolated test agent running until its signing check finishes."""
    with subprocess.Popen(
        ["ssh-agent", "-D", "-a", socket],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    ) as process:
        try:
            for _ in range(100):
                if Path(socket).exists():
                    break
                time.sleep(0.01)
            yield
        finally:
            process.terminate()
            process.wait(timeout=5)


class SSHCredentialTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp()).resolve()
        self.addCleanup(shutil.rmtree, self.root)
        self.ssh = self.root / ".ssh"
        self.ssh.mkdir()
        self.key = self.ssh / "github-key"
        self.key.write_text("test fixture")
        self.enterContext(
            patch.object(container_tools.Path, "home", return_value=self.root)
        )

    def test_config_includes_and_home_tokens_are_resolved(self):
        include = self.ssh / "included.conf"
        include.write_text(
            "Host github.com\n  IdentityFile %d/.ssh/github-key\n"
        )
        # OpenSSH rejects group- or world-writable included files, which a
        # permissive umask would otherwise create.
        include.chmod(0o600)
        (self.ssh / "config").write_text(f"Include {include}\n")
        self.assertEqual(container_tools.resolve_ssh_key(), self.key)

    def test_missing_or_ambiguous_config_requires_override(self):
        with self.assertRaisesRegex(RuntimeError, "--ssh-key"):
            container_tools.resolve_ssh_key()
        other = self.ssh / "other-key"
        other.write_text("test fixture")
        (self.ssh / "config").write_text(
            f"Host github.com\n  IdentityFile {self.key}\n"
            f"  IdentityFile {other}\n"
        )
        with self.assertRaisesRegex(RuntimeError, "--ssh-key"):
            container_tools.resolve_ssh_key()

    def test_default_ssh_identities_are_not_guessed(self):
        (self.ssh / "config").write_text("Host github.com\n  User git\n")
        (self.ssh / "id_rsa").write_text("unconfigured key")
        with self.assertRaisesRegex(RuntimeError, "--ssh-key"):
            container_tools.resolve_ssh_key()

    def test_existing_container_cannot_change_key_mount(self):
        known_hosts = self.ssh / "known_hosts"
        known_hosts.write_text("test fixture")
        mounts = [
            {
                "Destination": container_tools.SSH_KEY,
                "Source": str(self.key),
                "RW": False,
            },
            {
                "Destination": "/home/builder/.ssh/known_hosts",
                "Source": str(known_hosts),
                "RW": False,
            },
        ]
        with patch.object(
            container_tools.subprocess,
            "check_output",
            return_value=json.dumps(mounts),
        ):
            container_tools.verify_ssh_mounts(
                ["docker"], "test-container", self.key
            )
            other = self.ssh / "other-key"
            other.write_text("test fixture")
            with self.assertRaisesRegex(
                RuntimeError, "persists for its lifetime"
            ):
                container_tools.verify_ssh_mounts(
                    ["docker"], "test-container", other
                )

    def test_agent_prefers_configured_public_key_and_strips_comments(self):
        (self.ssh / "config").write_text(
            f"Host github.com\n  IdentityFile {self.key}\n"
        )
        Path(str(self.key) + ".pub").write_text(
            "ssh-ed25519 BBBB configured\n", encoding="utf-8"
        )
        self.assertEqual(
            container_tools.agent_identity(
                "ssh-ed25519 AAAA first\nssh-ed25519 BBBB second\n"
            ),
            "ssh-ed25519 BBBB",
        )
        self.assertIsNone(
            container_tools.agent_identity("ssh-ed25519 AAAA first\n")
        )

    def test_agent_matches_configured_key_without_private_key_file(self):
        agent_only = self.ssh / "agent-only-key"
        (self.ssh / "config").write_text(
            f"Host github.com\n  IdentityFile {self.key}\n"
            f"  IdentityFile {agent_only}\n"
        )
        Path(str(agent_only) + ".pub").write_text(
            "ssh-ed25519 BBBB agent-only\n", encoding="utf-8"
        )
        self.assertEqual(
            container_tools.agent_identity(
                "ssh-ed25519 AAAA first\nssh-ed25519 BBBB second\n"
            ),
            "ssh-ed25519 BBBB",
        )

    def test_agent_without_config_uses_first_public_identity(self):
        self.assertEqual(
            container_tools.agent_identity(
                "ssh-ed25519 AAAA first\nssh-ed25519 BBBB second\n"
            ),
            "ssh-ed25519 AAAA",
        )
        self.assertIsNone(
            container_tools.agent_identity("The agent has no identities.\n")
        )

    def check_signing(self, agent=False):
        signing_key = self.root / "signing-key"
        subprocess.run(
            [
                "ssh-keygen",
                "-q",
                "-t",
                "ed25519",
                "-N",
                "",
                "-f",
                str(signing_key),
            ],
            check=True,
        )
        environment = dict(
            os.environ,
            GIT_CONFIG_GLOBAL=str(self.root / "gitconfig"),
            GIT_CONFIG_NOSYSTEM="1",
        )
        if agent:
            socket = str(self.root / "agent.sock")
            self.enterContext(running_agent(socket))
            environment["SSH_AUTH_SOCK"] = socket
            subprocess.run(
                ["ssh-add", str(signing_key)],
                env=environment,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                check=True,
            )
            signing_key.rename(self.root / "unmounted-private-key")
            self.enterContext(
                patch.object(container_tools, "SSH_AGENT", socket)
            )
            self.enterContext(
                patch.object(
                    container_tools,
                    "SSH_AGENT_KEY",
                    str(self.root / "agent.pub"),
                )
            )
        real_run = subprocess.run

        def docker_run(command, **kwargs):
            return real_run(
                command[command.index("bash") :],
                check=kwargs.pop("check", True),
                **kwargs,
            )

        with (
            patch.object(container_tools, "SSH_KEY", str(signing_key)),
            patch.object(
                container_tools.subprocess, "run", side_effect=docker_run
            ),
        ):
            container_tools.configure_ssh(
                ["test-docker"],
                "test-container",
                env=environment,
                agent_key=signing_key.with_suffix(".pub").read_text()
                if agent
                else None,
                identity=("Signing Test", "signing-test"),
            )
        repo = self.root / "repository"
        subprocess.run(
            ["git", "init", "-q", str(repo)], check=True, env=environment
        )
        subprocess.run(
            [
                "git",
                "-C",
                str(repo),
                "commit",
                "--allow-empty",
                "-qm",
                "Signing check",
            ],
            check=True,
            env=environment,
        )
        signers = self.root / "allowed-signers"
        signers.write_text(
            "signing-test " + signing_key.with_suffix(".pub").read_text()
        )
        result = subprocess.run(
            [
                "git",
                "-C",
                str(repo),
                "-c",
                f"gpg.ssh.allowedSignersFile={signers}",
                "verify-commit",
                "HEAD",
            ],
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=environment,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Good", result.stderr)
        author = subprocess.run(
            ["git", "-C", str(repo), "log", "-1", "--format=%an <%ae>"],
            text=True,
            stdout=subprocess.PIPE,
            env=environment,
            check=True,
        )
        self.assertEqual(author.stdout.strip(), "Signing Test <signing-test>")

    def test_direct_key_enables_verifiable_commit_signing(self):
        self.check_signing()

    def test_forwarded_agent_signs_without_mounted_private_key(self):
        self.check_signing(agent=True)

    def test_git_identity_is_read_from_host(self):
        environment = dict(
            os.environ,
            GIT_CONFIG_GLOBAL=str(self.root / "gitconfig"),
            GIT_CONFIG_NOSYSTEM="1",
        )
        self.enterContext(patch.dict(os.environ, environment, clear=True))
        self.enterContext(contextlib.chdir(self.root))
        with self.assertRaisesRegex(RuntimeError, "user.name is not set"):
            container_tools.git_identity()
        for key, value in (
            ("user.name", "Host User"),
            ("user.email", "host@example.com"),
        ):
            subprocess.run(
                ["git", "config", "--global", key, value], check=True
            )
        self.assertEqual(
            container_tools.git_identity(), ("Host User", "host@example.com")
        )


class FakeAgentDocker:
    """Emulate the Docker commands that probe SSH agent sockets."""

    def __init__(self, agents):
        # Maps each available socket to its `ssh-add -L` output, or to an
        # exception raised when its probe starts.
        self.agents = agents
        self.probes = {}
        self.created = 0

    def __call__(self, command, **_kwargs):
        verb = command[1]
        if verb == "create":
            mount = command[command.index("--mount") + 1]
            source = dict(
                part.split("=", 1) for part in mount.split(",") if "=" in part
            )["source"]
            if source not in self.agents:
                return subprocess.CompletedProcess(
                    command, 1, "", "missing socket"
                )
            self.created += 1
            identifier = f"probe-{self.created}"
            self.probes[identifier] = source
            return subprocess.CompletedProcess(
                command, 0, identifier + "\n", ""
            )
        if verb == "start":
            agent = self.agents[self.probes[command[-1]]]
            if isinstance(agent, BaseException):
                raise agent
            if not agent:
                return subprocess.CompletedProcess(
                    command, 1, "", "The agent has no identities."
                )
            return subprocess.CompletedProcess(command, 0, agent, "")
        if verb == "rm":
            del self.probes[command[-1]]
            return subprocess.CompletedProcess(command, 0)
        raise AssertionError(f"Unexpected Docker command: {command}")


class AgentDetectionTests(unittest.TestCase):
    def setUp(self):
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root)
        self.enterContext(
            patch.object(container_tools.Path, "home", return_value=root)
        )
        self.enterContext(contextlib.redirect_stderr(io.StringIO()))

    def find_agent(self, agents, platform):
        docker = FakeAgentDocker(agents)
        with (
            patch.object(container_tools.sys, "platform", platform),
            patch.object(container_tools.subprocess, "run", side_effect=docker),
        ):
            result = container_tools.find_ssh_agent(
                "docker", {"SSH_AUTH_SOCK": "/host/agent"}, {"Id": "image"}
            )
        self.assertEqual(docker.probes, {})
        return result

    def test_unavailable_bridge_tries_environment_socket(self):
        self.assertEqual(
            self.find_agent(
                {"/host/agent": "ssh-ed25519 AAAA comment\n"}, "darwin"
            ),
            ("/host/agent", "ssh-ed25519 AAAA"),
        )

    def test_empty_or_unresponsive_agents_are_skipped_and_probes_removed(self):
        for agent in ("", subprocess.TimeoutExpired(["docker", "start"], 15)):
            with self.subTest(agent=agent):
                self.assertIsNone(
                    self.find_agent({"/host/agent": agent}, "linux")
                )


class ContainerCreationTests(unittest.TestCase):
    def setUp(self):
        self.toolchain = self.enterContext(
            patch.object(container_tools, "configure_toolchain")
        )
        self.cipd = self.enterContext(
            patch.object(container_tools, "copy_cipd_metadata")
        )
        self.image = {
            "Id": "image-id",
            "Config": {
                "Env": [
                    "RBE_tls_client_auth_cert=/run/cert",
                    "RBE_tls_client_auth_key=/run/key",
                ]
            },
        }
        self.environment = {"DOCKER_HOST": "ssh://docker-host"}
        self.key = Path("/fixture/github-key")
        self.hosts = Path("/fixture/known_hosts")
        self.enterContext(
            patch.object(
                container_tools,
                "credentials",
                return_value=("/fixture/cert", "/fixture/key"),
            )
        )
        self.resolve = self.enterContext(
            patch.object(
                container_tools, "resolve_ssh_key", return_value=self.key
            )
        )
        self.files = self.enterContext(
            patch.object(
                container_tools,
                "host_ssh_files",
                return_value={
                    container_tools.SSH_KEY: self.key,
                    "/home/builder/.ssh/known_hosts": self.hosts,
                },
            )
        )
        self.enterContext(
            patch.object(
                container_tools, "host_known_hosts", return_value=self.hosts
            )
        )
        self.agent = self.enterContext(
            patch.object(container_tools, "find_ssh_agent", return_value=None)
        )
        self.configure = self.enterContext(
            patch.object(container_tools, "configure_ssh")
        )
        self.identity = ("Host User", "host@example.com")
        self.git_identity = self.enterContext(
            patch.object(
                container_tools, "git_identity", return_value=self.identity
            )
        )
        self.run = self.enterContext(
            patch.object(
                container_tools.subprocess,
                "run",
                return_value=subprocess.CompletedProcess([], 0),
            )
        )

    def test_new_container_copies_cipd_metadata(self):
        container_tools.create_container(
            "docker", self.environment, "development", self.image, self.key
        )
        self.cipd.assert_called_once_with(
            ["docker"], "development", env=self.environment
        )

    def test_agent_mode_does_not_mount_private_key(self):
        self.agent.return_value = ("/fixture/agent.sock", "ssh-ed25519 AAAA")
        container_tools.create_container(
            "docker", self.environment, "development", self.image
        )
        self.assertFalse(
            any(
                f"target={container_tools.SSH_KEY}," in argument
                for call in self.run.call_args_list
                for argument in call.args[0]
            )
        )

    def test_missing_git_identity_stops_before_creation(self):
        self.git_identity.side_effect = RuntimeError("user.email is not set")
        with self.assertRaisesRegex(RuntimeError, "user.email"):
            container_tools.create_container(
                "docker", self.environment, "development", self.image, self.key
            )
        self.run.assert_not_called()
        self.configure.assert_not_called()

    def test_missing_ssh_file_stops_before_creation(self):
        self.files.side_effect = RuntimeError("missing SSH file")
        with self.assertRaisesRegex(RuntimeError, "missing SSH file"):
            container_tools.create_container(
                "docker", self.environment, "development", self.image, self.key
            )
        self.run.assert_not_called()
        self.configure.assert_not_called()

    def test_creation_failure_does_not_start_or_remove_container(self):
        self.run.side_effect = subprocess.CalledProcessError(
            7, ["docker", "create"]
        )
        with self.assertRaises(subprocess.CalledProcessError):
            container_tools.create_container(
                "docker", self.environment, "development", self.image, self.key
            )
        self.run.assert_called_once()
        self.configure.assert_not_called()

    def test_start_failure_retains_created_container_without_ssh_setup(self):
        self.run.side_effect = [
            subprocess.CompletedProcess([], 0),
            subprocess.CalledProcessError(9, ["docker", "start"]),
        ]
        with self.assertRaises(subprocess.CalledProcessError):
            container_tools.create_container(
                "docker", self.environment, "development", self.image, self.key
            )
        self.assertEqual(
            [call.args[0][1] for call in self.run.call_args_list],
            ["create", "start"],
        )
        self.configure.assert_not_called()
        self.cipd.assert_not_called()

    def test_running_and_paused_containers_are_not_restarted(self):
        container_tools.start_container(
            "docker", self.environment, "development", running=True
        )
        with self.assertRaisesRegex(RuntimeError, "paused"):
            container_tools.start_container(
                "docker", self.environment, "development", paused=True
            )
        self.run.assert_not_called()


class CipdMetadataTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp()).resolve()
        self.addCleanup(shutil.rmtree, self.root)
        self.enterContext(
            patch.object(
                container_tools,
                "CIPD_DIRECTORIES",
                (
                    str(self.root / ".cipd"),
                    str(self.root / "depot_tools/*/.cipd"),
                    str(self.root / "missing/.cipd"),
                ),
            )
        )

    def copy(self):
        """Run the container command locally instead of through Docker."""
        run = subprocess.run
        with patch.object(
            container_tools.subprocess,
            "run",
            side_effect=lambda command, check, **kwargs: run(
                command[3:], check=check, **kwargs
            ),
        ) as docker:
            container_tools.copy_cipd_metadata(
                ["docker"], "development", env={}
            )
        command = docker.call_args.args[0]
        self.assertEqual(command[:4], ["docker", "exec", "development", "bash"])

    def package(self, cipd):
        pkgs = cipd / "pkgs/0"
        (pkgs / "instance").mkdir(parents=True)
        (pkgs / "instance/tool").write_text("tool")
        (pkgs / "_current").symlink_to("instance")
        return cipd / "pkgs"

    def assert_package(self, pkgs):
        self.assertEqual((pkgs / "0/_current/tool").read_text(), "tool")
        self.assertEqual(os.readlink(pkgs / "0/_current"), "instance")
        self.assertFalse(pkgs.with_name("pkgs.copyup").exists())
        self.assertFalse(pkgs.with_name("pkgs.partial").exists())

    def test_copies_every_matching_root_including_hidden_directories(self):
        roots = [
            self.package(self.root / ".cipd"),
            self.package(self.root / "depot_tools/.cipd_bin/.cipd"),
            self.package(self.root / "depot_tools/bootstrap-3_bin/.cipd"),
        ]
        self.copy()
        for pkgs in roots:
            self.assert_package(pkgs)

    def test_resumes_after_original_metadata_was_removed(self):
        pkgs = self.package(self.root / ".cipd")
        pkgs.rename(pkgs.with_name("pkgs.copyup"))
        self.copy()
        self.assert_package(pkgs)

    def test_discards_incomplete_copy(self):
        pkgs = self.package(self.root / ".cipd")
        (pkgs.with_name("pkgs.partial") / "stale").mkdir(parents=True)
        self.copy()
        self.assert_package(pkgs)
        self.assertFalse((pkgs / "stale").exists())


class ContainerCommandLineTests(unittest.TestCase):
    def setUp(self):
        self.create = None

    def run_main(self, objects):
        self.enterContext(
            patch.object(
                container_tools,
                "docker_connection",
                return_value=("docker", {}),
            )
        )
        self.enterContext(
            patch.object(container_tools, "inspect", side_effect=objects)
        )
        self.create = self.enterContext(
            patch.object(container_tools, "create_container")
        )
        self.enterContext(contextlib.redirect_stderr(io.StringIO()))
        self.enterContext(contextlib.redirect_stdout(io.StringIO()))
        self.enterContext(
            patch.object(
                container_tools.sys,
                "argv",
                [
                    "create_container.py",
                    "--image",
                    "explicit-image",
                    "--name",
                    "development",
                ],
            )
        )
        return container_tools.main()

    def test_existing_container_is_retained(self):
        self.assertEqual(self.run_main([{"Id": "existing"}]), 1)
        self.create.assert_not_called()

    def test_missing_image_does_not_create_or_build(self):
        self.assertEqual(self.run_main([None, None]), 1)
        self.create.assert_not_called()

    def test_existing_container_cipd_metadata_is_copied_without_creation(self):
        with (
            patch.object(
                container_tools,
                "docker_connection",
                return_value=("docker", {}),
            ),
            patch.object(container_tools, "copy_cipd_metadata") as copy,
            patch.object(container_tools, "create_container") as create,
            patch.object(
                container_tools.sys,
                "argv",
                [
                    "create_container.py",
                    "--copy-cipd-metadata",
                    "--name",
                    "development",
                ],
            ),
        ):
            self.assertEqual(container_tools.main(), 0)
        copy.assert_called_once_with(["docker"], "development", env={})
        create.assert_not_called()

    def test_help_requires_no_docker_or_credentials(self):
        with (
            patch.object(container_tools, "docker_connection") as connect,
            contextlib.redirect_stdout(io.StringIO()),
            self.assertRaises(SystemExit) as result,
        ):
            container_tools.parse_args(["--help"])
        self.assertEqual(result.exception.code, 0)
        connect.assert_not_called()


if __name__ == "__main__":
    unittest.main()
