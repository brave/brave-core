/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_MATCHING_CAMPAIGN_CONVERSION_INFO_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_MATCHING_CAMPAIGN_CONVERSION_INFO_H_

#include <string>

namespace brave_ads {

// One campaign conversion that matched a page for order extraction, and what
// it asked extraction to do.
struct MatchingCampaignConversionInfo final {
  bool operator==(const MatchingCampaignConversionInfo&) const = default;

  std::string campaign_id;
  bool should_extract_id = false;
  bool should_extract_value = false;
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_MATCHING_CAMPAIGN_CONVERSION_INFO_H_
