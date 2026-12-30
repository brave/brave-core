#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Verify the test wrapper against a stand-in for the emulator service."""

import json
from pathlib import Path
import shutil
import socket
import sys
import tempfile
import threading
import unittest

import android_emulator_test_wrapper as wrapper


class TestWrapperTest(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root)
        self.env_file = self.root / ".env"
        self.listener = socket.socket()
        self.listener.bind(("127.0.0.1", 0))
        self.listener.listen()
        self.addCleanup(self.listener.close)
        port = self.listener.getsockname()[1]
        self.env_file.write_text(
            f"quiet=true\nandroid_emulator_service=127.0.0.1:{port}\n",
            encoding="utf-8",
        )
        self.requests = []
        self.closed = threading.Event()

    def serve(self, response):
        """Answer one request the way the service does, in the background."""

        def answer():
            connection, _ = self.listener.accept()
            with connection:
                with connection.makefile("rb") as stream:
                    self.requests.append(json.loads(stream.readline()))
                connection.sendall(json.dumps(response).encode() + b"\n")
                if not connection.recv(1):
                    self.closed.set()

        thread = threading.Thread(target=answer)
        thread.start()
        self.addCleanup(thread.join, 10)

    def test_runs_the_command_with_the_emulator_and_then_releases_it(self):
        self.serve({"adb_port": 20001})
        output = self.root / "socket"
        status = wrapper.run(
            "android_33_google_apis_x64",
            [
                sys.executable,
                "-c",
                "import os, sys; open(sys.argv[1], 'w').write("
                "os.environ['ADB_SERVER_SOCKET']); sys.exit(7)",
                str(output),
            ],
            env_file=self.env_file,
        )
        self.assertEqual(status, 7)
        self.assertEqual(output.read_text(), "tcp:127.0.0.1:20001")
        self.assertEqual(
            self.requests, [{"config": "android_33_google_apis_x64"}]
        )
        self.assertTrue(self.closed.wait(10))

    def test_reports_the_service_error(self):
        self.serve({"error": "dev has no AVD config missing"})
        with self.assertRaisesRegex(RuntimeError, "no AVD config missing"):
            wrapper.run("missing", ["true"], env_file=self.env_file)

    def test_reports_a_missing_or_stopped_service(self):
        with self.assertRaisesRegex(RuntimeError, "no emulator service"):
            wrapper.run("config", ["true"], env_file=self.root / "missing")
        self.listener.close()
        with self.assertRaisesRegex(RuntimeError, "isn't running"):
            wrapper.run("config", ["true"], env_file=self.env_file)


if __name__ == "__main__":
    unittest.main()
