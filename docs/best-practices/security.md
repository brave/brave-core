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
