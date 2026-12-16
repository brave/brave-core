/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_EXTRACTION_PATTERNS_MATCHER_UTIL_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_EXTRACTION_PATTERNS_MATCHER_UTIL_H_

#include <optional>

#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_page_type.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"

class GURL;

namespace brave_ads {

// Returns true if an ad event allowed to convert for the given campaign
// conversion occurred within its observation window.
bool HasAdEventWithinObservationWindow(
    const CampaignConversionInfo& campaign_conversion,
    const AdEventList& ad_events);

// Returns true if order extraction is enabled for the given campaign
// conversion.
bool IsOrderExtractionEnabled(
    const CampaignConversionInfo& campaign_conversion);

// Returns the page type `url` matches, thank you checked first since a
// page is never genuinely both; `std::nullopt` if `url` matches neither.
std::optional<OrderExtractionPageType> MatchesUrl(
    const CampaignConversionInfo& campaign_conversion,
    const GURL& url);

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_EXTRACTION_PATTERNS_MATCHER_UTIL_H_
