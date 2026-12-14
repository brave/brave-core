/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_matcher_util.h"

#include "base/time/time.h"
#include "brave/components/brave_ads/core/internal/common/test/test_base.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/test/order_extraction_patterns_ad_event_test_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/test/campaign_conversion_test_util.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads {

// `HasAdEventWithinObservationWindow` calls `IsAllowedToConvertAdEvent`,
// which needs the environment `TestBase` sets up, not a bare `TEST()`.
class BraveAdsOrderExtractionPatternsMatcherUtilTest : public test::TestBase {};

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       HasAdEventWithinObservationWindow) {
  // Arrange
  const CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));
  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      campaign_conversion.id, /*created_at=*/base::Time::Now(),
      mojom::ConfirmationType::kClicked)};

  // Act & Assert
  EXPECT_TRUE(
      HasAdEventWithinObservationWindow(campaign_conversion, ad_events));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       DoesNotHaveAdEventWithinObservationWindowForMismatchingCampaignId) {
  // Arrange
  const CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));
  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      /*campaign_id=*/"a-different-campaign-id",
      /*created_at=*/base::Time::Now(), mojom::ConfirmationType::kClicked)};

  // Act & Assert
  EXPECT_FALSE(
      HasAdEventWithinObservationWindow(campaign_conversion, ad_events));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       DoesNotHaveAdEventWithinObservationWindowForEventOutsideWindow) {
  // Arrange
  const CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));
  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      campaign_conversion.id,
      /*created_at=*/base::Time::Now() - base::Days(2),
      mojom::ConfirmationType::kClicked)};

  // Act & Assert
  EXPECT_FALSE(
      HasAdEventWithinObservationWindow(campaign_conversion, ad_events));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       DoesNotHaveAdEventWithinObservationWindowForEmptyAdEvents) {
  // Arrange
  const CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));

  // Act & Assert
  EXPECT_FALSE(HasAdEventWithinObservationWindow(campaign_conversion,
                                                 /*ad_events=*/{}));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       DoesNotHaveAdEventWithinObservationWindowForServedOnlyImpression) {
  // Arrange
  const CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));
  // A served impression alone can never convert, so it must not be able to
  // trigger order extraction either.
  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      campaign_conversion.id, /*created_at=*/base::Time::Now(),
      mojom::ConfirmationType::kServedImpression)};

  // Act & Assert
  EXPECT_FALSE(
      HasAdEventWithinObservationWindow(campaign_conversion, ad_events));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       IsOrderExtractionEnabledForId) {
  // Arrange
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"https://brave.com/thank-you",
      /*observation_window=*/base::Days(1));
  campaign_conversion.should_extract_id = true;

  // Act & Assert
  EXPECT_TRUE(IsOrderExtractionEnabled(campaign_conversion));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       IsOrderExtractionEnabledForValue) {
  // Arrange
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"https://brave.com/thank-you",
      /*observation_window=*/base::Days(1));
  campaign_conversion.should_extract_value = true;

  // Act & Assert
  EXPECT_TRUE(IsOrderExtractionEnabled(campaign_conversion));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       DoesNotHaveOrderExtractionEnabledWhenNeitherIdNorValueSet) {
  // Arrange
  const CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));

  // Act & Assert
  EXPECT_FALSE(IsOrderExtractionEnabled(campaign_conversion));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       MatchUrlOnThankYouUrlPattern) {
  // Arrange
  const CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));

  // Act & Assert
  EXPECT_TRUE(MatchesUrl(campaign_conversion,
                         /*url=*/GURL("https://brave.com/thank-you")));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       MatchUrlOnCheckoutUrlPattern) {
  // Arrange
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"https://brave.com/thank-you",
      /*observation_window=*/base::Days(1));
  campaign_conversion.checkout_url_pattern = "https://brave.com/checkout";

  // Act & Assert
  EXPECT_TRUE(MatchesUrl(campaign_conversion,
                         /*url=*/GURL("https://brave.com/checkout")));
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       MatchesCheckoutUrlPatternOverThankYouUrlPatternWhenBothMatch) {
  // Arrange: an overlapping configuration should still resolve to one page
  // type deterministically, checkout takes precedence as the earlier step.
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"https://brave.com/order/*",
      /*observation_window=*/base::Days(1));
  campaign_conversion.checkout_url_pattern = "https://brave.com/order/*";

  // Act
  const std::optional<OrderExtractionPageType> matched_page_type =
      MatchesUrl(campaign_conversion,
                 /*url=*/GURL("https://brave.com/order/confirmation"));

  // Assert
  ASSERT_TRUE(matched_page_type);
  EXPECT_EQ(OrderExtractionPageType::kCheckout, *matched_page_type);
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherUtilTest,
       DoesNotMatchUrlForUnrelatedUrl) {
  // Arrange
  const CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));

  // Act & Assert
  EXPECT_FALSE(MatchesUrl(campaign_conversion,
                          /*url=*/GURL("https://brave.com/cart")));
}

}  // namespace brave_ads
