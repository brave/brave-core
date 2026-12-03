/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/webshare/share_service_impl.h"

#include "brave/browser/url_sanitizer/url_sanitizer_js_helper.h"
#include "content/public/browser/render_frame_host.h"
#include "url/gurl.h"

namespace {

// Sanitizes the URL carried by a navigator.share() call.
GURL MaybeSanitizeShareURL(content::RenderFrameHost& render_frame_host,
                           const GURL& share_url) {
  return brave::SanitizeURLForJsApi(&render_frame_host, share_url)
      .value_or(share_url);
}

}  // namespace

#include <chrome/browser/webshare/share_service_impl.cc>
