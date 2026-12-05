/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/ad_block_replace_rules_throttle.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "brave/components/brave_shields/content/browser/ad_block_request_type_util.h"
#include "brave/components/brave_shields/core/browser/ad_block_engine_wrapper.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"

namespace brave_shields {

namespace {

std::vector<adblock::ReplaceRule> GetReplaceRulesOnTaskRunner(
    const url::Origin& first_party_origin,
    const GURL& request_url,
    blink::mojom::ResourceType resource_type,
    const std::string& method,
    AdBlockEngineWrapper* engine_wrapper) {
  return engine_wrapper->GetReplaceRules(request_url,
                                         ToAdBlockRequestType(resource_type),
                                         first_party_origin, method);
}

std::optional<base::ListValue> ToRulesList(
    const std::vector<adblock::ReplaceRule>& replace_rules) {
  base::ListValue rules;
  for (const adblock::ReplaceRule& rule : replace_rules) {
    rules.Append(base::DictValue()
                     .Set("pattern", rule.pattern)
                     .Set("flags", rule.flags)
                     .Set("replacement", rule.replacement));
  }
  if (rules.empty()) {
    return std::nullopt;
  }
  return rules;
}

}  // namespace

AdBlockReplaceRulesThrottle::AdBlockReplaceRulesThrottle(
    AdBlockService* ad_block_service,
    blink::mojom::ResourceType resource_type,
    std::string method,
    std::optional<url::Origin> request_initiator)
    : ad_block_service_(ad_block_service),
      resource_type_(resource_type),
      method_(std::move(method)),
      request_initiator_(std::move(request_initiator)) {}

AdBlockReplaceRulesThrottle::~AdBlockReplaceRulesThrottle() = default;

void AdBlockReplaceRulesThrottle::WillProcessResponse(
    const GURL& response_url,
    network::mojom::URLResponseHead* response_head,
    bool* defer) {
  if (!response_url.SchemeIsHTTPOrHTTPS()) {
    return;
  }

  // For now, only explicit utf-8 bodies are considered for replacement.
  if (!response_head->charset.empty() &&
      !base::EqualsCaseInsensitiveASCII(response_head->charset, "utf-8")) {
    return;
  }

  const bool use_initiator_origin =
      request_initiator_ &&
      (resource_type_ != blink::mojom::ResourceType::kMainFrame ||
       request_initiator_->opaque());
  const url::Origin first_party_origin =
      use_initiator_origin ? *request_initiator_
                           : url::Origin::Create(response_url);

  // |response_head| is owned by ThrottlingURLLoader while the response is
  // deferred, so it stays valid until Resume() is called. The reply is dropped
  // if the loader, and so this throttle, is gone by then.
  *defer = true;
  ad_block_service_
      ->AsyncCallAndReplyWithResult<std::vector<adblock::ReplaceRule>>(
          base::BindOnce(&GetReplaceRulesOnTaskRunner, first_party_origin,
                         response_url, resource_type_, method_),
          base::BindOnce(&AdBlockReplaceRulesThrottle::OnReceiveReplaceRules,
                         weak_factory_.GetWeakPtr(), response_head));
}

void AdBlockReplaceRulesThrottle::OnReceiveReplaceRules(
    network::mojom::URLResponseHead* response_head,
    std::vector<adblock::ReplaceRule> replace_rules) {
  response_head->brave_body_replace_rules = ToRulesList(replace_rules);
  delegate_->Resume();
}

std::vector<std::unique_ptr<blink::URLLoaderThrottle>>
CreateAdBlockReplaceRulesThrottles(AdBlockService* ad_block_service,
                                   const network::ResourceRequest& request) {
  std::vector<std::unique_ptr<blink::URLLoaderThrottle>> throttles;
  if (ad_block_service && request.url.SchemeIsHTTPOrHTTPS()) {
    throttles.push_back(std::make_unique<AdBlockReplaceRulesThrottle>(
        ad_block_service,
        static_cast<blink::mojom::ResourceType>(request.resource_type),
        request.method, request.request_initiator));
  }
  return throttles;
}

}  // namespace brave_shields
