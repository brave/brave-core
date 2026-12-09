/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_REPLACE_RULES_THROTTLE_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_REPLACE_RULES_THROTTLE_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/brave_shields/core/browser/ad_block_replace_rule.h"
#include "services/network/public/mojom/url_response_head.mojom-forward.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"
#include "third_party/blink/public/mojom/loader/resource_load_info.mojom-shared.h"
#include "url/origin.h"

class GURL;

namespace network {
struct ResourceRequest;
}  // namespace network

namespace brave_shields {

class AdBlockService;

// Fills URLResponseHead::brave_body_replace_rules with the `$replace` rules of
// the adblock engine that apply to the response. The renderer only executes
// the rules, so the decision is made here, in the browser process.
class AdBlockReplaceRulesThrottle final : public blink::URLLoaderThrottle {
 public:
  AdBlockReplaceRulesThrottle(AdBlockService* ad_block_service,
                              blink::mojom::ResourceType resource_type,
                              std::string method,
                              std::optional<url::Origin> request_initiator);
  ~AdBlockReplaceRulesThrottle() override;

  AdBlockReplaceRulesThrottle(const AdBlockReplaceRulesThrottle&) = delete;
  AdBlockReplaceRulesThrottle& operator=(const AdBlockReplaceRulesThrottle&) =
      delete;

  // blink::URLLoaderThrottle:
  void WillProcessResponse(const GURL& response_url,
                           network::mojom::URLResponseHead* response_head,
                           bool* defer) override;

 private:
  void OnReceiveReplaceRules(network::mojom::URLResponseHead* response_head,
                             std::vector<adblock::ReplaceRule> replace_rules);

  const raw_ptr<AdBlockService> ad_block_service_;
  const blink::mojom::ResourceType resource_type_;
  const std::string method_;
  const std::optional<url::Origin> request_initiator_;

  base::WeakPtrFactory<AdBlockReplaceRulesThrottle> weak_factory_{this};
};

// Returns the throttles for |request|. It is used for subresources, with
// ThrottlingURLLoaderFactory, and for navigations, by
// ContentBrowserClient::CreateURLLoaderThrottles().
std::vector<std::unique_ptr<blink::URLLoaderThrottle>>
CreateAdBlockReplaceRulesThrottles(AdBlockService* ad_block_service,
                                   const network::ResourceRequest& request);

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_REPLACE_RULES_THROTTLE_H_
