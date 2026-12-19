# Video Picture in Picture on macOS

This implementation is covered by the Brave repository’s MPL-2.0 license.

Brave keeps its existing video surface, media controls, floating level and
return-to-tab action. This controller attaches to the existing AppKit window.
Document Picture in Picture uses a different window.

* Release a drag to dock at the nearest corner. Hold Command for free placement.
* Push the window through an outside left or right edge to reveal a 32-point
  restore strip. Click the strip to return to the previous visible position.
  Return, Space and Escape also restore a focused window.
* On a shared edge, the window docks if tucking would put video on another
  display. A display change or an unreachable handle can trigger a restore.
* A permission overlay or browser-requested tuck takes precedence over dragging.
  Hiding or closing the window restores its visible bounds before caching them.

The window asks macOS to join Spaces and eligible fullscreen apps. The OS
controls visibility in exclusive fullscreen and protected contexts. The
controller yields to Chromium's temporary move between fullscreen Spaces.
Launch a separate test profile with `--disable-mac-corner-pip` to compare
the normal Brave implementation.

## Testing

From this directory, run the geometry and state tests with a C++17 compiler.
The second command enables AddressSanitizer and UndefinedBehaviorSanitizer.

```sh
bash tests/run.sh
bash tests/run.sh --sanitize
```

From a logged-in Mac desktop with Xcode command line tools installed, run
the standalone AppKit checks. These build a test window with the same
controller and no browser bindings. The fullscreen check starts a temporary
ad-hoc signed app. Leave it in front until the check finishes. A single
display makes the result easier to interpret.

```sh
bash tests/run_mac_smoke.sh --auto
bash tests/run_mac_smoke.sh --fullscreen
```

In a full Brave checkout, the standalone executables can also be built
with GN/Ninja on macOS using the `mac_pip_geometry_test`,
`mac_pip_state_test` and `mac_pip_window_smoke` targets. Run the binaries
directly; pass `--auto` to the window smoke executable. The separate-process
fullscreen setup remains in the shell runner above.

Build from `src/brave` and run the
`BraveVideoOverlayWindowViewsBoundsBrowserTest.*` tests in
`brave_browser_tests`. Open `tests/video_check.html` in the built browser,
then repeat with a normal video that has audio. Verify both edges, Command
placement, keyboard restore, changing video size, switching Spaces, entering
and leaving fullscreen in Brave and another app, a side Dock, disconnecting
a display, and closing during motion. Reopen from another tab and check the
visible bounds. Verify the permission prompt and browser-requested tucking
still work. Repeat with Reduce Motion and Reduce Transparency enabled.
