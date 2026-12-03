# Peek

Spec for Peek, a link preview for Brave desktop. Written against the
[spec checklist](https://github.com/brave/handbook/blob/master/specs/checklist.md).
The security model and the per-case security behavior are in
[SECURITY.md](SECURITY.md); this document links to it instead of repeating it.

## Status

`In Development`. Behind `brave://flags/#brave-peek`, disabled by default.

## Team

| Role                | Who                 |
| ------------------- | ------------------- |
| Developer (Desktop) | Agustín Ruiz        |
| QA                  | Not assigned yet    |
| Design              | Not assigned yet    |
| PM                  | Not assigned yet    |
| Security            | Reviewing in the PR |

## Objective

Let a user look at a link without leaving the page they are on. Peek opens the
link in a card over the current tab. The user can read it, check it, and then
dismiss it, or keep it by moving it into a tab. The page behind stays exactly as
it was.

Triggers:

- Shift+click on a link. This replaces the browser's default "open in new
  window" for Shift+click.
- "Open Link in Peek" in the link context menu.

## Relation to company objectives

Peek is a browsing-flow feature. It makes following links cheaper, so users keep
their place in the page they are reading and don't open tabs they will close
right away. It adds no accounts, services, or data collection.

## Non-goals

- Android and iOS. iOS has its own link preview (Quick Views), reviewed
  separately.
- Previewing anything other than http(s) pages.
- Opening Peek from non-web pages (`chrome://`, `file:`, extension pages).
- More than one Peek per tab.
- Peek inside a Peek.
- Letting Peek pages ask for permissions, open the wallet, go fullscreen, or
  open windows without leaving Peek. Those move the page into a tab.
- Growing the card from the position of the clicked link. Possible later.
- Triggers other than Shift+click and the context menu.
- Changing Shields settings without leaving Peek. The Shields button moves the
  page into a tab first.

## Target platforms

Desktop: macOS, Windows, Linux. Android and iOS are not supported. The feature
flag is only listed on desktop (`kOsDesktop`) and the code is under
`TOOLKIT_VIEWS`.

## Channels and feature flag

`peek::features::kBravePeek`, `FEATURE_DISABLED_BY_DEFAULT`, listed as
`brave-peek` ("Brave Peek") in `brave://flags`. It lands on all channels with
the flag off, so it can land in pieces without reaching users. With the flag
off, no controller is created, the context menu item is not added, and
Shift+click behaves as it did.

## Changes from the current behavior

| Today                                                                 | With Peek                                                                                  |
| --------------------------------------------------------------------- | ------------------------------------------------------------------------------------------ |
| Shift+click on a link opens it in a new window                        | Opens it in Peek (flag on) when the source is a tab in this window and the link is http(s) |
| Link context menu has no preview item                                 | Adds "Open Link in Peek" for http(s) links on http(s) pages                                |
| A link can only be previewed by opening it in a tab                   | Peek loads it without adding a tab or changing the active tab                              |
| The page info bubble shows the combined Shields view for any contents | Contents that are not tabs, such as Peek, get the plain page info bubble                   |

## Behavior

### States

| State          | What the user sees                                                                                                   | Leaves the state when                 |
| -------------- | -------------------------------------------------------------------------------------------------------------------- | ------------------------------------- |
| Closed         | Nothing                                                                                                              | A Peek is opened                      |
| Opening        | Card grows from 90% to full size and the dim backdrop fades in over 200 ms. Skipped when reduced motion is on        | The animation ends, or the user acts  |
| Loading        | Card with toolbar. The page loads inside it                                                                          | The page commits or fails             |
| Open           | The loaded page. Toolbar shows security state, favicon, title, host, Shields state, "Open as tab", split view, close | Any of the exits below                |
| Open, error    | The browser's error page or certificate interstitial, inside the card                                                | The user leaves, or moves it to a tab |
| Moving to tab  | The page moves to a new tab next to the current one and the card goes away                                           | Done                                  |
| Closed by user | The card and its page are discarded                                                                                  | Done                                  |

Exits from Open:

- Escape, the close tab shortcut (Ctrl+W, Cmd+W on macOS), the close button, a
  click outside the card, or `window.close()` from the page. All close Peek and
  discard the page.
- "Open as tab". Moves the loaded page into a new active tab next to the current
  one. No reload.
- "Open in split view". Moves the loaded page into a new active tab, as "Open as
  tab" does, and puts it in a side-by-side split with the tab Peek was opened
  from. The source tab is the pivot, so the new tab takes its pinned state and
  group. Hidden when the source tab is already in a split.
- Switching tabs. Hides Peek with its page kept; switching back to the tab shows
  it again. Each tab has its own Peek.
- Opening another Peek from the same tab. Replaces the current one.
- The page asks for something that needs a normal tab (see
  [SECURITY.md](SECURITY.md)). Peek moves to a tab first, then the request
  continues there.

### Browser shortcuts

The card covers the active tab, so while Peek has focus a shortcut that acts on
"the page" means the Peek page, not the tab hidden under it.

| Shortcut                                                                                                    | While Peek has focus                                                                     |
| ----------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------- |
| Close tab                                                                                                   | Closes Peek. The source tab stays                                                        |
| Commands on the page: back, forward, reload, stop, find, print, save, zoom, bookmark, view source, devtools | Peek moves to a tab, then the command runs there (`peek::IsPageCommand()`)               |
| Anything else, e.g. new tab, new window, switch tab, quit                                                   | Runs as usual. If it changes the active tab, Peek is hidden until the user switches back |

Closing a Peek page doesn't ask first: `beforeunload` is suppressed in Peek,
like other JavaScript dialogs, so unsaved form data in a Peek page is lost when
Peek or its tab closes. Peek is a preview; "Open as tab" keeps the page.

### Persistent and non-persistent state

Peek persists one thing: the card size the user resized it to, as two profile
preferences. There are no files and no other per-profile data.

- A Peek page is a normal page load in the window's profile, or in the source
  tab's container. Its history entry, cookies, and site storage behave like any
  other page's.
- After "Open as tab" the page is an ordinary tab, including session restore.
- A Peek that is closed or replaced leaves nothing behind beyond the history
  entry and site data above.

### Clearing browsing data

Peek has no data of its own to clear. History, cookies, and site data from pages
loaded in Peek are cleared with the normal "Clear browsing data" actions,
because Peek pages use the normal tab helpers and storage.

### Window types

| Window         | Behavior                                                             |
| -------------- | -------------------------------------------------------------------- |
| Normal         | As described                                                         |
| Private        | Peek uses the private window's profile, so it is off the record      |
| Tor            | Peek uses the Tor window's profile. Not tested with a Tor window yet |
| Another window | A window's Peek can only be opened from tabs in that window          |

Container tabs: the Peek page loads in the same container storage as the tab it
was opened from. Split view: the card covers the whole contents area, both
panes, and "Open as tab" adds a standalone tab after the split. The split view
button is hidden there, since joining the split would replace one of its tabs.
Sidebar web panels cannot open Peek.

### Errors and edge cases

| Condition                                                                            | Behavior                                                                                                                   |
| ------------------------------------------------------------------------------------ | -------------------------------------------------------------------------------------------------------------------------- |
| Target is not http(s)                                                                | Not offered in the context menu. `Open()` refuses it                                                                       |
| Source page is not http(s) (`chrome://`, `file:`, extension, opaque origin)          | Not offered. `Open()` refuses it                                                                                           |
| Source is a Peek, a sidebar panel, or a tab from another window                      | Not offered                                                                                                                |
| The Peek page navigates to a non-http(s) URL, or redirects to one                    | Navigation is cancelled. The page stays on its last URL                                                                    |
| The page loads `about:blank`, `data:` or `blob:` at top level                        | Cancelled                                                                                                                  |
| Certificate error                                                                    | The normal interstitial shows in the card. Security button shows the dangerous state. "Open as tab" keeps the interstitial |
| HTTP page                                                                            | Security button shows not secure                                                                                           |
| Network error                                                                        | The browser's error page shows in the card                                                                                 |
| Page requests a permission, camera/mic, wallet, fullscreen, pointer or keyboard lock | Peek moves to a tab, then the request continues                                                                            |
| Page opens a popup with a user gesture                                               | Peek moves to a tab, then the popup opens                                                                                  |
| Page opens a popup, or a link in a new tab or window, without a gesture              | Blocked                                                                                                                    |
| HTTP auth or another tab-modal dialog                                                | Peek moves to a tab, then the dialog shows                                                                                 |
| The cookies and site data dialog is opened from page info                            | Peek moves to a tab, then the dialog shows                                                                                 |
| `alert`, `confirm`, `prompt`, `beforeunload`                                         | Suppressed while in Peek                                                                                                   |
| The peeked link is a download                                                        | Peek closes and the download proceeds                                                                                      |
| The page starts a download                                                           | Peek moves to a tab                                                                                                        |
| File chooser                                                                         | Peek moves to a tab and the chooser is cancelled; the user presses the input again                                         |
| Device chooser (USB, HID, serial, Bluetooth), FedCM, password manager, autofill      | Not shown while in Peek; works after "Open as tab"                                                                         |
| WebAuthn and Payment Request dialogs                                                 | Peek moves to a tab, then the dialog shows (tab-modal)                                                                     |
| Peek is opened from a tab that already has one                                       | The new one replaces it                                                                                                    |
| The active tab changes                                                               | Peek is hidden, with its page kept, and shown again when its tab is active                                                 |
| A hidden Peek's page needs a tab (permission, download, popup, fullscreen, wallet)   | It moves into a background tab after its source tab; the request continues as in any background tab                        |
| The source tab is closed or moved to another window                                  | Its Peek is closed                                                                                                         |

Not specified yet: what Peek shows if its renderer crashes. See open questions.

## UI

### Layout

The card is a frameless child widget over the contents area of the browser
window. Views cannot paint above the native web view on every platform, so a
separate widget is used.

- Top: flush with the bottom of the browser toolbar, with no gap, so it looks
  like it hangs from the toolbar. This makes it harder for a page to draw a
  convincing fake. It does not prevent a page from drawing a fake card inside
  its own content.
- Left, right, bottom: inset by the larger of 24 px or 7.5% of the covered width
  (left and right) or height (bottom).
- Resizing: the left, right and bottom edges can be dragged, from an 8 px handle
  just outside the card. The card stays centered horizontally, so the left and
  right edges resize it on both sides, and its top stays attached to the
  toolbar. It's at least 400 × 300 px and keeps a 24 px margin of backdrop. The
  size is saved in the profile (`brave.peek.card_width_ratio` and
  `brave.peek.card_height_ratio`), relative to the covered area, and used by
  every later Peek; until then the inset above applies.
- Corners: 16 px at the bottom and 4 px at the top. The top corners stay small
  because the card is attached to the toolbar.
- Backdrop: only the contents area is dimmed. The browser toolbar and omnibox
  are not.
- Toolbar inside the card: 40 px high, 12 px horizontal padding, 8 px between
  items. The title and host shrink (and elide) when space runs out, so the site
  info, Shields, Open as tab, split view and Close buttons always stay visible.
  Uses the browser toolbar color.
- Divider: 1 px, full card width, between the card toolbar and the page.
- Icons and favicon: 16 px.
- Shadow: offset y 4 px, blur 24 px, 16% opacity.
- Animation: 200 ms, ease out, from 90% size to full size. Backdrop fades in
  over the same time. The top edge stays attached to the toolbar while it grows.

### Toolbar contents, left to right

1. Site info button. Opens the standard page info bubble for the Peek page.
   Shows the tune icon on secure pages and the location bar security icon
   otherwise (HTTP, certificate errors).
2. Favicon.
3. Title, left aligned, tail elided.
4. Host, left aligned, head elided. Formatted with `FormatUrlForSecurityDisplay`
   and without the scheme for http(s).
5. Shields button. Shows whether Shields is on for the Peek page. Pressing it
   moves the page into a tab and opens that tab's Shields panel (the toolbar
   Shields button, or Page Info when Shields is shown there), because changing
   Shields is a decision about the site.
6. "Open as tab" button.
7. "Open in split view" button, with the browser toolbar's split view icon.
8. Close button.

### Colors

Nala tokens, and the browser toolbar's own colors for the toolbar buttons, so
light and dark themes follow the browser.

| Part            | Token                                                                                          |
| --------------- | ---------------------------------------------------------------------------------------------- |
| Card background | `nala::kColorContainerBackground`                                                              |
| Card toolbar    | `kColorToolbar`                                                                                |
| Divider         | `nala::kColorDividerSubtle`                                                                    |
| Title           | `nala::kColorTextPrimary`                                                                      |
| Host            | `nala::kColorTextTertiary`                                                                     |
| Button icons    | `kColorToolbarButtonIcon`, `kColorToolbarButtonIconHovered`, `kColorToolbarButtonIconInactive` |
| Button states   | `kColorToolbarInkDropHover`, `kColorToolbarInkDropRipple`, toolbar corner radius               |
| Backdrop        | `nala::kColorDialogsScrimBackground`, scaled by animation progress                             |
| Shadow          | `nala::kColorSchemesShadow` at 16%                                                             |

`nala::kColorDividerFaint` was too close to white in the light theme to be seen
against the toolbar and page, so the divider uses subtle.

### Responsive behavior

The card is sized from the contents area, so it follows window resizes and split
view. The 24 px minimum inset keeps a visible backdrop on small windows. The
toolbar keeps the buttons at a fixed size. When the card is narrow or the title
is long, the title elides first, then the host, which is the authoritative
origin.

### Platform differences

None in layout or behavior. It is the same views code on macOS, Windows and
Linux.

### Accessibility

- The Peek view has the dialog role and the accessible name "Peek".
- Every toolbar button has a tooltip that is also its accessible name.
- Escape and the close tab shortcut close Peek.
- The browser window keeps its active look while Peek has focus.
- Opening Peek focuses the page inside it. Tab and Shift+Tab leaving the page
  move focus to the card's toolbar, and focus cycles inside the card.
- Reduced motion turns the opening animation off.
- Colors come from Nala tokens, which are designed for contrast in both themes.

Not checked yet: where focus returns to when Peek closes, and screen reader
announcements when it opens. The Tab-out-of-page test has not been run. See open
questions.

### Strings

| ID                                 | Text                                                                                                        | Use                                                     |
| ---------------------------------- | ----------------------------------------------------------------------------------------------------------- | ------------------------------------------------------- |
| `IDS_PEEK_ACCESSIBLE_NAME`         | Peek                                                                                                        | Accessible name of the card. "Peek" is the feature name |
| `IDS_PEEK_OPEN_AS_TAB`             | Open as tab                                                                                                 | Tooltip and accessible name of the button               |
| `IDS_PEEK_OPEN_IN_SPLIT_VIEW`      | Open in split view                                                                                          | Tooltip and accessible name of the button               |
| `IDS_CONTENT_CONTEXT_OPENLINKPEEK` | Open Link in Peek (title case variant on macOS)                                                             | Context menu item                                       |
| `IDS_APP_CLOSE`                    | Close                                                                                                       | Existing string, reused for the close button            |
| Flag name                          | Brave Peek                                                                                                  | `brave://flags`                                         |
| Flag description                   | Opens links in a floating preview over the current tab. Triggered by Shift+click and the link context menu. | `brave://flags`                                         |

Strings need another pass once the feature is in a real build, and must be in by
the time it reaches the Dev channel.

### Mockups and screenshots

Screenshots are added to the PR. Nala tokens above stand in for color values.

## Technical design

- `//brave/browser/ui/peek:public` has `PeekController`, a per-window interface
  owned by `BraveBrowserWindowFeatures`, and `PeekShieldsPanelProvider`, which
  `BraveBrowserWindowFeatures` passes to the controller to open the window's own
  Shields panel. The provider finds the location bar's Shields button through
  `BrowserElementsViews` and calls `BraveShieldsActionView::ShowPanel()`, or
  opens Page Info when Shields is shown there.
- `//brave/browser/ui/peek` has the shared logic: URL and initiator checks
  (`peek_utils`) and `PeekNavigationThrottle`.
- `//brave/browser/ui/peek:context_menu` has two small hooks that the
  `chromium_src` override of `render_view_context_menu.cc` calls, so the
  override does not include Peek headers.
- `//brave/browser/ui/peek` also has the views code (built only with
  `toolkit_views`): `PeekControllerImpl`, `PeekView`, `PeekShieldsButton`, and
  `PeekContents`. `PeekContents` owns the page and is its `WebContentsDelegate`,
  `WebContentsModalDialogManagerDelegate`, `PermissionRequestManager::Observer`
  and `DownloadManager::Observer`.
- Chromium attaches tab helpers through `TabFeatures`, which only tabs get.
  `PeekContents` attaches the ones Peek relies on itself: Brave's
  privacy-sensitive helpers (`brave::AttachTabHelpers`: the Shields observer,
  ephemeral storage and page content settings), the tab-modal dialog manager,
  the permission request manager, the favicon driver and the history tab helper.
  `TabFeatures` reuses them once the page is in a tab. Other tab helpers, such
  as autofill and the password manager, are only attached then. Peek is
  deliberately not a `TabInterface`: tab features attach browser UI (omnibox
  page actions, tab dialogs) to the tab they belong to.
- Shift+click goes through `BraveBrowserWebContentsDelegate::OpenURLFromTab`.
  Callers that ask for the navigation handle get the new window instead, since
  Peek doesn't hand out its navigation; link clicks from the renderer never ask
  for it. The context menu uses `IDC_CONTENT_CONTEXT_OPENLINKPEEK`.
- Browser shortcuts: keys the Peek page doesn't handle go to the window, through
  `PeekControllerImpl`, which marks them as coming from Peek.
  `BraveBrowserCommandController` asks `PeekController::HandleCommand()` before
  running a command; it handles close tab and `peek::IsPageCommand()` commands
  while Peek has focus (a key from the page, or the Peek widget is active), as
  tasks, since the key's event handlers are still running. `BraveBrowserView`
  also asks it before ignoring close tab on a shared pinned tab, so Ctrl+W
  closes a Peek opened from one.
- `PeekController::Open(source, params)` returns false unless the source is a
  tab in this window and the params pass `CanOpenInPeek` (http(s) target,
  non-opaque http(s) initiator, and the initiator's navigation state).
- Shared code that changed: `BraveShieldsActionController` icon and tooltip
  helpers (which show the site's Shields state for contents without a Shields
  tab helper), `BraveShieldsActionView::ShowPanel()`, `BravePageInfoBubbleView`
  for non-tab contents, `BraveBrowserCommandController` asking Peek before it
  runs a command, and `ViewShadow` moved to its own target.
- `BraveContentBrowserClient` registers `PeekNavigationThrottle`, including for
  commits without a URL loader.
- Brave Wallet's provider delegate moves Peek into a tab before it shows a panel
  or account creation.

## Privacy and security

- Network requests: none from Peek itself. The previewed page loads like any
  tab, through the window's profile network context (Tor in Tor windows).
- Encryption and hashing: none.
- Persisted sensitive information: none added.
- Referrer and initiator: Peek loads carry the opener's origin, navigation state
  and referrer, so SameSite cookies and Fetch Metadata match a link click and
  the load has the initiator's policies on record.
- The security team has reason to review this: it is a new way to browse, with a
  web page rendered inside browser-owned UI. The review is in the PR. The model,
  per-case behavior and the audit checklist results are in
  [SECURITY.md](SECURITY.md).

## Devops

No service, download, CDN, proxy, or scheduled job is needed.

## P3A

None added. Whether to measure Peek usage is an open question.

## Testing and QA

- Unit tests: `peek_utils_unittest.cc` (URL and initiator eligibility,
  Shift+click rules, page commands).
- Browser tests: `peek_browsertest.cc`. They cover each trigger, dismissal, open
  as tab, the site info and Shields buttons, the card attachment, each security
  case in [SECURITY.md](SECURITY.md), containers, split view, nested Peek, other
  windows and incognito.
- A QA plan has not been written yet. Manual steps to start from:
  - Enable `brave://flags/#brave-peek`.
  - Shift+click a link and use "Open Link in Peek", in a normal tab.
  - Dismiss with Escape, the close button and a click outside. Switching tabs
    hides Peek and switching back shows it again.
  - "Open as tab" keeps the page without reloading.
  - "Open in split view" keeps the page and splits it with the source tab.
  - Site info acts on the Peek page. Shields moves it into a tab and opens the
    Shields panel there.
  - Open https://permission.site/ and https://badssl.com/ pages in Peek.
  - From a Peek page try a download, `window.open`, fullscreen and a link to a
    `data:` URL.
  - Peek a link from a container tab, a split view, a private window and a Tor
    window.
  - With the flag off, nothing changes.

## Phases

1. Peek with Shift+click, the context menu, the toolbar, Shields and open as
   tab. This is in the PR.
2. Security hardening: toolbar anchoring, navigation blocking, promotion to tab,
   initiator origin and navigation state, containers. Also in the PR.
3. Later: a better opening animation (the card is resized each frame today,
   which resizes the web view), growing from the clicked link, more triggers.

No time estimate is given for phase 3.

## Related specs and conflicts

No conflicting in-progress spec is known. Peek touches Split View, Sidebar,
Containers, Shields and Brave Wallet, and the interactions are described above.

## Acronyms

- P3A: Privacy-Preserving Product Analytics.
- Nala: Brave's design system, with the color tokens used above.
- SameSite: the cookie attribute that limits cookies on cross-site requests.
- Fetch Metadata: the `Sec-Fetch-*` request headers.

## Open questions

1. Who are the QA, design and PM owners, and who is the co-maintainer for
   security reports?
2. Should Peek record any P3A metric, such as how often it opens and how often
   it becomes a tab?
3. What should Peek show if its renderer crashes?
4. Where should focus go when Peek closes, and should screen readers announce it
   when it opens?
5. Should Peek be available in Tor windows, or only normal and private ones?
6. Permissions the site already has (location, notifications, clipboard) work in
   Peek without a prompt, and the omnibox indicators for them show the active
   tab, not Peek. Should Peek move to a tab when a page uses one?

Device choosers, WebAuthn, Payment Request, FedCM, and autofill and password
manager UI were traced; see "Other browser UI" in [SECURITY.md](SECURITY.md).
