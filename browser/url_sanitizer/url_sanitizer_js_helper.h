/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_URL_SANITIZER_URL_SANITIZER_JS_HELPER_H_
#define BRAVE_BROWSER_URL_SANITIZER_URL_SANITIZER_JS_HELPER_H_

#include <optional>

class GURL;

namespace content {
class RenderFrameHost;
}  // namespace content

namespace brave {

// Sanitizes a page-supplied URL for a JavaScript-API surface, such as a
// clipboard write via the async Clipboard API or a navigator.share() call.
// Returns the cleaned URL only when the committed page holds the URL-sanitizer
// JS permission, and sanitization actually changed the URL; otherwise returns
// std::nullopt. This is the single policy both the clipboard and Web Share
// paths share.
std::optional<GURL> SanitizeURLForJsApi(
    content::RenderFrameHost* render_frame_host,
    const GURL& url);

}  // namespace brave

#endif  // BRAVE_BROWSER_URL_SANITIZER_URL_SANITIZER_JS_HELPER_H_
