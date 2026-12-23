// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_wallet/zcash_core/zcash_core_no_network_connection_allowlist_throttle.h"

#include "base/check.h"
#include "base/feature_list.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "content/public/common/url_constants.h"
#include "net/http/http_response_headers.h"
#include "services/network/public/cpp/connection_allowlist_parser.h"
#include "services/network/public/cpp/features.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

// static
std::unique_ptr<blink::URLLoaderThrottle>
ZCashCoreNoNetworkConnectionAllowlistThrottle::MaybeCreateThrottleFor(
    const GURL& url) {
  // With the feature off, the network service parses no allowlist, so the
  // parsed headers this throttle sets would not match.
  if (!base::FeatureList::IsEnabled(network::features::kConnectionAllowlists)) {
    return nullptr;
  }
  if (!url.SchemeIs(content::kChromeUIUntrustedScheme) ||
      url.host() != kUntrustedZCashCoreHost) {
    return nullptr;
  }
  return std::make_unique<ZCashCoreNoNetworkConnectionAllowlistThrottle>();
}

ZCashCoreNoNetworkConnectionAllowlistThrottle::
    ZCashCoreNoNetworkConnectionAllowlistThrottle() = default;
ZCashCoreNoNetworkConnectionAllowlistThrottle::
    ~ZCashCoreNoNetworkConnectionAllowlistThrottle() = default;

void ZCashCoreNoNetworkConnectionAllowlistThrottle::WillProcessResponse(
    const GURL& response_url,
    network::mojom::URLResponseHead* response_head,
    bool* defer) {
  // Chromium reads the parsed copy, and debug builds check that it matches the
  // response header.
  CHECK(response_head->headers);
  CHECK(response_head->parsed_headers);
  response_head->headers->SetHeader("Connection-Allowlist",
                                    "();redirects=block;webrtc=block");
  response_head->parsed_headers->connection_allowlists =
      network::ParseConnectionAllowlistsFromHeaders(*response_head->headers,
                                                    response_url);
}

}  // namespace brave_wallet
