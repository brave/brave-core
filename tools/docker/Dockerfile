# syntax=docker/dockerfile:1
# check=skip=SecretsUsedInArgOrEnv
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Shared Linux x64 checkout and build dependencies; refresh for new Chromium majors.
# https://github.com/brave/brave-browser/wiki/Linux-Development-Environment
FROM ubuntu:24.04 AS checkout
ARG DEBIAN_FRONTEND=noninteractive
ARG BUILD_UID=1001
ARG BUILD_GID=1001

# Only what's needed before install-build-deps.sh, which installs Chromium's
# build dependencies after `pnpm run init`, or what it doesn't install itself.
RUN apt-get update && apt-get install -y --no-install-recommends \
    # Required for Ubuntu by the Linux development wiki.
    build-essential \
    # HTTPS for the clone, the Node download, npm, and cipd.
    ca-certificates \
    # depot_tools' cipd bootstrap downloads the cipd client with curl.
    curl \
    # install-build-deps.py runs `file -L /sbin/init` to pick packages.
    file \
    # ciopfs mount for the Windows SDK, in its sync hook and the entrypoint.
    fuse \
    # install-build-deps.py checks the distribution with lsb_release.
    lsb-release \
    # GitHub SSH authentication and SSH commit signing.
    openssh-client \
    # depot_tools, install-build-deps, and the Node/pnpm setup.
    python3 \
    # Scripts with `#!/usr/bin/env python`, such as script/deps.py.
    python-is-python3 \
    # add-apt-repository for the Git PPA below.
    software-properties-common \
    # install-build-deps.py runs `sudo apt-get` even as root.
    sudo \
    # Brave sync hooks: script/lib/util.py and tools/cr/tarball_installer.py.
    unzip \
    # Extracting Node's .tar.xz during the Node/pnpm setup.
    xz-utils \
    # Chromium requires Git later than 2.46.0; Ubuntu 24.04 ships 2.43.
    && add-apt-repository --yes ppa:git-core/ppa \
    && apt-get update && apt-get install -y --no-install-recommends git \
    && git --version \
    && dpkg --compare-versions "$(git --version | cut -d ' ' -f 3)" ge 2.46.0

# The base image's unused ubuntu account can hold BUILD_UID. OpenSSH looks up
# the home directory by UID, so builder must be the only account with it.
RUN userdel --remove ubuntu \
    && if ! getent group "${BUILD_GID}" >/dev/null; then \
      groupadd --gid "${BUILD_GID}" builder; \
    fi \
    && useradd --uid "${BUILD_UID}" --gid "${BUILD_GID}" \
       --create-home --home-dir /home/builder --shell /bin/bash builder \
    && install -d -o "${BUILD_UID}" -g "${BUILD_GID}" /workspace

# Credential settings contain paths and a helper mode; credentials are runtime mounts.
ENV LANG=en_US.UTF-8 \
    RBE_service=rbe.ba.brave.com:443 \
    RBE_tls_client_auth_cert=/run/brave-rbe/engflow.crt \
    RBE_tls_client_auth_key=/run/brave-rbe/engflow.key \
    SISO_CREDENTIAL_HELPER=mTLS

COPY --chmod=755 <<'ENTRYPOINT' /usr/local/bin/brave-container-entrypoint
#!/bin/bash
set -euo pipefail
sdk=/workspace/src/third_party/depot_tools/win_toolchain/vs_files
# The bootstrap image has no SDK yet; init hooks create its first mount.
if [[ -d "${sdk}.ciopfs" ]] && ! mountpoint -q "$sdk"; then
  mkdir -p "$sdk"
  /workspace/src/build/ciopfs -o use_ino "${sdk}.ciopfs" "$sdk"
fi
exec "$@"
ENTRYPOINT

COPY --chmod=755 <<'BUILD' /usr/local/bin/brave-build
#!/bin/bash
set -euo pipefail
test -r "$RBE_tls_client_auth_cert"
test -r "$RBE_tls_client_auth_key"
exec pnpm run build "$@"
BUILD

COPY --chmod=755 <<'SYNC' /usr/local/bin/brave-linux-build
#!/bin/bash
set -euo pipefail
cd /workspace/src/brave
if [[ ${1:-} == --sync ]]; then
  exec pnpm run sync
fi
exec brave-build "$@"
SYNC

ARG BRAVE_HEAD
LABEL io.brave.checkout.format="6" io.brave.checkout.head="${BRAVE_HEAD}"
USER builder
WORKDIR /workspace
RUN git clone https://github.com/brave/brave-core.git src/brave \
    && git -C src/brave checkout --detach "${BRAVE_HEAD}"

WORKDIR /workspace/src/brave
COPY create_container.py build_brave_image.py android_emulator_test_wrapper.py \
  /usr/local/lib/brave-docker/
USER root
RUN python3 /usr/local/lib/brave-docker/create_container.py --install-toolchain
USER builder
RUN <<'CONFIG'
cat > .env <<EOF
use_remoteexec=true
rbe_service=${RBE_service}
rbe_tls_client_auth_cert=${RBE_tls_client_auth_cert}
rbe_tls_client_auth_key=${RBE_tls_client_auth_key}
siso_cache_dir=/home/builder/.cache/brave/siso
quiet=false
EOF
CONFIG
# The image launcher synchronizes and builds this stage in a credential-mounted container.
ENTRYPOINT ["/usr/local/bin/brave-container-entrypoint"]
CMD ["sleep", "infinity"]

FROM checkout AS checkout-cached
# Enable the Git cache only when the image launcher supplies one.
COPY --from=git_cache --chown=${BUILD_UID}:${BUILD_GID} / /home/builder/.cache/brave/git/
RUN echo 'git_cache_path=/home/builder/.cache/brave/git' >> .env
