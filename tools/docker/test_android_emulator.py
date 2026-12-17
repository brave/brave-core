# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Verify host emulator setup without Docker, downloads, or an emulator."""

import contextlib
import io
from pathlib import Path
import stat
import sys
import tempfile
import unittest
import zipfile

import android_emulator


class HostPlatformTest(unittest.TestCase):
    def test_x86_64_linux_and_macos_hosts_run_x86_images(self):
        for system, machine, os_name in (
            ("Linux", "x86_64", "linux"),
            ("Darwin", "x86_64", "darwin"),
        ):
            self.assertEqual(
                android_emulator.host_platform(system, machine),
                (os_name, "x64"),
            )
        android_emulator.check_abi("x86_64", "x64")
        android_emulator.check_abi("x86", "x64")

    def test_arm_and_windows_hosts_are_rejected(self):
        for system, machine in (
            ("Darwin", "arm64"),
            ("Linux", "aarch64"),
            ("Windows", "AMD64"),
        ):
            with self.assertRaises(RuntimeError):
                android_emulator.host_platform(system, machine)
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


if __name__ == "__main__":
    unittest.main()
