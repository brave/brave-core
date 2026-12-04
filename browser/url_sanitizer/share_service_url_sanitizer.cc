/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/url_sanitizer/url_sanitizer_js_helper.h"
#include "content/public/browser/render_frame_host.h"
#include "url/gurl.h"

// Sanitizes the URL carried by a navigator.share() call. Declared (as a
// forward declaration) and called from the chromium_src shadow of
// //chrome/browser/webshare/share_service_impl.cc, and defined here so the
// upstream webshare target does not have to depend on a Brave target.
GURL BraveMaybeSanitizeShareURL(content::RenderFrameHost& render_frame_host,
                                const GURL& share_url) {
  return brave::SanitizeURLForJsApi(&render_frame_host, share_url)
      .value_or(share_url);
}
