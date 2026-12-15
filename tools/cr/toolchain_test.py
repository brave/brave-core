#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests for the `toolchain` module.

Layers:

* Pure helpers -- `RustToolchain._commit_title`,
  `XcodeToolchain._provenance_comment`, and `get_assigned_value`.

* Detection / attribution -- `Toolchain.was_updated`, the unified
  `Toolchain.find_culprit`, `RustToolchain.is_published`, and `Toolchain.check`,
  driven against a `FakeChromiumRepo`.

* Recovery -- `ensure_published` across all three toolchains: `is_published`
  decides whether CI has to build.

* Repin -- `RustToolchain.repin` and `XcodeToolchain.repin` end-to-end against a
  `FakeChromiumRepo` with the commit-msg hook installed (builders faked, so no
  network), validating the file rewrite *and* the `tags=toolchain` /
  `culprit=<hash>` commit.

* CI delegation -- `Toolchain.trigger` fans out to `ci.jenkins.JenkinsCi` with
  the toolchain's frozen job URLs.
"""

from __future__ import annotations

import stat
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

import toolchain
from test.fake_chromium_repo import FakeChromiumRepo
from versioning import Version

# Source of the commit-msg hook, run from the fake brave repo so the
# `tags` / `culprit` env wiring is exercised exactly as in production.
HOOK_SOURCE: Path = Path(__file__).resolve().parent / 'alias' / 'commit-msg.py'

# The Chromium tag the repin/detection tests resolve against.
CHROMIUM_TAG = '150.0.7850.1'

# ---------------------------------------------------------------------------
# Pure helpers.
# ---------------------------------------------------------------------------

SAMPLE_INSTALLER = """\
# Installer module.

extra_deps = {
    'src/other-dep': {
        'bucket': 'https://example.invalid/other/',
        'objects': [
            {
                'object_name': 'other.tar.xz',
                'sha256sum': 'othersha',
                'condition': 'host_os == "linux"',
            },
        ],
    },
    'src/third_party/rust-toolchain': {
        'bucket': 'https://example.invalid/rust-toolchain-aux/',
        'condition': 'not rust_force_head_revision',
        'objects': [
            {
                'object_name': 'old-linux-x64-1.tar.xz',
                'sha256sum': 'oldlinuxsha',
                'size_bytes': 1,
                'overlayed_on': 'Linux_x64/old-upstream.tar.xz',
                'condition': 'host_os == "linux"',
            },
            {
                'object_name': 'old-mac-arm64-1.tar.xz',
                'sha256sum': 'oldmacarmsha',
                'size_bytes': 1,
                'overlayed_on': 'Mac_arm64/old-upstream.tar.xz',
                'condition': 'host_os == "mac" and host_cpu == "arm64"',
            },
            {
                'object_name': 'old-win-1.tar.xz',
                'sha256sum': 'oldwinsha',
                'size_bytes': 1,
                'overlayed_on': 'Win/old-upstream.tar.xz',
                'condition': 'host_os == "win"',
            },
        ],
    },
}

OTHER_CONSTANT = 1
"""


class GetAssignedValueTest(unittest.TestCase):
    """Tests for `toolchain.get_assigned_value`."""

    def test_reads_quoted_value(self):
        self.assertEqual(
            toolchain.get_assigned_value(
                "RUST_REVISION = 'abc'", 'RUST_REVISION'
            ),
            'abc',
        )

    def test_reads_indented_gn_value(self):
        # mac_sdk.gni nests its assignments; the reader tolerates indentation.
        self.assertEqual(
            toolchain.get_assigned_value(
                '  mac_sdk_official_version = "26.5"',
                'mac_sdk_official_version',
            ),
            '26.5',
        )

    def test_reads_a_value_wrapped_in_parentheses(self):
        for name, contents in (
            ('one literal', "RUST_REVISION = (\n    'abc'\n)\n"),
            (
                'joined literals',
                "RUST_REVISION = (\n    'a'\n    'bc'  # x\n)\n",
            ),
            ('inline', "RUST_REVISION = ('abc')\n"),
            ('after others', "A = 1\nRUST_REVISION = (\n    'abc'\n)\nB = 2\n"),
        ):
            with self.subTest(name):
                self.assertEqual(
                    toolchain.get_assigned_value(contents, 'RUST_REVISION'),
                    'abc',
                )

    def test_ignores_what_is_not_an_assignment_of_the_key(self):
        for name, contents in (
            ('a comment', "# RUST_REVISION = 'abc'\n"),
            ('a comparison', "if RUST_REVISION == 'abc':\n  pass\n"),
            ('another key', "OTHER_RUST_REVISION = 'abc'\n"),
            ('a different name', "RUST_REVISION_X = 'abc'\n"),
            ('a diff line', "+RUST_REVISION = 'abc'\n"),
            ('a wrapped number', "RUST_REVISION = (\n    1\n)\n"),
        ):
            with self.subTest(name):
                self.assertIsNone(
                    toolchain.get_assigned_value(contents, 'RUST_REVISION')
                )

    def test_drops_a_trailing_comment(self):
        self.assertEqual(
            toolchain.get_assigned_value("X = 'a'  # why 'b'\n", 'X'), 'a'
        )


class CommitTitleTest(unittest.TestCase):
    """Tests for `RustToolchain._commit_title`."""

    @staticmethod
    def _objects(object_name: str) -> list[dict]:
        return [{'object_name': object_name}]

    def test_title_uses_upstream_rust_sub_revision(self):
        name = (
            'linux-x64-rust-toolchain-'
            '4c4205163abcbd08948b3efab796c543ba1ea687-2-'
            'llvmorg-23-init-10931-g20b6ec66-1.tar.xz'
        )
        title = toolchain.RustToolchain._commit_title(self._objects(name))
        self.assertEqual(
            title,
            'Rust/WASM toolchain (4c4205163abc-2, '
            'llvmorg-23-init-10931-g20b6ec66, sub 2)',
        )

    def test_unparseable_name_falls_back_to_stem(self):
        title = toolchain.RustToolchain._commit_title(
            self._objects('linux-x64-rust-toolchain-2.tar.xz')
        )
        self.assertEqual(
            title, 'Rust/WASM toolchain linux-x64-rust-toolchain-2'
        )


# Provenance-comment fixtures (shared with the xcode repin test).
FAKE_INDEX = {
    'url': (
        'https://example.invalid/xcode-hermetic-toolchain/'
        'xcode-hermetic-toolchain-26.5-25F70.tar.gz'
    ),
    'sha256sum': 'b' * 64,
    'size_bytes': 883762569,
    'xcode_version': '26.5',
    'xcode_build': '17F42',
    'metal_build': '17E188',
    'chromium_tag': CHROMIUM_TAG,
}


class ProvenanceCommentTest(unittest.TestCase):
    """Tests for `XcodeToolchain._provenance_comment`."""

    SDK_INFO = toolchain.build_xcode_toolchain.MacSdkInfo(
        sdk_version='26.5', product_build_version='25F70'
    )

    def test_records_xcode_sdk_and_metal(self):
        comment = toolchain.XcodeToolchain._provenance_comment(
            self.SDK_INFO, FAKE_INDEX
        )
        lines = comment.splitlines()
        self.assertTrue(all(line.startswith('# ') for line in lines))
        self.assertTrue(all(len(line) <= 79 for line in lines))
        prose = ' '.join(line[2:] for line in lines)
        self.assertEqual(
            prose,
            'This contains binaries from Xcode 26.5 (17F42) along with '
            'the macOS 26.5 SDK (25F70) and the Metal toolchain (17E188).',
        )

    def test_missing_metal_build_falls_back_to_unknown(self):
        comment = toolchain.XcodeToolchain._provenance_comment(
            self.SDK_INFO, {**FAKE_INDEX, 'metal_build': None}
        )
        self.assertIn('Metal toolchain (unknown)', comment.replace('\n# ', ' '))


# ---------------------------------------------------------------------------
# CI delegation.
# ---------------------------------------------------------------------------


class TriggerTest(unittest.TestCase):
    """`Toolchain.trigger` fans out to `JenkinsCi` with the frozen URLs."""

    def _trigger(self, target, **properties):
        launcher = MagicMock()
        with patch('toolchain.JenkinsCi.from_config', return_value=launcher):
            target.trigger(Version(CHROMIUM_TAG), watch=True, **properties)
        return launcher

    def test_rust_codifies_properties_and_no_build_param(self):
        spec = toolchain.RustToolchain().spec
        self.assertIsNone(spec.build_param)
        self.assertEqual(spec.properties, ('brave_subrevision', 'chromium_ref'))

    def test_rust_triggers_three_jobs_with_properties_payload(self):
        rust = toolchain.RustToolchain()
        launcher = self._trigger(rust, brave_subrevision=7)
        launcher.trigger.assert_called_once()
        args, kwargs = launcher.trigger.call_args
        self.assertEqual(args[0], rust.spec.job_urls)
        self.assertEqual(len(args[0]), 3)
        # Rust has no build parameter; the tag rides in the PROPERTIES payload,
        # with `chromium_ref` filled from the triggered version as a
        # fully-qualified tag ref.
        self.assertEqual(kwargs['params'], {})
        self.assertEqual(
            kwargs['properties'],
            {
                'brave_subrevision': 7,
                'chromium_ref': f'refs/tags/{CHROMIUM_TAG}',
            },
        )

    def test_rust_defaults_its_brave_subrevision(self):
        # `brave_subrevision` is not derivable from the version, but a build
        # nobody has made is always the first one -- which is what lets
        # `ensure_published` trigger without supplying it.
        rust = toolchain.RustToolchain()
        launcher = self._trigger(rust)
        _, kwargs = launcher.trigger.call_args
        self.assertEqual(
            kwargs['properties'],
            {
                'brave_subrevision': toolchain.FIRST_BRAVE_SUBREVISION,
                'chromium_ref': f'refs/tags/{CHROMIUM_TAG}',
            },
        )

    def test_rust_rejects_undeclared_properties(self):
        launcher = MagicMock()
        with patch('toolchain.JenkinsCi.from_config', return_value=launcher):
            with self.assertRaises(toolchain.InvalidInputException):
                toolchain.RustToolchain().trigger(
                    Version(CHROMIUM_TAG), not_a_field=1
                )
        launcher.trigger.assert_not_called()

    def test_xcode_codifies_properties_and_no_build_param(self):
        spec = toolchain.XcodeToolchain().spec
        self.assertIsNone(spec.build_param)
        self.assertEqual(spec.properties, ('chromium_ref',))

    def test_xcode_triggers_single_job_with_properties_payload(self):
        xcode = toolchain.XcodeToolchain()
        launcher = self._trigger(xcode)
        args, kwargs = launcher.trigger.call_args
        self.assertEqual(args[0], xcode.spec.job_urls)
        self.assertEqual(len(args[0]), 1)
        # Like Windows and Rust, Xcode has no build parameter; the tag rides
        # in the PROPERTIES payload instead, filled from the triggered
        # version as a fully-qualified `chromium_ref`.
        self.assertEqual(kwargs['params'], {})
        self.assertEqual(
            kwargs['properties'], {'chromium_ref': f'refs/tags/{CHROMIUM_TAG}'}
        )

    def test_xcode_rejects_unexpected_extra_properties(self):
        launcher = MagicMock()
        with patch('toolchain.JenkinsCi.from_config', return_value=launcher):
            with self.assertRaises(toolchain.InvalidInputException):
                toolchain.XcodeToolchain().trigger(
                    Version(CHROMIUM_TAG), brave_subrevision=1
                )
        launcher.trigger.assert_not_called()

    def test_windows_codifies_properties_and_no_build_param(self):
        spec = toolchain.WindowsToolchain().spec
        self.assertIsNone(spec.build_param)
        self.assertEqual(spec.properties, ('chromium_ref',))

    def test_windows_triggers_single_job_with_properties_payload(self):
        windows = toolchain.WindowsToolchain()
        launcher = self._trigger(windows)
        args, kwargs = launcher.trigger.call_args
        self.assertEqual(args[0], windows.spec.job_urls)
        self.assertEqual(len(args[0]), 1)
        # Like Rust, Windows has no build parameter; the tag rides in the
        # PROPERTIES payload instead, filled from the triggered version under
        # the same fully-qualified `chromium_ref` Rust uses.
        self.assertEqual(kwargs['params'], {})
        self.assertEqual(
            kwargs['properties'], {'chromium_ref': f'refs/tags/{CHROMIUM_TAG}'}
        )


# ---------------------------------------------------------------------------
# Detection, attribution, and repin against a fake Chromium repo.
# ---------------------------------------------------------------------------


class _FakeRepoTest(unittest.TestCase):
    """Base fixture: a `FakeChromiumRepo` on a `cr150` branch with the hook."""

    def setUp(self):
        self.repo = FakeChromiumRepo()
        self.repo.setup()
        self.addCleanup(self.repo.cleanup)
        self.repo._run_git_command(['checkout', '-b', 'cr150'], self.repo.brave)
        # The hook links culprits through Chromium's origin.
        self.repo._run_git_command(
            [
                'remote',
                'add',
                'origin',
                'https://chromium.googlesource.com/chromium/src.git',
            ],
            self.repo.chromium,
        )
        self._install_commit_msg_hook()

    def _install_commit_msg_hook(self) -> None:
        hooks_dir = self.repo.brave / '.git' / 'hooks'
        hooks_dir.mkdir(exist_ok=True)
        dest = hooks_dir / 'commit-msg'
        if dest.exists() or dest.is_symlink():
            dest.unlink()
        # A shim, as `git cr install-hook` writes on Windows: the hook imports
        # its `tools/cr` neighbours through its own path, which a copy loses.
        dest.write_text(
            f'#!/bin/sh\nexec python3 "{HOOK_SOURCE.as_posix()}" "$@"\n',
            encoding='utf-8',
            newline='\n',
        )
        dest.chmod(
            dest.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH
        )

    def _brave_head(self) -> str:
        return self.repo._run_git_command(
            ['rev-parse', 'HEAD'], self.repo.brave
        )

    def _last_brave_message(self) -> str:
        return self.repo._run_git_command(
            ['log', '-1', '--format=%B'], self.repo.brave
        )


class RustRepinTest(_FakeRepoTest):
    """End-to-end `RustToolchain.repin` against a `FakeChromiumRepo`."""

    INSTALLER = 'EXTRA_DEPS'

    # Matches the revision constants `_seed_rust_revision_bump` writes, via
    # `RustToolchain._upstream_stem`.
    UPSTREAM_STEM = 'rust-toolchain-abc123def-2-llvmorg-23-init-10931-g20b6ec66'
    BRAVE_SUBREVISION = 1

    @staticmethod
    def _fake_extra_dep(upstream_stem: str, brave_subrevision: int) -> dict:
        """A deterministic stand-in for
        `build_rust_toolchain.rust_toolchain_extra_dep`: derives a fake
        `sha256sum`/`size_bytes` per platform from its object name, so each
        platform's values are distinguishable without any network access."""
        build_rust_toolchain = toolchain.build_rust_toolchain
        objects = []
        for (
            platform_prefix,
            condition,
        ) in build_rust_toolchain.SUPPORTED_PLATFORM_CONDITIONS.items():
            object_name = (
                f'{platform_prefix}-{upstream_stem}-{brave_subrevision}.tar.xz'
            )
            host_os = build_rust_toolchain.PLATFORM_PREFIX_TO_CHROMIUM_HOST_OS[
                platform_prefix
            ]
            objects.append(
                {
                    'object_name': object_name,
                    'sha256sum': f'sha-{object_name}',
                    'size_bytes': len(object_name),
                    'overlayed_on': f'{host_os}/{upstream_stem}.tar.xz',
                    'condition': condition,
                }
            )
        return {
            build_rust_toolchain.RUST_TOOLCHAIN_DEP_PATH: {
                'bucket': f'{build_rust_toolchain.TOOLCHAIN_BUCKET_URL}/',
                'condition': build_rust_toolchain.RUST_TOOLCHAIN_DEP_CONDITION,
                'objects': objects,
            }
        }

    def setUp(self):
        super().setUp()
        self.rust = toolchain.RustToolchain()
        self._seed_installer()
        patcher = patch.object(
            toolchain.build_rust_toolchain,
            'rust_toolchain_extra_dep',
            side_effect=self._fake_extra_dep,
        )
        self.fetch = patcher.start()
        self.addCleanup(patcher.stop)

    def _seed_installer(self, content: str = SAMPLE_INSTALLER) -> None:
        path = self.repo.brave / self.INSTALLER
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding='utf-8', newline='')
        self.repo._run_git_command(['add', str(path)], self.repo.brave)
        self.repo._run_git_command(
            ['commit', '--no-verify', '-m', 'Seed installer'], self.repo.brave
        )

    def _seed_rust_revision_bump(self) -> str:
        """Seed a Chromium commit introducing the Rust/Clang revision constants
        and tag it as `CHROMIUM_TAG`, returning its hash (what the unified
        `find_culprit` pickaxe should attribute the update to)."""
        self.repo.write_and_stage_file(
            'tools/rust/update_rust.py',
            "RUST_REVISION = 'abc123def'\nRUST_SUB_REVISION = 2\n",
            self.repo.chromium,
        )
        self.repo.write_and_stage_file(
            'tools/clang/scripts/update.py',
            "CLANG_REVISION = 'llvmorg-23-init-10931-g20b6ec66'\n",
            self.repo.chromium,
        )
        culprit = self.repo.commit(
            'Roll clang+rust revision', self.repo.chromium
        )
        self.repo._run_git_command(['tag', CHROMIUM_TAG], self.repo.chromium)
        return culprit

    def _installer_text(self) -> str:
        return (self.repo.brave / self.INSTALLER).read_bytes().decode('utf-8')

    def _repin(self, culprit: str | None) -> None:
        self.rust.repin(
            Version(CHROMIUM_TAG),
            culprit=culprit,
            brave_subrevision=self.BRAVE_SUBREVISION,
        )

    def test_updates_and_commits_with_auto_culprit(self):
        culprit = self._seed_rust_revision_bump()

        self._repin(culprit=None)

        text = self._installer_text()
        linux_name = f'linux-x64-{self.UPSTREAM_STEM}-1.tar.xz'
        win_name = f'win-{self.UPSTREAM_STEM}-1.tar.xz'
        self.assertIn(linux_name, text)
        self.assertIn(win_name, text)
        self.assertIn(f'sha-{linux_name}', text)
        self.assertIn(f'sha-{win_name}', text)
        self.assertNotIn('old-linux-x64-1.tar.xz', text)
        # The overlay base is repinned alongside the archive itself.
        self.assertIn(f'Linux_x64/{self.UPSTREAM_STEM}.tar.xz', text)
        self.assertIn(f'Win/{self.UPSTREAM_STEM}.tar.xz', text)
        self.assertNotIn('old-upstream.tar.xz', text)
        # Every platform's object is read from its sibling index in one call.
        self.fetch.assert_called_once_with(
            self.UPSTREAM_STEM, self.BRAVE_SUBREVISION
        )
        # Everything setdep does not touch survives byte for byte.
        self.assertIn("'src/other-dep'", text)
        self.assertIn('OTHER_CONSTANT = 1', text)

        message = self._last_brave_message()
        subject = message.splitlines()[0]
        self.assertIn('[cr150]', subject)
        self.assertIn('[toolchain]', subject)
        self.assertIn('Rust/WASM toolchain', subject)
        self.assertIn(
            f'https://chromium.googlesource.com/chromium/src/+/{culprit}',
            message,
        )
        self.assertIn('Roll clang+rust revision', message)

    def test_explicit_culprit_overrides_autodetect(self):
        autodetect = self._seed_rust_revision_bump()
        self.repo.write_and_stage_file(
            'docs/unrelated.txt', 'noise\n', self.repo.chromium
        )
        culprit = self.repo.commit(
            'Unrelated chromium change', self.repo.chromium
        )

        self._repin(culprit=culprit)

        message = self._last_brave_message()
        self.assertIn(
            f'https://chromium.googlesource.com/chromium/src/+/{culprit}',
            message,
        )
        self.assertIn('Unrelated chromium change', message)
        self.assertNotIn(autodetect, message)

    def test_idempotent_second_run_does_not_commit(self):
        self._seed_rust_revision_bump()

        self._repin(culprit=None)
        head_after_first = self._brave_head()

        self._repin(culprit=None)
        self.assertEqual(self._brave_head(), head_after_first)

    def test_staged_files_block_the_update(self):
        self.repo.write_and_stage_file('staged.txt', 'wip\n', self.repo.brave)
        with self.assertRaises(toolchain.InvalidInputException):
            self._repin(culprit='deadbeef')

    def test_fetch_failure_raises(self):
        self._seed_rust_revision_bump()
        self.fetch.side_effect = RuntimeError('boom')
        with self.assertRaises(toolchain.BadOutcomeException):
            self._repin(culprit=None)


# Fixtures for the xcode repin test.
HERMETIC_XCODE_SCRIPT_INITIAL = """\
# Sample header.

MAC_BINARIES_HASH = 'oldhash'
MAC_BINARIES_SIZE = 999

# This contains binaries from Xcode 26.4 (17E202) along with the macOS 26.4 SDK
# (25E251) and the Metal toolchain (17E150).
MAC_SDK_OFFICIAL_VERSION = '26.4'
MAC_SDK_OFFICIAL_BUILD_VERSION = '25E251'
XCODE_TOOLCHAIN_DOWNLOAD_URL = (
    'https://example.invalid/xcode-hermetic-toolchain/xcode-hermetic-toolchain-'
    f'{MAC_SDK_OFFICIAL_VERSION}-{MAC_SDK_OFFICIAL_BUILD_VERSION}.tar.gz')

# The toolchain will not be downloaded if the minimum OS version is not met. 19
# is the Darwin major version number for macOS 10.15. Xcode 26.4 17E202 only
# runs on macOS 26.1 and newer, but some bots are still running older OS
# versions. macOS 10.15.4, the OS minimum through Xcode 12.4, still seems to
# work.
MAC_MINIMUM_OS_VERSION = [19, 4]
"""

# The shape a formatter gives the long hash in the real script.
HERMETIC_XCODE_SCRIPT_WRAPPED_HASH = HERMETIC_XCODE_SCRIPT_INITIAL.replace(
    "MAC_BINARIES_HASH = 'oldhash'",
    "MAC_BINARIES_HASH = (\n    'oldhash'\n)",
)

MAC_SDK_GNI_INITIAL = """\
  mac_sdk_official_version = "26.4"
  mac_sdk_official_build_version = "25E236"
"""

MAC_SDK_GNI_BUMPED = """\
  mac_sdk_official_version = "26.5"
  mac_sdk_official_build_version = "25F70"
"""

MAC_TOOLCHAIN_PY = """\
# Upstream header.
MAC_BINARIES_TAG = 'sometag'

# The toolchain will not be downloaded if the minimum OS version is not met. 19
# is the Darwin major version number for macOS 10.15. Xcode 26.5 17F42 only
# runs on macOS 26.3 and newer, but some bots are still running older OS
# versions. macOS 10.15.4, the OS minimum through Xcode 12.4, still seems to
# work.
MAC_MINIMUM_OS_VERSION = [20, 0]

OTHER_CONSTANT = 1
"""


class XcodeRepinTest(_FakeRepoTest):
    """End-to-end `XcodeToolchain.repin` against a `FakeChromiumRepo`."""

    def setUp(self):
        super().setUp()
        self.xcode = toolchain.XcodeToolchain()
        self._seed_hermetic_xcode_script()
        patcher = patch.object(
            toolchain.build_xcode_toolchain,
            'fetch_published_index',
            return_value=FAKE_INDEX,
        )
        self.fetch_index = patcher.start()
        self.addCleanup(patcher.stop)

    def _seed_hermetic_xcode_script(
        self, content: str = HERMETIC_XCODE_SCRIPT_INITIAL
    ) -> None:
        script_path = self.repo.brave / self.xcode.spec.script
        script_path.parent.mkdir(parents=True, exist_ok=True)
        script_path.write_text(content, encoding='utf-8', newline='')
        self.repo._run_git_command(['add', str(script_path)], self.repo.brave)
        self.repo._run_git_command(
            ['commit', '--no-verify', '-m', 'Seed hermetic xcode script'],
            self.repo.brave,
        )

    def _seed_mac_sdk_bump(
        self, mac_toolchain_py: str = MAC_TOOLCHAIN_PY
    ) -> str:
        gni = self.repo.chromium / 'build' / 'config' / 'mac' / 'mac_sdk.gni'
        gni.parent.mkdir(parents=True, exist_ok=True)
        gni.write_text(MAC_SDK_GNI_INITIAL, encoding='utf-8', newline='')
        self.repo._run_git_command(['add', str(gni)], self.repo.chromium)
        self.repo._run_git_command(
            ['commit', '-m', 'mac: initial SDK pin'], self.repo.chromium
        )

        gni.write_text(MAC_SDK_GNI_BUMPED, encoding='utf-8', newline='')
        tc = self.repo.chromium / 'build' / 'mac_toolchain.py'
        tc.write_text(mac_toolchain_py, encoding='utf-8', newline='')
        self.repo._run_git_command(
            ['add', str(gni), str(tc)], self.repo.chromium
        )
        culprit = self.repo.commit(
            'mac: Switch to SDK 26.5', self.repo.chromium
        )
        self.repo._run_git_command(['tag', CHROMIUM_TAG], self.repo.chromium)
        return culprit

    def _read_hermetic_xcode_script(self) -> str:
        return (self.repo.brave / self.xcode.spec.script).read_text(
            encoding='utf-8'
        )

    def test_constants_rewritten_and_committed(self):
        culprit = self._seed_mac_sdk_bump()

        self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)

        script = self._read_hermetic_xcode_script()
        self.assertIn(
            f"MAC_BINARIES_HASH = '{FAKE_INDEX['sha256sum']}'", script
        )
        self.assertIn(f"MAC_BINARIES_SIZE = {FAKE_INDEX['size_bytes']}", script)
        self.assertIn("MAC_SDK_OFFICIAL_VERSION = '26.5'", script)
        self.assertIn("MAC_SDK_OFFICIAL_BUILD_VERSION = '25F70'", script)
        self.assertNotIn("'oldhash'", script)
        self.assertNotIn('MAC_BINARIES_SIZE = 999', script)
        sdk_info = toolchain.build_xcode_toolchain.MacSdkInfo(
            sdk_version='26.5', product_build_version='25F70'
        )
        self.assertIn(
            toolchain.XcodeToolchain._provenance_comment(sdk_info, FAKE_INDEX),
            script,
        )
        self.assertIn('MAC_MINIMUM_OS_VERSION = [20, 0]', script)
        self.assertIn('runs on macOS 26.3 and newer', script)
        self.assertNotIn('MAC_MINIMUM_OS_VERSION = [19, 4]', script)
        self.assertNotIn('OTHER_CONSTANT', script)
        self.assertNotIn('MAC_BINARIES_TAG', script)

        self.assertEqual(self.fetch_index.call_args.args[0], sdk_info)

        message = self._last_brave_message()
        subject = message.splitlines()[0]
        self.assertIn('[cr150]', subject)
        self.assertIn('[toolchain]', subject)
        self.assertIn('Switch to Xcode 26.5 17F42', subject)
        self.assertIn(
            f'https://chromium.googlesource.com/chromium/src/+/{culprit}',
            message,
        )
        self.assertIn('mac: Switch to SDK 26.5', message)

    def test_hash_wrapped_in_parentheses_is_pinned(self):
        self._seed_hermetic_xcode_script(HERMETIC_XCODE_SCRIPT_WRAPPED_HASH)
        self._seed_mac_sdk_bump()

        self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)

        script = self._read_hermetic_xcode_script()
        self.assertIn(
            f"MAC_BINARIES_HASH = (\n    '{FAKE_INDEX['sha256sum']}'\n)",
            script,
        )
        self.assertNotIn('oldhash', script)

    def test_a_constant_the_script_lacks_fails_the_repin(self):
        script = HERMETIC_XCODE_SCRIPT_INITIAL.replace(
            'MAC_BINARIES_SIZE = 999\n', ''
        )
        self._seed_hermetic_xcode_script(script)
        self._seed_mac_sdk_bump()

        with self.assertRaisesRegex(
            toolchain.BadOutcomeException, 'MAC_BINARIES_SIZE'
        ):
            self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)

        self.assertEqual(self._read_hermetic_xcode_script(), script)

    def test_a_script_without_the_minimum_os_block_fails_the_repin(self):
        script = HERMETIC_XCODE_SCRIPT_INITIAL.replace(
            'MAC_MINIMUM_OS_VERSION = [19, 4]\n', ''
        )
        self._seed_hermetic_xcode_script(script)
        self._seed_mac_sdk_bump()

        with self.assertRaisesRegex(
            toolchain.BadOutcomeException, 'MAC_MINIMUM_OS_VERSION'
        ):
            self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)

        self.assertEqual(self._read_hermetic_xcode_script(), script)

    def test_size_taken_from_archive_when_index_lacks_it(self):
        # Indices published before `size_bytes` existed still repin, with the
        # size taken from the archive's `Content-Length`.
        self._seed_mac_sdk_bump()
        self.fetch_index.return_value = {
            k: v for k, v in FAKE_INDEX.items() if k != 'size_bytes'
        }

        with patch('toolchain.requests.head') as head:
            head.return_value = MagicMock(headers={'Content-Length': '4242'})
            self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)

        self.assertEqual(head.call_args.args[0], FAKE_INDEX['url'])
        self.assertIn(
            'MAC_BINARIES_SIZE = 4242', self._read_hermetic_xcode_script()
        )

    def test_missing_size_and_failed_head_raises(self):
        self._seed_mac_sdk_bump()
        self.fetch_index.return_value = {
            k: v for k, v in FAKE_INDEX.items() if k != 'size_bytes'
        }

        with patch(
            'toolchain.requests.head',
            side_effect=toolchain.requests.RequestException('boom'),
        ):
            with self.assertRaises(toolchain.BadOutcomeException):
                self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)

    def test_culprit_override_skips_auto_detection(self):
        autodetect = self._seed_mac_sdk_bump()
        self.repo.write_and_stage_file(
            'docs/unrelated.txt', 'noise\n', self.repo.chromium
        )
        override = self.repo.commit(
            'Unrelated chromium change', self.repo.chromium
        )

        self.xcode.repin(Version(CHROMIUM_TAG), culprit=override)

        message = self._last_brave_message()
        self.assertIn(
            f'https://chromium.googlesource.com/chromium/src/+/{override}',
            message,
        )
        self.assertIn('Unrelated chromium change', message)
        self.assertNotIn(autodetect, message)

    def test_already_pinned_second_run_is_a_no_op(self):
        # Repinning is idempotent: a second run over the same values commits
        # nothing and does not raise, so a lift repinning a recovered toolchain
        # that is already correct can't fail.
        self._seed_mac_sdk_bump()

        self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)
        head_after_first = self._brave_head()

        self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)
        self.assertEqual(self._brave_head(), head_after_first)

    def test_index_fetch_failure_raises(self):
        self._seed_mac_sdk_bump()
        self.fetch_index.side_effect = RuntimeError('index not found')
        head_before = self._brave_head()

        with self.assertRaises(toolchain.BadOutcomeException):
            self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)
        self.assertEqual(self._brave_head(), head_before)

    def test_is_published_true_when_index_resolves(self):
        self._seed_mac_sdk_bump()
        self.assertTrue(self.xcode.is_published(CHROMIUM_TAG))

    def test_is_published_false_when_index_missing(self):
        self._seed_mac_sdk_bump()
        self.fetch_index.side_effect = RuntimeError('index not found')
        self.assertFalse(self.xcode.is_published(CHROMIUM_TAG))

    def test_is_published_false_on_network_error(self):
        # A probe that cannot answer must not take the lift down with it.
        self._seed_mac_sdk_bump()
        self.fetch_index.side_effect = TimeoutError('timed out')
        self.assertFalse(self.xcode.is_published(CHROMIUM_TAG))

    def test_missing_upstream_min_os_block_raises(self):
        self._seed_mac_sdk_bump(
            mac_toolchain_py='# upstream with no min-os block\nFOO = 1\n'
        )
        head_before = self._brave_head()

        with self.assertRaises(toolchain.InvalidInputException):
            self.xcode.repin(Version(CHROMIUM_TAG), culprit=None)
        self.assertEqual(self._brave_head(), head_before)

    def test_staged_files_block_the_update(self):
        self.repo.write_and_stage_file('staged.txt', 'wip\n', self.repo.brave)
        with self.assertRaises(toolchain.InvalidInputException):
            self.xcode.repin(Version(CHROMIUM_TAG), culprit='deadbeef')


# Fixtures for the windows repin test.
CONFIG_TS_INITIAL = """\
if (!this.useBraveHermeticToolchain) {
  env.DEPOT_TOOLS_WIN_TOOLCHAIN = '0'
} else {
  env.USE_BRAVE_HERMETIC_TOOLCHAIN = '1'
  env.DEPOT_TOOLS_WIN_TOOLCHAIN = '1'
  env.GYP_MSVS_HASH_oldhash123a = 'oldhash123a'
  env.DEPOT_TOOLS_WIN_TOOLCHAIN_BASE_URL = `${this.internalDepsUrl}/windows-hermetic-toolchain/`
}
"""

VS_TOOLCHAIN_PY_INITIAL = """\
# VS 2026 18 with 10.0.26100.0 SDK with ARM64 libraries and UWP support.
TOOLCHAIN_HASH = 'oldhash123a'
SDK_VERSION = '10.0.26100.0'

MSVS_VERSIONS = collections.OrderedDict([
    ('2026', '18.0'),  # The VS version in our packaged toolchain.
    ('2022', '17.0'),
])
"""

VS_TOOLCHAIN_PY_BUMPED = """\
# VS 2026 18 with 10.0.28000.2270 SDK with ARM64 libraries and UWP support.
TOOLCHAIN_HASH = '3bfcb536c8'
SDK_VERSION = '10.0.28000.0'

MSVS_VERSIONS = collections.OrderedDict([
    ('2026', '18.0'),  # The VS version in our packaged toolchain.
    ('2022', '17.0'),
])
"""

# Deliberately distinct from the upstream `TOOLCHAIN_HASH` above (`3bfcb536c8`)
# -- that's the whole point of the `GYP_MSVS_HASH_<upstream>` indirection:
# Microsoft's own toolchain build is not always byte-reproducible, so Brave's
# actual published hash can differ from what upstream produced for the same
# pin.
FAKE_WINDOWS_INDEX = {
    'url': (
        'https://example.invalid/windows-hermetic-toolchain/aaaa111122.zip'
    ),
    'sha256sum': 'c' * 64,
    'size_bytes': 123456789,
    'hash': 'aaaa111122',
    'sdk_version': '10.0.28000.0',
    'sdk_version_in_comment': '10.0.28000.2270',
    'upstream_toolchain_hash': '3bfcb536c8',
    'upstream_vs_version': '18.0',
    'installed_vs_version': '18.2.34567.89',
    'installed_vs_display_name': 'Visual Studio Community 2026',
    'chromium_tag': CHROMIUM_TAG,
    'brave_core_commit': 'deadbeef',
}


class WindowsRepinTest(_FakeRepoTest):
    """End-to-end `WindowsToolchain.repin` against a `FakeChromiumRepo`."""

    def setUp(self):
        super().setUp()
        self.windows = toolchain.WindowsToolchain()
        self._seed_config_ts()
        patcher = patch.object(
            toolchain.build_windows_toolchain,
            'fetch_published_index',
            return_value=FAKE_WINDOWS_INDEX,
        )
        self.fetch_index = patcher.start()
        self.addCleanup(patcher.stop)

    def _seed_config_ts(self, content: str = CONFIG_TS_INITIAL) -> None:
        script_path = self.repo.brave / self.windows.spec.script
        script_path.parent.mkdir(parents=True, exist_ok=True)
        script_path.write_text(content, encoding='utf-8', newline='')
        self.repo._run_git_command(['add', str(script_path)], self.repo.brave)
        self.repo._run_git_command(
            ['commit', '--no-verify', '-m', 'Seed config.ts'], self.repo.brave
        )

    def _seed_vs_toolchain_bump(self) -> str:
        vs_toolchain = self.repo.chromium / 'build' / 'vs_toolchain.py'
        vs_toolchain.parent.mkdir(parents=True, exist_ok=True)
        vs_toolchain.write_text(
            VS_TOOLCHAIN_PY_INITIAL, encoding='utf-8', newline=''
        )
        self.repo._run_git_command(
            ['add', str(vs_toolchain)], self.repo.chromium
        )
        self.repo._run_git_command(
            ['commit', '-m', 'win: initial SDK pin'], self.repo.chromium
        )

        vs_toolchain.write_text(
            VS_TOOLCHAIN_PY_BUMPED, encoding='utf-8', newline=''
        )
        self.repo._run_git_command(
            ['add', str(vs_toolchain)], self.repo.chromium
        )
        culprit = self.repo.commit(
            'win: Switch to SDK 10.0.28000.2270', self.repo.chromium
        )
        self.repo._run_git_command(['tag', CHROMIUM_TAG], self.repo.chromium)
        return culprit

    def _read_config_ts(self) -> str:
        return (self.repo.brave / self.windows.spec.script).read_text(
            encoding='utf-8'
        )

    def test_gyp_msvs_hash_rewritten_and_committed(self):
        culprit = self._seed_vs_toolchain_bump()

        self.windows.repin(Version(CHROMIUM_TAG), culprit=None)

        config = self._read_config_ts()
        self.assertIn("env.GYP_MSVS_HASH_3bfcb536c8 = 'aaaa111122'", config)
        self.assertNotIn('GYP_MSVS_HASH_oldhash123a', config)
        # Surrounding, untouched lines survive byte for byte.
        self.assertIn('DEPOT_TOOLS_WIN_TOOLCHAIN_BASE_URL', config)
        self.assertIn('USE_BRAVE_HERMETIC_TOOLCHAIN', config)

        expected_sdk_info = toolchain.build_windows_toolchain.WinSdkInfo(
            sdk_version='10.0.28000.0',
            toolchain_hash='3bfcb536c8',
            sdk_version_in_comment='10.0.28000.2270',
            vs_year='2026',
            vs_version='18.0',
        )
        self.assertEqual(self.fetch_index.call_args.args[0], expected_sdk_info)

        message = self._last_brave_message()
        subject = message.splitlines()[0]
        self.assertIn('[cr150]', subject)
        self.assertIn('[toolchain]', subject)
        self.assertIn('Switch to Windows SDK 10.0.28000.2270', subject)
        self.assertIn(
            f'https://chromium.googlesource.com/chromium/src/+/{culprit}',
            message,
        )
        self.assertIn('win: Switch to SDK 10.0.28000.2270', message)

    def test_culprit_override_skips_auto_detection(self):
        autodetect = self._seed_vs_toolchain_bump()
        self.repo.write_and_stage_file(
            'docs/unrelated.txt', 'noise\n', self.repo.chromium
        )
        override = self.repo.commit(
            'Unrelated chromium change', self.repo.chromium
        )

        self.windows.repin(Version(CHROMIUM_TAG), culprit=override)

        message = self._last_brave_message()
        self.assertIn(
            f'https://chromium.googlesource.com/chromium/src/+/{override}',
            message,
        )
        self.assertIn('Unrelated chromium change', message)
        self.assertNotIn(autodetect, message)

    def test_already_pinned_second_run_is_a_no_op(self):
        # See `XcodeRepinTest.test_already_pinned_second_run_is_a_no_op`.
        self._seed_vs_toolchain_bump()

        self.windows.repin(Version(CHROMIUM_TAG), culprit=None)
        head_after_first = self._brave_head()

        self.windows.repin(Version(CHROMIUM_TAG), culprit=None)
        self.assertEqual(self._brave_head(), head_after_first)

    def test_index_fetch_failure_raises(self):
        self._seed_vs_toolchain_bump()
        self.fetch_index.side_effect = RuntimeError('index not found')
        head_before = self._brave_head()

        with self.assertRaises(toolchain.BadOutcomeException):
            self.windows.repin(Version(CHROMIUM_TAG), culprit=None)
        self.assertEqual(self._brave_head(), head_before)

    def test_is_published_true_when_index_resolves(self):
        self._seed_vs_toolchain_bump()
        self.assertTrue(self.windows.is_published(CHROMIUM_TAG))

    def test_is_published_false_when_index_missing(self):
        self._seed_vs_toolchain_bump()
        self.fetch_index.side_effect = RuntimeError('index not found')
        self.assertFalse(self.windows.is_published(CHROMIUM_TAG))

    def test_is_published_false_on_network_error(self):
        # See `XcodeRepinTest.test_is_published_false_on_network_error`.
        self._seed_vs_toolchain_bump()
        self.fetch_index.side_effect = TimeoutError('timed out')
        self.assertFalse(self.windows.is_published(CHROMIUM_TAG))

    def test_malformed_vs_toolchain_py_raises(self):
        vs_toolchain = self.repo.chromium / 'build' / 'vs_toolchain.py'
        vs_toolchain.parent.mkdir(parents=True, exist_ok=True)
        vs_toolchain.write_text(
            '# nothing useful here\n', encoding='utf-8', newline=''
        )
        self.repo._run_git_command(
            ['add', str(vs_toolchain)], self.repo.chromium
        )
        self.repo.commit('win: malformed', self.repo.chromium)
        self.repo._run_git_command(['tag', CHROMIUM_TAG], self.repo.chromium)
        head_before = self._brave_head()

        with self.assertRaises(toolchain.BadOutcomeException):
            self.windows.repin(Version(CHROMIUM_TAG), culprit=None)
        self.assertEqual(self._brave_head(), head_before)

    def test_missing_gyp_msvs_hash_override_raises(self):
        self._seed_config_ts(content='// no override here\n')
        self._seed_vs_toolchain_bump()
        head_before = self._brave_head()

        with self.assertRaises(toolchain.InvalidInputException):
            self.windows.repin(Version(CHROMIUM_TAG), culprit=None)
        self.assertEqual(self._brave_head(), head_before)

    def test_staged_files_block_the_update(self):
        self.repo.write_and_stage_file('staged.txt', 'wip\n', self.repo.brave)
        with self.assertRaises(toolchain.InvalidInputException):
            self.windows.repin(Version(CHROMIUM_TAG), culprit='deadbeef')


class DetectionTest(_FakeRepoTest):
    """`was_updated`, `find_culprit`, and `check` against a fake repo."""

    def setUp(self):
        super().setUp()
        self.rust = toolchain.RustToolchain()

    def _seed_rust_range(self) -> tuple[str, str]:
        """Two Chromium commits: the base pin and a revision bump tagged as
        `CHROMIUM_TAG`. Returns `(base_ref, bump_culprit)`."""
        self.repo.write_and_stage_file(
            'tools/rust/update_rust.py',
            "RUST_REVISION = 'old'\nRUST_SUB_REVISION = 1\n",
            self.repo.chromium,
        )
        self.repo.write_and_stage_file(
            'tools/clang/scripts/update.py',
            "CLANG_REVISION = 'clang-old'\n",
            self.repo.chromium,
        )
        base = self.repo.commit('Base rust pin', self.repo.chromium)

        self.repo.write_and_stage_file(
            'tools/rust/update_rust.py',
            "RUST_REVISION = 'new'\nRUST_SUB_REVISION = 2\n",
            self.repo.chromium,
        )
        self.repo.write_and_stage_file(
            'tools/clang/scripts/update.py',
            "CLANG_REVISION = 'clang-new'\n",
            self.repo.chromium,
        )
        culprit = self.repo.commit('Roll rust revision', self.repo.chromium)
        self.repo._run_git_command(['tag', CHROMIUM_TAG], self.repo.chromium)
        return base, culprit

    def test_was_updated_true_on_revision_change(self):
        base, _ = self._seed_rust_range()
        self.assertTrue(self.rust.was_updated(base, CHROMIUM_TAG))

    def test_was_updated_false_without_change(self):
        base, _ = self._seed_rust_range()
        # base..base is an empty range: nothing changed.
        self.assertFalse(self.rust.was_updated(base, base))

    def test_was_updated_when_only_a_wrapped_value_changes(self):
        # The diff of a wrapped value has no line with the key on it.
        def pin(revision):
            self.repo.write_and_stage_file(
                'tools/rust/update_rust.py',
                f"RUST_REVISION = (\n    '{revision}'\n)\n",
                self.repo.chromium,
            )
            self.repo.write_and_stage_file(
                'tools/clang/scripts/update.py',
                "CLANG_REVISION = 'clang'\n",
                self.repo.chromium,
            )
            return self.repo.commit(f'Pin {revision}', self.repo.chromium)

        base = pin('old')
        commit = pin('new')

        self.assertTrue(self.rust.was_updated(base, commit))
        self.assertEqual(self.rust._revision(commit), 'new-?-clang')

    def test_was_updated_when_a_constant_appears_or_goes(self):
        self._seed_rust_range()
        self.repo.write_and_stage_file(
            'tools/rust/update_rust.py',
            "RUST_REVISION = 'new'\n",
            self.repo.chromium,
        )
        removed = self.repo.commit('Drop the sub revision', self.repo.chromium)

        self.assertTrue(self.rust.was_updated(CHROMIUM_TAG, removed))

    def test_was_updated_reads_files_missing_at_a_ref_as_unset(self):
        self.repo.write_and_stage_file(
            'tools/clang/scripts/update.py',
            "CLANG_REVISION = 'clang'\n",
            self.repo.chromium,
        )
        base = self.repo.commit('Only the clang pin', self.repo.chromium)
        self.repo.write_and_stage_file(
            'README', 'Unrelated.\n', self.repo.chromium
        )
        unchanged = self.repo.commit('Unrelated change', self.repo.chromium)
        self.repo.write_and_stage_file(
            'tools/rust/update_rust.py',
            "RUST_REVISION = 'new'\n",
            self.repo.chromium,
        )
        added = self.repo.commit('Add the rust pin', self.repo.chromium)

        self.assertFalse(self.rust.was_updated(base, unchanged))
        self.assertTrue(self.rust.was_updated(unchanged, added))
        self.assertEqual(self.rust._revision(base), '?-?-clang')

    def test_find_culprit_pickaxes_a_wrapped_value(self):
        self.repo.write_and_stage_file(
            'tools/rust/update_rust.py',
            "RUST_REVISION = (\n    'old'\n)\n",
            self.repo.chromium,
        )
        self.repo.write_and_stage_file(
            'tools/clang/scripts/update.py',
            "CLANG_REVISION = 'clang'\n",
            self.repo.chromium,
        )
        self.repo.commit('Base pin', self.repo.chromium)
        self.repo.write_and_stage_file(
            'tools/rust/update_rust.py',
            "RUST_REVISION = (\n    'new'\n)\n",
            self.repo.chromium,
        )
        culprit = self.repo.commit('Roll rust', self.repo.chromium)
        self.repo._run_git_command(['tag', CHROMIUM_TAG], self.repo.chromium)

        self.assertEqual(self.rust.find_culprit(CHROMIUM_TAG), culprit)

    def test_find_culprit_pickaxes_the_bump(self):
        _, culprit = self._seed_rust_range()
        self.assertEqual(self.rust.find_culprit(CHROMIUM_TAG), culprit)

    def test_find_culprit_returns_explicit_value(self):
        self._seed_rust_range()
        self.assertEqual(self.rust.find_culprit(CHROMIUM_TAG, 'given'), 'given')

    def test_find_culprit_raises_when_unresolvable(self):
        self._seed_rust_range()
        # No culprit assignment readable -> nothing to pickaxe.
        with patch.object(self.rust, '_culprit_regex', return_value=None):
            with self.assertRaises(toolchain.InvalidInputException):
                self.rust.find_culprit(CHROMIUM_TAG)

    def test_check_reports_advisory_on_change(self):
        base, culprit = self._seed_rust_range()
        advisory = self.rust.check(base, CHROMIUM_TAG)
        self.assertIsNotNone(advisory)
        self.assertIn('Rust toolchain', advisory.description)
        self.assertEqual(advisory.commit_hash, culprit)
        self.assertIn('Roll rust revision', advisory.commit_message)

    def test_check_reports_advisory_even_when_published(self):
        # An already-published artifact is not a reason to stay quiet: the
        # in-tree pin still has to move to it. This is the roll-then-revert
        # case, where the target lands back on a revision an earlier cycle
        # built while the pin sits on the rolled-forward one.
        base, _ = self._seed_rust_range()
        with patch.object(self.rust, 'is_published', return_value=True):
            self.assertIsNotNone(self.rust.check(base, CHROMIUM_TAG))

    def test_check_none_without_change(self):
        base, _ = self._seed_rust_range()
        self.assertIsNone(self.rust.check(base, base))


class IsPublishedTest(unittest.TestCase):
    """`RustToolchain.is_published` probes the S3 archive by HEAD."""

    def setUp(self):
        self.rust = toolchain.RustToolchain()

    def _head(self, status=None, exc=None):
        with patch.object(self.rust, '_revision', return_value='r-s-c'):
            with patch('toolchain.requests.head') as head:
                if exc is not None:
                    head.side_effect = exc
                else:
                    head.return_value = MagicMock(status_code=status)
                return self.rust.is_published(CHROMIUM_TAG), head

    def test_published_when_200(self):
        published, head = self._head(status=200)
        self.assertTrue(published)
        # The probed URL carries the revision triple and the first brave
        # sub-revision suffix.
        self.assertIn('r-s-c-1.tar.xz', head.call_args.args[0])

    def test_not_published_when_404(self):
        published, _ = self._head(status=404)
        self.assertFalse(published)

    def test_not_published_on_request_error(self):
        published, _ = self._head(
            exc=toolchain.requests.RequestException('boom')
        )
        self.assertFalse(published)


class EnsurePublishedTest(unittest.TestCase):
    """`ensure_published` builds only when needed, and never repins.

    One inherited implementation serves every toolchain, so each case runs
    across all three. `is_published` is pinned explicitly throughout: False is
    the plain forward roll (build first), True is the revert onto an
    already-built revision (no CI).
    """

    def setUp(self):
        self.version = Version(CHROMIUM_TAG)
        self.toolchains = (
            toolchain.RustToolchain(),
            toolchain.XcodeToolchain(),
            toolchain.WindowsToolchain(),
        )

    def test_success_triggers_and_watches(self):
        for tc in self.toolchains:
            with (
                self.subTest(toolchain=tc.spec.key),
                patch.object(tc, 'is_published', return_value=False),
                patch.object(tc, 'trigger', return_value=True) as trigger,
                patch.object(tc, 'repin') as repin,
            ):
                self.assertTrue(tc.ensure_published(self.version))
                # No toolchain-specific arguments: `brave_subrevision` reaches
                # the Rust job through the PROPERTIES payload.
                trigger.assert_called_once_with(self.version, watch=True)
                # The repin is left to the lift, after its version commit.
                repin.assert_not_called()

    def test_published_does_not_build(self):
        for tc in self.toolchains:
            with (
                self.subTest(toolchain=tc.spec.key),
                patch.object(tc, 'is_published', return_value=True),
                patch.object(tc, 'trigger') as trigger,
            ):
                self.assertTrue(tc.ensure_published(self.version))
                trigger.assert_not_called()

    def test_failed_build_keeps_advisory(self):
        for tc in self.toolchains:
            with (
                self.subTest(toolchain=tc.spec.key),
                patch.object(tc, 'is_published', return_value=False),
                patch.object(tc, 'trigger', return_value=False),
            ):
                self.assertFalse(tc.ensure_published(self.version))

    def test_missing_credentials_keeps_advisory(self):
        for tc in self.toolchains:
            with (
                self.subTest(toolchain=tc.spec.key),
                patch.object(tc, 'is_published', return_value=False),
                patch.object(
                    tc,
                    'trigger',
                    side_effect=toolchain.InvalidInputException('creds'),
                ),
            ):
                self.assertFalse(tc.ensure_published(self.version))


class PinPythonConstantsTest(unittest.TestCase):
    """`_pin_python_constants`, whatever way the script lays a value out."""

    def _pin(self, source: str, **values) -> str:
        return toolchain._pin_python_constants(source, values, 'script.py')

    def test_pins_a_value_however_it_is_laid_out(self):
        for name, layout in (
            ('one line', "HASH = 'old'\n"),
            ('wrapped', "HASH = (\n    'old'\n)\n"),
            ('spaced', "HASH='old'  # why\n"),
            ('joined strings', "HASH = (\n    'ol'\n    'd'\n)\n"),
        ):
            with self.subTest(name):
                pinned = self._pin(layout, HASH='new')
                self.assertIn("'new'", pinned)
                self.assertNotIn('old', pinned.replace('# why', ''))
                self.assertEqual(
                    pinned.count('('), pinned.count(')'), msg=pinned
                )

    def test_keeps_the_layout_around_the_value(self):
        self.assertEqual(
            self._pin("HASH = (\n    'old'\n)\nSIZE = 1  # bytes\n", SIZE=2),
            "HASH = (\n    'old'\n)\nSIZE = 2  # bytes\n",
        )

    def test_pins_an_int_and_several_values_at_once(self):
        self.assertEqual(
            self._pin("A = 'x'\nB = 1\nC = 'y'\n", A='1', B=22, C='yy'),
            "A = '1'\nB = 22\nC = 'yy'\n",
        )

    def test_text_before_the_value_in_utf8_does_not_shift_it(self):
        self.assertEqual(
            self._pin("# É é ✓\nHASH = 'old'  # ü\n", HASH='new'),
            "# É é ✓\nHASH = 'new'  # ü\n",
        )

    def test_a_constant_that_is_not_a_literal_fails(self):
        for name, source in (
            ('absent', "OTHER = 'x'\n"),
            ('computed', "HASH = make_hash()\n"),
            ('f-string', "HASH = f'{PREFIX}old'\n"),
            ('in a function', "def f():\n    HASH = 'old'\n"),
            ('in a tuple', "HASH, SIZE = 'old', 1\n"),
        ):
            with self.subTest(name):
                with self.assertRaisesRegex(
                    toolchain.BadOutcomeException, 'HASH.*script.py'
                ):
                    self._pin(source, HASH='new')


if __name__ == '__main__':
    unittest.main()
