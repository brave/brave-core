# Shields settings origin: summary

Every request uses the Shields settings of one origin, called its **settings
origin**. If no settings origin can be found, the default Shields settings
apply.

> [!IMPORTANT]
>
> **A document's settings origin is decided once and stored with it.** It is set
> when the document commits, or for a new window's initial empty document when
> the window opens, and it doesn't change for the document's lifetime. This
> holds whether it is the document's own origin or one inherited from an opener:
> it stays the same even if the opener later navigates, changes its fragment,
> removes the opening frame, or closes. Code must use the stored value. It must
> not work the settings origin out again when a request is made from the current
> state of the tab or its opener, such as the top frame's current URL, the
> opener's current URL, whether the opener still exists, or a pending
> navigation: these can change after the document commits. These scenarios catch
> such checks:
>
> - [the opener navigates or changes its URL](#sso-188215);
> - [the opener closes](#sso-4899ef);
> - [the opening frame navigates or is removed](#sso-75a675);
> - [an opener further up the chain closes or navigates](#sso-85145d);
> - [going Back after the opener navigates or closes](#sso-2e53dd);
> - [a navigation that hasn't committed yet](#sso-96165d);
> - [a canceled navigation](#sso-6b44b6).

**Which settings a settings origin selects.** Shields settings are stored per
host, with the pattern `*://<host>/*`, so the scheme and port of the settings
origin don't matter: `http://a.com` and `https://a.com:8443` both use a.com's
settings. Each subdomain has its own settings, so `https://sub.a.com` uses
sub.a.com's settings, not a.com's.

**Requests inside a tab.** All requests in a tab use the settings origin of the
tab's top-level document. That includes requests from iframes at any depth,
workers and WebSockets, and every redirect hop. A subframe's own origin never
matters.

**A top-level document's settings origin**

1. **Its own origin**, if the document's URL has an origin that:

   - is not opaque (`url::Origin::Create(url)` is not opaque); and

   - uses a scheme that an ordinary, non-privileged web page is allowed to
     navigate to (for example `http:`, `https:`, `blob:` of those,
     `chrome-extension:`, but not `chrome:`).

   A sandboxed `https://a.com` page still uses a.com, and a
   `blob:https://b.com/…` page uses b.com.

2. **Otherwise, the settings origin inherited from its opener.** This applies to
   documents such as `about:blank`, `data:` or privileged pages. It is the
   settings origin of the opening tab's top-level document, and that origin was
   found by the same rules, so it can come from further up the opener chain. If
   there is no opener, the default settings apply.

**When the opener connection is set or lost.** The inherited origin is recorded
by each navigation and fixed for the lifetime of the document it creates.

- **New window:** a window opened by a page inherits that page's settings origin
  when it opens, with or without `noopener`. Its initial empty document uses it
  straight away. A tab the browser opens, such as with the context menu's "Open
  link in new tab", has no opener.

- **Navigation:** a navigation keeps the tab's current inherited origin. It
  doesn't matter which frame or tab started it, or whether the browser did.

- **Typed, bookmark or search navigation to another site:** has no opener if
  Chromium moves the tab to a new browsing context group because of the
  navigation's page transition. Chromium does this for top-level navigations
  whose page transition is `PAGE_TRANSITION_TYPED`,
  `PAGE_TRANSITION_AUTO_BOOKMARK`, `PAGE_TRANSITION_GENERATED` or
  `PAGE_TRANSITION_KEYWORD`, such as entering a URL in the address bar, opening
  a bookmark or searching. What matters is the page transition, not which part
  of the browser starts the navigation. The resulting document, and later
  documents in that tab, no longer inherit from the opener. Brave follows
  Chromium's decision, including its exceptions.

  Chromium started moving tabs to a new group on these navigations to avoid
  unneeded process sharing, treating them as a sign that it's OK to break the
  opener relationship ([crbug.com/803367](https://crbug.com/803367),
  [7e26ecaa672c0](https://chromium.googlesource.com/chromium/src/+/7e26ecaa672c0)).
  It keeps the tab in its group:

  - for `data:` and `file:` URLs;
  - for a URL on the same site;
  - if the tab hasn't committed a navigation yet, such as a window that is still
    on the `about:blank` page it was opened at. Chromium added this condition so
    that the first New Tab Page could use the spare renderer
    ([crbug.com/1094088](https://crbug.com/1094088),
    [eb70e975cc73a](https://chromium.googlesource.com/chromium/src/+/eb70e975cc73a)).
    Its effect on popups appears to be unintended: the change was about the New
    Tab Page, and it accidentally made typing a URL in such a window, even one
    on another site, keep the window connected to its opener, so it keeps its
    inherited origin. Once the window has committed any navigation, typing a URL
    on another site ends inheritance.

**History, reload and session restore.** Going back or forward, reloading, or
restoring a session returns to the settings origin and inherited origin saved
with that history entry. Exception: if a server redirect makes the entry load a
different URL, the settings origin is worked out again for the new URL. Only the
origin is saved, so the current settings for that origin apply.

**Pending navigations.** A navigation that hasn't committed yet, or that is
canceled, doesn't change the current document's settings origin.

# Shields settings origin: scenarios and steps to reproduce

This document covers Brave Shields settings which are the content settings that
get applied for a given request. Shields interventions do not necessarily use
the same rules and are out of the scope of this document.

Each scenario says which site's Shields settings apply to a request. Tab 1
contains the opener frame, tab 2 is the tab or window it opens, and tab 3 is a
tab or window that tab 2 opens.

## Conventions

a.com, b.com, c.com, d.com and e.com stand for five different sites.
`https://a.com/page.html` stands for an ordinary page on a.com that sends no
special headers. A step that needs a page with special headers, or a URL that
redirects, says what the server sends.

"Tab 1, a.com page: run" means: open DevTools in tab 1, select the a.com page in
the console's context menu, and run the code. "Tab 1, b.com iframe: run" means
the same with the b.com iframe selected. Code run from the DevTools console
counts as a user gesture, so `window.open()` and top-level navigations from an
iframe are allowed.

"Default shield settings" means the default content setting values in
brave://settings with no site specific overrides applied. As mentioned above
this is for setting values only and is not necessarily the same value that gets
used to determine which (if any) interventions to apply for any given shield
setting.

Where a step specifies "fetch" it uses:

```js
fetch('https://e.com/ad.js', { mode: 'no-cors' })
```

## 1. Top-level navigations

<a id="sso-6ade92"></a>

### Tab 1 is on an a.com page. The a.com page navigates tab 1 to a b.com page.

**Expected:** b.com, for the navigation request and tab 1's b.com page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
// The a.com page navigates its own tab (tab 1) to a b.com page.
location = 'https://b.com/page.html'
```

<a id="sso-fd0c88"></a>

### Tab 1 is on an a.com page and navigates to a b.com page. b.com's cookie setting is "clear on exit", so the navigation's isolation info carries a nonce.

**Expected:** b.com, for the navigation request.

**Step 1.** In brave://settings/content/cookies, add b.com to the sites that
always clear cookies when windows are closed.

**Step 2.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 3.** Tab 1, a.com page: run

```js
location = 'https://b.com/page.html'
```

<a id="sso-96165d"></a>

### Tab 1 is on an a.com page and starts navigating to a b.com page that hasn't responded yet.

**Expected:** a.com, for a fetch from the a.com page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run the following. The b.com server holds
`https://b.com/slow` without responding.

```js
location = 'https://b.com/slow'
```

**Step 3.** While tab 1 still shows the a.com page, tab 1, a.com page: run the
fetch.

## 2. Server redirects

<a id="sso-e3d5ed"></a>

### Tab 1 is on an a.com page. The a.com page navigates tab 1 to a b.com URL. The b.com server responds with a redirect to c.com, and the c.com server responds with a redirect back to b.com.

**Expected:** Each hop's destination: b.com, then c.com, then b.com.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run the following. The b.com server answers
`https://b.com/start` with `302 Found` and `Location: https://c.com/middle`. The
c.com server answers that with `302 Found` and `Location: https://b.com/end`.

```js
// The a.com page navigates its own tab (tab 1) to a b.com URL.
// The servers then redirect: b.com -> c.com -> b.com.
location = 'https://b.com/start'
```

<a id="sso-bde124"></a>

### Tab 1 is on an a.com page, which fetches a URL that redirects b.com → c.com → b.com.

**Expected:** a.com, for every hop.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run the following. The servers redirect as in
[this scenario](#sso-e3d5ed): `https://b.com/start` to `https://c.com/middle`,
then to `https://b.com/end`.

```js
fetch('https://b.com/start')
```

<a id="sso-33d93a"></a>

### Tab 1 is on an a.com page, which adds an iframe whose URL redirects b.com → c.com → b.com.

**Expected:** a.com, for every hop.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run the following. The servers redirect as in
[this scenario](#sso-e3d5ed): `https://b.com/start` to `https://c.com/middle`,
then to `https://b.com/end`.

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/start'
document.body.appendChild(frame)
```

<a id="sso-436a2a"></a>

### Tab 1 is on an a.com page, which loads a script whose URL redirects from b.com to c.com.

**Expected:** a.com applies to all subresource loads.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run the following. The b.com server answers
`https://b.com/to-c-script` with `302 Found` and
`Location: https://c.com/ad.js`.

```js
const script = document.createElement('script')
script.src = 'https://b.com/to-c-script'
document.body.appendChild(script)
```

<a id="sso-d97188"></a>

### Tab 1 is on an a.com page, which adds an iframe whose URL redirects from b.com to c.com.

**Expected:** a.com applies to all subresource loads include loads inside
iframes that are not a.com

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run the following. The b.com server answers
`https://b.com/to-c-page` with `302 Found` and
`Location: https://c.com/page.html`.

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/to-c-page'
document.body.appendChild(frame)
```

<a id="sso-ac2646"></a>

### Tab 1 navigates to a b.com page, then to an a.com page, and goes Back. b.com now redirects to c.com. BFCache is disabled.

**Expected:** c.com, for tab 1's c.com page.

**Step 1.** Start the browser with `--disable-features=BackForwardCache`.

**Step 2.** Tab 1: enter `https://b.com/history` in the address bar. On this
first visit the b.com server answers with an HTML page. Once the `redirect`
cookie is set, it answers with `302 Found` and
`Location: https://c.com/page.html`.

**Step 3.** Tab 1, b.com page: run

```js
document.cookie = 'redirect=1'
```

**Step 4.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 5.** Tab 1: click Back. Tab 1 ends on `https://c.com/page.html`.

<a id="sso-9b1d28"></a>

### Tab 1 is on an a.com page, which opens tab 2 at a b.com URL that redirects to c.com, and c.com redirects back to b.com.

**Expected:** Each hop's destination: b.com, then c.com, then b.com.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run the following. The servers redirect as in
[this scenario](#sso-e3d5ed): `https://b.com/start` to `https://c.com/middle`,
then to `https://b.com/end`.

```js
window.open('https://b.com/start') // opens tab 2
```

<a id="sso-11f8ed"></a>

### Tab 1 is on an a.com page, which opens tab 2 at a b.com URL that redirects to a c.com page served with `Content-Security-Policy: sandbox`.

**Expected:** a.com, for requests from tab 1's a.com page. c.com, for a fetch
from tab 2's c.com page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run the following. The b.com server answers
`https://b.com/to-c-sandboxed` with `302 Found` and
`Location: https://c.com/sandboxed.html`. The c.com server sends that page with
`Content-Security-Policy: sandbox allow-scripts`.

```js
window.open('https://b.com/to-c-sandboxed') // opens tab 2
```

## 3. Frames and subresources

<a id="sso-0dc225"></a>

### Tab 1 is on an a.com page with a b.com iframe.

**Expected:** a.com, for a fetch from the b.com iframe.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

<a id="sso-1da5e1"></a>

### Tab 1 is on an a.com page with a b.com iframe, which has a c.com iframe.

**Expected:** a.com, for a fetch from the c.com iframe.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
const inner = document.createElement('iframe')
inner.src = 'https://c.com/page.html'
document.body.appendChild(inner)
```

<a id="sso-a08e6b"></a>

### Tab 1 is on an a.com page. The address bar then navigates tab 1 to a `data:` URL, which adds a b.com iframe.

**Expected:** Default shield settings, for a fetch from the b.com iframe.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1: enter `data:text/html,<body></body>` in the address bar.

**Step 3.** Tab 1, `data:` page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

<a id="sso-77fe7b"></a>

### Tab 1 is on an a.com page with a b.com iframe, which creates a child frame at a blob: URL whose inner origin is b.com.

**Expected:** a.com, for a fetch from the blob: frame — not b.com.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
const url = URL.createObjectURL(
  new Blob(['<p>child</p>'], { type: 'text/html' }),
) // blob:https://b.com/<uuid>
const child = document.createElement('iframe')
child.src = url
document.body.appendChild(child)
```

## 4. Documents with an opaque origin in tab 1

<a id="sso-6c605b"></a>

### Tab 1 navigates to an a.com page served with `Content-Security-Policy: sandbox allow-scripts`.

**Expected:** a.com, for a fetch from that page.

**Step 1.** Tab 1: enter `https://a.com/sandboxed.html` in the address bar. The
a.com server sends this page with
`Content-Security-Policy: sandbox allow-scripts`.

<a id="sso-6cf135"></a>

### Tab 1 navigates to an a.com page served with `Content-Security-Policy: sandbox allow-scripts`, and that page navigates tab 1 to `about:blank`.

**Expected:** Shield defaults, for a fetch from tab 1's `about:blank` page.

**Step 1.** Tab 1: enter `https://a.com/sandboxed.html` in the address bar. The
a.com server sends this page with
`Content-Security-Policy: sandbox allow-scripts`.

**Step 2.** Tab 1, a.com page: run

```js
location = 'about:blank'
```

<a id="sso-763bb4"></a>

### Tab 1 is on an a.com page with a b.com iframe that has `sandbox="allow-scripts allow-top-navigation"`. The iframe sets `top.location` to `about:blank`.

**Expected:** Shield defaults, for a fetch from tab 1's `about:blank` page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.sandbox = 'allow-scripts allow-top-navigation'
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
top.location = 'about:blank'
```

<a id="sso-fcc666"></a>

### Tab 1 is on an a.com page with a b.com iframe, which sets `top.location` to a c.com page.

**Expected:** c.com, for a fetch from tab 1's c.com page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
top.location = 'https://c.com/page.html'
```

## 5. Opening tab 2

<a id="sso-4bd0d9"></a>

### Tab 1 is on an a.com page served with `Cross-Origin-Opener-Policy: same-origin`. The a.com page opens tab 2 at `about:blank`.

**Expected:** a.com's, for a fetch from tab 2.

**Step 1.** Tab 1: enter `https://a.com/coop.html` in the address bar. The a.com
server sends this page with `Cross-Origin-Opener-Policy: same-origin`.

**Step 2.** Tab 1, a.com page: run

```js
window.open('about:blank') // opens tab 2
```

<a id="sso-2df641"></a>

### Tab 1 is on an a.com page with a b.com iframe that has `sandbox="allow-scripts allow-popups"`. Open Link in New Tab on an `about:blank` link in the iframe opens tab 2.

**Expected:** Shields defaults, for a fetch from tab 2.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.sandbox = 'allow-scripts allow-popups'
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run 31

```js
document.body.innerHTML = '<a href="about:blank">blank</a>'
```

**Step 4.** Tab 1: right-click the "blank" link in the iframe and choose Open
Link in New Tab. This opens tab 2.

<a id="sso-d98ed2"></a>

### Tab 1 is on an a.com page with a b.com iframe, which calls `window.open()` with a c.com URL that hasn't responded yet. Tab 2's initial empty document fetches a URL.

**Expected:** a.com, for that fetch.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run the following. The c.com server never
responds to `https://c.com/slow`, so tab 2 stays on its initial empty document.

```js
const w = window.open('https://c.com/slow') // opens tab 2
w.fetch('https://e.com/ad.js', { mode: 'no-cors' }).then(
  () => 'loaded',
  () => 'blocked',
) // runs in tab 2's document
```

<a id="sso-3bde90"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`.

**Expected:** a.com, for requests from tab 2 and from a c.com iframe added to
tab 2.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://c.com/page.html'
document.body.appendChild(frame)
```

<a id="sso-23d5c2"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at a c.com page.

**Expected:** c.com, for the navigation request and a fetch from tab 2's c.com
page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('https://c.com/page.html') // opens tab 2
```

<a id="sso-54c6bb"></a>

### Tab 1 is on an a.com page. The a.com page adds an iframe that loads a b.com page. A script in the b.com iframe creates an HTML document in memory and calls `URL.createObjectURL()` for it, which returns a URL of the form `blob:https://b.com/<uuid>`. The script then calls `window.open()` with that URL, which opens tab 2 at the in-memory document.

**Expected:** b.com, for requests from tab 2's page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
const url = URL.createObjectURL(
  new Blob(['<p>tab 2</p>'], { type: 'text/html' }),
) // blob:https://b.com/<uuid>
window.open(url) // opens tab 2 at the blob: URL
```

<a id="sso-0e8ceb"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at a d.com URL that redirects to `javascript:`, so nothing commits in tab 2.

**Expected:** a.com, for a fetch from a c.com iframe added to tab 2's initial
empty document.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run the following. The d.com server answers
`https://d.com/to-javascript` with `302 Found` and
`Location: javascript:void(0)`. Chromium refuses that redirect, so tab 2 stays
on its initial empty document.

```js
window.open('https://d.com/to-javascript') // opens tab 2
```

**Step 4.** Tab 2, initial empty document: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://c.com/page.html'
document.body.appendChild(frame)
```

<a id="sso-f74ca3"></a>

### Tab 1 is on an a.com page with a b.com iframe that has `sandbox="allow-scripts allow-popups"`. The iframe opens tab 2 at `about:blank`, with or without `noopener`.

**Expected:** a.com, for a fetch from a c.com iframe in tab 2.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.sandbox = 'allow-scripts allow-popups'
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run one of these.

```js
window.open('about:blank') // opens tab 2
window.open('about:blank', '_blank', 'noopener') // opens tab 2 without an opener
```

**Step 4.** Tab 2, `about:blank` page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://c.com/page.html'
document.body.appendChild(frame)
```

<a id="sso-c3632e"></a>

### Tab 1 is on an a.com page with a b.com iframe that has `sandbox="allow-scripts allow-popups"`. The iframe opens tab 2 at `about:blank`, and tab 2 opens tab 3 at `about:blank`.

**Expected:** a.com, for a fetch from a c.com iframe in tab 3.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.sandbox = 'allow-scripts allow-popups'
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
window.open('about:blank') // opens tab 3
```

**Step 5.** Tab 3, `about:blank` page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://c.com/page.html'
document.body.appendChild(frame)
```

<a id="sso-c46f4c"></a>

### The address bar navigates tab 1 to a `data:` URL, which adds a b.com iframe. The iframe opens tab 2 at `about:blank`.

**Expected:** Default shield settings, for a fetch from tab 2.

**Step 1.** Tab 1: enter `data:text/html,<body></body>` in the address bar.

**Step 2.** Tab 1, `data:` page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

## 6. Navigations in tab 2

<a id="sso-02ca0d"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2 then navigates itself to a c.com page.

**Expected:** c.com, for the navigation request and a fetch from tab 2's c.com
page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
location = 'https://c.com/page.html'
```

<a id="sso-fde8c9"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2's address bar then navigates it to a c.com page.

**Expected:** c.com, for a fetch from tab 2's c.com page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2: enter `https://c.com/page.html` in the address bar.

<a id="sso-aa135a"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2's address bar then navigates it to a c.com page, and that page navigates tab 2 to `about:blank?after`.

**Expected:** a.com, for a fetch from tab 2's `about:blank?after` page. The
address bar navigation keeps the inherited origin because tab 2 hadn't committed
a navigation yet: Chromium doesn't move a window that is still on the
`about:blank` page it was opened at to a new browsing context group
([crbug.com/1094088](https://crbug.com/1094088)).

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2: enter `https://c.com/page.html` in the address bar.

**Step 5.** Tab 2, c.com page: run

```js
location = 'about:blank?after'
```

<a id="sso-30c509"></a>

### Tab 1 is on an a.com page with a b.com iframe. The b.com iframe opens tab 2 at `about:blank`. Tab 2's address bar then navigates it to `about:blank`.

**Expected:** a.com, for a fetch from tab 2's new `about:blank` page. The
address bar navigation keeps the inherited origin because tab 2 hadn't committed
a navigation yet: Chromium doesn't move a window that is still on the
`about:blank` page it was opened at to a new browsing context group
([crbug.com/1094088](https://crbug.com/1094088)).

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2: enter `about:blank` in the address bar.

<a id="sso-a11d81"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2 navigates itself to `about:blank?before`, its address bar then navigates it to a c.com page, and that page navigates tab 2 to `about:blank?after`.

**Expected:** Default shield settings, for a fetch from tab 2's
`about:blank?after` page. Tab 2 committed `about:blank?before` first, so the
address bar navigation to another site moves it to a new browsing context group
and ends inheritance. Without step 4, tab 2 would keep a.com, as in
[this scenario](#sso-aa135a). Going Back to `about:blank?before` still gives
a.com.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
location = 'about:blank?before'
```

**Step 5.** Tab 2: enter `https://c.com/page.html` in the address bar.

**Step 6.** Tab 2, c.com page: run

```js
location = 'about:blank?after'
```

<a id="sso-a39e4e"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at a b.com page. Tab 2's address bar then navigates it to another b.com page, and that page navigates tab 2 to `about:blank?after`.

**Expected:** a.com, for a fetch from tab 2's `about:blank?after` page. The
address bar navigation stays on the same site, so it keeps tab 2 in tab 1's
browsing context group.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('https://b.com/page.html') // opens tab 2
```

**Step 4.** Tab 2: enter `https://b.com/other.html` in the address bar.

**Step 5.** Tab 2, b.com page: run

```js
location = 'about:blank?after'
```

<a id="sso-e4a074"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at a b.com page. Tab 2's address bar then navigates it to a b.com URL that redirects to a c.com page, and that page navigates tab 2 to `about:blank?after`.

**Expected:** Default shield settings, for a fetch from tab 2's
`about:blank?after` page. Chromium decides again whether to move tab 2 to a new
browsing context group when the navigation redirects, and its final decision
applies: the redirect leads to another site, so tab 2 moves to a new group.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('https://b.com/page.html') // opens tab 2
```

**Step 4.** Tab 2: enter `https://b.com/to-c` in the address bar. The b.com
server answers it with `302 Found` and `Location: https://c.com/page.html`.

**Step 5.** Tab 2, c.com page: run

```js
location = 'about:blank?after'
```

<a id="sso-17d809"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at a b.com page. Tab 2's address bar then navigates it to a c.com URL that redirects to another b.com page, and that page navigates tab 2 to `about:blank?after`.

**Expected:** a.com, for a fetch from tab 2's `about:blank?after` page. The
redirect leads back to the same site, so Chromium's final decision keeps tab 2
in tab 1's browsing context group.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('https://b.com/page.html') // opens tab 2
```

**Step 4.** Tab 2: enter `https://c.com/to-b` in the address bar. The c.com
server answers it with `302 Found` and `Location: https://b.com/other.html`.

**Step 5.** Tab 2, b.com page: run

```js
location = 'about:blank?after'
```

<a id="sso-f06868"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Clicking a link in tab 2 navigates it to a c.com page.

**Expected:** c.com, for a fetch from tab 2's c.com page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
document.body.innerHTML = '<a href="https://c.com/page.html">c.com</a>'
```

**Step 5.** Tab 2: click the "c.com" link.

<a id="sso-08e095"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Clicking a link in tab 2 navigates it to `about:blank?link`.

**Expected:** a.com, for a fetch from tab 2's new `about:blank?link` page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
document.body.innerHTML = '<a href="about:blank?link">blank</a>'
```

**Step 5.** Tab 2: click the "blank" link.

<a id="sso-6e7476"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2 then navigates itself to `about:blank?new`.

**Expected:** a.com, for a fetch from tab 2's `about:blank?new` page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
location = 'about:blank?new'
```

<a id="sso-308b0b"></a>

### Tab 1 is on an a.com page with a b.com iframe. The b.com iframe opens tab 2 at `about:blank`. Tab 2 navigates itself to a c.com page, and that page navigates tab 2 to `about:blank?self`.

**Expected:** a.com, for a fetch from tab 2's `about:blank?self` page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
location = 'https://c.com/page.html'
```

**Step 5.** Tab 2, c.com page: run

```js
location = 'about:blank?self'
```

<a id="sso-7015a3"></a>

### Tab 1 is on a b.com page, which opens tab 2 at a c.com page and then tab 1 sets tab 2's `location` to `about:blank`.

**Expected:** b.com, for a fetch from tab 2's `about:blank` page.

**Step 1.** Tab 1: enter `https://b.com/page.html` in the address bar.

**Step 2.** Tab 1, b.com page: run the following. `https://c.com/page.html`
sends no `Cross-Origin-Opener-Policy` header, so the two tabs stay linked.

```js
window.w = window.open('https://c.com/page.html') // opens tab 2
```

**Step 3.** After tab 2 has loaded the c.com page, tab 1, b.com page: run

```js
w.location = 'about:blank'
```

<a id="sso-48172d"></a>

### Tab 1 is on an a.com page, which opens tab 2 at another a.com page. The browser then navigates tab 2 to a `data:` URL.

**Expected:** a.com, for a fetch from tab 2. Chromium doesn't move a tab to a
new browsing context group for a `data:` URL.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
window.open('https://a.com/other.html') // opens tab 2
```

**Step 3.** Tab 2: enter `data:text/html,<body></body>` in the address bar.

<a id="sso-d70a79"></a>

### Tab 1 is on an a.com page with a b.com iframe that has `sandbox="allow-scripts allow-popups"`. The iframe opens tab 2 at `about:blank`, and tab 2 then navigates to `about:blank#section`.

**Expected:** a.com, for a fetch from a b.com iframe in tab 2.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.sandbox = 'allow-scripts allow-popups'
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
location = 'about:blank#section'
```

**Step 5.** Tab 2, `about:blank#section` page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

<a id="sso-6b44b6"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2 then starts navigating to a c.com page, which is canceled before it commits.

**Expected:** a.com, for a fetch from tab 2's `about:blank` page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run the following. The c.com server holds
`https://c.com/slow` without responding.

```js
location = 'https://c.com/slow'
```

**Step 5.** While the navigation is pending, tab 2, `about:blank` page: run the
fetch.

**Step 6.** Tab 2: click Stop (or press Esc). The navigation is canceled and tab
2 keeps its `about:blank` page.

**Step 7.** Tab 2, `about:blank` page: run the fetch.

## 7. The opener changes or goes away

<a id="sso-188215"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 1's topmost frame then navigates to another a.com page or to a c.com page, changes its fragment, or calls `history.pushState`.

**Expected:** a.com, for a fetch from tab 2.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Do one of these in tab 1:

- enter `https://a.com/other.html` in the address bar;
- enter `https://c.com/page.html` in the address bar;
- in the a.com page, run `location.hash = 'new';`
- in the a.com page, run `history.pushState(null, '', '/new-path');`

<a id="sso-4899ef"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 1 then closes.

**Expected:** a.com, for tab 2's first fetch after tab 1 closes.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Close tab 1.

**Step 5.** Tab 2, `about:blank` page: run the fetch.

<a id="sso-75a675"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. The b.com iframe then navigates to a c.com page, or is removed.

**Expected:** a.com, for a fetch from tab 2.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Do one of these in tab 1. Tab 2 doesn't navigate.

- in the b.com iframe, run `location = 'https://c.com/page.html';` (the iframe
  navigates itself);
- in the a.com page, run `document.querySelector('iframe').remove();`

<a id="sso-85145d"></a>

### Tab 1 is on an a.com page with a b.com iframe that has `sandbox="allow-scripts allow-popups"`. The iframe opens tab 2 at `about:blank`, and tab 2 opens tab 3 at `about:blank`. Tab 2 then closes or navigates to a c.com page.

**Expected:** a.com, for a fetch from tab 3.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.sandbox = 'allow-scripts allow-popups'
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
window.open('about:blank') // opens tab 3
```

**Step 5.** Close tab 2, or enter `https://c.com/page.html` in tab 2's address
bar.

## 8. History, reload and session restore

<a id="sso-a68974"></a>

### Tab 1 navigates to an a.com page served with `Content-Security-Policy: sandbox allow-scripts`, then to a c.com page, then goes Back, which restores the a.com page from the back-forward cache.

**Expected:** a.com, for a fetch from the restored a.com page.

**Step 1.** Tab 1: enter `https://a.com/sandboxed.html` in the address bar. The
a.com server sends this page with
`Content-Security-Policy: sandbox allow-scripts`.

**Step 2.** Tab 1: enter `https://c.com/page.html` in the address bar.

**Step 3.** Tab 1: click Back. The back-forward cache restores the a.com page;
it is not reloaded.

<a id="sso-2e53dd"></a>

### Tab 1 is on an a.com page with a b.com iframe that has `sandbox="allow-scripts allow-popups"`. The iframe opens tab 2 at `about:blank`, and tab 2 navigates itself to `about:blank?history`, then to a c.com page, so the `about:blank?history` page is destroyed. Tab 1's topmost frame navigates to a d.com page, or tab 1 closes. Tab 2 then goes Back.

**Expected:** a.com, for a fetch from tab 2's recreated `about:blank?history`
page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.sandbox = 'allow-scripts allow-popups'
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
location = 'about:blank?history'
```

**Step 5.** Tab 2: enter `https://c.com/page.html` in the address bar. The
back-forward cache never keeps `about:blank` pages, so the `about:blank?history`
page is destroyed.

**Step 6.** Enter `https://d.com/page.html` in tab 1's address bar, or close
tab 1.

**Step 7.** Tab 2: click Back. The `about:blank?history` page is loaded again.

<a id="sso-423252"></a>

### The address bar navigates tab 1 to a `data:` URL, which adds a b.com iframe with `sandbox="allow-scripts allow-popups"`. The iframe opens tab 2 at `about:blank`, and tab 2 navigates itself to `about:blank?history`, then to a c.com page, so the `about:blank?history` page is destroyed. Tab 1 navigates to a b.com page. Tab 2 then goes Back.

**Expected:** Default shield settings, for a fetch from tab 2's recreated
`about:blank?history` page.

**Step 1.** Tab 1: enter `data:text/html,<body></body>` in the address bar.

**Step 2.** Tab 1, `data:` page: run

```js
const frame = document.createElement('iframe')
frame.sandbox = 'allow-scripts allow-popups'
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
location = 'about:blank?history'
```

**Step 5.** Tab 2: enter `https://c.com/page.html` in the address bar. The
`about:blank?history` page is destroyed.

**Step 6.** Tab 1: enter `https://b.com/page.html` in the address bar.

**Step 7.** Tab 2: click Back. The `about:blank?history` page is loaded again.

<a id="sso-b3b12b"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2 navigates itself to `about:blank?reload`, then reloads.

**Expected:** a.com, for a fetch from tab 2's reloaded page.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
location = 'about:blank?reload'
```

**Step 5.** Tab 2: click Reload.

<a id="sso-82b064"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2 navigates itself to `about:blank?restore`. Tab 1 closes, the browser restarts, and the last session is restored.

**Expected:** a.com's current settings, for a fetch from restored tab 2.

**Step 1.** In brave://settings/getStarted, set "On startup" to "Continue where
you left off".

**Step 2.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 3.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 4.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 5.** Tab 2, `about:blank` page: run

```js
location = 'about:blank?restore'
```

**Step 6.** Close tab 1.

**Step 7.** Quit the browser and start it again. Tab 2 is restored at
`about:blank?restore`.

<a id="sso-803b4a"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2 navigates itself to `about:blank?restore`. Tab 1 closes, the browser restarts, the last session is restored, and tab 2 then navigates itself to `about:blank?after`.

**Expected:** a.com, for a fetch from tab 2's `about:blank?after` page.

**Step 1.** In brave://settings/getStarted, set "On startup" to "Continue where
you left off".

**Step 2.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 3.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 4.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 5.** Tab 2, `about:blank` page: run

```js
location = 'about:blank?restore'
```

**Step 6.** Close tab 1.

**Step 7.** Quit the browser and start it again. Tab 2 is restored at
`about:blank?restore`.

**Step 8.** Tab 2, `about:blank?restore` page: run

```js
location = 'about:blank?after'
```

<a id="sso-2416cc"></a>

### The address bar navigates tab 1 to a `data:` URL, which adds a b.com iframe. The iframe opens tab 2 at `about:blank`, and tab 2 navigates itself to `about:blank?restore`. Tab 1 closes, the browser restarts, and the last session is restored.

**Expected:** Default shield settings, for a fetch from restored tab 2.

**Step 1.** In brave://settings/getStarted, set "On startup" to "Continue where
you left off".

**Step 2.** Tab 1: enter `data:text/html,<body></body>` in the address bar.

**Step 3.** Tab 1, `data:` page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 4.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 5.** Tab 2, `about:blank` page: run

```js
location = 'about:blank?restore'
```

**Step 6.** Close tab 1.

**Step 7.** Quit the browser and start it again. Tab 2 is restored at
`about:blank?restore`.

## 9. Workers and WebSockets

These scenarios use three worker scripts on b.com. Each one makes the request
named in the message it receives.

`https://b.com/fetch-worker.js`, for dedicated workers:

```js
onmessage = ({ data }) => {
  if (data.startsWith('wss:')) {
    const ws = new WebSocket(data)
    ws.onopen = () => postMessage('connected')
    ws.onerror = () => postMessage('blocked')
  } else {
    fetch(data, { mode: 'no-cors' }).then(
      () => postMessage('loaded'),
      () => postMessage('blocked'),
    )
  }
}
```

`https://b.com/fetch-shared-worker.js`, for shared workers: the same code,
inside `onconnect = ({ports: [port]}) => { port.onmessage = …; }`, replying with
`port.postMessage`.

`https://b.com/fetch-service-worker.js`, for service workers: the same code,
inside `self.onmessage`, replying with `event.source.postMessage`.

For WebSockets, `wss://e.com/echo` is a WebSocket server.

<a id="sso-2998d9"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens a WebSocket.

**Expected:** a.com, for the WebSocket handshake.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
const ws = new WebSocket('wss://e.com/echo')
ws.onopen = () => console.log('connected')
ws.onerror = () => console.log('blocked')
```

<a id="sso-f1fd6b"></a>

### Tab 1 is on an a.com page with a b.com iframe, whose dedicated, shared, or service worker makes a fetch or opens a WebSocket.

**Expected:** a.com, for the fetch or the WebSocket handshake.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run one of these. Replace the URL with
`'wss://e.com/echo'` to open a WebSocket instead.

```js
// Dedicated worker:
const worker = new Worker('https://b.com/fetch-worker.js')
worker.onmessage = ({ data }) => console.log(data)
worker.postMessage('https://e.com/ad.js')

// Shared worker:
const shared = new SharedWorker('https://b.com/fetch-shared-worker.js')
shared.port.onmessage = ({ data }) => console.log(data)
shared.port.postMessage('https://e.com/ad.js')

// Service worker:
const reg = await navigator.serviceWorker.register('/fetch-service-worker.js')
await navigator.serviceWorker.ready
navigator.serviceWorker.onmessage = ({ data }) => console.log(data)
reg.active.postMessage('https://e.com/ad.js')
```

<a id="sso-c14333"></a>

### The address bar navigates tab 1 to a `data:` URL, which adds a b.com iframe. The iframe's shared worker makes a fetch, follows a redirect from b.com to c.com, or opens a WebSocket.

**Expected:** Default shield settings, for the fetch, the redirected request, or
the WebSocket handshake.

**Step 1.** Tab 1: enter `data:text/html,<body></body>` in the address bar.

**Step 2.** Tab 1, `data:` page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run the following, with one of these URLs:
`'https://e.com/ad.js'` for a fetch; `'https://b.com/to-c'` for a redirect,
which the b.com server answers with `302 Found` and
`Location: https://c.com/page.html`; or `'wss://e.com/echo'` for a WebSocket.

```js
const shared = new SharedWorker('https://b.com/fetch-shared-worker.js')
shared.port.onmessage = ({ data }) => console.log(data)
shared.port.postMessage('https://e.com/ad.js')
```

<a id="sso-36e83a"></a>

### Tab 1 is on a sub.a.com page with a b.com iframe. The iframe's shared or service worker, or a shared worker that the sub.a.com page creates from a `data:` URL, makes a fetch.

**Expected:** sub.a.com, for the fetch, not a.com. sub.a.com has its own Shields
settings.

**Step 1.** Tab 1: enter `https://sub.a.com/page.html` in the address bar.

**Step 2.** Tab 1, sub.a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run one of these.

```js
// Shared worker:
const shared = new SharedWorker('https://b.com/fetch-shared-worker.js')
shared.port.onmessage = ({ data }) => console.log(data)
shared.port.postMessage('https://e.com/ad.js')

// Service worker:
const reg = await navigator.serviceWorker.register('/fetch-service-worker.js')
await navigator.serviceWorker.ready
navigator.serviceWorker.onmessage = ({ data }) => console.log(data)
reg.active.postMessage('https://e.com/ad.js')
```

**Step 4.** Tab 1, sub.a.com page: run

```js
const code = `onconnect = ({ ports: [port] }) => {
  port.onmessage = ({ data }) => fetch(data, { mode: 'no-cors' }).then(
    () => port.postMessage('loaded'),
    () => port.postMessage('blocked'),
  )
}`
const shared = new SharedWorker(
  'data:text/javascript,' + encodeURIComponent(code),
)
shared.port.onmessage = ({ data }) => console.log(data)
shared.port.postMessage('https://e.com/ad.js')
```

<a id="sso-a57f56"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2's dedicated or shared worker makes a fetch or opens a WebSocket.

**Expected:** a.com, for the fetch or the WebSocket handshake.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run one of these. Replace the URL with
`'wss://e.com/echo'` to open a WebSocket instead.

```js
// Dedicated worker:
const worker = new Worker('https://b.com/fetch-worker.js')
worker.onmessage = ({ data }) => console.log(data)
worker.postMessage('https://e.com/ad.js')

// Shared worker:
const shared = new SharedWorker('https://b.com/fetch-shared-worker.js')
shared.port.onmessage = ({ data }) => console.log(data)
shared.port.postMessage('https://e.com/ad.js')
```

<a id="sso-7d65e3"></a>

### Tab 1 is on an a.com page with a b.com iframe, which opens tab 2 at `about:blank`. Tab 2 navigates itself to a c.com page, and that page navigates tab 2 to `about:blank?self`. Tab 2's shared worker makes a fetch or opens a WebSocket.

**Expected:** a.com, for the fetch or the WebSocket handshake.

**Step 1.** Tab 1: enter `https://a.com/page.html` in the address bar.

**Step 2.** Tab 1, a.com page: run

```js
const frame = document.createElement('iframe')
frame.src = 'https://b.com/page.html'
document.body.appendChild(frame)
```

**Step 3.** Tab 1, b.com iframe: run

```js
window.open('about:blank') // opens tab 2
```

**Step 4.** Tab 2, `about:blank` page: run

```js
location = 'https://c.com/page.html'
```

**Step 5.** Tab 2, c.com page: run

```js
location = 'about:blank?self'
```

**Step 6.** Tab 2, `about:blank?self` page: run the following. c.com serves the
same `fetch-shared-worker.js` as b.com. Replace the URL with
`'wss://e.com/echo'` to open a WebSocket instead.

```js
const shared = new SharedWorker('https://c.com/fetch-shared-worker.js')
shared.port.onmessage = ({ data }) => console.log(data)
shared.port.postMessage('https://e.com/ad.js')
```
