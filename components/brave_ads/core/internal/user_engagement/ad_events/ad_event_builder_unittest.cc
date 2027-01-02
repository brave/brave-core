/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_builder.h"

#include "brave/components/brave_ads/core/internal/ad_units/test/ad_test_constants.h"
#include "brave/components/brave_ads/core/internal/ad_units/test/ad_test_util.h"
#include "brave/components/brave_ads/core/internal/common/test/test_base.h"
#include "brave/components/brave_ads/core/internal/common/test/time_test_util.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/ad_units/ad_info.h"
#include "url/gurl.h"

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads {

class BraveAdsAdEventBuilderTest : public test::TestBase {};

TEST_F(BraveAdsAdEventBuilderTest, BuildAdEvent) {
  // Arrange
  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);

  // Act
  const AdEventInfo ad_event =
      BuildAdEvent(ad, mojom::ConfirmationType::kViewedImpression,
                   /*created_at=*/test::Now());

  // Assert
  EXPECT_THAT(
      ad_event,
      ::testing::FieldsAre(
          mojom::AdType::kNotificationAd,
          mojom::ConfirmationType::kViewedImpression, test::kPlacementId,
          test::kCreativeInstanceId, test::kCreativeSetId, test::kCampaignId,
          test::kAdvertiserId, test::kSegment, GURL(test::kTargetUrl),
          /*created_at*/ test::Now(), /*has_order_id=*/false,
          /*has_order_value=*/false));
}

TEST_F(BraveAdsAdEventBuilderTest, RebuildAdEvent) {
  // Arrange
  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);

  const AdEventInfo ad_event =
      BuildAdEvent(ad, mojom::ConfirmationType::kViewedImpression,
                   /*created_at=*/test::Now());

  // Act
  const AdEventInfo rebuilt_ad_event =
      RebuildAdEvent(ad_event, mojom::ConfirmationType::kConversion,
                     /*created_at=*/test::DistantFuture());

  // Assert
  EXPECT_THAT(
      rebuilt_ad_event,
      ::testing::FieldsAre(
          mojom::AdType::kNotificationAd, mojom::ConfirmationType::kConversion,
          test::kPlacementId, test::kCreativeInstanceId, test::kCreativeSetId,
          test::kCampaignId, test::kAdvertiserId, test::kSegment,
          GURL(test::kTargetUrl), /*created_at*/ test::DistantFuture(),
          /*has_order_id=*/false, /*has_order_value=*/false));
}

}  // namespace brave_ads
