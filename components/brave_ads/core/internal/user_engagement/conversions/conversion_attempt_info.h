/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSION_ATTEMPT_INFO_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSION_ATTEMPT_INFO_H_

#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/attempted_ad_event_key.h"

namespace brave_ads {

// An ad event eligible to convert, carrying what it was itself waiting on
// if its tab's order extraction had to resolve first.
struct ConversionAttemptInfo final {
  bool operator==(const ConversionAttemptInfo&) const = default;

  AdEventInfo ad_event;
  AttemptedAdEventKey attempted_ad_event_key;
  bool should_extract_id = false;
  bool should_extract_value = false;
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSION_ATTEMPT_INFO_H_
