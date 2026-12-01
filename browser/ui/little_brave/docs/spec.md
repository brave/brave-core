# Little Brave — Spec

Status: Draft v1 · Plan: [plan.md](plan.md) · Platforms: macOS, Windows, Linux
(desktop only) Inspired by Arc's "Little Arc".

## 1. Summary

Little Brave is a small, single-tab Brave window. It opens when the user clicks
a link in another app (Brave must be the default browser) or presses a
system-wide hotkey. The user can read the page and handle it quickly without
seeing their existing tabs. One click ("Open in Brave") moves the page into
their main window without reloading it.

## 2. Goals / Non-goals

Goals

- Open links coming from other apps in a Little Brave window instead of a new
  tab in the last active window.
- A global hotkey opens an empty Little Brave window with the omnibox focused.
- "Open in Brave" moves the tab, with its live state and no reload, into the
  last active normal window of the same profile.
- Cold start from an external link shows only the Little Brave window. The
  user's previous session is kept and restored later.
- Gated by a feature flag and user-facing settings.

Non-goals (v1)

- Opening links inside Brave in Little Brave (e.g. a modifier-click).
- Picking which window or profile to move to.
- Android / iOS.
- Linux handoff detection: Linux has no reliable signal, so external links keep
  today's behavior there. The hotkey still works on Linux.
- P3A metrics.

## 3. User experience

### 3.1 Entry points

| Entry point           | macOS | Windows | Linux                        |
| --------------------- | ----- | ------- | ---------------------------- |
| Link from another app | Yes   | Yes     | No (v1)                      |
| Global hotkey         | Yes   | Yes     | Yes (XDG portal; may prompt) |

- The profile used is the same one external links use today (last used). Little
  Brave never opens in Private, Tor or Guest windows.
- Links that a web app's protocol or file handler claims keep their current
  behavior.
- The hotkey works only while the Brave process is running, on all platforms.

### 3.2 The window

- Smaller default size than a normal window, roughly 1000×700 and centered. Size
  and position are saved separately from normal and popup windows.
- Each Little Brave window has exactly one tab. Several Little Brave windows can
  be open at once.
- Little Brave windows are never saved anywhere: not in session restore, the
  tab-restore window list or workspaces. They are lost on quit, crash or cold
  start, and that is intended.
- Only the user's _normal_ session has to survive (§3.7).
- Closing the tab closes the window.

### 3.3 Feature matrix for `TYPE_LITTLE`

| Feature                                                          | Little Brave                              |
| ---------------------------------------------------------------- | ----------------------------------------- |
| Title bar (system/frame)                                         | Yes                                       |
| Tab strip (horizontal/vertical/tree)                             | No                                        |
| Bookmark bar                                                     | No                                        |
| Toolbar: Back, Forward, Reload                                   | Yes                                       |
| Toolbar: Home, split-tab, tab-search, avatar, side-panel button  | No                                        |
| Omnibox (editable, suggestions)                                  | Yes; Alt/Cmd+Enter opens in normal window |
| Location-bar Shields + Rewards                                   | Yes                                       |
| Extensions toolbar + pinned actions                              | Yes                                       |
| Brave toolbar buttons: Wallet, Leo, VPN, Screenshot, Bookmark    | No                                        |
| "Open in Brave" button (toolbar, trailing)                       | Yes                                       |
| App menu (⋮)                                                     | Yes, reduced (§3.4)                       |
| Sidebar / side panel (Leo, Playlist, Reading list…)              | No                                        |
| Split view, workspaces, focus mode, shared pinned tabs           | No                                        |
| Page actions (Speedreader, Wayback, Containers, PSST, Tor onion) | Yes (unchanged)                           |
| Find, zoom, print, save page, devtools, Shields shortcuts        | Yes                                       |
| New tab / Ctrl+T / Cmd+T                                         | Opens in the normal window                |
| Links with a new-tab/new-window disposition                      | Open in the normal window                 |
| `window.open` popups                                             | Normal popup behavior                     |
| Fullscreen                                                       | Yes                                       |

### 3.4 Reduced app menu

The menu contains:

- Open in Brave
- New window
- New private window
- Zoom
- Print
- Find
- Cast
- Save page as
- Copy link
- More tools ▸ Developer tools / Task manager
- Settings
- Help
- Exit

Removed:

- Tabs and tab groups
- Bookmarks submenus
- History submenu
- Sidebar options
- Downloads
- Extensions submenu (the toolbar container stays)
- Brave Wallet / VPN / Leo entries

### 3.5 Promotion ("Open in Brave")

Triggers:

- The toolbar button
- The app-menu item
- A keyboard shortcut: ⌘⇧O on macOS (free today); Ctrl+Shift+O on Windows/Linux.
  Ctrl+Shift+O is the Bookmarks Manager, so it is remapped **only inside little
  windows**, which don't offer the Bookmarks Manager. Normal windows keep the
  Bookmarks Manager.

Behavior:

1. Find the target: the last active `TYPE_NORMAL` window of the same profile on
   the current workspace.
2. If there's no such window, create one. If this is the first normal window
   since a Little-only cold start, run normal startup / session restore first,
   then add the tab.
3. Move the WebContents without reloading. Back/forward history, form state,
   scroll position, media and Shields settings all carry over.
4. Make the moved tab active, show and focus the target window, and close the
   little window.

### 3.6 Global hotkey

Default shortcuts (all platforms use the same keys):

- macOS: ⌘⌥⇧N.
  - ⌘⌥N is not used because it's Brave's New Private Window with Tor.
  - ⌘⌃N is not used because it clashes with Finder.
- Windows/Linux: Ctrl+Shift+Alt+N.
  - This works with Chromium's existing global-shortcut code, so no upstream
    patch is needed.
  - It avoids clashing with plain AltGr (Ctrl+Alt) combinations.

**Launcher state (omnibox only).** Pressing the hotkey opens a Little Brave
window in a collapsed "launcher" state:

- frameless and centered on the active screen;
- only as tall as the omnibox;
- no toolbar buttons and no web contents visible;
- omnibox focused, with Brave Search and regular suggestions. The suggestion
  list is its own popup window and opens below the bar, like Spotlight.

What happens next:

- **Enter (or picking a suggestion):** the window expands, with an animation
  (honouring reduced-motion), to the normal Little Brave size and loads the page
  in that window. A new-tab action such as Alt/Cmd+Enter opens the page in the
  normal window and closes the launcher.
- **Esc, an empty-omnibox blur, or clicking outside:** closes the launcher
  window.
- **Pressing the hotkey again while the launcher is open:** focuses the
  launcher.

If registration fails (e.g. the shortcut is taken), nothing happens and the
setting shows that the shortcut is unavailable.

### 3.7 Cold start (Brave not running)

- When an external link launches Brave, only the Little Brave window opens. No
  normal window, no session restore, no NTP.
- A process run that only ever had little windows must **not** overwrite the
  saved normal session. Little windows from that run are simply lost.
- The last session is kept and restored the next time a normal window opens:
  - Dock/taskbar reopen
  - New Window
  - Promotion
  - The hotkey does not count

### 3.8 Settings

- brave://settings › Content, last row of the "Content" section: toggle "Little
  Brave" (default on) turns the whole feature on or off.
- brave://settings › Get started, under "Default browser", shown while Little
  Brave is on:
  - Toggle: "Open links from other apps in Little Brave" (default on).
  - Toggle: "Open Little Brave with a keyboard shortcut" (default on, all
    platforms), with the shortcut shown.
- Customizing the shortcut in Get started: stretch goal.

## 4. Gating

- `base::Feature kLittleBrave` (default disabled), exposed in brave://flags.
- Local-state prefs, browser-wide, like the default-browser setting:
  - `brave.little_brave.enabled` (bool, the Settings › Content toggle)
  - `brave.little_brave.open_external_links` (bool)
  - `brave.little_brave.hotkey_enabled` (bool)
  - `brave.little_brave.hotkey` (string accelerator)
- Policy: none in v1. The feature is off whenever `kLittleBrave` is disabled.

## 5. Architecture decision

- Add a new window type, `BrowserWindowInterface::TYPE_LITTLE`, inside
  `#if !BUILDFLAG(IS_ANDROID)`.
- Rejected alternatives:

  - **"Little mode" on `TYPE_NORMAL`:** about 250 places treat `TYPE_NORMAL` as
    "tabbed main window". Among them:

    - `FindTabbedBrowser` (it would send links into the little window)
    - extensions
    - shared pinned tabs
    - session restore
    - sidebar, vertical tabs, workspaces

    Each would quietly leak into the little window.

  - **`TYPE_POPUP` + flag:** inherits popup meaning (web `window.open`,
    extension type "popup", shared window placement, the Mac popup frame).

- Upstream discourages new types. The cost is one enum patch plus about 7
  exhaustive switches (§ plan, Phase 1).
- The type is fixed when the window is created, because both `Browser::type_`
  and `WindowFeatureController::browser_type_` are `const`. Promotion therefore
  moves the WebContents into another window; the window itself never changes
  type. This is the same model as `ConvertPopupToTabbedBrowser` and
  `OpenInChrome`.

## 6. Edge cases

- **Profile deleted or locked:** fall back to today's path (profile picker or a
  normal window).
- **Little window fullscreen:** the toolbar hides as it does in a normal window.
  Promotion still works.
- **Brave quits while only little windows are open:** the session is not
  overwritten (verified in Phase 0).
- **Last little window closes on Windows/Linux:** the process exits as usual
  (unless background mode).
- **Promotion when the target window is in another space or virtual desktop:**
  bring it to the front; macOS's standard space switch is acceptable.
- **Extensions:** `chrome.windows` reports `type: "popup"`. `tabs.move` /
  `tabs.create` with the little window's ID are rejected or redirected the same
  way as for popups.
- **Enterprise:** `URLBlocklist` and the incognito-mode policy apply as usual.
  If the profile is forced incognito, there is no Little Brave; use today's
  path.

## 7. Success criteria

- Links from Mail, Slack, etc. open in a little window on macOS and Windows,
  whether Brave is already running or cold-starting.
- Promotion keeps the same `WebContents*` and does not start a new navigation.
- No regressions:
  - Session restore
  - `FindTabbedBrowser`
  - Extension window types
  - Brave features that only exist in normal windows

## 8. Open questions

Resolved:

- Open in Brave: ⌘⇧O / Ctrl+Shift+O, remapped only inside little windows (§3.5).
- Hotkey UI: launcher state, omnibox only (§3.6).
- Windows/Linux hotkey: Ctrl+Shift+Alt+N.
- macOS hotkey: ⌘⌥⇧N.
- The hotkey is on by default on all platforms.
- The hotkey never opens a Private, Tor or Guest little window. It always uses
  the last active (or last used) regular profile, even when the active window is
  private.

No open questions remain.
