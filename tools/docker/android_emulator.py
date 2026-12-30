#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Start Android test emulators on the host for a development container.

Development containers can't run the Android emulator: they have no hardware
acceleration. `serve --name NAME` runs on the host for one container and starts
emulators for its Android test runs. create_container.py starts it with the
container and it exits when the container stops.

In the container, `run` starts an emulator for a config and runs a command that
connects to it, for example:

  brave-android-emulator --config android_33_google_apis_x64 -- \\
    pnpm run test brave_java_unit_tests Static --target_os=android \\
    --target_arch=x64 --manual_android_test_device

The service installs this script in its container with that command, which runs
`run`. It listens on a localhost port and sets
android_emulator_service to its address in the container's
/workspace/src/brave/.env, where `run` finds it. A request names only an AVD
config from tools/android/avd/proto. The service installs that
config from the container if needed: avd.py downloads the config's CIPD packages
in the container, as a local test run would, and the system image, AVD,
emulator, and adb are copied to the host. It then starts an adb server and the
emulator, replies with the adb server's port once Android has booted, and stops
both when the request's connection closes. Each container has its own install,
because its Chromium release may pin different versions.

The config's emulator and the checkout's adb are Linux builds. `fetch` downloads
the macOS builds of each emulator release the checkout's configs pin, and
macOS's adb, from Google's Android repository into the container; images come
with them. `fetch --name NAME` runs it in that container from the host, which is
needed after a sync to a Chromium release that pins a new emulator.

Each emulator has its own adb server, which doesn't scan for emulators, so
several containers can run tests at the same time without sharing devices. adb
servers and the service listen only on localhost. On macOS, Docker forwards
host.docker.internal to the host's localhost; on Linux, containers use host
networking, which create_container.py sets up there.

Requires an x86_64 Linux host with KVM or an x86_64 macOS host, because every
Chromium AVD config uses an x86 or x86_64 system image. The prebuilt AVD's boot
snapshot was saved on Linux with KVM. Other hypervisors, such as macOS's, can't
load it, so the emulator boots the same AVD from scratch, which takes about a
minute longer.

Installs and logs live in ~/.cache/brave-android-emulator/NAME, under
BRAVE_ANDROID_EMULATOR_DIR when it is set. Docker uses DOCKER_HOST and
DOCKER_CONTEXT as usual.
"""

import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import re
import select
import shutil
import signal
import socket
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request
import zipfile


CONTAINER_SRC = "/workspace/src"
# Host programs that fetch downloads into a container, for each host OS.
HOST_PROGRAMS = "/home/builder/.cache/brave/android-emulator-host"
ENV_FILE = f"{CONTAINER_SRC}/brave/.env"
# Where images keep this tooling, and the command that runs `run`.
SUPPORT_IN_IMAGE = "/usr/local/lib/brave-docker"
RUN_COMMAND = "/usr/local/bin/brave-android-emulator"
ENV_KEY = "android_emulator_service"
REPOSITORY_URL = "https://dl.google.com/android/repository"

# Ports start here, above the 5555-5585 range adb servers scan for emulators.
FIRST_PORT = 20000

# Seconds to wait for an adb command that isn't bounded by BOOT_TIMEOUT.
ADB_TIMEOUT = 60
BOOT_TIMEOUT = 600

# Requests name a config, which becomes a directory on the host.
CONFIG_PATTERN = r"[A-Za-z0-9_]+"
# Docker's own rule for container names.
CONTAINER_NAME_PATTERN = r"[a-zA-Z0-9][a-zA-Z0-9_.-]*"

# From build/android/pylib/local/emulator/avd.py.
DEFAULT_GPU_MODE = "swiftshader_indirect"
DEFAULT_SNAPSHOT_NAME = "default_boot"
LONG_PRESS_TIMEOUT = "1000"
SDCARD_NAME = "cr-sdcard.img"
BACKING_FILES = ("system.img", "vendor.img")

# System image ABIs each host architecture can run with acceleration.
HOST_ABIS = {"x64": ("x86", "x86_64")}

# Kills the process groups given after the process given first exits, so a
# service that is killed doesn't leave its adb server and emulator running.
WATCHER = """
import os, select, signal, sys
parent, groups = int(sys.argv[1]), [int(group) for group in sys.argv[2:]]
try:
    if sys.platform == "darwin":
        queue = select.kqueue()
        event = select.kevent(parent, select.KQ_FILTER_PROC,
                              select.KQ_EV_ADD, select.KQ_NOTE_EXIT)
        queue.control([event], 1)
    else:
        select.select([os.pidfd_open(parent)], [], [])
except ProcessLookupError:
    pass
for group in groups:
    try:
        os.killpg(group, signal.SIGKILL)
    except ProcessLookupError:
        pass
"""

# Sets one key in a .env file in the container, keeping its other lines.
SET_ENV = """
import os, sys, tempfile
path, key, value = sys.argv[1:]
lines = []
if os.path.exists(path):
    with open(path, encoding="utf-8") as env:
        lines = env.read().splitlines()
entry = f"{key}={value}"
matches = [i for i, line in enumerate(lines)
           if line.split("=", 1)[0].strip() == key]
if matches:
    lines[matches[0]] = entry
    lines = [line for i, line in enumerate(lines) if i not in matches[1:]]
else:
    lines.append(entry)
mode = os.stat(path).st_mode & 0o777 if os.path.exists(path) else 0o644
fd, temporary = tempfile.mkstemp(dir=os.path.dirname(path), prefix=".env.")
with os.fdopen(fd, "w", encoding="utf-8") as output:
    output.write("\\n".join(lines) + "\\n")
os.chmod(temporary, mode)
os.replace(temporary, path)
"""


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


def download_and_extract(url, destination):
    """Download the zip at url and extract it in destination."""
    log(f"Downloading {url}")
    with tempfile.TemporaryFile() as archive:
        with urllib.request.urlopen(url) as response:
            shutil.copyfileobj(response, archive)
        extract_zip(archive, destination)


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


def container_dir(name):
    return root_dir() / name


def inside(path, root):
    path, root = os.path.normpath(path), os.path.normpath(root)
    return os.path.commonpath([path, root]) == root


def contain_avd_paths(sdk_root, location):
    """Point every path in the AVD's files at location, or reject the AVD.

    The files come from the container and the host emulator reads them.
    prepare_avd() rewrites the paths avd.py knows about. The emulator's own
    configs hold absolute paths under the android.sdk.root of the machine that
    made the AVD, so those are moved under location. Any path that still points
    outside location, and any disk image backed by a file outside the install,
    rejects it.
    """
    sdk_root, location = Path(sdk_root), Path(location)
    for ini in (sdk_root / "avd").rglob("*.ini"):
        values = read_properties(ini)
        old_root = values.get("android.sdk.root", "").rstrip("/")
        updates = {}
        for key, value in values.items():
            if old_root and (
                value == old_root or value.startswith(old_root + "/")
            ):
                value = str(location) + value[len(old_root) :]
                updates[key] = value
            if "/" in value and not inside(location / value, location):
                raise RuntimeError(
                    f"{ini.name} sets {key} outside the install: {value}"
                )
        if updates:
            update_ini(ini, updates)
    qemu_img = sdk_root / "emulator" / "qemu-img"
    for image in (sdk_root / "avd").rglob("*.qcow2"):
        info = json.loads(
            subprocess.run(
                [str(qemu_img), "info", "--output=json", str(image)],
                check=True,
                text=True,
                stdout=subprocess.PIPE,
            ).stdout
        )
        backing = info.get("backing-filename")
        if backing and not inside(image.parent / backing, sdk_root):
            raise RuntimeError(
                f"{image.name} is backed by a file outside the install"
            )


def install(docker, env, name, config):
    """Install config from container name, unless its install is current."""
    try:
        proto = container_output(
            docker, env, name, "cat", f"tools/android/avd/proto/{config}.textpb"
        )
    except subprocess.CalledProcessError as error:
        raise RuntimeError(f"{name} has no AVD config {config}") from error
    digest = hashlib.sha256(proto.encode()).hexdigest()
    sdk_root = container_dir(name) / config
    installed = sdk_root / "install.json"
    if (
        installed.exists()
        and json.loads(installed.read_text(encoding="utf-8")).get("proto")
        == digest
    ):
        return sdk_root
    sdk_root.parent.mkdir(parents=True, exist_ok=True)
    staging = Path(tempfile.mkdtemp(dir=sdk_root.parent, prefix=f".{config}."))
    try:
        stage_install(docker, env, name, config, proto, staging, sdk_root)
        replace_install(staging, sdk_root)
    except BaseException:
        shutil.rmtree(staging, ignore_errors=True)
        raise
    log(f"Installed {config} in {sdk_root}")
    return sdk_root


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


def stage_install(docker, env, name, config, proto, sdk_root, location):
    """Install config in sdk_root, an empty directory.

    Configs point at location, where install() moves it.
    """
    os_name, arch = host_platform()
    proto_path = f"tools/android/avd/proto/{config}.textpb"
    cipd_root = f"{CONTAINER_SRC}/.android_emulator/{config}"

    log(f"Installing {proto_path}'s CIPD packages in {name}")
    subprocess.run(
        [
            docker,
            "exec",
            "--workdir",
            CONTAINER_SRC,
            name,
            "bash",
            "-c",
            "export PATH=$PWD/third_party/depot_tools:$PATH; "
            f'tools/android/avd/avd.py install --avd-config "{proto_path}"',
        ],
        env=env,
        check=True,
    )
    emulator = read_properties_text(
        container_output(
            docker, env, name, "cat", f"{cipd_root}/emulator/source.properties"
        )
    )
    version, build = emulator["Pkg.Revision"], emulator["Pkg.BuildId"]
    if not build.isdigit():
        raise RuntimeError(f"Unexpected emulator build {build!r}")
    gpu_mode = DEFAULT_GPU_MODE
    for line in proto.splitlines():
        if line.strip().startswith("gpu_mode:"):
            gpu_mode = line.split(":", 1)[1].strip().strip('"')
    if not re.fullmatch(r"[a-z_]+", gpu_mode):
        raise RuntimeError(f"Unexpected gpu_mode {gpu_mode!r}")

    log(f"Copying the system image and AVD to {sdk_root}")
    # The config's emulator is the Linux build, which macOS can't run; fetch
    # puts the macOS build of the same release in the container.
    exclude = ["--exclude=./emulator"] if os_name == "darwin" else []
    copy_from_container(
        docker, env, name, cipd_root, sdk_root, "--exclude=./.cipd", *exclude
    )
    sysdir = read_properties(next((sdk_root / "avd").glob("*.avd/config.ini")))[
        "image.sysdir.1"
    ]
    check_abi(Path(sysdir).name, arch)
    if os_name == "darwin":
        emulator_dir = f"{HOST_PROGRAMS}/darwin/emulator-{build}"
        tools_dir = f"{HOST_PROGRAMS}/darwin"
        missing = subprocess.run(
            [docker, "exec", name, "test", "-d", emulator_dir],
            env=env,
            check=False,
        ).returncode
        if missing:
            raise RuntimeError(
                f"{name} doesn't have the macOS build of emulator {version}; "
                f"run: python3 tools/docker/android_emulator.py fetch "
                f"--name {name}"
            )
        copy_from_container(docker, env, name, emulator_dir, sdk_root)
    else:
        tools_dir = f"{CONTAINER_SRC}/third_party/android_sdk/public"
    copy_from_container(
        docker, env, name, tools_dir, sdk_root, "platform-tools"
    )
    host_version = read_properties(sdk_root / "emulator" / "source.properties")
    if host_version.get("Pkg.Revision") != version:
        raise RuntimeError(
            f"The host's emulator is {host_version.get('Pkg.Revision')}, "
            f"but {proto_path} pins {version}"
        )
    # The emulator only accepts an SDK root that has this directory too.
    (sdk_root / "platforms").mkdir(exist_ok=True)
    prepare_avd(sdk_root, location=location)
    contain_avd_paths(sdk_root, location)
    (sdk_root / "install.json").write_text(
        json.dumps(
            {
                "config": config,
                "proto": hashlib.sha256(proto.encode()).hexdigest(),
                "emulator_version": version,
                "emulator_build": build,
                "gpu_mode": gpu_mode,
            },
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )
    log(f"Staged {config} with emulator {version} ({build})")


def copy_from_container(docker, env, name, directory, destination, *paths):
    """Copy paths (default: everything) under directory out of a container.

    Takes tar options such as --exclude before the paths. CIPD installs
    symlinks into its cache, so they are dereferenced.
    """
    paths = (
        paths if any(not p.startswith("-") for p in paths) else (*paths, ".")
    )
    with subprocess.Popen(
        [
            docker,
            "exec",
            "--workdir",
            directory,
            name,
            "tar",
            "-chf",
            "-",
            *paths,
        ],
        env=env,
        stdout=subprocess.PIPE,
    ) as copy:
        with tarfile.open(fileobj=copy.stdout, mode="r|") as contents:
            contents.extractall(destination, filter="data")
    if copy.returncode:
        raise RuntimeError(f"Copying {directory} out of {name} failed")


def pinned_emulators(proto_dir):
    """Return the CIPD (package, version) of each emulator AVD configs pin."""
    pinned = set()
    for proto in Path(proto_dir).glob("*.textpb"):
        text = re.sub(r"#[^\n]*", "", proto.read_text(encoding="utf-8"))
        pinned.update(
            (package, version)
            for package, version in re.findall(
                r'package_name:\s*"([^"]+)"\s*version:\s*"([^"]+)"', text
            )
            if "/emulator/" in package
        )
    return sorted(pinned)


def fetch_here():
    """Download the host programs the checkout's AVD configs need.

    Runs in a container, for the macOS builds of each pinned emulator release
    and macOS's adb. Linux hosts use the config's own emulator and the
    checkout's adb, which are already there.
    """
    darwin = Path(HOST_PROGRAMS) / "darwin"
    darwin.mkdir(parents=True, exist_ok=True)
    cipd = Path(CONTAINER_SRC) / "third_party/depot_tools/cipd"
    proto_dir = Path(CONTAINER_SRC) / "tools/android/avd/proto"
    for package, version in pinned_emulators(proto_dir):
        with tempfile.TemporaryDirectory() as temp:
            archive = Path(temp) / "emulator.zip"
            subprocess.run(
                [
                    str(cipd),
                    "pkg-fetch",
                    package,
                    "-version",
                    version,
                    "-out",
                    str(archive),
                ],
                check=True,
                stdout=subprocess.DEVNULL,
            )
            with zipfile.ZipFile(archive) as contents:
                properties = read_properties_text(
                    contents.read("emulator/source.properties").decode()
                )
        build = properties["Pkg.BuildId"]
        if not build.isdigit():
            raise RuntimeError(f"Unexpected emulator build {build!r}")
        target = darwin / f"emulator-{build}"
        if not target.exists():
            staging = Path(tempfile.mkdtemp(dir=darwin, prefix=".emulator-"))
            download_and_extract(emulator_url("darwin", "x64", build), staging)
            staging.rename(target)
        release = properties["Pkg.Revision"]
        log(f"macOS emulator {release} ({build}) is in {target}")
    if not (darwin / "platform-tools").exists():
        staging = Path(tempfile.mkdtemp(dir=darwin, prefix=".platform-tools-"))
        download_and_extract(platform_tools_url("darwin"), staging)
        (staging / "platform-tools").rename(darwin / "platform-tools")
        shutil.rmtree(staging)
    log(f"macOS adb is in {darwin / 'platform-tools'}")


def fetch_in_container(command, identifier, env=None):
    """Run fetch in a container with this script; command runs Docker."""
    with open(__file__, "rb") as script:
        subprocess.run(
            [*command, "exec", "-i", identifier, "python3", "-", "fetch"],
            env=env,
            stdin=script,
            check=True,
        )


def fetch(args):
    if args.name is None:
        fetch_here()
        return
    # pylint: disable-next=import-outside-toplevel
    from build_brave_image import docker_connection

    docker, env = docker_connection(args.docker)
    fetch_in_container([docker], args.name, env)


def read_properties_text(text):
    entries = {}
    for line in text.splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            entries[key.strip()] = value.strip()
    return entries


def adb(binary, port, *args, serial=None, check=True, timeout=ADB_TIMEOUT):
    command = [str(binary), "-P", str(port)]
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
        raise RuntimeError("The emulator didn't boot in time")
    return left


def ensure_system_settings(binary, port, serial, deadline):
    """Apply avd.py's _EnsureSystemSettings() to a booted emulator."""

    def run(*args, check=True):
        return adb(
            binary,
            port,
            *args,
            serial=serial,
            check=check,
            timeout=remaining(deadline),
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


class Emulator:
    """An adb server and emulator this process started, and their watcher."""

    def __init__(self, sdk_root, logs):
        self.sdk_root = Path(sdk_root)
        self.logs = Path(logs)
        self.adb_binary = self.sdk_root / "platform-tools" / "adb"
        self.server = self.process = self.watcher = None
        self.port = self.serial = None

    def start(self):
        """Start on free ports and wait for boot; return the adb port."""
        installed = json.loads(
            (self.sdk_root / "install.json").read_text(encoding="utf-8")
        )
        emulator = self.sdk_root / "emulator" / "emulator"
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
        deadline = time.monotonic() + BOOT_TIMEOUT
        # Each attempt takes three ports: the adb server's, then the
        # emulator's console port, which must be even, and its adb port.
        for _ in range(5):
            first = random.randrange(FIRST_PORT + 1, 65534, 2)
            if self.launch(emulator, installed["gpu_mode"], first, deadline):
                return self.port
            self.stop()
        raise RuntimeError(f"The emulator didn't start; see {self.logs}")

    def launch(self, emulator, gpu_mode, first, deadline):
        """Start on ports from first; False if a port was taken."""
        self.port, console = str(first), first + 1
        self.serial = f"emulator-{console}"
        server_log = self.logs / f"adb_server_{self.port}.log"
        with open(server_log, "w", encoding="utf-8") as output:
            # Their own sessions keep signals for the service from reaching
            # the children before the emulator is shut down through adb.
            # pylint: disable-next=consider-using-with
            self.server = subprocess.Popen(
                [str(self.adb_binary), "-P", self.port, "nodaemon", "server"],
                env={**os.environ, "ADB_LOCAL_TRANSPORT_MAX_PORT": "5554"},
                stdout=output,
                stderr=subprocess.STDOUT,
                start_new_session=True,
            )
        self.watch()
        time.sleep(2)
        # A server that can't bind its port exits.
        if self.server.poll() is not None:
            return False
        name = avd_name(self.sdk_root)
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
            f"{console},{console + 1}",
        ]
        emulator_log = self.logs / f"emulator_{name}_{self.port}.log"
        log(f"Starting {' '.join(command)}")
        with open(emulator_log, "w", encoding="utf-8") as output:
            # pylint: disable-next=consider-using-with
            self.process = subprocess.Popen(
                command,
                env={
                    **os.environ,
                    "ANDROID_SDK_ROOT": str(self.sdk_root),
                    "ANDROID_HOME": str(self.sdk_root),
                    "ANDROID_AVD_HOME": str(self.sdk_root / "avd"),
                    "ANDROID_EMULATOR_HOME": str(self.sdk_root),
                    "ANDROID_EMULATOR_WAIT_TIME_BEFORE_KILL": "1",
                    "ANDROID_SNAPSHOT_COMPRESS": "1",
                    "ANDROID_ADB_SERVER_PORT": self.port,
                    "XDG_CONFIG_DIRS": str(self.sdk_root / "xdg-config"),
                },
                stdout=output,
                stderr=subprocess.STDOUT,
                start_new_session=True,
            )
        self.watch()
        booted = False
        while not booted:
            if (
                self.process.poll() is not None
                or self.server.poll() is not None
            ):
                # An emulator whose console port is taken exits right away.
                return False
            booted = (
                adb(
                    self.adb_binary,
                    self.port,
                    "shell",
                    "getprop",
                    "sys.boot_completed",
                    serial=self.serial,
                    check=False,
                    timeout=remaining(deadline),
                )
                == "1"
            )
            if not booted:
                remaining(deadline)
                time.sleep(3)
        ensure_system_settings(
            self.adb_binary, self.port, self.serial, deadline
        )
        log(f"{self.serial} is up on adb port {self.port}")
        return True

    def watch(self):
        """Replace the watcher so it covers every child started so far."""
        groups = [
            str(child.pid)
            for child in (self.server, self.process)
            if child is not None
        ]
        previous = self.watcher
        self.watcher = subprocess.Popen(  # pylint: disable=consider-using-with
            [sys.executable, "-c", WATCHER, str(os.getpid()), *groups],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            start_new_session=True,
        )
        if previous is not None:
            previous.kill()
            previous.wait()

    def alive(self):
        return self.process.poll() is None and self.server.poll() is None

    def stop(self):
        """Shut down the emulator, then its adb server and the watcher."""
        if self.process is not None and self.process.poll() is None:
            adb(
                self.adb_binary,
                self.port,
                "emu",
                "kill",
                serial=self.serial,
                check=False,
            )
            try:
                self.process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                pass
        for child in (self.process, self.server):
            if child is not None:
                try:
                    os.killpg(child.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                child.wait()
        if self.watcher is not None:
            self.watcher.kill()
            self.watcher.wait()
        self.server = self.process = self.watcher = None


def read_request(connection):
    connection.settimeout(30)
    with connection.makefile("rb") as stream:
        line = stream.readline(4096)
    connection.settimeout(None)
    return json.loads(line)


def reply(connection, message):
    connection.sendall(json.dumps(message).encode() + b"\n")


def serve_request(connection, docker, env, name, stopped):
    """Handle one connection; return whether the container has stopped."""
    try:
        request = read_request(connection)
    except (OSError, ValueError) as error:
        log(f"Ignoring a request that couldn't be read: {error}")
        return False
    config = request.get("config")
    if not isinstance(config, str) or not re.fullmatch(CONFIG_PATTERN, config):
        reply(connection, {"error": "config must be an AVD config name"})
        return False
    logs = container_dir(name) / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    emulator = None
    try:
        emulator = Emulator(install(docker, env, name, config), logs)
        reply(connection, {"adb_port": int(emulator.start())})
        # Run until the test run closes its connection, the emulator exits,
        # or the container stops.
        while emulator.alive():
            ready, _, _ = select.select([connection, stopped], [], [], 1)
            if stopped in ready:
                return True
            if connection in ready and not connection.recv(4096):
                return False
        log(f"The emulator for {config} exited; see {logs}")
        return False
    except (RuntimeError, OSError, subprocess.CalledProcessError) as error:
        log(f"Couldn't start {config}: {error}")
        try:
            reply(connection, {"error": str(error)})
        except OSError:
            pass
        return False
    finally:
        if emulator is not None:
            emulator.stop()


def listen():
    """Listen on a free localhost port from FIRST_PORT."""
    while True:
        listener = socket.socket()
        try:
            listener.bind(("127.0.0.1", random.randrange(FIRST_PORT, 65536)))
        except OSError:
            listener.close()
            continue
        listener.listen()
        return listener


def install_run_command(docker, env, name):
    """Give the container this script, with RUN_COMMAND to run `run`."""
    script = f"{SUPPORT_IN_IMAGE}/android_emulator.py"
    with open(__file__, "rb") as source:
        contents = source.read()
    for destination, data in (
        (script, contents),
        (RUN_COMMAND, f'#!/bin/sh\nexec python3 {script} run "$@"\n'.encode()),
    ):
        subprocess.run(
            [
                docker,
                "exec",
                "-i",
                "--user",
                "root",
                name,
                "sh",
                "-c",
                'mkdir -p "$(dirname "$1")" && cat > "$1" && chmod 755 "$1"',
                "install",
                destination,
            ],
            input=data,
            env=env,
            check=True,
        )


def set_container_env(docker, env, name, key, value):
    subprocess.run(
        [docker, "exec", name, "python3", "-c", SET_ENV, ENV_FILE, key, value],
        env=env,
        check=True,
    )


def serve(args):
    """Serve emulator requests for one container until it stops."""
    host_platform()
    directory = container_dir(args.name)
    directory.mkdir(parents=True, exist_ok=True)
    # Held while this process runs, so a container has one service; the OS
    # releases it even if the process is killed.
    with open(directory / "service.lock", "w", encoding="utf-8") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            log(f"{args.name} already has an emulator service")
            return
        serve_container(args)


def serve_container(args):
    # pylint: disable-next=import-outside-toplevel
    from build_brave_image import docker_connection

    docker, env = docker_connection(args.docker)
    container = json.loads(
        subprocess.run(
            [docker, "container", "inspect", args.name],
            env=env,
            check=True,
            text=True,
            stdout=subprocess.PIPE,
        ).stdout
    )[0]
    if platform.system() == "Linux":
        if container["HostConfig"]["NetworkMode"] != "host":
            raise RuntimeError(
                f"{args.name} doesn't use host networking, so it can't reach "
                "this host's localhost. Recreate it with create_container.py"
            )
        host = "127.0.0.1"
    else:
        host = "host.docker.internal"
    with subprocess.Popen(
        [docker, "wait", container["Id"]],
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
    ) as waiter:
        # SIGTERM and closing the terminal stop emulators like Ctrl-C does.
        for number in (signal.SIGTERM, signal.SIGHUP):
            signal.signal(number, lambda *_: sys.exit(0))
        with listen() as listener:
            address = f"{host}:{listener.getsockname()[1]}"
            install_run_command(docker, env, args.name)
            set_container_env(docker, env, args.name, ENV_KEY, address)
            log(f"Serving {args.name} on {address}")
            try:
                while True:
                    ready, _, _ = select.select(
                        [listener, waiter.stdout], [], []
                    )
                    if waiter.stdout in ready:
                        break
                    connection, _ = listener.accept()
                    with connection:
                        if serve_request(
                            connection, docker, env, args.name, waiter.stdout
                        ):
                            break
            except KeyboardInterrupt:
                pass
            finally:
                if waiter.poll() is None:
                    waiter.kill()
        log(f"Stopped serving {args.name}")


def run_with_emulator(args):
    """Run a command in a container with an emulator from its host service.

    The command connects to the emulator with ADB_SERVER_SOCKET, for example
    `pnpm run test ... --manual_android_test_device`. The service stops the
    emulator when this exits.
    """
    address = None
    if os.path.exists(ENV_FILE):
        address = read_properties(ENV_FILE).get(ENV_KEY)
    if not address:
        raise RuntimeError(
            "This container has no emulator service; start the container "
            "with tools/docker/create_container.py on the host"
        )
    host, port = address.rsplit(":", 1)
    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    if not command:
        raise RuntimeError("Give the command to run after --")
    try:
        connection = socket.create_connection((host, int(port)))
    except OSError as error:
        raise RuntimeError(
            f"The container's emulator service at {address} isn't running: "
            f"{error}. Restart the container with create_container.py, or run "
            "android_emulator.py serve --name NAME on the host"
        ) from error
    with connection:
        log(f"Starting {args.config}")
        reply(connection, {"config": args.config})
        with connection.makefile("rb") as stream:
            response = json.loads(stream.readline() or b"{}")
        if "adb_port" not in response:
            raise RuntimeError(
                response.get("error", "The emulator service didn't reply")
            )
        socket_address = f"tcp:{host}:{response['adb_port']}"
        log(f"Running with ADB_SERVER_SOCKET={socket_address}")
        return subprocess.run(
            command,
            env={**os.environ, "ADB_SERVER_SOCKET": socket_address},
            check=False,
        ).returncode


def parse_args(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
        allow_abbrev=False,
    )
    parser.add_argument(
        "--docker",
        metavar="EXECUTABLE",
        help="Docker executable (default: docker from PATH)",
    )
    commands = parser.add_subparsers(dest="command_name", required=True)
    serve_parser = commands.add_parser("serve")
    serve_parser.add_argument("--name", required=True, help="Container name")
    serve_parser.set_defaults(func=serve)
    fetch_parser = commands.add_parser(
        "fetch",
        help="Download the macOS emulator and adb in a container",
    )
    fetch_parser.add_argument(
        "--name", help="Container to fetch into (default: this container)"
    )
    fetch_parser.set_defaults(func=fetch)
    run_parser = commands.add_parser(
        "run",
        help="In a container, run a command with an emulator for --config",
    )
    run_parser.add_argument(
        "--config",
        required=True,
        help="AVD config in tools/android/avd/proto",
    )
    run_parser.add_argument(
        "command", nargs=argparse.REMAINDER, help="-- and the command to run"
    )
    run_parser.set_defaults(func=run_with_emulator)
    args = parser.parse_args(argv)
    # The name is a directory under root_dir().
    if getattr(args, "name", None) is not None and not re.fullmatch(
        CONTAINER_NAME_PATTERN, args.name
    ):
        parser.error("--name must be a Docker container name")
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
