/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/ad_block_replace_rules_throttle.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"

namespace brave_shields {

namespace {

constexpr std::string_view kTestUrlSubstring = "replace-test";

// See response_body_rewriter.h for the format.
constexpr char kTestRules[] =
    R"({"rules":[{"pattern":"foo","flags":"g","replacement":"bar"}]})";

}  // namespace

AdBlockReplaceRulesThrottle::AdBlockReplaceRulesThrottle() = default;

AdBlockReplaceRulesThrottle::~AdBlockReplaceRulesThrottle() = default;

void AdBlockReplaceRulesThrottle::WillProcessResponse(
    const GURL& response_url,
    network::mojom::URLResponseHead* response_head,
    bool* defer) {
  if (response_url.SchemeIsHTTPOrHTTPS() &&
      response_url.spec().find(kTestUrlSubstring) != std::string::npos) {
    response_head->brave_body_replace_rules = kTestRules;
  }
}

std::vector<std::unique_ptr<blink::URLLoaderThrottle>>
CreateAdBlockReplaceRulesThrottles(const network::ResourceRequest& request) {
  std::vector<std::unique_ptr<blink::URLLoaderThrottle>> throttles;
  if (request.url.SchemeIsHTTPOrHTTPS()) {
    throttles.push_back(std::make_unique<AdBlockReplaceRulesThrottle>());
  }
  return throttles;
}

}  // namespace brave_shields
