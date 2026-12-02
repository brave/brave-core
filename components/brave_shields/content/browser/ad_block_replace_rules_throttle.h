/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_REPLACE_RULES_THROTTLE_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_REPLACE_RULES_THROTTLE_H_

#include <memory>
#include <vector>

#include "services/network/public/mojom/url_response_head.mojom-forward.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"

class GURL;

namespace network {
struct ResourceRequest;
}  // namespace network

namespace brave_shields {

// Fills URLResponseHead::brave_body_replace_rules with the `$replace` rules to
// apply to the response body. The renderer only executes the rules, so the
// decision is made here, in the browser process.
//
// This is a stub that returns hardcoded rules for tests. It is to be replaced
// by a query to the adblock engine.
class AdBlockReplaceRulesThrottle final : public blink::URLLoaderThrottle {
 public:
  AdBlockReplaceRulesThrottle();
  ~AdBlockReplaceRulesThrottle() override;

  AdBlockReplaceRulesThrottle(const AdBlockReplaceRulesThrottle&) = delete;
  AdBlockReplaceRulesThrottle& operator=(const AdBlockReplaceRulesThrottle&) =
      delete;

  // blink::URLLoaderThrottle:
  void WillProcessResponse(const GURL& response_url,
                           network::mojom::URLResponseHead* response_head,
                           bool* defer) override;
};

// Returns the throttles for |request|, to be used with
// ThrottlingURLLoaderFactory.
std::vector<std::unique_ptr<blink::URLLoaderThrottle>>
CreateAdBlockReplaceRulesThrottles(const network::ResourceRequest& request);

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_REPLACE_RULES_THROTTLE_H_
