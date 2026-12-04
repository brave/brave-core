/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/url_sanitizer/url_sanitizer_js_helper.h"

#include "base/check.h"
#include "base/feature_list.h"
#include "brave/browser/brave_browser_features.h"
#include "brave/browser/url_sanitizer/url_sanitizer_service_factory.h"
#include "brave/components/url_sanitizer/core/browser/url_sanitizer_service.h"
#include "content/public/browser/render_frame_host.h"
#include "url/gurl.h"

namespace brave {

std::optional<GURL> SanitizeURLForJsApi(
    content::RenderFrameHost* render_frame_host,
    const GURL& url) {
  if (!base::FeatureList::IsEnabled(features::kBraveCopyCleanLinkFromJs)) {
    return std::nullopt;
  }
  CHECK(render_frame_host);
  CHECK(render_frame_host->GetBrowserContext());
  auto* url_sanitizer_service =
      URLSanitizerServiceFactory::GetForBrowserContext(
          render_frame_host->GetBrowserContext());
  CHECK(url_sanitizer_service);
  const GURL page_url = render_frame_host->GetLastCommittedURL();
  if (!url_sanitizer_service->CheckJsPermission(page_url)) {
    return std::nullopt;
  }
  const GURL sanitized_url = url_sanitizer_service->SanitizeURL(url);
  if (sanitized_url == url) {
    // No actual replacements were made.
    return std::nullopt;
  }
  return sanitized_url;
}

}  // namespace brave
