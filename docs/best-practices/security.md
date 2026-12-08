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
