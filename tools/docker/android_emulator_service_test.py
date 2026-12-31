#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Verify host emulator setup without Docker, downloads, or an emulator."""

import contextlib
import io
from pathlib import Path
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch
import zipfile

import android_emulator_service as android_emulator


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


CONFIG = "android_33_google_apis_x64"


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
        self.sdk_root = self.root / "dev" / CONFIG
        self.sdk_root.mkdir(parents=True)
        (self.sdk_root / "install.json").write_text("{}", encoding="utf-8")
        # The container's config, which differs from the installed one.
        self.enterContext(
            patch.object(
                android_emulator, "container_output", return_value="avd {}"
            )
        )

    def test_failed_reinstalls_keep_the_previous_install(self):
        def fail(*args):
            (args[5] / "partial").write_text("partial", encoding="utf-8")
            raise RuntimeError("copy failed")

        with (
            patch.object(android_emulator, "stage_install", side_effect=fail),
            self.assertRaisesRegex(RuntimeError, "copy failed"),
        ):
            android_emulator.install("docker", {}, "dev", CONFIG)
        self.assertEqual(
            (self.sdk_root / "install.json").read_text(encoding="utf-8"), "{}"
        )
        self.assertEqual(list(self.sdk_root.parent.iterdir()), [self.sdk_root])


class ContainAvdPathsTest(unittest.TestCase):
    BOT_ROOT = "/b/s/w/ir/cache/builder/src/.android_emulator/test"

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        self.sdk_root = self.root / "staging"
        self.location = self.root / "final"
        self.avd = self.sdk_root / "avd" / "test.avd"
        (self.avd / "snapshots" / "default_boot").mkdir(parents=True)
        (self.avd / "config.ini").write_text(
            "image.sysdir.1 = system-images/android-33/google_apis/x86_64/\n",
            encoding="utf-8",
        )
        (self.avd / "snapshots" / "default_boot" / "hardware.ini").write_text(
            f"android.sdk.root = {self.BOT_ROOT}\n"
            f"kernel.path = {self.BOT_ROOT}/system-images/kernel-ranchu\n"
            f"disk.dataPartition.path = {self.BOT_ROOT}/avd/../avd/test.avd/"
            "userdata-qemu.img\n",
            encoding="utf-8",
        )
        # qemu-img info for disk images without backing files.
        qemu_img = self.sdk_root / "emulator" / "qemu-img"
        qemu_img.parent.mkdir()
        qemu_img.write_text("#!/bin/sh\necho '{}'\n", encoding="utf-8")
        qemu_img.chmod(0o755)
        (self.avd / "userdata-qemu.img.qcow2").write_text("", encoding="utf-8")

    def contain(self):
        android_emulator.contain_avd_paths(self.sdk_root, self.location)

    def test_moves_paths_from_the_making_machine_into_the_install(self):
        self.contain()
        values = android_emulator.read_properties(
            self.avd / "snapshots" / "default_boot" / "hardware.ini"
        )
        self.assertEqual(values["android.sdk.root"], str(self.location))
        self.assertEqual(
            values["kernel.path"],
            f"{self.location}/system-images/kernel-ranchu",
        )

    def test_rejects_paths_outside_the_install(self):
        for value in ("/etc/passwd", "../../outside", "avd/../../outside"):
            with self.subTest(value=value):
                (self.avd / "config.ini").write_text(
                    f"hw.sdCard.path = {value}\n", encoding="utf-8"
                )
                with self.assertRaisesRegex(
                    RuntimeError, "outside the install"
                ):
                    self.contain()

    def test_rejects_disk_images_backed_by_outside_files(self):
        (self.sdk_root / "emulator" / "qemu-img").write_text(
            "#!/bin/sh\necho '{\"backing-filename\": \"/etc/passwd\"}'\n",
            encoding="utf-8",
        )
        with self.assertRaisesRegex(RuntimeError, "backed by a file outside"):
            self.contain()


class SetEnvTest(unittest.TestCase):
    def set_env(self, contents, value="host.docker.internal:20000"):
        with tempfile.TemporaryDirectory() as temp:
            env = Path(temp) / ".env"
            env.write_text(contents, encoding="utf-8")
            subprocess.run(
                [
                    sys.executable,
                    "-c",
                    android_emulator.SET_ENV,
                    str(env),
                    android_emulator.ENV_KEY,
                    value,
                ],
                check=True,
            )
            return env.read_text(encoding="utf-8")

    def test_replaces_the_address_and_keeps_other_lines(self):
        self.assertEqual(
            self.set_env(
                "use_remoteexec=true\n"
                "android_emulator_service=host.docker.internal:30000\n"
                "quiet=true\n"
                "android_emulator_service=stale:1\n"
            ),
            "use_remoteexec=true\n"
            "android_emulator_service=host.docker.internal:20000\n"
            "quiet=true\n",
        )

    def test_adds_the_address_when_missing(self):
        self.assertEqual(
            self.set_env("use_remoteexec=true\n"),
            "use_remoteexec=true\n"
            "android_emulator_service=host.docker.internal:20000\n",
        )


class WatcherTest(unittest.TestCase):
    def test_kills_the_children_when_the_service_is_killed(self):
        sleeper = [sys.executable, "-c", "import time; time.sleep(60)"]
        # Starts the watcher as its child, as the service does.
        service = (
            "import os, subprocess, sys, time\n"
            "subprocess.Popen([sys.executable, '-c', sys.argv[1], "
            "str(os.getpid()), sys.argv[2]])\n"
            "time.sleep(60)\n"
        )
        with subprocess.Popen(sleeper, start_new_session=True) as child:
            with subprocess.Popen(
                [
                    sys.executable,
                    "-c",
                    service,
                    android_emulator.WATCHER,
                    str(child.pid),
                ]
            ) as watched:
                time.sleep(1)
                watched.kill()
            self.assertEqual(child.wait(timeout=10), -signal.SIGKILL)


class FetchTest(unittest.TestCase):
    def test_script_runs_in_a_container_without_its_neighbors(self):
        with (
            tempfile.TemporaryDirectory() as temp,
            open(android_emulator.__file__, "rb") as script,
        ):
            result = subprocess.run(
                [sys.executable, "-I", "-", "fetch", "--help"],
                cwd=temp,
                stdin=script,
                capture_output=True,
                text=True,
                check=False,
            )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_finds_each_pinned_emulator_once(self):
        with tempfile.TemporaryDirectory() as temp:
            emulator = (
                '  package_name: "chromium/third_party/android_sdk/public/'
                'emulator/linux-amd64"\n'
            )
            for name, version in (("a", "v1"), ("b", "v1"), ("c", "v2")):
                (Path(temp) / f"{name}.textpb").write_text(
                    "emulator_package {\n"
                    f"{emulator}"
                    "  # 36.4.9 (Stable)\n"
                    f'  version: "{version}"\n'
                    '  dest_path: "emulator"\n'
                    "}\n"
                    "system_image_package {\n"
                    '  package_name: "chromium/system-images/x86_64"\n'
                    '  version: "image"\n'
                    "}\n",
                    encoding="utf-8",
                )
            package = emulator.split('"')[1]
            self.assertEqual(
                android_emulator.pinned_emulators(temp),
                [(package, "v1"), (package, "v2")],
            )


class ParseArgsTest(unittest.TestCase):
    def test_rejects_container_names_that_are_paths(self):
        for name in ("..", "dev/../other", "/tmp/dev", ""):
            with (
                self.subTest(name=name),
                self.assertRaises(SystemExit),
                contextlib.redirect_stderr(io.StringIO()),
            ):
                android_emulator.parse_args(["serve", "--name", name])
        args = android_emulator.parse_args(["serve", "--name", "brave-dev.1"])
        self.assertEqual(args.name, "brave-dev.1")


if __name__ == "__main__":
    unittest.main()
