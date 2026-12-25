# Brave checkout image

`Dockerfile` and `build_brave_image.py` build a reusable Linux x64 image with
Brave and dependencies for macOS x64, Windows x64, Linux x64, and Android x64.
`create_container.py` starts persistent development containers from that image.

Each script's `--help` is the reference for its requirements, credentials,
Docker selection, SSH setup, Node and pnpm selection, and failure recovery. Run
these from the brave-core checkout.

## Build an image

```sh
python3 tools/docker/build_brave_image.py --help
python3 tools/docker/build_brave_image.py v1.101.39
```

Use the exact image tag the builder prints. It doesn't create a `latest` tag.

## Create a development container

Load your GitHub key into the host's SSH agent first.

```bash
brave_image=brave-linux-build:v1.101.39
brave_container=brave-dev
brave_docker=(docker)
python3 tools/docker/create_container.py --help
python3 tools/docker/create_container.py \
  --image "$brave_image" --name "$brave_container"
```

Use the same `DOCKER_HOST` or `DOCKER_CONTEXT` for later Docker commands.

The image already configures remote execution in `/workspace/src/brave/.env`,
with `use_remoteexec=true`, service `rbe.ba.brave.com:443`, and the mTLS paths
under `/run/brave-rbe`. It also sets `SISO_CREDENTIAL_HELPER=mTLS`. No
credential contents are copied into the image.

The image entrypoint restores the Windows SDK's case-insensitive FUSE mount on
every start when the cached SDK is present, so the FUSE device and capabilities
are required even for other targets. Startup doesn't sync or build sources.

## Configure Git and build

Verify the remote-build mounts and GitHub repository access:

```bash
"${brave_docker[@]}" exec --workdir /workspace/src/brave \
  "$brave_container" bash -c '
    set -euo pipefail
    test -r "$RBE_tls_client_auth_cert"
    test -r "$RBE_tls_client_auth_key"
    git ls-remote origin HEAD
  '
```

The checkout initially contains the image's ref. If you select a different ref,
synchronize all the platforms baked into the image so sync keeps their cached
packages. First update Node and pnpm for that checkout, then build the desired
platform and target:

```bash
# Run after selecting a different ref inside the container.
python3 tools/docker/create_container.py --setup-toolchain --name "$brave_container"
"${brave_docker[@]}" exec --workdir /workspace/src/brave --env CI=true \
  "$brave_container" pnpm run sync \
  --target_os linux,ios,mac,win,android --target_arch x64,arm64

"${brave_docker[@]}" exec --workdir /workspace/src/brave \
  "$brave_container" brave-build Component \
  --target_os linux --target_arch x64 --target brave

# Open a shell, or stop and later restart the persistent container.
"${brave_docker[@]}" exec --workdir /workspace/src/brave -it \
  "$brave_container" bash
"${brave_docker[@]}" stop "$brave_container"
"${brave_docker[@]}" start "$brave_container"
```

`brave-build` forwards arguments to `pnpm run build`. Android falls back to a
Static build when Component is selected.

For containers created before cipd metadata was copied at creation, run
`--copy-cipd-metadata --name "$brave_container"` once, while no sync is running.

For callers preparing development builds, `selected_platforms()` in
`build_brave_image.py` defaults to Linux x64 when no requested or saved platform
is available. Explicit selections take precedence, followed by the last build's
platforms.

## Run Android tests on a host emulator

Containers can't run the Android emulator, so `android_emulator.py` runs the AVD
from a `tools/android/avd/proto` config on the host, for `pnpm run test` in the
container to use. It needs an x86_64 Linux host with KVM or an x86_64 macOS
host. Run it on the host:

```sh
python3 tools/docker/android_emulator.py --help
python3 tools/docker/android_emulator.py install --name "$brave_container"
python3 tools/docker/android_emulator.py start --name "$brave_container" &
python3 tools/docker/android_emulator.py exec --name "$brave_container" -- \
  pnpm run test brave_java_unit_tests Static \
  --target_os=android --target_arch=x64 \
  --filter='PasswordSettingsSearchTest*' --manual_android_test_device
kill %1
```

Wait for `start` to report that the emulator is up before running `exec`.
`start` runs until it's interrupted or ended, and then stops the emulator and
its adb server. `--manual_android_test_device` makes `pnpm run test` use the
connected emulator instead of launching one. Filters match test names, so a
class needs a wildcard, such as `PasswordSettingsSearchTest*`. Use `--config`
for other AVDs, and `start --server-port --console-port` for more emulators.

adb servers listen only on the host's localhost. On Linux, containers reach them
through host networking, which `create_container.py` sets up there; recreate
Linux containers created before that to use the emulator.

## Verify the tooling

Presubmit runs the tooling tests, which need no Docker or remote build
credentials. To run them directly:

```sh
python3 -m unittest discover -s tools/docker -p '*_test.py'
```
