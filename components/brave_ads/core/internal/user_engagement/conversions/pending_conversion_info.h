/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_PENDING_CONVERSION_INFO_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_PENDING_CONVERSION_INFO_H_

#include <cstddef>

#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_util.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"

namespace brave_ads {

// One tab's campaign conversion buckets held back pending order extraction,
// see `Conversions::FinishOrderExtraction`.
struct PendingConversionInfo final {
  PendingConversionInfo();

  PendingConversionInfo(const PendingConversionInfo&) = delete;
  PendingConversionInfo& operator=(const PendingConversionInfo&) = delete;

  PendingConversionInfo(PendingConversionInfo&&) noexcept;
  PendingConversionInfo& operator=(PendingConversionInfo&&) noexcept;

  ~PendingConversionInfo();

  AdEventList ad_events;
  CampaignConversionBucketMap campaign_conversion_buckets;
  size_t campaign_conversion_cap = 0;
  CampaignConversionCountMap campaign_conversion_counts;
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_PENDING_CONVERSION_INFO_H_
