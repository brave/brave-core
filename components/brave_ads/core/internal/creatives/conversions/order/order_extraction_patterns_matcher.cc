/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_matcher.h"

#include <optional>

#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_matcher_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_page_type.h"
#include "url/gurl.h"

namespace brave_ads {

OrderExtractionInfo GetOrderExtraction(
    const CampaignConversionList& campaign_conversions,
    const AdEventList& ad_events,
    const GURL& url) {
  OrderExtractionInfo order_extraction;

  if (!url.SchemeIsCryptographic()) {
    // Extraction is never attempted for a non-HTTPS page, so a conversion
    // must not wait on extraction that will never occur.
    return order_extraction;
  }

  for (const CampaignConversionInfo& campaign_conversion :
       campaign_conversions) {
    if (!IsOrderExtractionEnabled(campaign_conversion)) {
      continue;
    }

    std::optional<OrderExtractionPageType> matched_page_type =
        MatchesUrl(campaign_conversion, url);
    if (!matched_page_type) {
      continue;
    }

    if (!HasAdEventWithinObservationWindow(campaign_conversion, ad_events)) {
      continue;
    }

    order_extraction.should_extract_id |= campaign_conversion.should_extract_id;
    order_extraction.should_extract_value |=
        campaign_conversion.should_extract_value;
    if (campaign_conversion.should_extract_id) {
      order_extraction.matched_id_page_types.insert(*matched_page_type);
    }
    if (campaign_conversion.should_extract_value) {
      order_extraction.matched_value_page_types.insert(*matched_page_type);
    }
    order_extraction.matching_campaign_conversions.push_back(
        {.campaign_id = campaign_conversion.id,
         .should_extract_id = campaign_conversion.should_extract_id,
         .should_extract_value = campaign_conversion.should_extract_value});
  }

  return order_extraction;
}

}  // namespace brave_ads
