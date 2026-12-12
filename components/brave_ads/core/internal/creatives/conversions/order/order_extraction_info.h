/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_EXTRACTION_INFO_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_EXTRACTION_INFO_H_

#include <vector>

#include "base/containers/flat_set.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/matching_campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_page_type.h"

namespace brave_ads {

// Whether order extraction should run for this page, ORed across every
// matching campaign conversion so one's omission can't block another's.
struct OrderExtractionInfo final {
  bool operator==(const OrderExtractionInfo&) const = default;

  bool should_extract_id = false;
  bool should_extract_value = false;

  // Matched page types, kept separate per field so one field's selectors
  // can't leak into the other's.
  base::flat_set<OrderExtractionPageType> matched_id_page_types;
  base::flat_set<OrderExtractionPageType> matched_value_page_types;

  // The same matches broken out per campaign, so a caller needing to know
  // which campaign asked for what doesn't need a second matching pass.
  std::vector<MatchingCampaignConversionInfo> matching_campaign_conversions;
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_EXTRACTION_INFO_H_
