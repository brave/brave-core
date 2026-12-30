# Security Best Practices

<!-- See also: architecture.md, coding-standards.md -->

<a id="SEC-001"></a>

## ❌ Never Let Untrusted Content Choose the Target of a Privileged Operation

**Every privileged operation exposed to untrusted content MUST be a predefined
action. It MUST NOT take a URL, origin, file path, host, pref name, command,
script, or any other parameter that changes what the operation does or where it
applies. The privileged side decides the target; the caller only selects which
predefined action to run.**

Untrusted content includes web pages and their renderers, `chrome-untrusted://`
WebUI, extensions, and JavaScript bridges injected into pages (Android
`@JavascriptInterface` methods, iOS script message handlers). Treat every value
it sends as attacker-chosen: a compromised renderer can call any method on any
interface it can reach, with any arguments, and any script in a page can call a
JavaScript bridge. A parameter that selects the target turns one intended action
into a general-purpose primitive, such as opening `chrome://` or `file://` pages
that a web page cannot navigate to, sending credentialed requests to arbitrary
endpoints, or writing arbitrary files. Validating free-form input on the
privileged side is easy to get wrong and is not a substitute for removing the
parameter.

This applies to operations the caller could not perform with its own privileges,
on interfaces untrusted content can reach. It does not apply to
browser-to-renderer calls, or to interfaces bound only to trusted `chrome://`
WebUI, although the same design is preferred there. A `chrome-untrusted://`
frame embedded in a `chrome://` page is untrusted.

```cpp
// ❌ WRONG - the caller picks the URL, so it can open chrome:// or file://
// pages that a web page cannot navigate to
// mojom: interface PageHandler { OpenUrl(url.mojom.Url url); };
void PageHandler::OpenUrl(const GURL& url) {
  ShowSingletonTab(browser_, url);
}

// ✅ CORRECT - each action is predefined, and the browser owns the URL
// mojom: interface PageHandler { OpenTermsOfService(); OpenHelpCenter(); };
void PageHandler::OpenTermsOfService() {
  ShowSingletonTab(browser_, GURL(kTermsOfServiceURL));
}
```

When the caller must choose between several targets, use a mojom enum whose
values map to fixed targets on the privileged side, or an opaque ID that the
privileged side issued and looks up itself. Mojo rejects unknown values of
non-`[Extensible]` enums before the handler runs, so the handler can `switch`
over every value with no `default`. NEVER accept a URL and check it against an
allowlist instead; map an enum to the URL on the privileged side.

NEVER send identity or context, such as the caller's origin, as a parameter.
Derive it on the privileged side, for example from
`RenderFrameHost::GetLastCommittedOrigin()` for the frame that bound the
interface.

Parameters that are only data and cannot change the target, such as search text
or a count, are allowed. Validate them. In a Mojo method, reject bad input with
`mojo::ReportBadMessage()` (or `mojo::GetBadMessageCallback()` if validation is
asynchronous) followed by an immediate `return`. In other bridges, ignore the
call. NEVER use `CHECK()` on input from untrusted content, because a compromised
renderer could then crash the browser.

<a id="SEC-002"></a>

## ✅ Pair Connection-Blocking CSP With `Connection-Allowlist`

**Whenever a Content Security Policy is meant to stop a document from making
network connections, the response MUST also send a `Connection-Allowlist` header
with `redirects=block;webrtc=block`.**

CSP directives such as `default-src 'none'`, `connect-src 'none'`, `img-src`,
`font-src`, `media-src`, `frame-src`, `worker-src`, and `form-action 'none'`
restrict where subresources load from, but they do not govern WebRTC. A page
restricted to `connect-src 'none'` can still open an `RTCPeerConnection` and
exfiltrate data through ICE candidates. CSP also has no general control over
navigations or popups to arbitrary origins. `Connection-Allowlist` limits the
destinations of all connections, including WebRTC, navigations, popups,
WebSockets, WebTransport, and redirects.

Keep the CSP. `Connection-Allowlist` only limits destinations; CSP still
provides script-execution limits, `frame-ancestors`, `sandbox`, and per-type
blocks of same-origin loads such as `frame-src 'none'`.

```text
# ❌ WRONG - WebRTC and navigations remain open
Content-Security-Policy: default-src 'none'; connect-src 'none'; ...

# ✅ CORRECT
Content-Security-Policy: default-src 'none'; connect-src 'none'; ...
Connection-Allowlist: (response-origin);redirects=block;webrtc=block
```

List every origin the CSP permits loads from, or the document breaks.
`response-origin` matches the document's own origin. Add other origins as URL
patterns, for example `(response-origin "https://resources")`. Local schemes
(`data:`, `blob:`, `about:`, `filesystem:`) are always allowed. An empty list
`()` blocks everything and is only appripriate if the document loads nothing
over a non-local scheme.

`redirects=block` and `webrtc=block` are the defaults, but spell them out so the
intent is explicit and survives changes to the defaults.

This applies to documents served by a service worker too: set the header on the
synthesized `Response` alongside its CSP.

At the moment, `WebUIDataSource` has no API for setting arbitrary response
headers, so WebUI served through it may need a `chromium_src` override or patch
(for example, an `OverrideConnectionAllowlist()` modeled on
`OverrideCrossOriginOpenerPolicy()`) before it can send `Connection-Allowlist`.
The absence of this API is not a reason to violate this best-practice.

<a id="SEC-003"></a>

## ✅ Run Privileged Main-World JavaScript With Safe Builtins

**Privileged JavaScript that Brave runs in a page's main world MUST run with the
safe builtins: through `brave::LoadScriptWithSafeBuiltins()` on desktop and
Android, or with the iOS safe builtins. The script MUST use `$Object`,
`$Function`, and `$Array` instead of the page's builtins, and it MUST NOT do
anything that implicitly calls code that could be overridden by the page.**

Privileged JavaScript is any script Brave injects that holds native callbacks or
provider objects, or whose behavior Brave depends on. The main world is shared
with the page, so this script is exposed to prototype pollution. The page can
replace globals such as `Object` and `Array`, add getters and setters to
`window` and to builtin prototypes, and replace methods such as
`Array.prototype.forEach`. Each of these runs page script in the middle of
Brave's script. That page script can change what Brave's script does, or remove
the frame and destroy the native objects that are running the script.

Safe builtins make main-world code harder to subvert, but they don't make it
trusted. Treat all code running in the main world, including Brave's, as
untrusted, and treat everything it sends to native code as untrusted input. Keep
main-world code to a thin shim. Run any non-trivial logic in an isolated
environment, ideally an isolated world or otherwise something like a web worker,
and communicate with it through `postMessage()` using serialized data only.
Everything MUST be serialized and passed by copy, so that nothing one side
receives is still reachable from the other. NEVER pass anything that is shared
or moved instead of copied. Examples include objects or functions passed by
reference, anything in the `postMessage()` transfer list such as a `MessagePort`
or an `ArrayBuffer`, a `SharedArrayBuffer`, and a shared `WebAssembly.Memory`.

Apart from calling functions that the page passed to it, such as callbacks and
event listeners, Brave's main-world script may only run page code while a shim
that holds no native callbacks, provider objects, or anything else that Brave
depends on copies values that the page passed to it. This lets pages pass
objects with getters or Proxies, for example as request arguments. That page
code can only change the copy, which the page could have forged anyway. Copy
into objects created with `__proto__: null`, send only the copy, and finish
copying before the shim changes its own state, so that page code that calls back
into the shim can't break it. Everything else in the shim still follows the
rules below.

The safe builtins for a context are copied from its globals the first time any
caller uses them in that context. A feature that uses
`LoadScriptWithSafeBuiltins()` MUST call it from `DidCreateScriptContext()` for
the main world, before any page script can run. NEVER call it from
`DidClearWindowObject()`. That also runs when a new document reuses an existing
window, after page script may have changed the builtins.

```cpp
// ❌ WRONG - can run after page script has changed the builtins
void MyRenderFrameObserver::DidClearWindowObject() {
  brave::LoadScriptWithSafeBuiltins(render_frame()->GetWebFrame(), kScript);
}

// ✅ CORRECT - runs before any page script in the new context
void MyRenderFrameObserver::DidCreateScriptContext(
    v8::Local<v8::Context> context,
    int32_t world_id) {
  if (world_id != content::ISOLATED_WORLD_ID_GLOBAL) {
    return;
  }
  brave::LoadScriptWithSafeBuiltins(render_frame()->GetWebFrame(), kScript);
}
```

The safe builtins only stop the page from replacing the methods they wrap. NEVER
do any of the following in privileged main-world script, because each one can
run page script:

- Reading globals other than the safe builtins, such as `Object`, `Reflect`,
  `Proxy`, `JSON`, or `window.foo`.
- Calling methods through a prototype, such as `array.forEach()`, `fn.call()`,
  or `string.split()`.
- Using array or argument spread, `for...of`, or array destructuring, which use
  the array iterator. Object spread runs getters.
- Passing an object literal to a builtin that reads optional fields, such as a
  property descriptor. Missing fields are looked up on `Object.prototype`, so
  create the object with `__proto__: null`.
- Reading properties of objects the page can reach, such as `window` or an
  event, or any property that isn't an own data property. The lookup can run a
  getter or a proxy trap.
- Writing a property that isn't already an own data property, including array
  elements and `$Array.push()`. The write can run a setter on the prototype
  chain. Use `$Object.defineProperty()` or objects created with
  `__proto__: null`.
- Converting objects to strings or numbers, for example in template literals,
  `+`, `==`, or `$Array.join()`. This calls `toString`, `valueOf`, or
  `Symbol.toPrimitive`.
- Using `instanceof`, which calls `Symbol.hasInstance`, or Promises and `await`,
  which call `then`.
- Using wrapped methods that make their own implicit calls: `$Array.map()`,
  `filter()`, `slice()`, `splice()`, and `concat()` read `constructor` from the
  array, and `$Object.assign()` runs getters and setters.

The platforms call prototype methods differently:

- In `LoadScriptWithSafeBuiltins()` scripts, each method is wrapped, and
  prototype methods take the receiver as the first argument, for example
  `$Array.forEach(names, fn)`.
- On iOS, `$Object`, `$Function`, and `$Array` hold the original methods without
  wrappers. Static methods such as `$Object.freeze()`,
  `$Object.defineProperty()`, `$Array.of()`, and `$Array.isArray()` work the
  same as on desktop. NEVER call a prototype method through them, such as
  `$Array.forEach(names, fn)` or `$Function.apply(target, thisArg, args)`. These
  use `$Array` or `$Function` itself as the receiver, so they throw a
  `TypeError` or silently act on the wrong object. Use an indexed loop over an
  array the script created instead, or add a wrapper to the safe builtins.

```js
// ❌ WRONG - each line calls code that could be overridden by the page
names.forEach(function (name) {})
var desc = Object.getOwnPropertyDescriptor(window, name)
Object.defineProperty(window, name, { configurable: true, get: getter })
return Reflect.apply(...arguments)

// ✅ CORRECT - LoadScriptWithSafeBuiltins() scripts
$Array.forEach(names, function (name) {})
var desc = $Object.getOwnPropertyDescriptor(window, name)
$Object.defineProperty(window, name, {
  __proto__: null,
  configurable: true,
  get: getter,
})
return $Function.apply(target, thisArg, args)
```

iOS has two script models. Both use the iOS calling convention above, and both
install the safe builtins at document start in every frame.

- Chromium JavaScript features (`web::JavaScriptFeature`) are the model going
  forward. Currently they are only used when the
  `UseProfileWebViewConfiguration` feature is enabled. Import the safe builtins
  from `//brave/ios/web/js_messaging/resources/safe_builtins.js`, or read
  `window.__gSafeBuiltins` in a script that isn't a module.
  `SafeBuiltinsJavaScriptFeature` installs them.
- Legacy user scripts (`WKUserScript`) are used otherwise. Wrap the script in
  `window.__firefox__.execute()` or `window.__firefox__.includeOnce()`, which
  pass `$`, `$Object`, `$Function`, and `$Array` to the callback.
  `__firefox__.js` installs them.

```ts
// Chromium JavaScript features
import {
  $Array,
  $Object,
} from '//brave/ios/web/js_messaging/resources/safe_builtins.js'

const names = $Array.of('ethereum', 'solana')

// ❌ WRONG - iOS: prototype methods aren't wrapped
$Array.forEach(names, install)

// ✅ CORRECT - iOS: static methods and an indexed loop
for (let i = 0; i < names.length; i++) {
  install(names[i])
}
$Object.freeze(provider)
```

```js
// ✅ CORRECT - legacy user scripts
window.__firefox__.execute(function ($, $Object, $Function, $Array) {
  const names = $Array.of('ethereum', 'solana')
  for (let i = 0; i < names.length; i++) {
    install(names[i])
  }
  $Object.freeze(provider)
})
```

If the script needs a builtin or method the safe builtins don't provide, add it
to the safe builtins. NEVER fall back to the page's version.
