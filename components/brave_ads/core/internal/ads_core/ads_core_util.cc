/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/ads_core/ads_core_util.h"

#include "base/check.h"
#include "brave/components/brave_ads/core/internal/account/tokens/token_generator_interface.h"
#include "brave/components/brave_ads/core/internal/ads_core/ads_core.h"
#include "brave/components/brave_ads/core/internal/global_state/global_state.h"

namespace brave_ads {

namespace {

AdsCore& GetAdsCore() {
  CHECK(GlobalState::HasInstance());

  return GlobalState::GetInstance()->GetAdsCore();
}

}  // namespace

TokenGeneratorInterface* GetTokenGenerator() {
  return GetAdsCore().GetTokenGenerator();
}

Account& GetAccount() {
  return GetAdsCore().GetAccount();
}

AdHandler& GetAdHandler() {
  return GetAdsCore().GetAdHandler();
}

Reactions& GetReactions() {
  return GetAdsCore().GetReactions();
}

Conversions& GetConversions() {
  return GetAdHandler().GetConversions();
}

void UpdateReportMetricState(
    const std::string& creative_instance_id,
    mojom::NewTabPageAdMetricType mojom_ad_metric_type) {
  GetAdsCore().UpdateReportMetricState(creative_instance_id,
                                       mojom_ad_metric_type);
}

bool ShouldReportMetric(const std::string& creative_instance_id) {
  return GetAdsCore().ShouldReportMetric(creative_instance_id);
}

}  // namespace brave_ads
