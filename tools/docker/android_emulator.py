#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Run Chromium's Android test emulators on the host for a build container.

`pnpm run test` on Android launches the AVD described by a config in
tools/android/avd/proto, but development containers can't run an emulator: they
have no hardware acceleration. This runs the same AVD on the host, and the
container's tests connect to it through an adb server on the host.

  install  Download the config's CIPD packages in the container with avd.py,
           copy the system image and AVD to the host, download the host build
           of the emulator release the config pins, and prepare the AVD the way
           avd.py installs it. The host's adb comes from Android's
           platform-tools.
  start    Start an adb server on its own port and the emulator with avd.py's
           launch flags, wait for boot, and apply avd.py's system settings.
  exec     Run a command in the container with ADB_SERVER_SOCKET pointing at
           an instance, for example:
             exec --name dev -- pnpm run test brave_java_unit_tests Static \\
               --target_os=android --target_arch=x64 \\
               --filter='PasswordSettingsSearchTest*' \\
               --manual_android_test_device
  stop     Stop an instance and its adb server.
  status   List instances.

Each instance has its own adb server, which doesn't scan for emulators, and an
emulator on ports above the range adb servers scan. So each server sees only
its own emulator, and several containers can run tests at the same time
without sharing devices or killing each other's server.

Requires an x86_64 Linux host with KVM or an x86_64 macOS host, because every
Chromium AVD config uses an x86 or x86_64 system image. adb servers listen
only on localhost, because they don't authenticate clients. On macOS, Docker
forwards host.docker.internal to the host's localhost. On Linux, containers
reach it through host networking, which create_container.py sets up there;
--host-address overrides the address the container uses.

The prebuilt AVD's boot snapshot was saved on Linux with KVM. Other
hypervisors, such as macOS's, can't load it, so the emulator boots the same AVD
from scratch, which takes about a minute longer.

Files live under ~/.cache/brave-android-emulator, or BRAVE_ANDROID_EMULATOR_DIR.
Docker uses DOCKER_HOST and DOCKER_CONTEXT as usual.
"""

import argparse
import ipaddress
import json
import os
from pathlib import Path
import platform
import re
import shutil
import signal
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request
import zipfile

from build_brave_image import docker_connection

CONTAINER_SRC = "/workspace/src"
REPOSITORY_URL = "https://dl.google.com/android/repository"
DEFAULT_CONFIG = "android_33_google_apis_x64"
DEFAULT_SERVER_PORT = 5040
DEFAULT_CONSOLE_PORT = 6004

# adb servers look for emulators on ports 5555-5585 by default.
LAST_SCANNED_PORT = 5585

# Seconds to wait for an adb command that isn't bounded by --boot-timeout.
ADB_TIMEOUT = 60

AVD_CONFIG_PATTERN = r"[A-Za-z0-9_]+"

# From build/android/pylib/local/emulator/avd.py.
DEFAULT_GPU_MODE = "swiftshader_indirect"
DEFAULT_SNAPSHOT_NAME = "default_boot"
LONG_PRESS_TIMEOUT = "1000"
SDCARD_NAME = "cr-sdcard.img"
BACKING_FILES = ("system.img", "vendor.img")

# System image ABIs each host architecture can run with acceleration.
HOST_ABIS = {"x64": ("x86", "x86_64")}


def log(message):
    print(f"[android_emulator] {message}", flush=True)


def root_dir():
    return Path(
        os.environ.get(
            "BRAVE_ANDROID_EMULATOR_DIR", "~/.cache/brave-android-emulator"
        )
    ).expanduser()


def host_platform(system=None, machine=None):
    """Return the (os, arch) names Android's repository uses for this host."""
    system = (system or platform.system()).lower()
    machine = (machine or platform.machine()).lower()
    os_name = {"linux": "linux", "darwin": "darwin"}.get(system)
    arch = {"x86_64": "x64", "amd64": "x64"}.get(machine)
    if os_name is None or arch is None:
        raise RuntimeError(
            f"Unsupported host {system} {machine}: Chromium's AVDs need an "
            "x86_64 Linux or macOS host"
        )
    return os_name, arch


def check_abi(abi, arch):
    if abi not in HOST_ABIS.get(arch, ()):
        raise RuntimeError(
            f"A {arch} host can't run the config's {abi} system image"
        )


def emulator_url(os_name, arch, build):
    return f"{REPOSITORY_URL}/emulator-{os_name}_{arch}-{build}.zip"


def platform_tools_url(os_name):
    return f"{REPOSITORY_URL}/platform-tools-latest-{os_name}.zip"


def read_properties(path):
    """Read `key = value` lines from an Android .ini or .properties file."""
    entries = {}
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        if "=" in line and not line.lstrip().startswith(("#", ";", "[")):
            key, value = line.split("=", 1)
            entries[key.strip()] = value.strip()
    return entries


def update_ini(path, values):
    """Set `key = value` lines in an .ini file, keeping the others."""
    path = Path(path)
    lines = (
        path.read_text(encoding="utf-8").splitlines() if path.exists() else []
    )
    seen = set()
    for index, line in enumerate(lines):
        key = line.split("=", 1)[0].strip() if "=" in line else None
        if key in values:
            lines[index] = f"{key} = {values[key]}"
            seen.add(key)
    lines += [f"{k} = {v}" for k, v in values.items() if k not in seen]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def extract_zip(archive, destination):
    """Extract a zip, keeping the file modes and symlinks unzip would."""
    destination = Path(destination).resolve()
    with zipfile.ZipFile(archive) as contents:
        for info in contents.infolist():
            target = (destination / info.filename).resolve()
            if not target.is_relative_to(destination):
                raise RuntimeError(
                    f"{archive} has an unsafe path {info.filename}"
                )
            mode = info.external_attr >> 16
            if info.is_dir():
                target.mkdir(parents=True, exist_ok=True)
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            if stat.S_ISLNK(mode):
                link = contents.read(info).decode()
                if (
                    not (target.parent / link)
                    .resolve()
                    .is_relative_to(destination)
                ):
                    raise RuntimeError(
                        f"{archive} has an unsafe link {info.filename}"
                    )
                if target.is_symlink() or target.exists():
                    target.unlink()
                target.symlink_to(link)
                continue
            with contents.open(info) as source, open(target, "wb") as output:
                shutil.copyfileobj(source, output)
            if mode & 0o777:
                target.chmod(mode & 0o777)


def download(url, path):
    """Download url to path atomically, keeping an existing download."""
    path = Path(path)
    if path.exists():
        return path
    path.parent.mkdir(parents=True, exist_ok=True)
    log(f"Downloading {url}")
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as output:
        with urllib.request.urlopen(url) as response:
            shutil.copyfileobj(response, output)
    os.replace(output.name, path)
    return path


def adb_path():
    return root_dir() / "platform-tools" / "adb"


def ensure_platform_tools(os_name):
    if adb_path().exists():
        return
    archive = download(
        platform_tools_url(os_name),
        root_dir() / "downloads" / f"platform-tools-{os_name}.zip",
    )
    extract_zip(archive, root_dir())


def avd_name(sdk_root):
    inis = sorted((Path(sdk_root) / "avd").glob("*.ini"))
    if len(inis) != 1:
        raise RuntimeError(f"Expected one AVD in {sdk_root}, found {len(inis)}")
    return inis[0].stem


def prepare_avd(sdk_root, qemu_img=None, location=None):
    """Do what avd.py's Install() does after the CIPD packages are in place.

    The AVD's configs hold absolute paths from the machine that installed it,
    and its qcow2 overlays name their backing images, so both are pointed at
    sdk_root. Configs get paths under location instead when sdk_root will be
    moved there.
    """
    sdk_root = Path(sdk_root)
    location = Path(location or sdk_root)
    name = avd_name(sdk_root)
    avd_home = sdk_root / "avd"
    avd_dir = avd_home / f"{name}.avd"
    final_avd_dir = location / "avd" / f"{name}.avd"

    # _MakeWriteable()
    for path in sdk_root.rglob("*"):
        if path.is_file() and not path.is_symlink():
            path.chmod(path.stat().st_mode | stat.S_IWUSR)

    # _UpdateConfigs()
    update_ini(avd_home / f"{name}.ini", {"path": str(final_avd_dir)})
    if (avd_dir / SDCARD_NAME).exists():
        for config in [
            avd_dir / "config.ini",
            *avd_dir.glob("snapshots/*/hardware.ini"),
        ]:
            update_ini(
                config, {"hw.sdCard.path": str(final_avd_dir / SDCARD_NAME)}
            )
    qt_dir = sdk_root / "xdg-config" / "Android Open Source Project"
    qt_dir.mkdir(parents=True, exist_ok=True)
    (qt_dir / "Emulator.conf").write_text(
        "[General]\nshowNestedWarning=false\n\n[set]\nautoFindAdb=false\n",
        encoding="utf-8",
    )

    # _RebaseQcow2Images()
    sysdir = (
        sdk_root / read_properties(avd_dir / "config.ini")["image.sysdir.1"]
    )
    qemu_img = qemu_img or sdk_root / "emulator" / "qemu-img"
    for backing in BACKING_FILES:
        qcow2 = avd_dir / f"{backing}.qcow2"
        if qcow2.exists():
            subprocess.run(
                [
                    str(qemu_img),
                    "rebase",
                    "-u",
                    "-f",
                    "qcow2",
                    "-b",
                    os.path.relpath(sysdir / backing, qcow2.parent),
                    str(qcow2),
                ],
                check=True,
            )


def container_output(docker, env, name, *command, workdir=CONTAINER_SRC):
    return subprocess.run(
        [docker, "exec", "--workdir", workdir, name, *command],
        env=env,
        check=True,
        text=True,
        stdout=subprocess.PIPE,
    ).stdout


def running_instances(config):
    """Return the ports of instances of config that are still running."""
    return [
        key
        for key, instance in load_instances().items()
        if instance["config"] == config
        and (alive(instance["emulator_pid"]) or alive(instance["server_pid"]))
    ]


def install(args):
    running = running_instances(args.config)
    if running:
        raise RuntimeError(
            f"{args.config} is in use by the instances on ports "
            f"{', '.join(running)}; stop them before reinstalling"
        )
    root_dir().mkdir(parents=True, exist_ok=True)
    staging = Path(tempfile.mkdtemp(dir=root_dir(), prefix=f".{args.config}."))
    try:
        stage_install(args, staging)
        replace_install(staging, root_dir() / args.config)
    except BaseException:
        shutil.rmtree(staging, ignore_errors=True)
        raise
    log(f"Installed {args.config}")


def replace_install(staging, sdk_root):
    """Move a complete install from staging to sdk_root."""
    previous = None
    if sdk_root.exists():
        previous = staging.with_name(staging.name + ".previous")
        sdk_root.rename(previous)
    try:
        staging.rename(sdk_root)
    except BaseException:
        if previous is not None:
            previous.rename(sdk_root)
        raise
    if previous is not None:
        shutil.rmtree(previous)


def stage_install(args, sdk_root):
    """Install args.config in sdk_root, an empty directory.

    Configs point at root_dir() / args.config, where install() moves it.
    """
    os_name, arch = host_platform()
    docker, env = docker_connection(args.docker)
    proto = f"tools/android/avd/proto/{args.config}.textpb"
    cipd_root = f"{CONTAINER_SRC}/.android_emulator/{args.config}"

    log(f"Installing {proto}'s CIPD packages in {args.name}")
    subprocess.run(
        [
            docker,
            "exec",
            "--workdir",
            CONTAINER_SRC,
            args.name,
            "bash",
            "-c",
            "export PATH=$PWD/third_party/depot_tools:$PATH; "
            f'tools/android/avd/avd.py install --avd-config "{proto}"',
        ],
        env=env,
        check=True,
    )
    emulator = {}
    for line in container_output(
        docker, env, args.name, "cat", f"{cipd_root}/emulator/source.properties"
    ).splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            emulator[key.strip()] = value.strip()
    version, build = emulator["Pkg.Revision"], emulator["Pkg.BuildId"]
    gpu_mode = DEFAULT_GPU_MODE
    for line in container_output(
        docker, env, args.name, "cat", proto
    ).splitlines():
        if line.strip().startswith("gpu_mode:"):
            gpu_mode = line.split(":", 1)[1].strip().strip('"')

    log(f"Copying the system image and AVD to {sdk_root}")
    # CIPD installs symlinks into its cache, so dereference them. The
    # container's emulator is for Linux; the host's build is downloaded
    # below.
    with subprocess.Popen(
        [
            docker,
            "exec",
            "--workdir",
            cipd_root,
            args.name,
            "tar",
            "-chf",
            "-",
            "--exclude=./.cipd",
            "--exclude=./emulator",
            ".",
        ],
        env=env,
        stdout=subprocess.PIPE,
    ) as copy:
        with tarfile.open(fileobj=copy.stdout, mode="r|") as contents:
            contents.extractall(sdk_root, filter="data")
    if copy.returncode:
        raise RuntimeError(f"Copying the AVD out of {args.name} failed")

    sysdir = read_properties(next((sdk_root / "avd").glob("*.avd/config.ini")))[
        "image.sysdir.1"
    ]
    check_abi(Path(sysdir).name, arch)

    archive = download(
        emulator_url(os_name, arch, build),
        root_dir() / "downloads" / f"emulator-{os_name}_{arch}-{build}.zip",
    )
    extract_zip(archive, sdk_root)
    host_version = read_properties(sdk_root / "emulator" / "source.properties")
    if host_version.get("Pkg.Revision") != version:
        raise RuntimeError(
            f"Downloaded emulator {host_version.get('Pkg.Revision')}, "
            f"but {proto} pins {version}"
        )
    # The emulator only accepts an SDK root that has these directories.
    for directory in ("platforms", "platform-tools"):
        (sdk_root / directory).mkdir(exist_ok=True)
    prepare_avd(sdk_root, location=root_dir() / args.config)
    ensure_platform_tools(os_name)
    (sdk_root / "install.json").write_text(
        json.dumps(
            {
                "config": args.config,
                "emulator_version": version,
                "emulator_build": build,
                "gpu_mode": gpu_mode,
            },
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )
    log(f"Staged {args.config} with emulator {version} ({build})")


def instances_path():
    return root_dir() / "instances.json"


def load_instances():
    path = instances_path()
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else {}


def save_instances(instances):
    root_dir().mkdir(parents=True, exist_ok=True)
    instances_path().write_text(
        json.dumps(instances, indent=2) + "\n", encoding="utf-8"
    )


def adb(port, *args, serial=None, check=True, timeout=ADB_TIMEOUT):
    command = [str(adb_path()), "-P", str(port)]
    command += ["-s", serial] if serial else []
    command += list(args)
    try:
        result = subprocess.run(
            command,
            text=True,
            capture_output=True,
            check=False,
            timeout=timeout,
        )
    except subprocess.TimeoutExpired as error:
        if check:
            raise RuntimeError(f"{' '.join(command)} timed out") from error
        return ""
    if check and result.returncode:
        raise RuntimeError(f"{' '.join(command)}: {result.stderr}")
    return result.stdout.strip()


def remaining(deadline):
    """Return the seconds left before deadline, a time.monotonic() value."""
    left = deadline - time.monotonic()
    if left <= 0:
        raise RuntimeError("The emulator didn't start within --boot-timeout")
    return left


def ensure_system_settings(port, serial, deadline):
    """Apply avd.py's _EnsureSystemSettings() to a booted emulator."""

    def run(*args, check=True):
        return adb(
            port, *args, serial=serial, check=check, timeout=remaining(deadline)
        )

    run(
        "shell",
        "settings",
        "put",
        "secure",
        "long_press_timeout",
        LONG_PRESS_TIMEOUT,
    )
    if run("shell", "getprop", "ro.build.type") != "user":
        run("root", check=False)
        run("wait-for-device")
        if run("shell", "getprop", "persist.sys.timezone") != "Etc/UTC":
            run("shell", "setprop", "persist.sys.timezone", "Etc/UTC")
        run("shell", "date", time.strftime("%m%d%H%M%Y.%S", time.gmtime()))
    run("shell", "settings", "put", "global", "hide_error_dialogs", "1")


def alive(pid):
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    return True


def stop_instance(instances, key):
    instance = instances.pop(key)
    adb(int(key), "emu", "kill", serial=instance["serial"], check=False)
    for pid in (instance["emulator_pid"], instance["server_pid"]):
        for _ in range(20):
            if not alive(pid):
                break
            time.sleep(0.5)
        if alive(pid):
            os.kill(pid, signal.SIGTERM)
    save_instances(instances)
    log(f"Stopped {instance['serial']} and the adb server on port {key}")


def start(args):
    sdk_root = root_dir() / args.config
    installed = sdk_root / "install.json"
    if not installed.exists():
        raise RuntimeError(f"{args.config} isn't installed; run install first")
    gpu_mode = (
        args.gpu
        or json.loads(installed.read_text(encoding="utf-8"))["gpu_mode"]
    )
    instances = load_instances()
    key = str(args.server_port)
    if key in instances:
        raise RuntimeError(
            f"Port {key} is in use by {instances[key]['serial']}"
        )
    emulator = sdk_root / "emulator" / "emulator"
    check = subprocess.run(
        [str(emulator), "-accel-check"],
        text=True,
        capture_output=True,
        check=False,
    )
    if check.returncode:
        raise RuntimeError(
            "The emulator can't use hardware acceleration on this host "
            f"(on Linux, check /dev/kvm):\n{check.stdout}{check.stderr}"
        )

    name = avd_name(sdk_root)
    logs = root_dir() / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    server_log_path = logs / f"adb_server_{key}.log"
    serial = f"emulator-{args.console_port}"
    server = process = None
    try:
        with open(server_log_path, "w", encoding="utf-8") as server_log:
            # The server and emulator outlive this command.
            server = subprocess.Popen(  # pylint: disable=consider-using-with
                [str(adb_path()), "-P", key, "nodaemon", "server"],
                env={**os.environ, "ADB_LOCAL_TRANSPORT_MAX_PORT": "5554"},
                stdout=server_log,
                stderr=subprocess.STDOUT,
                start_new_session=True,
            )
        time.sleep(2)
        # A server that can't bind its port exits, and adb commands would
        # then reach whichever server already has it.
        if server.poll() is not None:
            raise RuntimeError(
                f"The adb server on port {key} exited; another process may "
                f"be using the port. See {server_log_path}"
            )
        # avd.py's _AvdInstance.Start() with its defaults, plus -ports and
        # ANDROID_ADB_SERVER_PORT to keep the emulator off other adb servers.
        command = [
            str(emulator),
            "-avd",
            name,
            "-no-boot-anim",
            "-no-snapshot-save",
            "-snapshot",
            DEFAULT_SNAPSHOT_NAME,
            "-read-only",
            "-gpu",
            gpu_mode,
            "-no-window",
            "-ports",
            f"{args.console_port},{args.console_port + 1}",
        ]
        emulator_env = {
            **os.environ,
            "ANDROID_SDK_ROOT": str(sdk_root),
            "ANDROID_HOME": str(sdk_root),
            "ANDROID_AVD_HOME": str(sdk_root / "avd"),
            "ANDROID_EMULATOR_HOME": str(sdk_root),
            "ANDROID_EMULATOR_WAIT_TIME_BEFORE_KILL": "1",
            "ANDROID_SNAPSHOT_COMPRESS": "1",
            "ANDROID_ADB_SERVER_PORT": key,
            "XDG_CONFIG_DIRS": str(sdk_root / "xdg-config"),
        }
        emulator_log = logs / f"emulator_{name}_{key}.log"
        log(f"Starting {' '.join(command)}")
        with open(emulator_log, "w", encoding="utf-8") as output:
            process = subprocess.Popen(  # pylint: disable=consider-using-with
                command,
                env=emulator_env,
                stdout=output,
                stderr=subprocess.STDOUT,
                start_new_session=True,
            )
        instances[key] = {
            "config": args.config,
            "serial": serial,
            "server_pid": server.pid,
            "emulator_pid": process.pid,
        }
        save_instances(instances)

        deadline = time.monotonic() + args.boot_timeout
        while (
            adb(
                int(key),
                "shell",
                "getprop",
                "sys.boot_completed",
                serial=serial,
                check=False,
                timeout=remaining(deadline),
            )
            != "1"
        ):
            if not alive(process.pid):
                raise RuntimeError(f"{serial} didn't boot; see {emulator_log}")
            remaining(deadline)
            time.sleep(3)
        ensure_system_settings(int(key), serial, deadline)
    except BaseException:
        if key in instances:
            stop_instance(instances, key)
        else:
            for child in (process, server):
                if child is not None and child.poll() is None:
                    child.terminate()
        raise

    release = adb(
        int(key), "shell", "getprop", "ro.build.version.release", serial=serial
    )
    build_id = adb(int(key), "shell", "getprop", "ro.build.id", serial=serial)
    snapshot = (
        "loaded the boot snapshot"
        if "Successfully loaded snapshot"
        in emulator_log.read_text(errors="replace", encoding="utf-8")
        else "booted without the snapshot"
    )
    log(f"{serial} is up: Android {release} ({build_id}), {snapshot}")


def host_address(getent_output, route_table):
    """Pick the address a container uses to reach its Docker host.

    getent_output is `getent hosts host.docker.internal` from the container,
    and route_table is the container's /proc/net/route.
    """
    if getent_output.strip():
        return "host.docker.internal"
    for line in route_table.splitlines()[1:]:
        fields = line.split()
        if len(fields) > 2 and fields[1] == "00000000":
            return str(ipaddress.IPv4Address(bytes.fromhex(fields[2])[::-1]))
    raise RuntimeError("Can't find the Docker host from the container")


def exec_command(args):
    instances = load_instances()
    key = str(args.server_port)
    if key not in instances:
        raise RuntimeError(f"No instance on port {key}; run start first")
    docker, env = docker_connection(args.docker)
    address = args.host_address
    network = subprocess.run(
        [
            docker,
            "inspect",
            "--format",
            "{{.HostConfig.NetworkMode}}",
            args.name,
        ],
        env=env,
        text=True,
        capture_output=True,
        check=True,
    ).stdout.strip()
    if address is None and network == "host":
        address = "127.0.0.1"
    elif address is None and platform.system() == "Linux":
        raise RuntimeError(
            f"{args.name} doesn't use host networking, so it can't reach the "
            "adb server on this host's localhost. Recreate it with "
            "create_container.py, or pass --host-address"
        )
    if address is None:
        getent = subprocess.run(
            [
                docker,
                "exec",
                args.name,
                "getent",
                "hosts",
                "host.docker.internal",
            ],
            env=env,
            text=True,
            capture_output=True,
            check=False,
        ).stdout
        routes = container_output(
            docker, env, args.name, "cat", "/proc/net/route"
        )
        address = host_address(getent, routes)
    socket = f"tcp:{address}:{key}"
    log(f"Running in {args.name} with ADB_SERVER_SOCKET={socket}")
    return subprocess.run(
        [
            docker,
            "exec",
            "--workdir",
            f"{CONTAINER_SRC}/brave",
            "--env",
            f"ADB_SERVER_SOCKET={socket}",
            args.name,
            *args.command,
        ],
        env=env,
        check=False,
    ).returncode


def stop(args):
    instances = load_instances()
    keys = list(instances) if args.all else [str(args.server_port)]
    for key in keys:
        if key not in instances:
            raise RuntimeError(f"No instance on port {key}")
        stop_instance(instances, key)


def status(_args):
    instances = load_instances()
    if not instances:
        log("No instances")
    for key, instance in instances.items():
        running = alive(instance["emulator_pid"]) and alive(
            instance["server_pid"]
        )
        log(
            f"port {key}: {instance['serial']} ({instance['config']}) "
            f"{'running' if running else 'not running'}"
        )


def parse_args(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
        allow_abbrev=False,
    )
    parser.add_argument(
        "--config",
        default=DEFAULT_CONFIG,
        help="Config name in tools/android/avd/proto "
        f"(default: {DEFAULT_CONFIG})",
    )
    parser.add_argument(
        "--docker",
        metavar="EXECUTABLE",
        help="Docker executable (default: docker from PATH)",
    )
    commands = parser.add_subparsers(dest="command_name", required=True)

    install_parser = commands.add_parser("install")
    install_parser.add_argument("--name", required=True, help="Container name")
    install_parser.set_defaults(func=install)

    server_port = {
        "type": int,
        "default": DEFAULT_SERVER_PORT,
        "help": "The instance's adb server port "
        f"(default: {DEFAULT_SERVER_PORT})",
    }
    start_parser = commands.add_parser("start")
    start_parser.add_argument("--server-port", **server_port)
    start_parser.add_argument(
        "--console-port",
        type=int,
        default=DEFAULT_CONSOLE_PORT,
        help="Even emulator console port above 5585; adb uses the next port "
        f"(default: {DEFAULT_CONSOLE_PORT})",
    )
    start_parser.add_argument("--gpu", help="Override the config's gpu_mode")
    start_parser.add_argument("--boot-timeout", type=int, default=600)
    start_parser.set_defaults(func=start)

    exec_parser = commands.add_parser("exec")
    exec_parser.add_argument("--name", required=True, help="Container name")
    exec_parser.add_argument("--server-port", **server_port)
    exec_parser.add_argument(
        "--host-address", help="Address the container uses to reach this host"
    )
    exec_parser.add_argument("command", nargs="+", help="Command to run")
    exec_parser.set_defaults(func=exec_command)

    stop_parser = commands.add_parser("stop")
    stop_parser.add_argument("--server-port", **server_port)
    stop_parser.add_argument("--all", action="store_true")
    stop_parser.set_defaults(func=stop)

    commands.add_parser("status").set_defaults(func=status)

    args = parser.parse_args(argv)
    # install and start use the name as a directory under root_dir().
    if not re.fullmatch(AVD_CONFIG_PATTERN, args.config):
        parser.error(
            "--config must be a config name, such as " + DEFAULT_CONFIG
        )
    if args.command_name == "start" and (
        args.console_port % 2 or args.console_port <= LAST_SCANNED_PORT
    ):
        parser.error(
            f"--console-port must be even and above {LAST_SCANNED_PORT}"
        )
    return args


def main():
    args = parse_args()
    try:
        return args.func(args) or 0
    except (RuntimeError, subprocess.CalledProcessError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
