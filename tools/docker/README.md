# Docker development containers

These scripts give you a Brave checkout in a Docker container that's already
synced and built, so you can start working on a branch without waiting for a
full sync and build.

- `build_brave_image.py` builds an image with a synced checkout and builds for
  Linux, macOS, and Windows (Component) and Android (Static), all x64.
- `create_container.py` creates a long-lived development container from that
  image.
- `android_emulator_service.py` runs an Android emulator on your machine for
  Android tests in a container.

Run them from your brave-core checkout. Each script's `--help` has the details.

## Before you start

You need:

- Docker, with containers running on x64 Linux. Docker Desktop and OrbStack both
  work.
- Python 3.11 or newer.
- Brave's remote build credentials in `~/.reclient/engflow.crt` and
  `~/.reclient/engflow.key`.
- Your GitHub SSH key loaded in your SSH agent (`ssh-add`). Without an agent,
  pass the key to `create_container.py` with `--ssh-key`.
- GitHub's host keys in `~/.ssh/known_hosts`, for example from connecting to
  GitHub with `ssh` once.
- `user.name` and `user.email` set in your Git config. The container uses them
  for commits.

## Build an image

```sh
python3 tools/docker/build_brave_image.py v1.101.39
```

Pass a brave-core branch or tag; the default is `master`. The build takes a
while, because it syncs every platform and builds four of them. When it
finishes, it prints the image name, such as `brave-linux-build:v1.101.39`.

If the build fails, run the same command again to pick up where it left off.

## Create a container

```sh
python3 tools/docker/create_container.py \
  --image brave-linux-build:v1.101.39 --name brave-dev
```

The container keeps running in the background until you stop it, and keeps your
changes when you stop and start it again:

```sh
docker stop brave-dev
docker start brave-dev
```

Open a shell in it with:

```sh
docker exec -it --workdir /workspace/src/brave brave-dev bash
```

The checkout is in `/workspace/src/brave`.

## Build

Remote builds are already set up in the container. Build the way you would on
your own machine, with `brave-build` in place of `pnpm run build`:

```sh
docker exec --workdir /workspace/src/brave brave-dev \
  brave-build Component --target_os linux --target_arch x64 --target brave
```

The image's builds are reused, so only what changed gets rebuilt.

## Switch to another branch

After you check out another branch in the container, update Node and pnpm for
it, then sync before you build:

```sh
python3 tools/docker/create_container.py --setup-toolchain --name brave-dev
docker exec --workdir /workspace/src/brave brave-dev \
  pnpm run sync --target_os linux,ios,mac,win,android --target_arch x64,arm64
```

## Run Android tests

Containers can't run the Android emulator, so it runs on your machine instead.
When `create_container.py` starts a container, it also starts that container's
emulator service on your machine. It needs an x64 Mac, or x64 Linux with KVM.

Build the tests for Android x64 in the container, then run them through the
emulator test wrapper, which starts an emulator for the AVD config you name and
stops it when the tests finish:

```sh
docker exec --workdir /workspace/src/brave brave-dev \
  python3 /usr/local/lib/brave-docker/android_emulator_test_wrapper.py \
  --config android_33_google_apis_x64 -- \
  pnpm run test brave_java_unit_tests Static \
  --target_os=android --target_arch=x64 --filter='PasswordSettingsSearchTest*' \
  --manual_android_test_device
```

The config is one from `tools/android/avd/proto`. The first run for each config
takes longer, while it's installed on your machine.

On a Mac, the emulator needs a macOS build that the image includes. If you sync
to a Chromium release that pins a newer emulator, the wrapper says so; fetch it
into the container with:

```sh
python3 tools/docker/android_emulator_service.py fetch --name brave-dev
```

The service stops when the container stops. If you start a container with
`docker start` instead, start its service with:

```sh
python3 tools/docker/android_emulator_service.py serve --name brave-dev &
```

On Linux, the container needs to have been created by the current
`create_container.py` to reach the emulator. Recreate older containers.
