# Mini Brave — Spec

Status: implemented behind the `brave-mini-brave` flag · Plan:
[plan.md](plan.md) · Platforms: macOS, Windows, Linux (desktop only)

Inspired by Arc's "Little Arc".

## 1. Summary

Mini Brave is a small, single-tab Brave window. It opens when the user clicks
a link in another app (Brave must be the default browser) or presses a
system-wide hotkey. The user can read the page and handle it quickly without
seeing their existing tabs. One click ("Open in Brave") moves the page into
their main window without reloading it.

## 2. Goals / Non-goals

Goals

- Open links coming from other apps in a Mini Brave window instead of a new
  tab in the last active window.
- A global hotkey opens an omnibox-only launcher that grows into a Mini Brave
  window once the user navigates.
- "Open in Brave" moves the tab, with its live state and no reload, into the
  last active normal window of the same profile.
- Cold start from an external link shows only the Mini Brave window. The
  user's previous session is kept and restored later.
- Gated by a feature flag and a user-facing on/off setting.

Non-goals (v1)

- Opening links inside Brave in Mini Brave (e.g. a modifier-click).
- Picking which window or profile to move to.
- Android / iOS.
- P3A metrics.

## 3. User experience

### 3.1 Entry points

| Entry point           | macOS | Windows | Linux                        |
| --------------------- | ----- | ------- | ---------------------------- |
| Link from another app | Yes   | Yes     | Yes (through xdg-open)       |
| Global hotkey         | Yes   | Yes     | Yes (XDG portal; may prompt) |

- On Linux, a link counts as coming from another app when it arrives through
  Brave's desktop entry, which is how xdg-open and the desktop's link handling
  open the default browser. Apps that run the browser directly (`$BROWSER`,
  `x-www-browser`) and URLs typed in a terminal keep today's behavior.

- The profile used is the one picked from the profile button (§3.9). Until one
  is picked, it is the same one external links use today (last used). Mini
  Brave never opens in Private, Tor or Guest windows.
- Links that a web app's protocol or file handler claims keep their current
  behavior, and so do anything other than `http(s)` links (e.g. files).
- Turning Mini Brave off in settings (§3.8) restores today's behavior for both
  entry points.
- The hotkey works only while the Brave process is running, on all platforms.

### 3.2 The window

- Smaller default size than a normal window: 1000×700, centered on the display
  new windows open on. Size and position are saved separately from normal and
  popup windows, and new Mini Brave windows don't copy the size of the last
  active normal window.
- Each Mini Brave window has exactly one tab. Several Mini Brave windows can
  be open at once.
- Mini Brave windows are never saved anywhere: not in session restore, the
  tab-restore window list or workspaces. They are lost on quit, crash or cold
  start, and that is intended.
- Only the user's _normal_ session has to survive (§3.7).
- Closing the tab closes the window.
- A Mini Brave window that hasn't loaded a page yet is titled "Mini Brave".

### 3.3 Feature matrix for `TYPE_MINI`

| Feature                                                          | Mini Brave                              |
| ---------------------------------------------------------------- | ----------------------------------------- |
| Title bar (system/frame)                                         | Yes                                       |
| Tab strip (horizontal/vertical/tree)                             | No                                        |
| Bookmark bar                                                     | No                                        |
| Toolbar: Back, Forward, Reload                                   | Yes                                       |
| Toolbar: Home, split-tab, tab-search, avatar, side-panel button  | No                                        |
| Profile switcher (left of the app menu, 2+ profiles)             | Yes (§3.9)                                |
| Omnibox (editable, suggestions)                                  | Yes; Alt/Cmd+Enter opens in normal window |
| Location-bar Shields + Rewards                                   | Yes                                       |
| Extensions toolbar + pinned actions                              | Yes                                       |
| Brave toolbar buttons: Wallet, Leo, VPN, Screenshot, Bookmark    | No                                        |
| "Open in Brave" button (toolbar, trailing)                       | Yes                                       |
| App menu (⋮)                                                     | Yes, reduced (§3.4)                       |
| Sidebar / side panel (Leo, Playlist, Reading list…)              | No                                        |
| Split view, workspaces, focus mode, shared pinned tabs           | No                                        |
| Page actions (Speedreader, Wayback, Containers, PSST, Tor onion) | Yes (unchanged)                           |
| Traffic Control container rules                                  | Yes, in place (§3.10)                     |
| Find, zoom, print, save page, devtools, Shields shortcuts        | Yes                                       |
| New tab / Ctrl+T / Cmd+T                                         | Opens in the normal window                |
| Links with a new-tab/new-window disposition                      | Open in the normal window                 |
| `window.open` popups                                             | Normal popup behavior                     |
| Fullscreen                                                       | Yes                                       |

### 3.4 Reduced app menu

The menu contains:

- Open in Brave
- New window, New private window, New private window with Tor
- Zoom
- Print
- Find and edit ▸
- Save and share ▸ (Save page as, Copy link, Cast, …)
- More tools ▸ Developer tools / Task manager
- Help ▸
- Settings
- Exit
- The "Managed by your organization" item, when it applies

Everything else is removed, including:

- New tab, tabs and tab groups
- History, Downloads, Bookmarks and lists
- Passwords and autofill, Clear browsing data
- Extensions submenu (the toolbar container stays)
- Sidebar options
- Brave Wallet / VPN / Leo / Sync entries

### 3.5 Promotion ("Open in Brave")

Triggers:

- The toolbar button
- The app-menu item
- "Show as tab" (e.g. from the window menu)
- A keyboard shortcut: ⌘⇧O on macOS (free today); Ctrl+Shift+O on Windows/Linux.
  Ctrl+Shift+O is the Bookmarks Manager, so it is remapped **only inside mini
  windows**, which don't offer the Bookmarks Manager. Normal windows keep the
  Bookmarks Manager.

Behavior:

1. Find the target: the last active `TYPE_NORMAL` window of the same profile,
   preferring one on the current workspace.
2. If there's no such window, create one. If this is the first normal window
   since a Mini-only cold start, it restores the previous session, then the
   tab is added.
3. Move the WebContents without reloading. Back/forward history, form state,
   scroll position, media and Shields settings all carry over.
4. Make the moved tab active, show and focus the target window, and close the
   mini window.

### 3.6 Global hotkey

Default shortcuts (all platforms use the same keys):

- macOS: ⌘⌥⇧N.
  - ⌘⌥N is not used because it's Brave's New Private Window with Tor.
  - ⌘⌃N is not used because it clashes with Finder.
- Windows/Linux: Ctrl+Shift+Alt+N.
  - This works with Chromium's existing global-shortcut code, so no upstream
    patch is needed.
  - It avoids clashing with plain AltGr (Ctrl+Alt) combinations.

On Linux, the hotkey goes through the XDG global shortcuts portal where
available, so the desktop may ask the user to confirm it.

**Launcher state (omnibox only).** Pressing the hotkey opens a Mini Brave
window in a collapsed "launcher" state:

- 680pt wide, centered horizontally, a quarter of the way down the screen;
- only as tall as the title bar and the omnibox (the system title bar stays, to
  avoid switching window frames at runtime);
- no toolbar buttons and no web contents visible;
- omnibox focused and empty, with Brave Search and regular suggestions. The
  suggestion list is its own popup window and opens below the bar, like
  Spotlight.

What happens next:

- **Enter (or picking a suggestion):** the window expands to its regular Mini
  Brave size and loads the page in that window. A new-tab action such as
  Alt/Cmd+Enter opens the page in the normal window and closes the launcher.
- **Esc** with an empty omnibox and no open suggestions, **clicking outside**
  (the window losing focus), or **closing the window:** closes the launcher. The
  collapsed size is never saved as the Mini Brave window size.
- **Pressing the hotkey again while the launcher is open:** brings the same
  launcher back, keeping what was typed.

If registering the hotkey fails (e.g. another app took it), nothing happens.
Showing that in settings is a follow-up.

### 3.7 Cold start (Brave not running)

- When an external link launches Brave, only the Mini Brave window opens. No
  normal window, no session restore, no NTP.
- A process run that only ever had mini windows must **not** overwrite the
  saved normal session. Mini windows from that run are simply lost.
- The last session is kept and restored the next time a normal window opens:
  - Dock/taskbar reopen
  - New Window
  - Promotion
  - The hotkey does not count
- On macOS, the link arrives just after launching finishes, so the regular
  startup is held back until then. It runs on the first Dock click, or after 2
  seconds if the launch turns out not to carry a link.

### 3.8 Settings

- brave://settings › Content has a "Mini Brave" section, shown while the flag
  is enabled, with a short description of the feature and:
  - Toggle: "Enable Mini Brave" (default on) turns the whole feature on or
    off.
  - Toggle: "Open links from other apps in Mini Brave" (default on), with a
    short description. Disabled while Mini Brave is off.
- brave://settings › Get started, under "Default browser", shown while Mini
  Brave is on:
  - Toggle: "Open Mini Brave with a keyboard shortcut" (default on, all
    platforms), with the shortcut shown.
- Customizing the shortcut in Get started: stretch goal.

### 3.9 Profile switcher

- A profile button sits right before the app menu. It shows the window's profile
  like the regular profile button, and only while there are two or more profiles
  (not counting omitted or locked ones).
- Clicking it opens a list of the profiles, with a check next to the window's.
- Picking another profile reopens the page in a Mini Brave window for that
  profile, in the same place, and closes the current window. The page loads
  again, since pages (cookies, logins) can't move between profiles.
- The picked profile is remembered: links from other apps and the hotkey open
  Mini Brave in it from then on. If it is deleted or can't load, Mini Brave
  falls back to the profile it would have used otherwise.

### 3.10 Containers and Traffic Control

- A Traffic Control rule that sends a site to a container (or a temporary
  container, or out of one) applies in Mini Brave windows too. Instead of
  opening the page in a normal window, the page reloads in its container inside
  the same Mini Brave window, which keeps its single tab.
- The location bar shows the container chip, as in normal windows.
- "Open in Brave" moves the page with its container.
- Moving the page into a container replaces the window's tab, so its
  back/forward history starts over.

## 4. Gating

- `base::Feature kMiniBrave` (default disabled), exposed in brave://flags as
  `brave-mini-brave`. While it is disabled, none of the settings show.
- Local-state prefs, browser-wide, like the default-browser setting:
  - `brave.mini_brave.enabled` (bool, the Settings › Content toggle)
  - `brave.mini_brave.open_external_links` (bool)
  - `brave.mini_brave.hotkey_enabled` (bool)
  - `brave.mini_brave.hotkey` (string accelerator)
  - `brave.mini_brave.profile` (string, the profile picked from the profile
    button, as its directory name)
- Profile pref: `brave.mini_brave.window_placement` (dict, the saved Mini
  Brave window size and position)
- Policy: none in v1. The feature is off whenever `kMiniBrave` is disabled.

## 5. Architecture decision

- Add a new window type, `BrowserWindowInterface::TYPE_MINI`, inside
  `#if !BUILDFLAG(IS_ANDROID)`.
- Rejected alternatives:

  - **"Mini mode" on `TYPE_NORMAL`:** about 250 places treat `TYPE_NORMAL` as
    "tabbed main window". Among them:

    - `FindTabbedBrowser` (it would send links into the mini window)
    - extensions
    - shared pinned tabs
    - session restore
    - sidebar, vertical tabs, workspaces

    Each would quietly leak into the mini window.

  - **`TYPE_POPUP` + flag:** inherits popup meaning (web `window.open`,
    extension type "popup", shared window placement, the Mac popup frame).

- Upstream discourages new types. The cost is one enum value plus a case in each
  exhaustive `switch`, and a few small upstream changes (toolbar mode, window
  sizing, window title, Mac caption bounds), all as plasters. See the plan for
  the list.
- The type is fixed when the window is created, because both `Browser::type_`
  and `WindowFeatureController::browser_type_` are `const`. Promotion therefore
  moves the WebContents into another window; the window itself never changes
  type. This is the same model as `ConvertPopupToTabbedBrowser` and
  `OpenInChrome`.
- The launcher is a per-window feature (`MiniBraveLauncher`) created only for
  `TYPE_MINI` windows, with its views implementation in
  `//brave/browser/ui/views/mini_brave`.

## 6. Edge cases

- **Profile deleted or locked:** fall back to today's path (profile picker or a
  normal window).
- **Mini window fullscreen:** the toolbar hides as it does in a normal window.
  Promotion still works.
- **Brave quits while only mini windows are open:** the session is not
  overwritten (verified manually on macOS).
- **Last mini window closes on Windows/Linux:** the process exits as usual
  (unless background mode).
- **Promotion when the target window is in another space or virtual desktop:**
  bring it to the front; macOS's standard space switch is acceptable.
- **Extensions:** `chrome.windows` reports `type: "popup"`. `tabs.move` /
  `tabs.create` with the mini window's ID are rejected or redirected the same
  way as for popups.
- **Enterprise:** `URLBlocklist` and the incognito-mode policy apply as usual.
  If the profile is forced incognito, there is no Mini Brave; use today's
  path.

## 7. Success criteria

- Links from Mail, Slack, etc. open in a mini window on macOS, Windows and
  Linux, whether Brave is already running or cold-starting.
- Promotion keeps the same `WebContents*` and does not start a new navigation.
- No regressions:
  - Session restore
  - `FindTabbedBrowser`
  - Extension window types
  - Brave features that only exist in normal windows

## 8. Open questions

Resolved:

- Open in Brave: ⌘⇧O / Ctrl+Shift+O, remapped only inside mini windows (§3.5).
- Hotkey UI: launcher state, omnibox only (§3.6).
- Windows/Linux hotkey: Ctrl+Shift+Alt+N.
- macOS hotkey: ⌘⌥⇧N.
- The hotkey is on by default on all platforms.
- Mini Brave is turned on or off, and links from other apps routed to it, in
  its own section of Settings › Content; the hotkey toggle lives in Get started.
- The hotkey never opens a Private, Tor or Guest mini window. It always uses
  the last active (or last used) regular profile, even when the active window is
  private.

No open questions remain.
