// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/renderer/android/web_store_layout_observer.h"

#include "content/public/renderer/render_frame.h"
#include "extensions/common/extension_urls.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/platform/web_url.h"
#include "third_party/blink/public/web/web_css_origin.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_local_frame_client.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace {

// Selectors avoid the store's generated class names, which change between
// deploys. Scoped to phone widths so tablets keep the desktop layout.
constexpr char kWebStoreMobileCss[] = R"(
@media (max-width: 700px) {
  body, header[role="banner"], main {
    min-width: 0 !important;
  }
  main {
    width: 100% !important;
    padding-inline: 12px !important;
    box-sizing: border-box !important;
  }
  /* Category sidebar. */
  div:has(> main) > section {
    display: none !important;
  }
  /* Fixed and 50px tall, so it would overlap the wrapped nav row. */
  header[role="banner"] {
    position: static !important;
    height: auto !important;
    padding: 8px 12px !important;
    box-sizing: border-box !important;
  }
  header[role="banner"] > div:has([role="search"]) {
    height: auto !important;
  }
  /* Let the search field shrink so the header buttons stay on screen. */
  header[role="banner"] [role="search"],
  header[role="banner"] [role="search"] div:has(input) {
    width: auto !important;
    min-width: 0 !important;
  }
  header[role="banner"] [role="search"] {
    flex: 1 1 auto !important;
  }
  /* Logo and Google apps launcher. */
  header[role="banner"] a:has(img),
  header[role="banner"] a[href*="/about/products"] {
    display: none !important;
  }
  main div:has(> div > a[href*="/detail/"]) {
    grid-template-columns: repeat(2, minmax(0, 1fr)) !important;
  }
  /* Search result rows. */
  main div:has(> img + div) {
    flex-direction: column !important;
    align-items: stretch !important;
  }
  main div:has(> img + div) > img {
    width: 100% !important;
    height: auto !important;
  }
  /* Promo banners reserve 412px for desktop artwork. */
  main section:has(> a[href*="/collection/"]) {
    width: 100% !important;
    max-width: 100% !important;
    align-self: stretch !important;
    aspect-ratio: auto !important;
    padding: 20px 16px !important;
    box-sizing: border-box !important;
  }
  img, video, iframe {
    max-width: 100% !important;
  }
}
)";

}  // namespace

WebStoreLayoutObserver::WebStoreLayoutObserver(
    content::RenderFrame* render_frame)
    : content::RenderFrameObserver(render_frame) {}

WebStoreLayoutObserver::~WebStoreLayoutObserver() = default;

void WebStoreLayoutObserver::DidCreateDocumentElement() {
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  const GURL url = frame->GetDocument().Url();
  // Without the browser's desktop UA override the store serves its
  // "desktop only" page instead.
  if (!url.SchemeIs(url::kHttpsScheme) ||
      url.host() != extension_urls::GetNewWebstoreLaunchURL().host() ||
      frame->Client()->UserAgentOverride().IsEmpty()) {
    return;
  }
  // User origin so the rules beat the page's own !important declarations.
  frame->GetDocument().InsertStyleSheet(
      blink::WebString::FromUtf8(kWebStoreMobileCss), /*key=*/nullptr,
      blink::WebCssOrigin::kUser);
}

void WebStoreLayoutObserver::OnDestruct() {
  delete this;
}
