#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Verify host emulator setup without Docker, downloads, or an emulator."""

import contextlib
import io
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import MagicMock, patch
import zipfile

import android_emulator


class HostPlatformTest(unittest.TestCase):
    def test_arm_hosts_and_images_are_rejected(self):
        with self.assertRaises(RuntimeError):
            android_emulator.host_platform("Darwin", "arm64")
        with self.assertRaises(RuntimeError):
            android_emulator.check_abi("arm64-v8a", "x64")


class ExtractZipTest(unittest.TestCase):
    def test_keeps_executable_bits_and_symlinks(self):
        with tempfile.TemporaryDirectory() as temp:
            archive = Path(temp) / "emulator.zip"
            with zipfile.ZipFile(archive, "w") as contents:
                binary = zipfile.ZipInfo("emulator/emulator")
                binary.external_attr = (stat.S_IFREG | 0o755) << 16
                contents.writestr(binary, "#!/bin/sh\n")
                link = zipfile.ZipInfo("emulator/lib/libc.so")
                link.external_attr = (stat.S_IFLNK | 0o777) << 16
                contents.writestr(link, "libc.so.1")
                contents.writestr("emulator/lib/libc.so.1", "library")
            output = Path(temp) / "out"
            android_emulator.extract_zip(archive, output)

            self.assertTrue(
                (output / "emulator/emulator").stat().st_mode & 0o100
            )
            self.assertEqual(
                (output / "emulator/lib/libc.so").read_text(encoding="utf-8"),
                "library",
            )
            self.assertTrue((output / "emulator/lib/libc.so").is_symlink())

    def test_rejects_paths_and_links_outside_the_destination(self):
        with tempfile.TemporaryDirectory() as temp:
            for name, mode, data in (
                ("../escape", stat.S_IFREG | 0o644, "x"),
                ("emulator/link", stat.S_IFLNK | 0o777, "../../escape"),
            ):
                archive = Path(temp) / "bad.zip"
                with zipfile.ZipFile(archive, "w") as contents:
                    info = zipfile.ZipInfo(name)
                    info.external_attr = mode << 16
                    contents.writestr(info, data)
                with self.assertRaises(RuntimeError):
                    android_emulator.extract_zip(archive, Path(temp) / "out")
            self.assertFalse((Path(temp) / "escape").exists())


class PrepareAvdTest(unittest.TestCase):
    def make_install(self, root):
        avd_dir = root / "avd" / "test_avd.avd"
        (avd_dir / "snapshots" / "default_boot").mkdir(parents=True)
        sysdir = (
            root / "system-images" / "android-33" / "google_apis" / "x86_64"
        )
        sysdir.mkdir(parents=True)
        (sysdir / "system.img").write_text("system", encoding="utf-8")
        (root / "avd" / "test_avd.ini").write_text(
            "avd.ini.encoding = UTF-8\n"
            "path = /b/s/w/ir/cache/src/.android_emulator/test/avd/"
            "test_avd.avd\n"
            "target = android-33\n",
            encoding="utf-8",
        )
        (avd_dir / "config.ini").write_text(
            "hw.sdCard.path = /b/s/w/old/cr-sdcard.img\n"
            "image.sysdir.1 = system-images/android-33/google_apis/x86_64/\n",
            encoding="utf-8",
        )
        (avd_dir / "snapshots" / "default_boot" / "hardware.ini").write_text(
            "hw.sdCard.path = /b/s/w/old/cr-sdcard.img\n", encoding="utf-8"
        )
        (avd_dir / android_emulator.SDCARD_NAME).write_text(
            "sdcard", encoding="utf-8"
        )
        (avd_dir / "system.img.qcow2").write_text("overlay", encoding="utf-8")
        readonly = avd_dir / "userdata.img"
        readonly.write_text("data", encoding="utf-8")
        readonly.chmod(0o444)
        return avd_dir

    def test_points_the_avd_at_its_new_location(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            avd_dir = self.make_install(root)
            rebased = root / "rebased"
            qemu_img = root / "qemu-img"
            qemu_img.write_text(
                f'#!{sys.executable}\nimport sys\n'
                f"open({str(rebased)!r}, 'w')"
                '.write("\\n".join(sys.argv[1:]))\n',
                encoding="utf-8",
            )
            qemu_img.chmod(0o755)

            android_emulator.prepare_avd(root, qemu_img=qemu_img)

            read = android_emulator.read_properties
            self.assertEqual(
                read(root / "avd" / "test_avd.ini")["path"], str(avd_dir)
            )
            sdcard = str(avd_dir / android_emulator.SDCARD_NAME)
            self.assertEqual(
                read(avd_dir / "config.ini")["hw.sdCard.path"], sdcard
            )
            self.assertEqual(
                read(avd_dir / "snapshots/default_boot/hardware.ini")[
                    "hw.sdCard.path"
                ],
                sdcard,
            )
            self.assertTrue((avd_dir / "userdata.img").stat().st_mode & 0o200)
            arguments = rebased.read_text(encoding="utf-8").splitlines()
            backing = arguments[arguments.index("-b") + 1]
            self.assertEqual(
                (avd_dir / backing).resolve(),
                (
                    root
                    / "system-images/android-33/google_apis/x86_64/system.img"
                ).resolve(),
            )
            self.assertEqual(arguments[-1], str(avd_dir / "system.img.qcow2"))

    def test_staged_configs_point_at_the_final_location(self):
        with tempfile.TemporaryDirectory() as temp:
            staging = Path(temp) / "staging"
            final = Path(temp) / "final"
            self.make_install(staging)
            qemu_img = Path(temp) / "qemu-img"
            qemu_img.write_text("#!/bin/sh\n", encoding="utf-8")
            qemu_img.chmod(0o755)

            android_emulator.prepare_avd(
                staging, qemu_img=qemu_img, location=final
            )

            read = android_emulator.read_properties
            final_avd = final / "avd" / "test_avd.avd"
            self.assertEqual(
                read(staging / "avd" / "test_avd.ini")["path"], str(final_avd)
            )
            self.assertEqual(
                read(staging / "avd" / "test_avd.avd" / "config.ini")[
                    "hw.sdCard.path"
                ],
                str(final_avd / android_emulator.SDCARD_NAME),
            )


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        self.enterContext(
            patch.dict(
                android_emulator.os.environ,
                {"BRAVE_ANDROID_EMULATOR_DIR": str(self.root)},
            )
        )
        self.sdk_root = self.root / android_emulator.DEFAULT_CONFIG
        self.sdk_root.mkdir()
        (self.sdk_root / "install.json").write_text("old", encoding="utf-8")
        self.args = android_emulator.parse_args(["install", "--name", "dev"])

    def leftovers(self):
        return [path for path in self.root.iterdir() if path != self.sdk_root]

    def test_refuses_while_the_config_is_running(self):
        android_emulator.save_instances(
            {
                "5040": {
                    "config": android_emulator.DEFAULT_CONFIG,
                    "serial": "emulator-6004",
                    "server_pid": os.getpid(),
                    "emulator_pid": os.getpid(),
                }
            }
        )
        with (
            patch.object(android_emulator, "stage_install") as stage,
            self.assertRaisesRegex(RuntimeError, "stop them"),
        ):
            android_emulator.install(self.args)
        stage.assert_not_called()
        self.assertEqual(
            (self.sdk_root / "install.json").read_text(encoding="utf-8"), "old"
        )

    def test_failed_reinstalls_keep_the_previous_install(self):
        def fail(_args, staging):
            (staging / "partial").write_text("partial", encoding="utf-8")
            raise RuntimeError("copy failed")

        with (
            patch.object(android_emulator, "stage_install", side_effect=fail),
            self.assertRaisesRegex(RuntimeError, "copy failed"),
        ):
            android_emulator.install(self.args)
        self.assertEqual(
            (self.sdk_root / "install.json").read_text(encoding="utf-8"), "old"
        )
        self.assertEqual(self.leftovers(), [])

    def test_reinstalls_replace_the_previous_install(self):
        def stage(_args, staging):
            (staging / "install.json").write_text("new", encoding="utf-8")

        with patch.object(android_emulator, "stage_install", side_effect=stage):
            android_emulator.install(self.args)
        self.assertEqual(
            (self.sdk_root / "install.json").read_text(encoding="utf-8"), "new"
        )
        self.assertEqual(self.leftovers(), [])


class HostAddressTest(unittest.TestCase):
    ROUTES = (
        "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\n"
        "eth0\t000011AC\t00000000\t0001\t0\t0\t0\t0000FFFF\n"
        "eth0\t00000000\t010011AC\t0003\t0\t0\t0\t00000000\n"
    )

    def test_prefers_host_docker_internal(self):
        self.assertEqual(
            android_emulator.host_address(
                "0.250.250.254   host.docker.internal\n", self.ROUTES
            ),
            "host.docker.internal",
        )

    def test_falls_back_to_the_default_gateway(self):
        self.assertEqual(
            android_emulator.host_address("", self.ROUTES), "172.17.0.1"
        )


class ParseArgsTest(unittest.TestCase):
    def test_rejects_console_ports_other_adb_servers_scan(self):
        for port in ("5554", "6005"):
            with (
                self.assertRaises(SystemExit),
                contextlib.redirect_stderr(io.StringIO()),
            ):
                android_emulator.parse_args(["start", "--console-port", port])
        args = android_emulator.parse_args(["start", "--console-port", "6006"])
        self.assertEqual(args.console_port, 6006)

    def test_rejects_config_names_that_are_paths(self):
        for config in ("../outside", "/tmp/avd", "name;true", ""):
            with (
                self.assertRaises(SystemExit),
                contextlib.redirect_stderr(io.StringIO()),
            ):
                android_emulator.parse_args(["--config", config, "status"])
        args = android_emulator.parse_args(
            ["--config", "android_34_google_apis_x64", "status"]
        )
        self.assertEqual(args.config, "android_34_google_apis_x64")


class AdbTimeoutTest(unittest.TestCase):
    def test_timeouts_fail_checked_commands_only(self):
        timeout = subprocess.TimeoutExpired(["adb"], 1)
        with patch.object(
            android_emulator.subprocess, "run", side_effect=timeout
        ):
            self.assertEqual(
                android_emulator.adb(5040, "devices", check=False, timeout=1),
                "",
            )
            with self.assertRaisesRegex(RuntimeError, "timed out"):
                android_emulator.adb(5040, "wait-for-device", timeout=1)

    def test_expired_deadlines_stop_startup(self):
        with self.assertRaisesRegex(RuntimeError, "--boot-timeout"):
            android_emulator.remaining(time.monotonic() - 1)
        self.assertGreater(android_emulator.remaining(time.monotonic() + 60), 0)


class StartTest(unittest.TestCase):
    def test_stops_when_the_adb_server_cant_take_its_port(self):
        with tempfile.TemporaryDirectory() as temp:
            sdk_root = Path(temp) / android_emulator.DEFAULT_CONFIG
            sdk_root.mkdir()
            (sdk_root / "install.json").write_text(
                '{"gpu_mode": "swiftshader_indirect"}', encoding="utf-8"
            )
            server = MagicMock(pid=1234)
            server.poll.return_value = 1
            accel_check = subprocess.CompletedProcess([], 0, "", "")
            with (
                patch.dict(
                    android_emulator.os.environ,
                    {"BRAVE_ANDROID_EMULATOR_DIR": temp},
                ),
                patch.object(
                    android_emulator.subprocess, "run", return_value=accel_check
                ),
                patch.object(
                    android_emulator.subprocess, "Popen", return_value=server
                ) as popen,
                patch.object(android_emulator, "avd_name", return_value="avd"),
                patch.object(android_emulator.time, "sleep"),
            ):
                args = android_emulator.parse_args(["start"])
                with self.assertRaisesRegex(RuntimeError, "another process"):
                    android_emulator.start(args)
                # The emulator never starts, and nothing is left registered.
                self.assertEqual(popen.call_count, 1)
                self.assertEqual(android_emulator.load_instances(), {})


if __name__ == "__main__":
    unittest.main()
