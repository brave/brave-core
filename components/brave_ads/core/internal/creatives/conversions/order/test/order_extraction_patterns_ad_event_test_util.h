/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_TEST_ORDER_EXTRACTION_PATTERNS_AD_EVENT_TEST_UTIL_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_TEST_ORDER_EXTRACTION_PATTERNS_AD_EVENT_TEST_UTIL_H_

#include <string>

#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-forward.h"

namespace base {
class Time;
}  // namespace base

namespace brave_ads {

struct AdEventInfo;

namespace test {

// Pass `kClicked`, allowed to convert for both Rewards and non-Rewards
// users, when a test is not exercising confirmation type itself.
AdEventInfo BuildAdEventForCampaignId(
    const std::string& campaign_id,
    base::Time created_at,
    mojom::ConfirmationType confirmation_type);

}  // namespace test

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_TEST_ORDER_EXTRACTION_PATTERNS_AD_EVENT_TEST_UTIL_H_
