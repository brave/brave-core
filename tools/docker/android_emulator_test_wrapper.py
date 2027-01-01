#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Run a command in a development container with an Android emulator.

Asks the container's emulator service on the host, which
android_emulator_service.py runs, to start an emulator for an AVD config from
tools/android/avd/proto. Then runs the command with ADB_SERVER_SOCKET pointing
at the emulator's adb server, and stops the emulator when the command exits:

  python3 /usr/local/lib/brave-docker/android_emulator_test_wrapper.py \\
    --config android_33_google_apis_x64 -- \\
    pnpm run test brave_unit_tests Static --target_os=android \\
    --target_arch=x64 --manual_android_test_device

The service sets its address as android_emulator_service in
/workspace/src/brave/.env. Starting the container copies this script to
/usr/local/lib/brave-docker from the host's tooling.
"""

import argparse
import json
import os
import socket
import subprocess
import sys

ENV_FILE = "/workspace/src/brave/.env"
ENV_KEY = "android_emulator_service"


def service_address(env_file):
    """Return the service's host:port from a .env file, or None."""
    if not os.path.exists(env_file):
        return None
    with open(env_file, encoding="utf-8") as lines:
        for line in lines:
            key, _, value = line.partition("=")
            if key.strip() == ENV_KEY:
                return value.strip()
    return None


def run(config, command, env_file=ENV_FILE):
    """Run command with an emulator for config; return its exit code."""
    address = service_address(env_file)
    if not address:
        raise RuntimeError(
            "This container has no emulator service; start the container with "
            "tools/docker/create_container.py on the host"
        )
    host, port = address.rsplit(":", 1)
    try:
        connection = socket.create_connection((host, int(port)))
    except OSError as error:
        raise RuntimeError(
            f"The container's emulator service at {address} isn't running: "
            f"{error}. Restart the container with create_container.py, or run "
            "android_emulator_service.py serve --name NAME on the host"
        ) from error
    with connection:
        print(f"Starting {config}", flush=True)
        connection.sendall(json.dumps({"config": config}).encode() + b"\n")
        with connection.makefile("rb") as stream:
            response = json.loads(stream.readline() or b"{}")
        if "adb_port" not in response:
            raise RuntimeError(
                response.get("error", "The emulator service didn't reply")
            )
        server = f"tcp:{host}:{response['adb_port']}"
        print(f"Running with ADB_SERVER_SOCKET={server}", flush=True)
        # The service stops the emulator once this connection closes.
        return subprocess.run(
            command,
            env={**os.environ, "ADB_SERVER_SOCKET": server},
            check=False,
        ).returncode


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
        allow_abbrev=False,
    )
    parser.add_argument(
        "--config",
        required=True,
        help="AVD config in tools/android/avd/proto",
    )
    parser.add_argument(
        "command", nargs=argparse.REMAINDER, help="-- and the command to run"
    )
    args = parser.parse_args()
    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    if not command:
        parser.error("give the command to run after --")
    try:
        return run(args.config, command)
    except RuntimeError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
