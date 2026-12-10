# Mini Brave — Implementation Plan

Companion to [spec.md](spec.md). Paths are relative to `src/` unless they start
with `brave/`. Prefer `chromium_src` overrides; use patches or plaster
(`brave/docs/plaster.md`) only for switch cases and enum values.

## Implementation status

What this PR implements, and where it deviates from the phases below.

- **Done:** Phases 1–6, Phase 5b (launcher) and Phase 7.
- **Not done:** customizing the hotkey from the Mini Brave settings rows (it
  can be changed through the `brave.mini_brave.hotkey` local-state pref),
  showing in settings that the hotkey couldn't be registered, and the expand
  animation.

Deviations from the plan:

- **Promotion command.** A new Brave command, `IDC_OPEN_MINI_BRAVE_IN_BRAVE`,
  is used instead of reusing `IDC_OPEN_IN_CHROME`, whose enabled state upstream
  keeps resetting to "web apps only". `IDC_SHOW_AS_TAB` (and, on Windows and
  Linux, Ctrl+Shift+O) is remapped to it in Mini Brave windows.
- **Toolbar buttons.** Home, split view and profile buttons are not created in
  Mini Brave windows (plaster on `ToolbarView::Init`), rather than hidden.
- **macOS cold start (Phase 0.1).** Links arrive just _after_
  `-applicationDidFinishLaunching:`. `StartupBrowserCreator::Start()` is
  deferred, and `NSApplicationLaunchIsDefaultLaunchKey == NO` tells the app it
  was launched to open URLs. The regular startup is then kept until the user
  clicks the Dock icon (which restores the session), or run if no link arrives
  within 2 seconds.
- **Session (Phase 0.2).** Verified manually: a process run with only Mini
  Brave windows writes no new `Session_*` file, so the previous normal session
  is restored afterwards. No guard was needed.
- **Window size.** `WindowSizer` sized new windows after the last active normal
  window; Mini Brave windows now use their own saved placement (plaster on
  `window_sizer.cc`).
- **Launcher (Phase 5b).** `MiniBraveLauncher` is a window feature, created by
  `BraveBrowserWindowFeatures` for `TYPE_MINI` windows; its views
  implementation lives in `//brave/browser/ui/views/mini_brave`. The collapsed
  window keeps the system title bar instead of becoming frameless, which avoids
  switching frame types at runtime. Everything in the toolbar but the location
  bar is hidden while collapsed, and on macOS the usual minimum window aspect
  ratio is skipped. Pressing the hotkey again focuses an open launcher. An empty
  Mini Brave window is titled "Mini Brave".
- **Settings.** A "Mini Brave" section in Settings › Content
  (`settings-brave-content-mini-brave`, like the Containers and Playlist
  sections) holds the on/off toggle (`brave.mini_brave.enabled`) and the
  external links toggle, which is disabled while Mini Brave is off. The hotkey
  toggle under Get started only shows while Mini Brave is on.
- **Linux hotkey.** On the XDG global shortcuts portal, the hotkey is offered
  through `GlobalAcceleratorListener::OnCommandsChanged()`.
- **Linux links.** Linux has no launch signal like Windows' `--single-argument`,
  so the desktop entry adds one: a plaster on `desktop.template` (shared by the
  deb, rpm, snap and flatpak packages) makes its `Exec` line pass
  `--source-desktop-entry`. xdg-open and the desktop's link handling launch the
  default browser through that entry, both cold and through
  `ProcessCommandLineAlreadyRunning`. Apps that run the browser directly
  (`$BROWSER`, `x-www-browser`) skip it, so their links keep opening in a
  normal window. Launching from the app menu passes the switch without a URL,
  which is ignored, and restarts drop the URLs.
- **Profile switcher (spec §3.9).** `MiniBraveProfileButton`
  (`//brave/browser/ui/views/mini_brave`) subclasses
  `BraveAvatarToolbarButton` and is added by `BraveToolbarView` right before the
  app menu; it isn't the toolbar's `avatar_`, which stays unset. Its menu calls
  `ReopenInProfile()`, which opens the page in a new Mini Brave window at the
  same bounds and stores the profile in `brave.mini_brave.profile`.
  `LoadProfileForMiniBrave()` resolves that profile, falling back to the
  previous choice, for external links (all platforms) and the hotkey. It
  holds a `ScopedKeepAlive` while the profile loads.
- **Traffic Control (spec §3.10).** `TrafficControlApplier` calls
  `NavigateInReplacedTab()` for Mini Brave windows: it creates the tab's new
  WebContents in the target storage partition, adds it, navigates it, then
  closes the old tab, so the window always keeps a tab.

## Phase 0 — Spikes (de-risk before coding)

1. **macOS cold start ordering.** `ChromeBrowserMainParts` calls
   `StartupBrowserCreator::Start()` (`chrome/browser/chrome_browser_main.cc`
   ~2162). That creates the normal window _before_ `-application:openURLs:` is
   delivered, which is queued in `_startupTabs` until
   `applicationDidFinishLaunching` (`chrome/browser/app_controller_mac.mm`
   1252-1345). Evaluate:
   - (a) In the Brave `Start()` wrapper
     (`brave/chromium_src/chrome/browser/ui/startup/startup_browser_creator.cc`
     ~164-203), when `kMiniBrave` and the pref are on, defer the browser
     launch on macOS until `BraveAppController` sees
     `applicationDidFinishLaunching`. Then decide using
     `NSApplicationLaunchIsDefaultLaunchKey == NO` and a non-empty
     `_startupTabs`: open Mini Brave only, or run the deferred normal launch.
   - (b) Check whether the pending `kAEGetURL` event can be read before
     `Start()` (e.g. `NSAppleEventManager` / launch services info).
   - Fallback if neither is safe: on macOS cold start, run normal startup and
     then open the mini window.
2. **Normal-session preservation.** Mini windows themselves are never
   persisted, and losing them is accepted. What we must verify is that a process
   lifetime containing only `omit_from_session_restore` windows does not
   overwrite the previous _normal_ session. Relevant code:
   `chrome/browser/sessions/session_service.cc` (`IsRelevantWindowType` 177-181)
   and `session_service_base.cc` (`ShouldTrackBrowser` 871-909).

   Test scenario:

   1. Quit with N normal tabs.
   2. Cold-start Brave from an external link, so only a mini window opens.
   3. Close it and quit.
   4. Relaunch normally and expect the N tabs back.

   Also check that the session is restored when the first normal window opens
   later, both through `GetOrCreateBrowser(..., should_trigger_session_restore)`
   and through a Dock reopen.

   **Fallback guard:** keep the `SessionService` from committing a new session
   or rotating the "last session" until the first `TYPE_NORMAL` window opens. Do
   this in a chromium_src override of `session_service.cc`.

3. **Popup layout with a full toolbar.** Confirm `BrowserViewPopupLayoutImpl`
   (`chrome/browser/ui/views/frame/layout/browser_view_layout.cc` 137-168) lays
   out a `kNormal` toolbar correctly. If it doesn't, use
   `BraveBrowserViewTabbedLayoutImpl` with no tab strip.

## Phase 1 — `TYPE_MINI` core

New component `brave/browser/ui/mini_brave/`. Model it on
`brave/browser/ui/focus_mode/`: `BUILD.gn`, `features.{h,cc}`, `pref_names.h`,
`prefs.{h,cc}`, `mini_brave_utils.{h,cc}`.

- `features`: `kMiniBrave`. Add a brave://flags entry in
  `brave/browser/about_flags.cc` (pattern at 765-779).
- `mini_brave_utils`:
  - `IsMiniBrowser(const BrowserWindowInterface*)`
  - `IsMiniBraveEnabled()`
  - `ShouldOpenExternalLinksInMini(PrefService* local_state)`
- `mini_brave_launcher.{h,cc}`:
  `OpenMiniBrowser(Profile*, const GURL&, OpenOptions)`.
  - Builds `BrowserWindowCreateParams(TYPE_MINI, profile, gesture)` with:
    - `omit_from_session_restore = true`
    - `should_trigger_session_restore = false`
    - initial bounds from the placement pref, or a centered default of about
      1000×700
  - Calls `CreateBrowserWindow`, then `Navigate` (`NavigateParams`,
    `CURRENT_TAB`, `PAGE_TRANSITION_AUTO_TOPLEVEL`, plus the untrusted-launch
    initiator semantics from `startup_browser_creator_impl.cc` 448-454), then
    `Show()`.
  - Option `focus_omnibox` is for the hotkey.

Upstream changes. Every exhaustive switch on `Type` needs a case:

| File                                                                                                              | Change                                                                                                                                                                                                               |
| ----------------------------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `chrome/browser/ui/browser_window/public/browser_window_interface.h` 127-162                                      | Add `TYPE_MINI` inside `#if !BUILDFLAG(IS_ANDROID)` (keeps it out of the Java enum)                                                                                                                                |
| `chrome/browser/ui/window_feature_controller/window_feature_controller.{h,cc}`                                    | Add `MiniBrowserSupportsWindowFeature` to the existing patch and override. TitleBar and Toolbar/LocationBar follow fullscreen (`check_can_support \|\| !IsFullscreen()`); TabStrip, BookmarkBar and None are false |
| `chrome/browser/ui/views/frame/layout/browser_view_layout.cc` 143-167                                             | Popup layout (or tabbed, per Phase 0.3)                                                                                                                                                                              |
| `chrome/browser/extensions/browser_extension_window_controller.cc` 78-106                                         | Report `"popup"`                                                                                                                                                                                                     |
| `chrome/browser/sessions/session_service_utils.cc` 9-27                                                           | Map to `TYPE_POPUP` (also omitted)                                                                                                                                                                                   |
| `chrome/browser/ui/browser_window_state.cc` 48-62                                                                 | Own placement key, e.g. `"brave_mini_window_placement"`                                                                                                                                                            |
| `chrome/browser/history/history_tab_helper.cc` 183-193                                                            | Treat like normal/tabbed                                                                                                                                                                                             |
| `chrome/browser/search_engine_choice/search_engine_choice_dialog_service.cc` 57-67                                | Not supported                                                                                                                                                                                                        |
| `chrome/browser/web_applications/web_app_navigation_capturing_parameterized_browsertest.cc` `BrowserTypeToString` | Return `"TYPE_MINI"` (upstream test; only built by `brave:all`)                                                                                                                                                    |
| `chrome/browser/ui/views/toolbar/toolbar_view.cc` 196-209 `GetDisplayMode`                                        | Return `kNormal` for `TYPE_MINI` (chromium_src wrapper). Needed for back/forward/reload, an editable omnibox, extensions and the app menu                                                                          |
| `chrome/browser/ui/views/frame/browser_native_widget_mac.mm` 735-760, `browser_frame_view_mac.mm` 474             | Use the system title bar (popup-style frame); confirm visually                                                                                                                                                       |
| `chrome/browser/ui/browser_browsertest.cc` `StartMaximized`                                                       | Upstream asks for this when a type is added (Brave test equivalent)                                                                                                                                                  |

What we get without extra work (verify with tests rather than code):

- **New tabs go to the normal window.** `WindowCanOpenTabs`
  (`chrome/browser/ui/navigator/browser_navigator.cc` 129-148) uses
  `CanSupportWindowFeature(kFeatureTabStrip)`, so NEW\_\*\_TAB from a mini
  window, Ctrl+T and Alt+Enter in the omnibox land in `FindTabbedBrowser()`.
- **Mini windows are ignored where a tabbed window is required.**
  `FindTabbedBrowser` (`profile_browser_collection.cc` 27-52) skips them, and so
  do:
  - sidebar (`brave/browser/ui/sidebar/sidebar_utils.cc` 105)
  - vertical tabs (`vertical_tab_controller.cc` 75)
  - focus mode, workspaces, tree tabs, shared pinned tabs
  - Leo tab-transfer bridge
  - playlist commands
  - normal-window commands (`browser_command_controller.cc` 1910+)
- **Closing the last tab closes the window**
  (`brave/browser/ui/tabs/closing_last_tab_controller.cc` 88-93).
- **Tab drag in or out is rejected** (`tab_drag_controller.cc` 3193-3216).

Audit, because these features are not gated by window type: Rewards panel,
Shields cache, VPN controller, email aliases, screenshot
(`brave_browser_window_features.cc`). Keep or skip each one in line with the
spec matrix.

## Phase 2 — Mini window UI

- **`BraveToolbarView`** (`brave/browser/ui/views/toolbar/brave_toolbar_view.cc`
  221+):
  - When `IsMiniBrowser`, skip these buttons: bookmark, side-panel, wallet,
    Leo, screenshot, VPN, vertical-tab toggle, tab-strip combo, workspaces.
  - Hide home, split-tabs, avatar and Glic from the upstream `kNormal` set. Use
    the visibility setters, or command disabling, which already happens for
    non-normal windows.
  - Force the forward button visible (`SetForwardButtonVisibility`, see
    `toolbar_view.cc` 674-679), since the spec includes Forward.
- **`OpenInBraveButton`** (`brave/browser/ui/views/mini_brave/`): a
  `ToolbarButton` with a label and a Leo icon (check
  `node_modules/@brave/nala/AGENTS.md` and `docs/best-practices/nala.md`). It
  runs `IDC_OPEN_IN_CHROME`; Brave already labels that "Open in Brave" in
  `brave/app/generate_command_metadata.py` 99/250.
- **`BraveLocationBarView`**: unchanged. It is editable because the toolbar is
  `kNormal`, so `is_popup_mode = false`. Shields and Rewards come through
  `BraveActionsContainer`. Check the minimum width in
  `brave_location_bar_view.cc` 278-280.
- **`MiniBraveAppMenuModel`** (`brave/browser/ui/toolbar/`): subclass or
  filter `BraveAppMenuModel` down to the items in spec §3.4. Select it wherever
  the app menu model is created for the window.
- **`BraveBrowserView`**: no sidebar or vertical-tab hosts, because those are
  already gated on `TYPE_NORMAL`. Decide whether to use rounded content corners
  (`brave_browser_view.cc` 214-218).

## Phase 3 — Promotion

- `mini_brave_promoter.{h,cc}`:
  `PromoteToNormalWindow(BrowserWindowInterface* mini_browser)`. Steps:
  1. `target = ProfileBrowserCollection::GetForProfile(p)->FindTabbedBrowser()`.
     If there is none, create a normal window with
     `should_trigger_session_restore = true`, so a Mini-only cold start
     restores the session first.
  2. `DetachWebContentsAtForInsertion(0)` from the mini window.
  3. Insert into `target` as active with inherit-opener, using
     `AppendWebContents` / `InsertWebContentsAt`. Copy the session-service
     bookkeeping from `web_app::ReparentWebContentsIntoBrowserImpl`
     (`web_app_launch_utils.cc` 329-433), but **do not call it directly**: it
     CHECKs `AreWebAppsEnabled`. The other pattern to follow is
     `chrome::ConvertPopupToTabbedBrowser` (`browser_commands.cc` 2044-2071).
  4. Show and activate `target`. The mini window closes by itself once its tab
     strip is empty.
- **Command wiring** in `brave/browser/ui/brave_browser_command_controller.cc`:
  - Add `IDC_OPEN_IN_CHROME` to `IsBraveOverrideCommands` (141-164).
  - Enable it for mini windows and run `PromoteToNormalWindow` from
    `ExecuteCommandWithDisposition...`.
  - Disable `IDC_SHOW_AS_TAB` for mini windows, so the system menu doesn't
    offer two ways to do the same thing.
- **Accelerator:**
  - **macOS:** add
    `{VKEY_O, EF_COMMAND_DOWN | EF_SHIFT_DOWN, IDC_OPEN_IN_CHROME}` to the Brave
    accelerator map
    (`brave/chromium_src/chrome/browser/ui/accelerator_table.cc`). It's free in
    Chromium (`accelerators_cocoa.mm` has only ⌘O → Open File, and ⌘⌥B is the
    Bookmarks Manager) and free in Brave. The command is only enabled in mini
    windows, so the shortcut does nothing elsewhere.
  - **Windows/Linux:** Ctrl+Shift+O is `IDC_SHOW_BOOKMARK_MANAGER`
    (`accelerator_table.cc` 149). In `BraveBrowserCommandController`, when the
    browser is a mini window, execute `IDC_SHOW_BOOKMARK_MANAGER` as promotion
    instead. That command is not in the mini app menu. Alternative: a
    per-window accelerator override in `BrowserView`. Normal windows are
    unchanged.

## Phase 4 — External link routing

- **Windows/Linux (warm and cold).** In the Brave wrappers in
  `brave/chromium_src/chrome/browser/ui/startup/startup_browser_creator.cc`
  (`Start` ~164-203, `ProcessCommandLineAlreadyRunning` ~210-221):
  - Treat the launch as external when all of these hold:
    - `kMiniBrave` and the pref are on
    - Windows: `HasSingleArgumentSwitch() || HasSwitch(kSourceSingleArgument)`
      (same check as `launch_mode_recorder.cc` 170-247)
    - the command-line tabs resolve to exactly one `http(s)` URL
  - If it is external:
    - Resolve the profile the way `GetStartupProfilePath` does.
    - Skip Mini Brave if `web_app::startup::MaybeHandleWebAppLaunch` claims
      the launch (protocol/file handlers).
    - Call `OpenMiniBrowser`.
    - On cold start, skip `LaunchBrowserForLastProfiles`, but still do the
      required startup work (profile init, first-run/FRE). If this is the first
      run, fall back to normal startup.
  - Linux: the same flow, keyed on `HasSwitch(kSourceDesktopEntry)` (see
    "Linux links" above).
- **macOS warm.** Override `-application:openURLs:` in
  `brave/browser/brave_app_controller_mac.mm`:
  - When enabled and every URL is http(s), route each one to `OpenMiniBrowser`
    using `RunInLastProfileSafely` (`app_controller_mac.mm` 517-521).
  - Otherwise call `super`.
  - Leave Handoff (`continueUserActivity:`) unchanged.
- **macOS cold.** Use the approach chosen in Phase 0.1.
- **Containers.** Brave's startup-tab container specifier
  (`brave_startup_tab_provider_impl.cc` 30-54) does not apply to plain URLs;
  confirm.

## Phase 5 — Global hotkey

- `MiniBraveHotkeyController` is a browser-process singleton, created in
  `BraveBrowserMainParts` (or `BraveBrowserProcessImpl`) after local state is
  ready. Model it on
  `chrome/browser/ui/omnibox/omnibox_everywhere/ omnibox_everywhere_controller.cc`
  345-382 and `glic_background_mode_manager.cc` 50-100.
  - Implements `ui::GlobalAcceleratorListener::Observer`.
  - Registers or unregisters on changes to `hotkey_enabled`, `hotkey` and the
    feature.
  - Handles the suspend toggle while shortcuts are being recorded in settings.
  - Handles a null `GetInstance()`.
  - On Linux, uses `IsRegistrationHandledExternally()` and the portal flow
    (`OnCommandsChanged` / `ExecuteCommand`).
- **Defaults:**
  - macOS: ⌘⌥⇧N (`VKEY_N`, `EF_COMMAND_DOWN | EF_ALT_DOWN | EF_SHIFT_DOWN`). It
    does not collide with ⌘⌥N, which Brave uses for Tor
    (`brave/chromium_src/chrome/browser/ui/accelerator_table.cc` 27-29).
  - Windows/Linux: Ctrl+Shift+Alt+N. Supported by `GlobalAcceleratorListenerWin`
    (`global_accelerator_listener_win.cc` 102-105). It doesn't conflict with
    `accelerator_table.cc`.
- **`OnKeyPressed`:**
  - If a launcher window is already open, focus it.
  - Otherwise pick the last active regular profile (or the last used one) and
    call `OpenMiniBrowser(profile, GURL(), {.launcher = true})`.
  - Never use a Private, Tor or Guest profile: if the active window is
    off-the-record, use `profile->GetOriginalProfile()`.
  - `OpenMiniBrowser` CHECKs that the profile is a regular one.
  - On macOS, also activate the app.

### Phase 5b — Launcher state (omnibox only)

A `TYPE_MINI` window created with `launcher = true` starts collapsed. The
state is kept on a per-window `MiniBraveLauncherController`, a user-data
object attached through `BraveBrowserWindowFeatures`, gated on `TYPE_MINI`.

- **Collapsed:**
  - Frameless, so `kFeatureTitleBar` is false while collapsed. That keeps
    "supports" consistent with "can support" (`CanSupport`).
  - Bounds equal the toolbar height and about 640px wide, centered on the active
    display.
  - Toolbar buttons and the contents container are hidden. Only the
    `BraveLocationBarView` is visible and focused.
- **Suggestions:** `OmniboxPopupViewViews` is its own `TYPE_POPUP` widget
  (`omnibox_popup_view_views.cc` 96-112), so it can extend below the small
  window. Verify placement on all three platforms, especially Linux/Wayland.
- **Expand when navigation is committed in the same tab:**
  - Observe the first `CURRENT_TAB` navigation, through
    `WebContentsObserver::DidStartNavigation` or an omnibox-accept hook.
  - Then restore the frame and toolbar and animate the bounds to Mini Brave
    size. Use `ui::Animation`, and honour `prefers-reduced-motion` and the
    OS-level setting.
  - Then call `LayoutRootViewIfNecessary` and `UpdateCommandState`.
- **New-tab dispositions** already go to the normal window
  (`WindowCanOpenTabs`). Close the launcher afterwards.
- **Dismiss:** Esc in an empty omnibox, the window losing activation, or the
  user clicking outside closes the window.
- **Risks:**
  - Frame changes at runtime: switching frameless ↔ framed may need the widget
    to be recreated on some platforms. If so, create the launcher as a separate
    frameless `TYPE_MINI` and transfer the WebContents on expand, using the
    same move as promotion.
  - Make sure the omnibox in a frameless window still gets keyboard focus on
    macOS (activation policy) and on Windows (foreground lock). Brave was in the
    background when the hotkey fired.
- Command ID: add `IDC_OPEN_MINI_BRAVE` (next free ID after 56482) to
  `brave/app/brave_command_ids.h`, and add `IDS_IDC_OPEN_MINI_BRAVE` to
  `brave/components/resources/commands.grdp`. This lets the command appear in
  brave://settings/system/shortcuts. The global binding itself comes from the
  pref, not the per-window accelerator table.

## Phase 6 — Prefs and settings

- **Local-state prefs** (`brave/browser/ui/mini_brave/prefs.cc`), registered
  from `brave/browser/brave_local_state_prefs.cc` (`RegisterLocalStatePrefs`
  178-318):
  - `open_external_links` (true)
  - `hotkey_enabled` (true)
  - `hotkey` (⌘⌥⇧N on macOS, Ctrl+Shift+Alt+N elsewhere)
- **Settings UI:** a toggle row in brave://settings › Get started under Default
  browser
  (`brave/browser/resources/settings/getting_started_page/ getting_started.html`
  18-35).
  - Show it only when `isMiniBraveEnabled` (`AddBoolean` in
    `brave/browser/ui/webui/settings/brave_settings_localized_strings_provider.cc`).
  - Add the prefs to the allowlist in
    `brave/browser/extensions/api/settings_private/brave_prefs_util.cc` (116+).
    Confirm the local-state prefs are exposed; Chromium does this for some, e.g.
    hardware acceleration. If not, add a small settings handler.
  - Strings go in `brave/app/brave_settings_strings.grdp`.

## Phase 7 — Tests

- **Unit:** `WindowFeatureController` matrix for `TYPE_MINI` (pattern:
  `window_feature_controller_unittest.cc`); hotkey controller with a fake
  `GlobalAcceleratorListener`; prefs defaults.
- **Browser tests** (`brave/browser/ui/mini_brave/*_browsertest.cc`):
  - Window creation and the feature matrix: no tab strip; `kNormal` toolbar with
    Brave buttons hidden; extensions container present.
  - `FindTabbedBrowser` ignores mini windows. Ctrl+T, `target=_blank` and
    Alt+Enter open in the normal window.
  - Promotion: the same `WebContents*` ends up in the target, the navigation
    entry count is unchanged, no new navigation starts, and the mini window
    closes. Also cover promotion with no normal window (creates one and triggers
    restore).
  - Session restore excludes mini windows, and the previous session survives a
    Mini-only process lifetime.
  - Extensions: `chrome.windows.getAll` reports `"popup"`, and `tabs.create`
    redirects.
  - Launcher:
    - The hotkey opens a collapsed window with the omnibox focused and no
      contents visible.
    - Enter expands the window and navigates inside it.
    - Alt/Cmd+Enter opens the page in the normal window and closes the launcher.
    - Esc and losing focus close it.
    - Pressing the hotkey again focuses the existing launcher.
    - When a Private or Tor window is active, the hotkey opens the launcher in
      the regular profile.
    - Interactive UI tests go in `*_interactive_uitest.cc`, because focus and
      activation are involved.
  - Shortcuts:
    - ⌘⇧O / Ctrl+Shift+O promotes from a mini window.
    - Ctrl+Shift+O still opens the Bookmarks Manager in normal windows.
  - Startup:
    - Windows: a command line with `--single-argument <url>`, both cold and
      through `ProcessCommandLineAlreadyRunning`.
    - Linux: a command line with `--source-desktop-entry <url>`, and that the
      switch alone (an app-menu launch) or a bare URL is ignored.
    - macOS: an `openURLs:` test (pattern: `app_controller_mac_browsertest.mm`).
    - Feature/pref off: unchanged behavior.
- Run the suites following `brave/docs/running_test_suites.md`. Before review,
  run the preflight skill (format, gn_check, presubmit, build, tests).

## Sequencing / PRs

1. Phase 0 spikes (no PR, findings written up).
2. PR1: Phase 1 (type, feature, launcher, upstream switch cases, tests).
3. PR2: Phase 2 (UI) and Phase 3 (promotion).
4. PR3: Phase 4 (external links, Windows plus macOS warm, then macOS cold).
5. PR4: Phase 5 (hotkey) and Phase 6 (settings).
6. PR5: Phase 5b (launcher state). Until it lands, the hotkey can fall back to
   opening an expanded mini window with the omnibox focused.

## Risks

- Every upstream rebase that adds a `Type` switch breaks the build. That's
  expected and easy to fix, but we must keep those cases in mind.
- macOS cold-start deferral touches startup ordering (Phase 0.1), and there is a
  fallback.
- Global hotkey conflicts or AltGr on Windows/Linux. Registration is best-effort
  and the UI shows when the shortcut is unavailable.
- Per-tab features are rebuilt on promotion, because moving a tab between window
  types creates a new tab object (`tab_strip_model.h` 351-366). Check that tab
  helpers which keep window-scoped state (Shields, Speedreader, Containers)
  survive.
