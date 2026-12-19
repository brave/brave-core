#!/usr/bin/env bash
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

set -euo pipefail
cd "$(dirname "$0")/.."
if [[ "$(uname -s)" != Darwin ]]; then
  echo "Requires a Mac with the macOS SDK and Xcode command-line tools." >&2
  exit 1
fi
case "${1:-}" in
  --auto|--build-only|--fullscreen|"") ;;
  *) echo "Usage: tests/run_mac_smoke.sh [--auto|--build-only|--fullscreen]" >&2; exit 2 ;;
esac
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
xcrun --sdk macosx clang++ -std=c++20 -fobjc-arc -fblocks -Wall -Wextra \
  -Wno-unused-parameter -Werror -framework AppKit \
  tests/mac_window_smoke.mm -o "$build/pip-window-smoke"
echo "AppKit standalone test compiled."
case "${1:-}" in
  --build-only) exit 0 ;;
  --fullscreen)
    # The foreground host must be a separate macOS application to prove that
    # joining the active Space is cross-process. Its test lifetime is bounded.
    app="$build/PiPFullscreenTest.app"
    mkdir -p "$app/Contents/MacOS"
    cp "$build/pip-window-smoke" "$app/Contents/MacOS/FullscreenTest"
    cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>org.nativepip.tests.FullscreenHost</string>
<key>CFBundleExecutable</key><string>FullscreenTest</string>
<key>CFBundleName</key><string>PiP Fullscreen Test</string>
<key>CFBundleVersion</key><string>1</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST
    /usr/bin/codesign --force --sign - "$app"
    echo "A temporary app will enter fullscreen. Leave it in front until it closes."
    "$build/pip-window-smoke" --observe "$build" &
    observer=$!
    for ((i=0; i<100; ++i)); do
      [[ ! -f "$build/observer.ready" ]] || break
      kill -0 "$observer" 2>/dev/null || break
      sleep 0.1
    done
    if [[ ! -f "$build/observer.ready" ]]; then
      echo "Observer never became ready." >&2
      wait "$observer" || true
      exit 1
    fi
    /usr/bin/open -n -W "$app" --args --host "$build" &
    host=$!
    result=0
    wait "$observer" || result=$?
    touch "$build/observer.done"
    wait "$host" || result=1
    exit "$result"
    ;;
  *) "$build/pip-window-smoke" "$@" ;;
esac
