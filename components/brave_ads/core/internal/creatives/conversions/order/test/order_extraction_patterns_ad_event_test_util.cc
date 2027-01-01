/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/creatives/conversions/order/test/order_extraction_patterns_ad_event_test_util.h"

#include "base/time/time.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"

namespace brave_ads::test {

AdEventInfo BuildAdEventForCampaignId(
    const std::string& campaign_id,
    base::Time created_at,
    mojom::ConfirmationType confirmation_type) {
  AdEventInfo ad_event;
  // `IsAllowedToConvertAdEvent` treats an undefined ad type as a
  // programming error, so this must always be a real, if arbitrary, one.
  ad_event.type = mojom::AdType::kNotificationAd;
  ad_event.campaign_id = campaign_id;
  ad_event.created_at = created_at;
  ad_event.confirmation_type = confirmation_type;
  return ad_event;
}

}  // namespace brave_ads::test
