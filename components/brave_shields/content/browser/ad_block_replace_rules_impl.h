/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_REPLACE_RULES_IMPL_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_REPLACE_RULES_IMPL_H_

#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/brave_shields/core/browser/ad_block_replace_rule.h"
#include "brave/components/brave_shields/core/common/ad_block_replace_rules.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "url/origin.h"

class GURL;

namespace brave_shields {

class AdBlockService;

// Answers the renderer's questions about the `$replace` rules of the adblock
// engine that apply to a response. The renderer only executes the rules.
class AdBlockReplaceRulesImpl final : public mojom::AdBlockReplaceRules {
 public:
  static void Bind(AdBlockService* ad_block_service,
                   mojo::PendingReceiver<mojom::AdBlockReplaceRules> receiver);

  ~AdBlockReplaceRulesImpl() override;

  AdBlockReplaceRulesImpl(const AdBlockReplaceRulesImpl&) = delete;
  AdBlockReplaceRulesImpl& operator=(const AdBlockReplaceRulesImpl&) = delete;

  // mojom::AdBlockReplaceRules:
  void GetReplaceRules(const GURL& response_url,
                       int32_t resource_type,
                       const std::string& method,
                       const std::optional<url::Origin>& request_initiator,
                       GetReplaceRulesCallback callback) override;

 private:
  explicit AdBlockReplaceRulesImpl(AdBlockService* ad_block_service);

  void OnReceiveReplaceRules(GetReplaceRulesCallback callback,
                             std::vector<adblock::ReplaceRule> replace_rules);

  const raw_ptr<AdBlockService> ad_block_service_;

  base::WeakPtrFactory<AdBlockReplaceRulesImpl> weak_factory_{this};
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_REPLACE_RULES_IMPL_H_
