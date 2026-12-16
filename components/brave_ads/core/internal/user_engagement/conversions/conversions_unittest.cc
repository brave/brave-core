/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions.h"

#include <algorithm>
#include <tuple>

#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/test/gmock_callback_support.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "brave/components/brave_ads/core/internal/account/tokens/test/token_generator_test_util.h"
#include "brave/components/brave_ads/core/internal/ad_units/test/ad_test_constants.h"
#include "brave/components/brave_ads/core/internal/ad_units/test/ad_test_util.h"
#include "brave/components/brave_ads/core/internal/common/test/test_base.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_database_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/test/campaign_conversion_test_util.h"
#include "brave/components/brave_ads/core/internal/tabs/extracted_order_info.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_builder.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_events_database_table_test_util.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/test/ad_event_test_util.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversion/conversion_info.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions_feature.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions_test_base.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/test/conversions_test_constants.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/test/conversions_test_util.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/ad_units/ad_info.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "url/gurl.h"

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads {

class BraveAdsConversionsTest : public test::BraveAdsConversionsTestBase {};

TEST_F(BraveAdsConversionsTest, DoNotCapConversionsWithinDifferentCampaigns) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad_1 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad_1.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad_1, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression});

  const AdInfo ad_2 = test::BuildAd(mojom::AdType::kSearchResultAd,
                                    /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad_2.campaign_id,
                                       test::kAnotherMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad_2, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression,
                              mojom::ConfirmationType::kClicked});

  // Act & Assert
  base::RunLoop view_through_run_loop;
  VerifyOnDidConvertAdExpectation(ad_1, ConversionActionType::kViewThrough,
                                  view_through_run_loop.QuitClosure());
  base::RunLoop click_through_run_loop;
  VerifyOnDidConvertAdExpectation(ad_2, ConversionActionType::kClickThrough,
                                  click_through_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  view_through_run_loop.Run();
  click_through_run_loop.Run();
}

TEST_F(BraveAdsConversionsTest, ConvertAdForMatchingCampaignConversion) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  // Act & Assert
  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();
}

TEST_F(BraveAdsConversionsTest, ConvertAdOnNewTabsFirstNavigation) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  // Act & Assert
  base::test::TestFuture<void> did_convert_ad_test_future;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  did_convert_ad_test_future.GetCallback());
  ads_client_notifier_.NotifyTabDidChange(
      test::kTabId, test::BuildDefaultConversionRedirectChain(),
      /*is_new_navigation=*/true, /*is_restoring=*/false,
      /*is_visible=*/true);
  ASSERT_TRUE(did_convert_ad_test_future.Wait());
}

TEST_F(BraveAdsConversionsTest, DoNotCapConversionsWithinTheSameCampaign) {
  // Arrange
  base::test::ScopedFeatureList scoped_feature_list;
  scoped_feature_list.InitAndEnableFeatureWithParameters(
      kConversionsFeature, {{"campaign_conversion_cap", "0"}});

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  base::RunLoop view_through_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  view_through_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  view_through_run_loop.Run();

  // A second, genuinely distinct ad event for the same campaign, e.g. the
  // user viewed the ad again later, should still be allowed to convert.
  AdvanceClockBy(base::Milliseconds(1));
  test::RecordAdEvent(ad, mojom::ConfirmationType::kViewedImpression);

  // Act & Assert
  base::RunLoop click_through_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  click_through_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  click_through_run_loop.Run();
}

TEST_F(BraveAdsConversionsTest, CapConversionsWithinTheSameCampaign) {
  // Arrange
  base::test::ScopedFeatureList scoped_feature_list;
  scoped_feature_list.InitAndEnableFeatureWithParameters(
      kConversionsFeature, {{"campaign_conversion_cap", "2"}});

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  base::RunLoop view_through_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  view_through_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  view_through_run_loop.Run();

  // A second, genuinely distinct ad event for the same campaign should still
  // convert, as the cap has not yet been reached.
  AdvanceClockBy(base::Milliseconds(1));
  test::RecordAdEvent(ad, mojom::ConfirmationType::kViewedImpression);

  base::RunLoop click_through_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  click_through_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  click_through_run_loop.Run();

  // A third, genuinely distinct ad event for the same campaign must be
  // blocked, as the cap has now been reached.
  AdvanceClockBy(base::Milliseconds(1));
  test::RecordAdEvent(ad, mojom::ConfirmationType::kViewedImpression);

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest, DoNotConvertTheSameViewedAdEventMoreThanOnce) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());

  base::test::TestFuture<bool, AdEventList> test_future;
  test::GetAll(test_future.GetCallback<bool, const AdEventList&>());
  const auto [success, ad_events] = test_future.Take();
  ASSERT_TRUE(success);
  EXPECT_THAT(ad_events, ::testing::SizeIs(3));
}

TEST_F(BraveAdsConversionsTest, DoNotConvertTheSameClickedAdEventMoreThanOnce) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});

  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());

  base::test::TestFuture<bool, AdEventList> test_future;
  test::GetAll(test_future.GetCallback<bool, const AdEventList&>());
  const auto [success, ad_events] = test_future.Take();
  ASSERT_TRUE(success);
  EXPECT_THAT(ad_events, ::testing::SizeIs(3));
}

TEST_F(BraveAdsConversionsTest,
       DoNotConvertViewedAdEventAfterClickAlreadyConverted) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression,
                            mojom::ConfirmationType::kClicked});

  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();

  // Act & Assert

  // The click already converted, so the preceding viewed ad event must not
  // be allowed to convert as a view-through on a repeat check.
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest, ConvertClickAfterViewAlreadyConverted) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  base::RunLoop view_through_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  view_through_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  view_through_run_loop.Run();

  // A click recorded without advancing the clock shares the view's exact
  // `created_at`, so only `confirmation_type` distinguishes its key.
  test::RecordAdEvent(ad, mojom::ConfirmationType::kClicked);

  // Act & Assert
  base::RunLoop click_through_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  click_through_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  click_through_run_loop.Run();
}

TEST_F(BraveAdsConversionsTest, ConvertViewedAdAfterTheSameAdWasDismissed) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression,
                            mojom::ConfirmationType::kDismissed});

  // Act & Assert
  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();
}

TEST_F(BraveAdsConversionsTest, DoNotConvertNonViewedOrClickedAds) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(
      ad, {mojom::ConfirmationType::kDismissed,
           mojom::ConfirmationType::kServedImpression,
           mojom::ConfirmationType::kLanded,
           mojom::ConfirmationType::kMarkAdAsInappropriate,
           mojom::ConfirmationType::kSavedAd, mojom::ConfirmationType::kLikedAd,
           mojom::ConfirmationType::kDislikedAd,
           mojom::ConfirmationType::kConversion});

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest, DoNotConvertAdIfThereIsNoCampaignConversion) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression,
                            mojom::ConfirmationType::kClicked});

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest,
       DoNotConvertAdIfThereIsNoMatchingCampaignConversion) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMismatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression,
                            mojom::ConfirmationType::kClicked});

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest,
       DoNotConvertAdIfAnotherAdHasConvertedWithinTheSameCampaign) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad_1 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad_1.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad_1, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression,
                              mojom::ConfirmationType::kDismissed});

  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad_1, ConversionActionType::kViewThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();

  AdInfo ad_2 = ad_1;
  ad_2.creative_instance_id = test::kAnotherCreativeInstanceId;
  test::RecordAdEvents(ad_2, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression,
                              mojom::ConfirmationType::kClicked});

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest, DoNotConvertAdIfUrlPatternDoesNotMatch) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMismatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression,
                            mojom::ConfirmationType::kDismissed});

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest,
       ConvertAdIfCampaignConversionIsOnTheCuspOfExpiring) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvent(ad, mojom::ConfirmationType::kViewedImpression);

  AdvanceClockBy(base::Days(3) - base::Milliseconds(1));

  // Act & Assert
  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();
}

TEST_F(BraveAdsConversionsTest,
       DoNotConvertAdIfTheCampaignConversionHasExpired) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvent(ad, mojom::ConfirmationType::kViewedImpression);

  AdvanceClockBy(base::Days(3));

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest,
       ConvertAdIfObservationWindowIsOnTheCuspOfTheAdEventsTimeWindow) {
  // Arrange
  base::test::ScopedFeatureList scoped_feature_list;
  scoped_feature_list.InitAndEnableFeatureWithParameters(
      kConversionsFeature, {{"ad_events_time_window", "30d"}});

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(30));
  test::RecordAdEvent(ad, mojom::ConfirmationType::kViewedImpression);

  AdvanceClockBy(base::Days(30) - base::Milliseconds(1));

  // Act & Assert
  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();
}

TEST_F(BraveAdsConversionsTest,
       DoNotConvertAdIfTheAdEventsTimeWindowHasBeenExceeded) {
  // Arrange
  base::test::ScopedFeatureList scoped_feature_list;
  scoped_feature_list.InitAndEnableFeatureWithParameters(
      kConversionsFeature, {{"ad_events_time_window", "1d"}});

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  // The observation window is longer than the ad events time window, so the
  // ad event should be purged from the ad events fetch before the
  // observation window is ever checked.
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvent(ad, mojom::ConfirmationType::kViewedImpression);

  AdvanceClockBy(base::Days(1));

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest,
       ConvertTheSameClickedAdEventAgainAfterNavigatingAwayAndBack) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(30));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});

  base::RunLoop first_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  first_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  first_run_loop.Run();

  // The tab navigates away from the matching URL pattern, e.g. back to the
  // merchant's home page, then returns to the same page later and completes
  // a genuinely separate purchase without clicking the ad again.
  AdvanceClockBy(base::Days(1));
  GetConversions().MaybeConvert(test::kTabId,
                                {GURL(test::kMismatchingUrlPattern)});

  // Act & Assert
  base::RunLoop second_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  second_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  second_run_loop.Run();
}

TEST_F(BraveAdsConversionsTest,
       DoNotConvertTheSameClickedAdEventAgainWithoutNavigatingAway) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(30));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});

  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();

  // The tab refreshes the same matching page without ever navigating away,
  // e.g. the merchant's thank you page, so this must not convert again.
  AdvanceClockBy(base::Days(1));

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest, ConvertTheSameClickedAdEventInADifferentTab) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(30));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});

  base::RunLoop first_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  first_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  first_run_loop.Run();

  // Act & Assert
  base::RunLoop second_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  second_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kAnotherTabId,
                                test::BuildDefaultConversionRedirectChain());
  second_run_loop.Run();
}

TEST_F(BraveAdsConversionsTest, ConvertTheSameAdEventAgainAfterTabCloses) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(30));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});

  base::RunLoop first_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  first_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  first_run_loop.Run();

  ads_client_notifier_.NotifyDidCloseTab(test::kTabId);

  // Act & Assert
  base::RunLoop second_run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  second_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  second_run_loop.Run();
}

TEST_F(BraveAdsConversionsTest,
       ConvertsDeferredConversionAfterTabClosesBeforeOrderResolves) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  // The real `Account` reacts to this test's own conversion and needs a token
  // to confirm it.
  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(ad.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(30));
  campaign_conversion.should_extract_id = true;
  campaign_conversion.should_extract_value = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});

  // Unlike conversion matching, order extraction matches only the final
  // URL, so this must be a single-hop chain, not a first-hop-only one.
  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  base::test::TestFuture<bool, mojom::OrderIdExtractionPatternsInfoPtr, bool,
                         mojom::OrderValueExtractionPatternsInfoPtr>
      order_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(),
      /*detected_language=*/std::nullopt,
      order_patterns_test_future.GetCallback());
  ASSERT_TRUE(order_patterns_test_future.Wait());

  VerifyOnDidNotConvertAdExpectation();
  EXPECT_CALL(conversions_observer_mock_, OnFailedToConvertAd).Times(0);
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);

  // Drain the campaign conversion/ad event database reads so the ad event
  // is actually deferred, not merely still in flight, before the tab closes.
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Act & Assert: reports without the order rather than dropping the
  // conversion.
  base::test::TestFuture<void> did_convert_ad_test_future;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  did_convert_ad_test_future.GetCallback());
  ads_client_notifier_.NotifyDidCloseTab(test::kTabId);
  ASSERT_TRUE(did_convert_ad_test_future.Wait());

  // Confirms the order resolving late, after the tab already closed, cannot
  // reconvert what already converted without it.
  EXPECT_CALL(conversions_observer_mock_, OnDidConvertAd).Times(0);
  ads_client_notifier_.NotifyOrderIdResolved(test::kTabId,
                                             redirect_chain.back(), "order-id");
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // The recorded conversion event must reflect that no order ID/value was
  // found, rather than looking the same as one that was never requested.
  VerifyConversionAdEventOrderFlagsExpectation(/*campaign_id=*/std::nullopt,
                                               /*has_order_id=*/false,
                                               /*has_order_value=*/false);
}

TEST_F(BraveAdsConversionsTest,
       DoNotAttributeAnotherCampaignsExtractedOrderToConversion) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/2);

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  // Campaign A requests order ID extraction and resolves it on this tab.
  const AdInfo ad_extracting = test::BuildAd(mojom::AdType::kNotificationAd,
                                             /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion_extracting =
      test::BuildCampaignConversion(ad_extracting.campaign_id,
                                    test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(30));
  campaign_conversion_extracting.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion_extracting});
  test::RecordAdEvents(ad_extracting,
                       {mojom::ConfirmationType::kServedImpression,
                        mojom::ConfirmationType::kClicked});
  ads_client_notifier_.NotifyOrderIdResolved(test::kTabId,
                                             redirect_chain.back(), "order-id");

  base::RunLoop first_run_loop;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(::testing::FieldsAre(
                  ad_extracting.type, ad_extracting.creative_instance_id,
                  ad_extracting.creative_set_id, ad_extracting.campaign_id,
                  ad_extracting.advertiser_id, ad_extracting.segment,
                  ConversionActionType::kClickThrough,
                  ExtractedOrderInfo{.id = "order-id"})))
      .WillOnce(base::test::RunOnceClosure(first_run_loop.QuitClosure()));
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  first_run_loop.Run();

  // Campaign B matches the same tab and URL but never requested extraction.
  const AdInfo ad_not_extracting =
      test::BuildAd(mojom::AdType::kSearchResultAd, /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad_not_extracting.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(30));
  test::RecordAdEvents(ad_not_extracting,
                       {mojom::ConfirmationType::kServedImpression,
                        mojom::ConfirmationType::kClicked});

  // Act & Assert: campaign B's conversion must not carry campaign A's
  // extracted order, even though the tab still caches it.
  base::RunLoop second_run_loop;
  EXPECT_CALL(
      conversions_observer_mock_,
      OnDidConvertAd(::testing::FieldsAre(
          ad_not_extracting.type, ad_not_extracting.creative_instance_id,
          ad_not_extracting.creative_set_id, ad_not_extracting.campaign_id,
          ad_not_extracting.advertiser_id, ad_not_extracting.segment,
          ConversionActionType::kClickThrough, ExtractedOrderInfo())))
      .WillOnce(base::test::RunOnceClosure(second_run_loop.QuitClosure()));
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  second_run_loop.Run();
}

TEST_F(BraveAdsConversionsTest,
       DoNotAttributeExtractedOrderToASupersededConversionCheck) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/1);

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(ad.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(30));
  campaign_conversion.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});
  ads_client_notifier_.NotifyOrderIdResolved(test::kTabId,
                                             redirect_chain.back(), "order-a");

  // Act & Assert: a second conversion check for the same tab starts, and
  // the tab's cached order changes, before the first check's own async
  // chain resolves. The first check must not attach whatever order the
  // tab happens to cache by the time it finally reads it, since that order
  // could belong to the second, superseding check instead of its own.
  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  ads_client_notifier_.NotifyOrderIdResolved(test::kTabId,
                                             redirect_chain.back(), "order-b");
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  run_loop.Run();
}

struct AttributeRequestedOrderFieldsOnlyParamInfo {
  bool should_extract_id;
  bool should_extract_value;
};

class BraveAdsConversionsAttributeRequestedOrderFieldsOnlyTest
    : public BraveAdsConversionsTest,
      public ::testing::WithParamInterface<
          AttributeRequestedOrderFieldsOnlyParamInfo> {};

TEST_P(BraveAdsConversionsAttributeRequestedOrderFieldsOnlyTest,
       AttributeOnlyTheOrderFieldsThisCampaignRequested) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/2);

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  // Campaign A requests both fields and resolves both on this tab.
  const AdInfo ad_campaign_a =
      test::BuildAd(mojom::AdType::kNotificationAd, /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion_a = test::BuildCampaignConversion(
      ad_campaign_a.campaign_id, test::kMatchingUrlPattern,
      /*observation_window=*/base::Days(30));
  campaign_conversion_a.should_extract_id = true;
  campaign_conversion_a.should_extract_value = true;
  database::SaveCampaignConversions({campaign_conversion_a});
  test::RecordAdEvents(ad_campaign_a,
                       {mojom::ConfirmationType::kServedImpression,
                        mojom::ConfirmationType::kClicked});
  ads_client_notifier_.NotifyOrderIdResolved(test::kTabId,
                                             redirect_chain.back(), "order-id");
  ads_client_notifier_.NotifyOrderValueResolved(
      test::kTabId, redirect_chain.back(), "4.98", "USD");

  base::RunLoop first_run_loop;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(::testing::FieldsAre(
                  ad_campaign_a.type, ad_campaign_a.creative_instance_id,
                  ad_campaign_a.creative_set_id, ad_campaign_a.campaign_id,
                  ad_campaign_a.advertiser_id, ad_campaign_a.segment,
                  ConversionActionType::kClickThrough,
                  ExtractedOrderInfo{
                      .id = "order-id", .value = "4.98", .currency = "USD"})))
      .WillOnce(base::test::RunOnceClosure(first_run_loop.QuitClosure()));
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  first_run_loop.Run();

  // Campaign B matches the same tab and URL but requests only this case's
  // own combination of fields, not necessarily what campaign A requested.
  const AdInfo ad_campaign_b =
      test::BuildAd(mojom::AdType::kSearchResultAd, /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion_b = test::BuildCampaignConversion(
      ad_campaign_b.campaign_id, test::kMatchingUrlPattern,
      /*observation_window=*/base::Days(30));
  campaign_conversion_b.should_extract_id = GetParam().should_extract_id;
  campaign_conversion_b.should_extract_value = GetParam().should_extract_value;
  database::SaveCampaignConversions({campaign_conversion_b});
  test::RecordAdEvents(ad_campaign_b,
                       {mojom::ConfirmationType::kServedImpression,
                        mojom::ConfirmationType::kClicked});

  ExtractedOrderInfo expected_order;
  if (GetParam().should_extract_id) {
    expected_order.id = "order-id";
  }
  if (GetParam().should_extract_value) {
    expected_order.value = "4.98";
    expected_order.currency = "USD";
  }

  // Act & Assert: campaign B's conversion only carries the fields it
  // requested, never campaign A's, even though the tab caches both.
  base::RunLoop second_run_loop;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(::testing::FieldsAre(
                  ad_campaign_b.type, ad_campaign_b.creative_instance_id,
                  ad_campaign_b.creative_set_id, ad_campaign_b.campaign_id,
                  ad_campaign_b.advertiser_id, ad_campaign_b.segment,
                  ConversionActionType::kClickThrough, expected_order)))
      .WillOnce(base::test::RunOnceClosure(second_run_loop.QuitClosure()));
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  second_run_loop.Run();
}

INSTANTIATE_TEST_SUITE_P(
    ,
    BraveAdsConversionsAttributeRequestedOrderFieldsOnlyTest,
    ::testing::Values(
        AttributeRequestedOrderFieldsOnlyParamInfo{
            .should_extract_id = false,
            .should_extract_value = false},
        AttributeRequestedOrderFieldsOnlyParamInfo{
            .should_extract_id = true,
            .should_extract_value = false},
        AttributeRequestedOrderFieldsOnlyParamInfo{
            .should_extract_id = false,
            .should_extract_value = true},
        AttributeRequestedOrderFieldsOnlyParamInfo{
            .should_extract_id = true,
            .should_extract_value = true}),
    [](const ::testing::TestParamInfo<
        AttributeRequestedOrderFieldsOnlyParamInfo>& test_param_info) {
      return base::StrCat(
          {test_param_info.param.should_extract_id ? "ExtractId_"
                                                   : "DoNotExtractId_",
           test_param_info.param.should_extract_value ? "ExtractValue"
                                                      : "DoNotExtractValue"});
    });

TEST_F(BraveAdsConversionsTest,
       ConvertTheSameClickedAdEventAgainAfterNavigatingToADifferentCampaign) {
  // Arrange
  const base::test::ScopedFeatureList scoped_feature_list(kConversionsFeature);

  test::MockTokenGenerator(/*count=*/3);

  const AdInfo ad_1 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad_1.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(30));
  test::RecordAdEvents(ad_1, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kClicked});

  const AdInfo ad_2 = test::BuildAd(mojom::AdType::kSearchResultAd,
                                    /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad_2.campaign_id,
                                       test::kAnotherMatchingUrlPattern,
                                       /*observation_window=*/base::Days(30));
  test::RecordAdEvents(ad_2, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kClicked});

  base::RunLoop first_run_loop;
  VerifyOnDidConvertAdExpectation(ad_1, ConversionActionType::kClickThrough,
                                  first_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId, {GURL("https://foo.com/bar")});
  first_run_loop.Run();

  base::RunLoop second_run_loop;
  VerifyOnDidConvertAdExpectation(ad_2, ConversionActionType::kClickThrough,
                                  second_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                {GURL("https://qux.com/quux/corge")});
  second_run_loop.Run();

  // Act & Assert
  base::RunLoop third_run_loop;
  VerifyOnDidConvertAdExpectation(ad_1, ConversionActionType::kClickThrough,
                                  third_run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId, {GURL("https://foo.com/bar")});
  third_run_loop.Run();
}

TEST_F(
    BraveAdsConversionsTest,
    DoNotConvertAfterNavigatingAwayAndBackOnceCampaignConversionCapIsReached) {
  // Arrange
  base::test::ScopedFeatureList scoped_feature_list;
  scoped_feature_list.InitAndEnableFeatureWithParameters(
      kConversionsFeature, {{"campaign_conversion_cap", "1"}});

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(30));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();

  GetConversions().MaybeConvert(test::kTabId,
                                {GURL(test::kMismatchingUrlPattern)});

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
}

TEST_F(BraveAdsConversionsTest,
       DoesNotResolveOrderPatternsWithoutMatchingCampaignConversion) {
  // Arrange
  const std::vector<GURL> redirect_chain =
      test::BuildDefaultConversionRedirectChain();
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  // Act
  base::test::TestFuture<bool, mojom::OrderIdExtractionPatternsInfoPtr, bool,
                         mojom::OrderValueExtractionPatternsInfoPtr>
      test_future;
  GetConversions().MaybeGetOrderPatterns(test::kTabId, redirect_chain.back(),
                                         /*detected_language=*/std::nullopt,
                                         test_future.GetCallback());
  const auto [should_extract_id, id_patterns, should_extract_value,
              value_patterns] = test_future.Take();

  // Assert
  EXPECT_FALSE(should_extract_id);
  EXPECT_THAT(id_patterns->regexes, ::testing::IsEmpty());
  EXPECT_FALSE(should_extract_value);
  EXPECT_THAT(value_patterns->currency_regexes, ::testing::IsEmpty());
}

TEST_F(BraveAdsConversionsTest,
       DoesNotResolveOrderPatternsWithoutPendingAdEvent) {
  // Arrange
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      /*campaign_id=*/"6ee347cb-6b51-4e44-a0e5-c8fc21bca9bf",
      test::kMatchingUrlPattern, /*observation_window=*/base::Days(3));
  campaign_conversion.should_extract_value = true;
  database::SaveCampaignConversions({campaign_conversion});

  const std::vector<GURL> redirect_chain =
      test::BuildDefaultConversionRedirectChain();
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  // Act
  base::test::TestFuture<bool, mojom::OrderIdExtractionPatternsInfoPtr, bool,
                         mojom::OrderValueExtractionPatternsInfoPtr>
      test_future;
  GetConversions().MaybeGetOrderPatterns(test::kTabId, redirect_chain.back(),
                                         /*detected_language=*/std::nullopt,
                                         test_future.GetCallback());
  const auto [should_extract_id, id_patterns, should_extract_value,
              value_patterns] = test_future.Take();

  // Assert
  EXPECT_FALSE(should_extract_id);
  EXPECT_THAT(id_patterns->regexes, ::testing::IsEmpty());
  EXPECT_FALSE(should_extract_value);
  EXPECT_THAT(value_patterns->currency_regexes, ::testing::IsEmpty());
}

TEST_F(BraveAdsConversionsTest, ResolveEmptyOrderPatternsIfResourceNotLoaded) {
  // Arrange
  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/false);
  CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(ad.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion.should_extract_id = true;
  campaign_conversion.should_extract_value = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvent(ad, mojom::ConfirmationType::kViewedImpression);

  // Unlike conversion matching, order extraction matches only the final
  // URL, so this must be a single-hop chain, not a first-hop-only one.
  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  // Act
  base::test::TestFuture<bool, mojom::OrderIdExtractionPatternsInfoPtr, bool,
                         mojom::OrderValueExtractionPatternsInfoPtr>
      test_future;
  GetConversions().MaybeGetOrderPatterns(test::kTabId, redirect_chain.back(),
                                         /*detected_language=*/std::nullopt,
                                         test_future.GetCallback());
  const auto [should_extract_id, id_patterns, should_extract_value,
              value_patterns] = test_future.Take();

  // Assert
  // Extraction stays inert until a valid resource loads, even though the
  // campaign itself requests both fields.
  EXPECT_TRUE(should_extract_id);
  EXPECT_THAT(id_patterns->regexes, ::testing::IsEmpty());
  EXPECT_TRUE(should_extract_value);
  EXPECT_THAT(value_patterns->currency_regexes, ::testing::IsEmpty());
}

TEST_F(BraveAdsConversionsTest,
       DefersConversionUntilOrderIdExtractionResolves) {
  // Arrange
  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(ad.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  // Unlike conversion matching, order extraction matches only the final
  // URL, so this must be a single-hop chain, not a first-hop-only one.
  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  base::test::TestFuture<bool, mojom::OrderIdExtractionPatternsInfoPtr, bool,
                         mojom::OrderValueExtractionPatternsInfoPtr>
      get_order_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(), /*detected_language=*/std::nullopt,
      get_order_patterns_test_future.GetCallback());
  ASSERT_TRUE(std::get<0>(get_order_patterns_test_future.Take()));

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);

  // The ad event itself is not recorded until order extraction resolves, so
  // there is nothing externally observable to wait on here beforehand.

  base::RunLoop run_loop;
  EXPECT_CALL(
      conversions_observer_mock_,
      OnDidConvertAd(/*conversion=*/::testing::FieldsAre(
          ad.type, ad.creative_instance_id, ad.creative_set_id, ad.campaign_id,
          ad.advertiser_id, ad.segment, ConversionActionType::kViewThrough,
          ExtractedOrderInfo{.id = "order-id"})))
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  ads_client_notifier_.NotifyOrderIdResolved(test::kTabId,
                                             redirect_chain.back(), "order-id");
  run_loop.Run();

  // The recorded conversion event must persist that an order ID was found,
  // not just report it on this one notification.
  VerifyConversionAdEventOrderFlagsExpectation(/*campaign_id=*/std::nullopt,
                                               /*has_order_id=*/true,
                                               /*has_order_value=*/false);
}

TEST_F(BraveAdsConversionsTest,
       ConvertsDeferredConversionAsSoonAsItsOwnRequestedFieldResolves) {
  // Arrange
  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad_1 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion_1 =
      test::BuildCampaignConversion(ad_1.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion_1.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion_1});
  test::RecordAdEvents(ad_1, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression});

  const AdInfo ad_2 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion_2 =
      test::BuildCampaignConversion(ad_2.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion_2.should_extract_value = true;
  database::SaveCampaignConversions({campaign_conversion_2});
  test::RecordAdEvents(ad_2, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression});

  // Unlike conversion matching, order extraction matches only the final
  // URL, so this must be a single-hop chain, not a first-hop-only one.
  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  base::test::TestFuture<bool, mojom::OrderIdExtractionPatternsInfoPtr, bool,
                         mojom::OrderValueExtractionPatternsInfoPtr>
      get_order_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(), /*detected_language=*/std::nullopt,
      get_order_patterns_test_future.GetCallback());
  const auto [should_extract_id, id_patterns, should_extract_value,
              value_patterns] = get_order_patterns_test_future.Take();
  ASSERT_TRUE(should_extract_id);
  ASSERT_TRUE(should_extract_value);

  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Act

  // Only the order ID resolves; the order value stays pending for
  // `ad_2`'s own deferred conversion.
  base::RunLoop run_loop;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(/*conversion=*/::testing::FieldsAre(
                  ad_1.type, ad_1.creative_instance_id, ad_1.creative_set_id,
                  ad_1.campaign_id, ad_1.advertiser_id, ad_1.segment,
                  ConversionActionType::kViewThrough,
                  ExtractedOrderInfo{.id = "order-id"})))
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  ads_client_notifier_.NotifyOrderIdResolved(test::kTabId,
                                             redirect_chain.back(), "order-id");
  run_loop.Run();

  // Assert

  // `ad_1` only ever asked for the order ID, so it must not wait on the
  // still-pending order value that a different campaign requested.
  base::test::TestFuture<bool, AdEventList> get_all_test_future;
  test::GetAll(get_all_test_future.GetCallback<bool, const AdEventList&>());
  const auto [success, ad_events] = get_all_test_future.Take();
  ASSERT_TRUE(success);
  EXPECT_EQ(1,
            std::ranges::count(ad_events, mojom::ConfirmationType::kConversion,
                               &AdEventInfo::confirmation_type));

  VerifyConversionAdEventOrderFlagsExpectation(ad_1.campaign_id,
                                               /*has_order_id=*/true,
                                               /*has_order_value=*/false);
}

TEST_F(BraveAdsConversionsTest,
       DoNotAttributeLaterPageOrderIdToEarlierDeferredConversion) {
  // Arrange
  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(ad.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  const GURL first_page_url("https://foo.com/bar");
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, {first_page_url},
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  base::test::TestFuture<bool, mojom::OrderIdExtractionPatternsInfoPtr, bool,
                         mojom::OrderValueExtractionPatternsInfoPtr>
      get_order_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, first_page_url, /*detected_language=*/std::nullopt,
      get_order_patterns_test_future.GetCallback());
  ASSERT_TRUE(std::get<0>(get_order_patterns_test_future.Take()));

  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId, {first_page_url});

  // Act: resolving the first page's order id flushes the deferred
  // conversion, which must capture it synchronously, not after the record.
  ads_client_notifier_.NotifyOrderIdResolved(test::kTabId, first_page_url,
                                             "order-id-from-first-page");

  // A same-domain second page's order resolves before the first page's ad
  // event finishes recording, overwriting the tab's live extracted order.
  const GURL second_page_url("https://foo.com/baz");
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, {second_page_url},
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  ads_client_notifier_.NotifyOrderIdResolved(test::kTabId, second_page_url,
                                             "order-id-from-second-page");

  // Assert: must report the first page's order id, captured at flush time,
  // not the second page's id that later overwrote the tab's live order.
  base::test::TestFuture<void> did_convert_ad_test_future;
  EXPECT_CALL(
      conversions_observer_mock_,
      OnDidConvertAd(/*conversion=*/::testing::FieldsAre(
          ad.type, ad.creative_instance_id, ad.creative_set_id, ad.campaign_id,
          ad.advertiser_id, ad.segment, ConversionActionType::kViewThrough,
          ExtractedOrderInfo{.id = "order-id-from-first-page"})))
      .WillOnce(
          base::test::RunOnceClosure(did_convert_ad_test_future.GetCallback()));
  ASSERT_TRUE(did_convert_ad_test_future.Wait());
}

TEST_F(BraveAdsConversionsTest,
       ConvertDeferredAdEventOnceOrderExtractionWillNotResolve) {
  // Arrange
  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      ad.campaign_id, test::kAnotherMatchingUrlPattern,
      /*observation_window=*/base::Days(3));
  campaign_conversion.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  const std::vector<GURL> redirect_chain =
      test::BuildDefaultConversionRedirectChain();
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  base::test::TestFuture<bool, mojom::OrderIdExtractionPatternsInfoPtr, bool,
                         mojom::OrderValueExtractionPatternsInfoPtr>
      get_order_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(), /*detected_language=*/std::nullopt,
      get_order_patterns_test_future.GetCallback());
  ASSERT_TRUE(std::get<0>(get_order_patterns_test_future.Take()));

  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);

  // Act & Assert

  // A reload or back/forward navigation abandons the extraction request this
  // conversion was deferred for; it must still convert, with no order id,
  // rather than stay stuck waiting for a request that will never resolve.
  base::RunLoop run_loop;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(/*conversion=*/::testing::FieldsAre(
                  ad.type, ad.creative_instance_id, ad.creative_set_id,
                  ad.campaign_id, ad.advertiser_id, ad.segment,
                  ConversionActionType::kViewThrough, ExtractedOrderInfo())))
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  ads_client_notifier_.NotifyOrderExtractionWillNotResolve(test::kTabId);
  run_loop.Run();
}

TEST_F(
    BraveAdsConversionsTest,
    DoNotFlushAnotherTabsDeferredConversionWhenOrderExtractionWillNotResolve) {
  // Arrange
  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      ad.campaign_id, test::kAnotherMatchingUrlPattern,
      /*observation_window=*/base::Days(3));
  campaign_conversion.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  const std::vector<GURL> redirect_chain =
      test::BuildDefaultConversionRedirectChain();
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  base::test::TestFuture<bool, mojom::OrderIdExtractionPatternsInfoPtr, bool,
                         mojom::OrderValueExtractionPatternsInfoPtr>
      get_order_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(), /*detected_language=*/std::nullopt,
      get_order_patterns_test_future.GetCallback());
  ASSERT_TRUE(std::get<0>(get_order_patterns_test_future.Take()));

  VerifyOnDidNotConvertAdExpectation();
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);

  // Drain the campaign conversion/ad event database reads so the ad event
  // is deferred before the other tab's extraction is abandoned.
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Act & Assert

  constexpr int32_t kAnotherTabId = test::kTabId + 1;
  VerifyOnDidNotConvertAdExpectation();
  ads_client_notifier_.NotifyOrderExtractionWillNotResolve(kAnotherTabId);

  // A wrongly flushed `OnDidConvertAd` call needs to actually run here so
  // `VerifyOnDidNotConvertAdExpectation()`'s `Times(0)` can catch it.
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));
}

}  // namespace brave_ads
