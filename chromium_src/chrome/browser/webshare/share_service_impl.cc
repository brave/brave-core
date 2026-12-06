/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/webshare/share_service_impl.h"

#include "content/public/browser/render_frame_host.h"
#include "url/gurl.h"

// Sanitizes the URL carried by a navigator.share() call. Defined in a Brave
// target (//brave/browser/url_sanitizer) that is linked into the browser via
// //brave/browser, so this upstream webshare target does not have to depend on
// a Brave target.
GURL BraveMaybeSanitizeShareURL(content::RenderFrameHost& render_frame_host,
                                const GURL& share_url);

#include <chrome/browser/webshare/share_service_impl.cc>
