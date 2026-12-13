/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/ad_block_replace_rules_impl.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "brave/components/brave_shields/content/browser/ad_block_request_type_util.h"
#include "brave/components/brave_shields/core/browser/ad_block_engine_wrapper.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "mojo/public/cpp/bindings/message.h"
#include "mojo/public/cpp/bindings/self_owned_receiver.h"
#include "third_party/blink/public/mojom/loader/resource_load_info.mojom-shared.h"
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

}  // namespace

// static
void AdBlockReplaceRulesImpl::Bind(
    AdBlockService* ad_block_service,
    mojo::PendingReceiver<mojom::AdBlockReplaceRules> receiver) {
  mojo::MakeSelfOwnedReceiver(
      base::WrapUnique(new AdBlockReplaceRulesImpl(ad_block_service)),
      std::move(receiver));
}

AdBlockReplaceRulesImpl::AdBlockReplaceRulesImpl(
    AdBlockService* ad_block_service)
    : ad_block_service_(ad_block_service) {}

AdBlockReplaceRulesImpl::~AdBlockReplaceRulesImpl() = default;

void AdBlockReplaceRulesImpl::GetReplaceRules(
    const GURL& response_url,
    int32_t resource_type,
    const std::string& method,
    const std::optional<url::Origin>& request_initiator,
    GetReplaceRulesCallback callback) {
  const auto type = static_cast<blink::mojom::ResourceType>(resource_type);
  if (!blink::mojom::IsKnownEnumValue(type)) {
    mojo::ReportBadMessage("Unknown resource type");
    return;
  }

  if (!ad_block_service_ || !response_url.SchemeIsHTTPOrHTTPS() ||
      type == blink::mojom::ResourceType::kMainFrame ||
      type == blink::mojom::ResourceType::kSubFrame) {
    std::move(callback).Run({});
    return;
  }

  const url::Origin first_party_origin =
      request_initiator ? *request_initiator
                        : url::Origin::Create(response_url);

  ad_block_service_
      ->AsyncCallAndReplyWithResult<std::vector<adblock::ReplaceRule>>(
          base::BindOnce(&GetReplaceRulesOnTaskRunner, first_party_origin,
                         response_url, type, method),
          base::BindOnce(&AdBlockReplaceRulesImpl::OnReceiveReplaceRules,
                         weak_factory_.GetWeakPtr(), std::move(callback)));
}

void AdBlockReplaceRulesImpl::OnReceiveReplaceRules(
    GetReplaceRulesCallback callback,
    std::vector<adblock::ReplaceRule> replace_rules) {
  std::vector<mojom::ReplaceRulePtr> rules;
  rules.reserve(replace_rules.size());
  for (adblock::ReplaceRule& rule : replace_rules) {
    rules.push_back(mojom::ReplaceRule::New(std::move(rule.pattern),
                                            std::move(rule.flags),
                                            std::move(rule.replacement)));
  }
  std::move(callback).Run(std::move(rules));
}

}  // namespace brave_shields
