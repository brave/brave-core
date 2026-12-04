/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_matcher.h"

#include <vector>

#include "base/containers/flat_set.h"
#include "base/time/time.h"
#include "brave/components/brave_ads/core/internal/common/test/test_base.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/matching_campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_page_type.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/test/order_extraction_patterns_ad_event_test_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/test/campaign_conversion_test_util.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads {

// `GetOrderExtraction` calls `IsAllowedToConvertAdEvent`, which needs the
// environment `TestBase` sets up, not a bare `TEST()`.
class BraveAdsOrderExtractionPatternsMatcherTest : public test::TestBase {};

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       RequestsOrderValueExtractionForMatchingCampaignConversion) {
  // Arrange
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"https://brave.com/thank-you",
      /*observation_window=*/base::Days(1));
  campaign_conversion.should_extract_value = true;

  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      campaign_conversion.id, /*created_at=*/base::Time::Now(),
      mojom::ConfirmationType::kClicked)};

  // Act
  const OrderExtractionInfo order_extraction =
      GetOrderExtraction({campaign_conversion}, ad_events,
                         /*url=*/GURL("https://brave.com/thank-you"));

  // Assert
  EXPECT_FALSE(order_extraction.should_extract_id);
  EXPECT_TRUE(order_extraction.should_extract_value);
  EXPECT_TRUE(order_extraction.matched_id_page_types.empty());
  EXPECT_EQ((base::flat_set<OrderExtractionPageType>{
                OrderExtractionPageType::kThankYou}),
            order_extraction.matched_value_page_types);
  EXPECT_EQ((std::vector<MatchingCampaignConversionInfo>{
                {.campaign_id = campaign_conversion.id,
                 .should_extract_id = false,
                 .should_extract_value = true}}),
            order_extraction.matching_campaign_conversions);
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       RequestsOrderExtractionForCampaignConversionMatchingCheckoutUrlPattern) {
  // Arrange
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"https://brave.com/thank-you",
      /*observation_window=*/base::Days(1));
  campaign_conversion.should_extract_value = true;
  campaign_conversion.checkout_url_pattern = "https://brave.com/checkout";

  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      campaign_conversion.id, /*created_at=*/base::Time::Now(),
      mojom::ConfirmationType::kClicked)};

  // Act
  const OrderExtractionInfo order_extraction =
      GetOrderExtraction({campaign_conversion}, ad_events,
                         /*url=*/GURL("https://brave.com/checkout"));

  // Assert
  EXPECT_TRUE(order_extraction.should_extract_value);
  EXPECT_TRUE(order_extraction.matched_id_page_types.empty());
  EXPECT_EQ((base::flat_set<OrderExtractionPageType>{
                OrderExtractionPageType::kCheckout}),
            order_extraction.matched_value_page_types);
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       RequestsAFieldIfAnyMatchingCampaignConversionWantsIt) {
  // Arrange
  CampaignConversionInfo campaign_conversion_requesting_id =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));
  campaign_conversion_requesting_id.should_extract_id = true;

  CampaignConversionInfo campaign_conversion_requesting_value =
      test::BuildCampaignConversion(
          /*campaign_id=*/"a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));
  campaign_conversion_requesting_value.should_extract_value = true;

  const AdEventList ad_events = {
      test::BuildAdEventForCampaignId(campaign_conversion_requesting_id.id,
                                      /*created_at=*/base::Time::Now(),
                                      mojom::ConfirmationType::kClicked),
      test::BuildAdEventForCampaignId(campaign_conversion_requesting_value.id,
                                      /*created_at=*/base::Time::Now(),
                                      mojom::ConfirmationType::kClicked)};

  // Act
  const OrderExtractionInfo order_extraction = GetOrderExtraction(
      {campaign_conversion_requesting_id, campaign_conversion_requesting_value},
      ad_events,
      /*url=*/GURL("https://brave.com/thank-you"));

  // Assert
  EXPECT_TRUE(order_extraction.should_extract_id);
  EXPECT_TRUE(order_extraction.should_extract_value);

  // The combined should-extract flags must not hide which campaign asked
  // for which field.
  EXPECT_EQ((std::vector<MatchingCampaignConversionInfo>{
                {.campaign_id = campaign_conversion_requesting_id.id,
                 .should_extract_id = true,
                 .should_extract_value = false},
                {.campaign_id = campaign_conversion_requesting_value.id,
                 .should_extract_id = false,
                 .should_extract_value = true}}),
            order_extraction.matching_campaign_conversions);
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       KeepsMatchedPageTypesSeparatePerFieldForTheSameUrl) {
  // Arrange
  CampaignConversionInfo campaign_conversion_requesting_id_on_checkout_page =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/never-matches",
          /*observation_window=*/base::Days(1));
  campaign_conversion_requesting_id_on_checkout_page.should_extract_id = true;
  campaign_conversion_requesting_id_on_checkout_page.checkout_url_pattern =
      "https://brave.com/order";

  CampaignConversionInfo
      campaign_conversion_requesting_value_on_thank_you_page =
          test::BuildCampaignConversion(
              /*campaign_id=*/"a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e",
              /*thank_you_url_pattern=*/"https://brave.com/order",
              /*observation_window=*/base::Days(1));
  campaign_conversion_requesting_value_on_thank_you_page.should_extract_value =
      true;

  const AdEventList ad_events = {
      test::BuildAdEventForCampaignId(
          campaign_conversion_requesting_id_on_checkout_page.id,
          /*created_at=*/base::Time::Now(), mojom::ConfirmationType::kClicked),
      test::BuildAdEventForCampaignId(
          campaign_conversion_requesting_value_on_thank_you_page.id,
          /*created_at=*/base::Time::Now(), mojom::ConfirmationType::kClicked)};

  // Act
  const OrderExtractionInfo order_extraction = GetOrderExtraction(
      {campaign_conversion_requesting_id_on_checkout_page,
       campaign_conversion_requesting_value_on_thank_you_page},
      ad_events,
      /*url=*/GURL("https://brave.com/order"));

  // Assert

  // The ID-only campaign matched as checkout, so only checkout should
  // contribute ID selectors, never thank you from the value-only campaign.
  EXPECT_EQ((base::flat_set<OrderExtractionPageType>{
                OrderExtractionPageType::kCheckout}),
            order_extraction.matched_id_page_types);

  // The value-only campaign matched as thank you, so only thank you should
  // contribute value selectors, never checkout from the ID-only campaign.
  EXPECT_EQ((base::flat_set<OrderExtractionPageType>{
                OrderExtractionPageType::kThankYou}),
            order_extraction.matched_value_page_types);
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       DoesNotRequestOrderExtractionForCampaignConversionNotRequestingIt) {
  // Arrange
  const CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(
          /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
          /*thank_you_url_pattern=*/"https://brave.com/thank-you",
          /*observation_window=*/base::Days(1));

  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      campaign_conversion.id, /*created_at=*/base::Time::Now(),
      mojom::ConfirmationType::kClicked)};

  // Act
  const OrderExtractionInfo order_extraction =
      GetOrderExtraction({campaign_conversion}, ad_events,
                         /*url=*/GURL("https://brave.com/thank-you"));

  // Assert
  EXPECT_FALSE(order_extraction.should_extract_id);
  EXPECT_FALSE(order_extraction.should_extract_value);
  EXPECT_TRUE(order_extraction.matched_id_page_types.empty());
  EXPECT_TRUE(order_extraction.matched_value_page_types.empty());
  EXPECT_TRUE(order_extraction.matching_campaign_conversions.empty());
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       DoesNotRequestOrderExtractionWithoutAdEventWithinObservationWindow) {
  // Arrange
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"https://brave.com/thank-you",
      /*observation_window=*/base::Days(1));
  campaign_conversion.should_extract_value = true;

  // Act
  const OrderExtractionInfo order_extraction =
      GetOrderExtraction({campaign_conversion}, /*ad_events=*/{},
                         /*url=*/GURL("https://brave.com/thank-you"));

  // Assert
  EXPECT_FALSE(order_extraction.should_extract_value);
  EXPECT_TRUE(order_extraction.matching_campaign_conversions.empty());
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       DoesNotRequestOrderExtractionWithAdEventOutsideObservationWindow) {
  // Arrange
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"https://brave.com/thank-you",
      /*observation_window=*/base::Days(1));
  campaign_conversion.should_extract_value = true;

  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      campaign_conversion.id,
      /*created_at=*/base::Time::Now() - base::Days(2),
      mojom::ConfirmationType::kClicked)};

  // Act
  const OrderExtractionInfo order_extraction =
      GetOrderExtraction({campaign_conversion}, ad_events,
                         /*url=*/GURL("https://brave.com/thank-you"));

  // Assert
  EXPECT_FALSE(order_extraction.should_extract_value);
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       DoesNotRequestOrderExtractionWithMismatchingUrl) {
  // Arrange
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"https://brave.com/thank-you",
      /*observation_window=*/base::Days(1));
  campaign_conversion.should_extract_value = true;

  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      campaign_conversion.id, /*created_at=*/base::Time::Now(),
      mojom::ConfirmationType::kClicked)};

  // Act
  const OrderExtractionInfo order_extraction =
      GetOrderExtraction({campaign_conversion}, ad_events,
                         /*url=*/GURL("https://brave.com/cart"));

  // Assert
  EXPECT_FALSE(order_extraction.should_extract_value);
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       DoesNotRequestOrderExtractionForNonCryptographicUrl) {
  // Arrange

  // Extraction is never attempted for a non-HTTPS page, so a conversion
  // must not be left waiting on extraction that will never occur.
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      /*thank_you_url_pattern=*/"http://brave.com/thank-you",
      /*observation_window=*/base::Days(1));
  campaign_conversion.should_extract_id = true;

  const AdEventList ad_events = {test::BuildAdEventForCampaignId(
      campaign_conversion.id, /*created_at=*/base::Time::Now(),
      mojom::ConfirmationType::kClicked)};

  // Act
  const OrderExtractionInfo order_extraction =
      GetOrderExtraction({campaign_conversion}, ad_events,
                         /*url=*/GURL("http://brave.com/thank-you"));

  // Assert
  EXPECT_FALSE(order_extraction.should_extract_id);
  EXPECT_TRUE(order_extraction.matching_campaign_conversions.empty());
}

TEST_F(BraveAdsOrderExtractionPatternsMatcherTest,
       DoesNotRequestOrderExtractionForEmptyCampaignConversionList) {
  // Act
  const OrderExtractionInfo order_extraction = GetOrderExtraction(
      /*campaign_conversions=*/{}, /*ad_events=*/{},
      /*url=*/GURL("https://brave.com/thank-you"));

  // Assert
  EXPECT_FALSE(order_extraction.should_extract_id);
  EXPECT_FALSE(order_extraction.should_extract_value);
}

}  // namespace brave_ads
