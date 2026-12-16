/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions.h"

#include <algorithm>
#include <tuple>

#include "base/containers/map_util.h"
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
#include "brave/components/brave_ads/core/internal/tabs/tab_info.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_manager.h"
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

  test::MockTokenGenerator(/*count=*/2);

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

  test::MockTokenGenerator(/*count=*/1);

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

  test::MockTokenGenerator(/*count=*/1);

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

  test::MockTokenGenerator(/*count=*/1);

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

  test::MockTokenGenerator(/*count=*/1);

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

  // The cap, not deduplication, is what must block `ad_2`: it is a
  // genuinely distinct ad event, so it would otherwise be free to convert.
  base::test::ScopedFeatureList scoped_feature_list;
  scoped_feature_list.InitAndEnableFeatureWithParameters(
      kConversionsFeature, {{"campaign_conversion_cap", "1"}});

  test::MockTokenGenerator(/*count=*/1);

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

  test::MockTokenGenerator(/*count=*/1);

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

  test::MockTokenGenerator(/*count=*/1);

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
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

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

  test::MockTokenGenerator(/*count=*/1);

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

  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      order_extraction_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(), /*detected_language=*/std::nullopt,
      order_extraction_patterns_test_future.GetCallback());
  ASSERT_TRUE(order_extraction_patterns_test_future.Wait());

  VerifyOnDidNotConvertAdExpectation();
  EXPECT_CALL(conversions_observer_mock_, OnFailedToConvertAd).Times(0);

  // Drain the campaign conversion/ad event database reads so the ad event
  // is actually held back, not merely still in flight, before the tab closes.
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
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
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
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad_extracting.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);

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
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, /*extracted_for_url=*/redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-a", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);

  // Act & Assert: a second conversion check for the same tab starts, and
  // the tab's cached order for this campaign changes, before the first
  // check's own async chain resolves. The first check must not attach
  // whatever order the tab happens to cache by the time it finally reads
  // it, since that order could belong to the second, superseding check's
  // own page instead of its own.
  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, /*extracted_for_url=*/redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-b", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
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
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad_campaign_a.campaign_id},
      /*value_extraction_campaign_ids=*/{ad_campaign_a.campaign_id},
      /*id_requested=*/true, /*id=*/"order-id", /*value_requested=*/true,
      /*value=*/"4.98", /*currency=*/"USD");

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

  // Campaign B's own slot resolves separately from campaign A's, matching
  // only the fields this case's campaign B actually requested.
  if (GetParam().should_extract_id || GetParam().should_extract_value) {
    ads_client_notifier_.NotifyOrderExtractionHasResolved(
        test::kTabId, redirect_chain.back(),
        /*id_extraction_campaign_ids=*/{ad_campaign_b.campaign_id},
        /*value_extraction_campaign_ids=*/{ad_campaign_b.campaign_id},
        /*id_requested=*/GetParam().should_extract_id,
        /*id=*/"order-id",
        /*value_requested=*/GetParam().should_extract_value,
        /*value=*/"4.98", /*currency=*/"USD");
  }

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

  test::MockTokenGenerator(/*count=*/1);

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
  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      test_future;
  GetConversions().MaybeGetOrderPatterns(test::kTabId, redirect_chain.back(),
                                         /*detected_language=*/std::nullopt,
                                         test_future.GetCallback());
  const auto [order_id_extraction_request, order_value_extraction_request] =
      test_future.Take();

  // Assert
  EXPECT_FALSE(order_id_extraction_request.should_extract);
  EXPECT_TRUE(order_id_extraction_request.extraction_patterns->regexes.empty());
  EXPECT_FALSE(order_value_extraction_request.should_extract);
  EXPECT_TRUE(order_value_extraction_request.extraction_patterns
                  ->currency_regexes.empty());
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
  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      test_future;
  GetConversions().MaybeGetOrderPatterns(test::kTabId, redirect_chain.back(),
                                         /*detected_language=*/std::nullopt,
                                         test_future.GetCallback());
  const auto [order_id_extraction_request, order_value_extraction_request] =
      test_future.Take();

  // Assert
  EXPECT_FALSE(order_id_extraction_request.should_extract);
  EXPECT_TRUE(order_id_extraction_request.extraction_patterns->regexes.empty());
  EXPECT_FALSE(order_value_extraction_request.should_extract);
  EXPECT_TRUE(order_value_extraction_request.extraction_patterns
                  ->currency_regexes.empty());
}

TEST_F(BraveAdsConversionsTest,
       DoesNotRequestOrderExtractionIfResourceNotLoaded) {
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
  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      test_future;
  GetConversions().MaybeGetOrderPatterns(test::kTabId, redirect_chain.back(),
                                         /*detected_language=*/std::nullopt,
                                         test_future.GetCallback());
  const auto [order_id_extraction_request, order_value_extraction_request] =
      test_future.Take();

  // Assert
  // Extraction does nothing until a valid resource loads, even though the
  // campaign itself requests both fields, so the renderer isn't asked to
  // scrape a DOM with no usable selectors or regexes to find anything.
  EXPECT_FALSE(order_id_extraction_request.should_extract);
  EXPECT_TRUE(order_id_extraction_request.extraction_patterns->regexes.empty());
  EXPECT_FALSE(order_value_extraction_request.should_extract);
  EXPECT_TRUE(order_value_extraction_request.extraction_patterns
                  ->currency_regexes.empty());
}

TEST_F(BraveAdsConversionsTest,
       DeferConversionUntilPendingOrderIdExtractionResolves) {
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

  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      order_extraction_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(), /*detected_language=*/std::nullopt,
      order_extraction_patterns_test_future.GetCallback());
  const auto [order_id_extraction_request, _] =
      order_extraction_patterns_test_future.Take();
  // No resource is loaded, so there is nothing usable to ask the renderer to
  // extract, since deferral follows the campaign's own `should_extract_id`.
  ASSERT_FALSE(order_id_extraction_request.should_extract);

  // Act & Assert
  VerifyOnDidNotConvertAdExpectation();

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
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, /*extracted_for_url=*/redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
  run_loop.Run();

  // The recorded conversion event must persist that an order ID was found,
  // not just report it on this one notification.
  VerifyConversionAdEventOrderFlagsExpectation(/*campaign_id=*/std::nullopt,
                                               /*has_order_id=*/true,
                                               /*has_order_value=*/false);
}

TEST_F(BraveAdsConversionsTest,
       DoesNotRequestOrderExtractionWhenTheMostRecentAdEventAlreadyConverted) {
  // Arrange
  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);

  // Converts immediately, without extraction, so the most recent click is
  // already attempted before the extraction-requiring check.
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));

  // An earlier click, never attempted.
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});

  // A later click, about to be attempted.
  AdvanceClockBy(base::Hours(1));
  test::RecordAdEvent(ad, mojom::ConfirmationType::kClicked);

  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kClickThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId,
                                test::BuildDefaultConversionRedirectChain());
  run_loop.Run();

  // A second campaign conversion for the same campaign, requiring
  // extraction, matched only on a different page.
  CampaignConversionInfo campaign_conversion_requiring_extraction =
      test::BuildCampaignConversion(ad.campaign_id,
                                    test::kAnotherMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion_requiring_extraction.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion_requiring_extraction});

  const GURL url("https://qux.com/quux/corge");
  const std::vector<GURL> redirect_chain = {url};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  // Act
  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      order_extraction_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, url, /*detected_language=*/std::nullopt,
      order_extraction_patterns_test_future.GetCallback());
  const auto [order_id_extraction_request, _] =
      order_extraction_patterns_test_future.Take();

  // Assert

  // The campaign's most recent qualifying click already converted; the
  // earlier, unattempted click can never be reached by last-touch
  // attribution, so this campaign could not convert again and must not be
  // asked to extract for.
  EXPECT_THAT(order_id_extraction_request.campaign_ids,
              ::testing::Not(::testing::Contains(ad.campaign_id)));
}

TEST_F(BraveAdsConversionsTest,
       ConvertsAllMatchingCampaignsOnceThePagesOrderExtractionResolves) {
  // Arrange

  test::MockTokenGenerator(/*count=*/2);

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

  // Both campaigns are decided against the same, single order extraction
  // attempt for the page, so wait for the conversion check to actually
  // defer before resolving it.
  VerifyOnDidNotConvertAdExpectation();
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Act

  // The attempt finds an order ID but no value, and only tags `ad_1`'s
  // campaign; `ad_2` must still convert once this one attempt concludes,
  // just without the value it asked for, rather than keep waiting on a
  // separate attempt of its own that will never come.
  //
  // Asserted via the observer mock, not the real ad events database table:
  // the production `AdHandler`'s own `Conversions` instance independently
  // reacts to the same notifier call and would otherwise double up every
  // row this test itself expects to see.
  base::test::TestFuture<ConversionInfo> did_convert_ad_1_test_future;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(::testing::FieldsAre(
                  ad_1.type, ad_1.creative_instance_id, ad_1.creative_set_id,
                  ad_1.campaign_id, ad_1.advertiser_id, ad_1.segment,
                  ConversionActionType::kViewThrough,
                  ExtractedOrderInfo{.id = "order-id"})))
      .WillOnce(
          [&did_convert_ad_1_test_future](const ConversionInfo& conversion) {
            did_convert_ad_1_test_future.SetValue(conversion);
          });
  base::test::TestFuture<ConversionInfo> did_convert_ad_2_test_future;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(::testing::FieldsAre(
                  ad_2.type, ad_2.creative_instance_id, ad_2.creative_set_id,
                  ad_2.campaign_id, ad_2.advertiser_id, ad_2.segment,
                  ConversionActionType::kViewThrough, ExtractedOrderInfo())))
      .WillOnce(
          [&did_convert_ad_2_test_future](const ConversionInfo& conversion) {
            did_convert_ad_2_test_future.SetValue(conversion);
          });
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, /*extracted_for_url=*/redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad_1.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id", /*value_requested=*/true,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);

  // Assert
  EXPECT_TRUE(did_convert_ad_1_test_future.Wait());
  EXPECT_TRUE(did_convert_ad_2_test_future.Wait());
}

TEST_F(BraveAdsConversionsTest,
       ConvertsBothCampaignsOnTheSamePageWithTheirOwnRequestedField) {
  // Arrange

  test::MockTokenGenerator(/*count=*/2);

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

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  // Both campaigns are decided against the same, single order extraction
  // attempt for the page, so wait for the conversion check to actually
  // defer before resolving it; otherwise resolving could race ahead of the
  // check even deciding to wait on it.
  VerifyOnDidNotConvertAdExpectation();
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Act

  // `ad_1` only requested the id and `ad_2` only requested the value, so
  // each must receive only its own field, not the other's.
  //
  // Asserted via the observer mock, not the real ad events database table:
  // the production `AdHandler`'s own `Conversions` instance independently
  // reacts to the same notifier call and would otherwise double up every
  // row this test itself expects to see.
  base::test::TestFuture<ConversionInfo> did_convert_ad_1_test_future;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(::testing::FieldsAre(
                  ad_1.type, ad_1.creative_instance_id, ad_1.creative_set_id,
                  ad_1.campaign_id, ad_1.advertiser_id, ad_1.segment,
                  ConversionActionType::kViewThrough,
                  ExtractedOrderInfo{.id = "order-id"})))
      .WillOnce(
          [&did_convert_ad_1_test_future](const ConversionInfo& conversion) {
            did_convert_ad_1_test_future.SetValue(conversion);
          });
  base::test::TestFuture<ConversionInfo> did_convert_ad_2_test_future;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(::testing::FieldsAre(
                  ad_2.type, ad_2.creative_instance_id, ad_2.creative_set_id,
                  ad_2.campaign_id, ad_2.advertiser_id, ad_2.segment,
                  ConversionActionType::kViewThrough,
                  ExtractedOrderInfo{.value = "4.98", .currency = "USD"})))
      .WillOnce(
          [&did_convert_ad_2_test_future](const ConversionInfo& conversion) {
            did_convert_ad_2_test_future.SetValue(conversion);
          });
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, /*extracted_for_url=*/redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad_1.campaign_id},
      /*value_extraction_campaign_ids=*/{ad_2.campaign_id},
      /*id_requested=*/true, /*id=*/"order-id", /*value_requested=*/true,
      /*value=*/"4.98", /*currency=*/"USD");

  // Assert
  EXPECT_TRUE(did_convert_ad_1_test_future.Wait());
  EXPECT_TRUE(did_convert_ad_2_test_future.Wait());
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

  const GURL first_extracted_for_url("https://foo.com/bar");
  ads_client_notifier_.NotifyTabDidChange(test::kTabId,
                                          {first_extracted_for_url},
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      order_extraction_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, first_extracted_for_url,
      /*detected_language=*/std::nullopt,
      order_extraction_patterns_test_future.GetCallback());
  const auto [order_id_extraction_request, _] =
      order_extraction_patterns_test_future.Take();
  // No resource is loaded, so there is nothing usable to ask the renderer to
  // extract, since deferral follows the campaign's own `should_extract_id`.
  ASSERT_FALSE(order_id_extraction_request.should_extract);

  VerifyOnDidNotConvertAdExpectation();

  // Act

  // Act: resolving the first page's order id flushes the deferred
  // conversion, which must capture it synchronously, not after the record.
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, first_extracted_for_url,
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id-from-first-page", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);

  // The tab navigates to a same-domain second page whose own order resolves
  // before the first page's ad event finishes recording, overwriting the
  // tab's live extracted order.
  const GURL second_extracted_for_url("https://foo.com/baz");
  ads_client_notifier_.NotifyTabDidChange(test::kTabId,
                                          {second_extracted_for_url},
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, second_extracted_for_url,
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id-from-second-page", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);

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

  // The second page's order id remains cached, since a conversion never
  // clears the cache entry it read from.
  std::optional<TabInfo> tab =
      TabManager::GetInstance().MaybeGetForId(test::kTabId);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo* const extracted_order =
      base::FindOrNull(tab->extracted_orders_by_campaign_id, ad.campaign_id);
  ASSERT_TRUE(extracted_order);
  EXPECT_EQ("order-id-from-second-page", extracted_order->id);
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

  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      order_extraction_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(), /*detected_language=*/std::nullopt,
      order_extraction_patterns_test_future.GetCallback());
  const auto [order_id_extraction_request, _] =
      order_extraction_patterns_test_future.Take();
  // No resource is loaded, so there is nothing usable to ask the renderer to
  // extract, since deferral follows the campaign's own `should_extract_id`.
  ASSERT_FALSE(order_id_extraction_request.should_extract);

  VerifyOnDidNotConvertAdExpectation();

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

  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      order_extraction_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(), /*detected_language=*/std::nullopt,
      order_extraction_patterns_test_future.GetCallback());
  const auto [order_id_extraction_request, _] =
      order_extraction_patterns_test_future.Take();
  // No resource is loaded, so there is nothing usable to ask the renderer to
  // extract, since deferral follows the campaign's own `should_extract_id`.
  ASSERT_FALSE(order_id_extraction_request.should_extract);

  VerifyOnDidNotConvertAdExpectation();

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

TEST_F(
    BraveAdsConversionsTest,
    ConvertAdEventWhenExtractedOrderIsClearedWhileConversionCheckIsInFlight) {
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

  // Starts this page's conversion check, deliberately left in its database
  // round-trips so the extracted order clears out from under it.
  ads_client_notifier_.NotifyTabDidChange(
      test::kTabId, /*redirect_chain=*/{GURL("https://foo.com/bar")},
      /*is_new_navigation=*/true,
      /*is_restoring=*/false,
      /*is_visible=*/true);

  // Act: a back/forward or reload navigation to a different domain clears the
  // tab's extracted order, without `OnTabDidChange` ever firing for it.
  base::test::TestFuture<ConversionInfo> did_convert_ad_test_future;
  EXPECT_CALL(conversions_observer_mock_, OnDidConvertAd)
      .WillOnce(
          [&did_convert_ad_test_future](const ConversionInfo& conversion) {
            did_convert_ad_test_future.SetValue(conversion);
          });
  ads_client_notifier_.NotifyTabDidChange(
      test::kTabId, /*redirect_chain=*/{GURL("https://bar.com/qux")},
      /*is_new_navigation=*/false,
      /*is_restoring=*/false,
      /*is_visible=*/true);

  // Assert: the in-flight check must convert now, with no order ID, rather than
  // hold back for an order the cleared slots can no longer provide.
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));
  ASSERT_TRUE(did_convert_ad_test_future.IsReady());
  EXPECT_THAT(did_convert_ad_test_future.Take(),
              ::testing::FieldsAre(
                  ad.type, ad.creative_instance_id, ad.creative_set_id,
                  ad.campaign_id, ad.advertiser_id, ad.segment,
                  ConversionActionType::kViewThrough, ExtractedOrderInfo()));
}

TEST_F(BraveAdsConversionsTest,
       DoesNotAttachAnEarlierCampaignsExtractedOrderToAnUnrelatedCampaign) {
  // Arrange

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad_1 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion_1 =
      test::BuildCampaignConversion(ad_1.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion_1.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion_1});
  test::RecordAdEvents(ad_1, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression});

  const GURL first_extracted_for_url("https://foo.com/bar");
  ads_client_notifier_.NotifyTabDidChange(test::kTabId,
                                          {first_extracted_for_url},
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Extraction tags the tab's extracted order with the campaign(s) it ran
  // for.
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, first_extracted_for_url,
      /*id_extraction_campaign_ids=*/{ad_1.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);

  // A second, unrelated campaign later requests extraction on the same tab
  // and domain, as if the user had started a different purchase; a fresh,
  // same-domain navigation is what re-triggers the conversion check that
  // decides whether this new campaign needs its own extraction.
  const AdInfo ad_2 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion_2 =
      test::BuildCampaignConversion(ad_2.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion_2.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion_2});
  test::RecordAdEvents(ad_2, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression});

  const GURL second_extracted_for_url("https://foo.com/baz");
  ads_client_notifier_.NotifyTabDidChange(test::kTabId,
                                          {second_extracted_for_url},
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Act
  base::RunLoop run_loop;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(/*conversion=*/::testing::FieldsAre(
                  ad_2.type, ad_2.creative_instance_id, ad_2.creative_set_id,
                  ad_2.campaign_id, ad_2.advertiser_id, ad_2.segment,
                  ConversionActionType::kViewThrough, ExtractedOrderInfo())))
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, second_extracted_for_url,
      /*id_extraction_campaign_ids=*/{ad_2.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/std::nullopt, /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
  run_loop.Run();
}

TEST_F(BraveAdsConversionsTest,
       DoesNotCarryOverExtractedOrderToALaterAdEventForTheSameCampaign) {
  // Arrange

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(ad.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(30));
  campaign_conversion.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};

  // `NotifyTabDidChange` registers the tab with `TabManager`, which
  // `NotifyOrderExtractionHasResolved` requires to notify observers.
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  VerifyOnDidNotConvertAdExpectation();
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  base::test::TestFuture<ConversionInfo> did_convert_ad_1_test_future;
  EXPECT_CALL(conversions_observer_mock_, OnDidConvertAd)
      .WillOnce(
          [&did_convert_ad_1_test_future](const ConversionInfo& conversion) {
            did_convert_ad_1_test_future.SetValue(conversion);
          });
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
  EXPECT_THAT(
      did_convert_ad_1_test_future.Take(),
      ::testing::FieldsAre(ad.type, ad.creative_instance_id, ad.creative_set_id,
                           ad.campaign_id, ad.advertiser_id, ad.segment,
                           ConversionActionType::kClickThrough,
                           ExtractedOrderInfo{.id = "order-id"}));

  // A second, genuinely distinct ad event for the same campaign converts
  // separately; navigating away first, as in
  // `ConvertTheSameClickedAdEventAgainAfterNavigatingAwayAndBack`, allows the
  // same ad event's key to be reused. This must be a real navigation, not a
  // direct `MaybeConvert` call, so `OnTabDidChange` clears this page's
  // resolved-extraction marker; otherwise returning to the same URL
  // would be mistaken for the same, already-resolved page and convert
  // immediately rather than waiting on a fresh extraction.
  AdvanceClockBy(base::Days(1));
  ads_client_notifier_.NotifyTabDidChange(
      test::kTabId, {GURL(test::kMismatchingUrlPattern)},
      /*is_new_navigation=*/true, /*is_restoring=*/false,
      /*is_visible=*/true);
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));
  test::RecordAdEvent(ad, mojom::ConfirmationType::kClicked);
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Act
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  VerifyOnDidNotConvertAdExpectation();
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Assert

  // This ad event's own extraction finds nothing, so it must convert with no
  // order id, not the first ad event's order id left behind in the tab's
  // per-campaign extracted order cache.
  base::test::TestFuture<ConversionInfo> did_convert_ad_2_test_future;
  EXPECT_CALL(conversions_observer_mock_, OnDidConvertAd)
      .WillOnce(
          [&did_convert_ad_2_test_future](const ConversionInfo& conversion) {
            did_convert_ad_2_test_future.SetValue(conversion);
          });
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/std::nullopt, /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
  EXPECT_THAT(did_convert_ad_2_test_future.Take(),
              ::testing::FieldsAre(
                  ad.type, ad.creative_instance_id, ad.creative_set_id,
                  ad.campaign_id, ad.advertiser_id, ad.segment,
                  ConversionActionType::kClickThrough, ExtractedOrderInfo()));
}

TEST_F(
    BraveAdsConversionsTest,
    ConvertsCampaignNotRequiringExtractionWhileAnotherOnTheSamePageAwaitsIt) {
  // Arrange

  test::MockTokenGenerator(/*count=*/2);

  const AdInfo ad_1 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad_1.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad_1, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression});

  const AdInfo ad_2 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion_2 =
      test::BuildCampaignConversion(ad_2.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion_2.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion_2});
  test::RecordAdEvents(ad_2, {mojom::ConfirmationType::kServedImpression,
                              mojom::ConfirmationType::kViewedImpression});

  // Act

  // `ad_1`'s campaign does not need order extraction, so it must not wait
  // on `ad_2`'s campaign, which does, even though both match the same page.
  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad_1, ConversionActionType::kViewThrough,
                                  run_loop.QuitClosure());
  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  run_loop.Run();

  // Assert

  // `ad_2` has not converted yet, held back pending its own extraction.
  base::test::TestFuture<bool, AdEventList> get_all_test_future;
  test::GetAll(get_all_test_future.GetCallback<bool, const AdEventList&>());
  const auto [success, ad_events] = get_all_test_future.Take();
  ASSERT_TRUE(success);
  EXPECT_EQ(
      ad_events.cend(),
      std::ranges::find_if(ad_events, [&ad_2](const AdEventInfo& ad_event) {
        return ad_event.confirmation_type ==
                   mojom::ConfirmationType::kConversion &&
               ad_event.campaign_id == ad_2.campaign_id;
      }));

  // `ad_2` converts once its own extraction resolves.
  base::RunLoop another_run_loop;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(/*conversion=*/::testing::FieldsAre(
                  ad_2.type, ad_2.creative_instance_id, ad_2.creative_set_id,
                  ad_2.campaign_id, ad_2.advertiser_id, ad_2.segment,
                  ConversionActionType::kViewThrough,
                  ExtractedOrderInfo{.id = "order-id"})))
      .WillOnce(base::test::RunOnceClosure(another_run_loop.QuitClosure()));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad_2.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
  another_run_loop.Run();
}

TEST_F(
    BraveAdsConversionsTest,
    DoesNotConvertTwiceWhenAPreCloseConversionCheckResolvesAfterTheTabIsReopenedWithTheSameId) {
  // Arrange

  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(ad.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};

  // Act

  // A tab discard reports the same tab ID as closed and immediately
  // reopened; see `AdsTabHelper::OnDiscardContents`. The pre-close check's
  // own campaign conversion/ad event fetch is still in flight when that
  // happens, so its eventual response must not convert the same ad event a
  // second time alongside the reopened tab's own check, which
  // `NotifyTabDidChange` triggers internally via `OnTabDidChange`.
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  ads_client_notifier_.NotifyDidCloseTab(test::kTabId);

  base::RunLoop run_loop;
  EXPECT_CALL(conversions_observer_mock_, OnDidConvertAd)
      .Times(1)
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));

  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  run_loop.Run();

  // Assert

  // Draining any remaining tasks confirms the pre-close check's own
  // response never runs a second, unnecessary conversion afterward.
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));
}

TEST_F(
    BraveAdsConversionsTest,
    ConvertsImmediatelyWithNoOrderWhenAPreCloseCheckRequiringExtractionResolvesAfterTabCloseAndReopen) {
  // Arrange

  // This campaign requires extraction, so whether the pre-close check is
  // recognized as stale is directly observable, unlike the dedup-only case.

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

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};

  // Act

  // A tab discard reports the same tab ID as closed and immediately
  // reopened; see `AdsTabHelper::OnDiscardContents`. The pre-close check's
  // own fetch is still in flight when that happens, so it only resolves
  // once the reopened tab already has its own, newer sequence number.
  GetConversions().MaybeConvert(test::kTabId, redirect_chain);
  ads_client_notifier_.NotifyDidCloseTab(test::kTabId);
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);

  // Assert

  // A reused sequence number would instead let the pre-close check pass as
  // current, holding it back pending extraction forever rather than
  // resolving it here.
  base::RunLoop run_loop;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(/*conversion=*/::testing::FieldsAre(
                  ad.type, ad.creative_instance_id, ad.creative_set_id,
                  ad.campaign_id, ad.advertiser_id, ad.segment,
                  ConversionActionType::kViewThrough, ExtractedOrderInfo())))
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  run_loop.Run();
}

TEST_F(
    BraveAdsConversionsTest,
    ConvertsImmediatelyWhenExtractionAlreadyResolvedBeforeTheConversionCheckDecidesToHoldBack) {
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

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};

  // Act

  // The conversion check's own fetch is still in flight when extraction
  // resolves, so there is nothing pending yet for it to resume.
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);

  // Assert

  // The conversion check's own fetch resolves afterward, finds its campaign
  // already resolved, and converts immediately rather than holding back for
  // a trigger that will never come.
  base::test::TestFuture<ConversionInfo> did_convert_ad_test_future;
  EXPECT_CALL(conversions_observer_mock_, OnDidConvertAd)
      .WillOnce(
          [&did_convert_ad_test_future](const ConversionInfo& conversion) {
            did_convert_ad_test_future.SetValue(conversion);
          });
  EXPECT_THAT(
      did_convert_ad_test_future.Take(),
      ::testing::FieldsAre(ad.type, ad.creative_instance_id, ad.creative_set_id,
                           ad.campaign_id, ad.advertiser_id, ad.segment,
                           ConversionActionType::kViewThrough,
                           ExtractedOrderInfo{.id = "order-id"}));
}

TEST_F(BraveAdsConversionsTest,
       ConvertsACampaignNotRequiringExtractionFromASupersededNavigation) {
  // Arrange

  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  test::BuildAndSaveCampaignConversion(ad.campaign_id,
                                       test::kMatchingUrlPattern,
                                       /*observation_window=*/base::Days(3));
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  // Act

  // A second, unrelated navigation supersedes the first before the first
  // navigation's own campaign conversion/ad event fetch resolves.
  base::RunLoop run_loop;
  VerifyOnDidConvertAdExpectation(ad, ConversionActionType::kViewThrough,
                                  run_loop.QuitClosure());
  GetConversions().MaybeConvert(test::kTabId, {GURL("https://foo.com/bar")});
  GetConversions().MaybeConvert(test::kTabId, {GURL("https://unrelated.com")});

  // Assert

  // The first navigation's own eligible conversion, not requiring order
  // extraction, still completes even though its own determination was
  // superseded before it resolved.
  run_loop.Run();
}

TEST_F(BraveAdsConversionsTest,
       ConvertsACampaignRequiringExtractionFromASupersededNavigation) {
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

  // Act

  // A second, unrelated navigation supersedes the first before the first
  // navigation's own campaign conversion/ad event fetch resolves.
  base::test::TestFuture<ConversionInfo> did_convert_ad_test_future;
  EXPECT_CALL(conversions_observer_mock_, OnDidConvertAd)
      .WillOnce(
          [&did_convert_ad_test_future](const ConversionInfo& conversion) {
            did_convert_ad_test_future.SetValue(conversion);
          });
  GetConversions().MaybeConvert(test::kTabId, {GURL("https://foo.com/bar")});
  GetConversions().MaybeConvert(test::kTabId, {GURL("https://unrelated.com")});

  // Assert

  // The first navigation's own eligible conversion still completes with no
  // order, since no live page is left to extract one from, rather than
  // waiting forever for a trigger that will never come.
  EXPECT_THAT(did_convert_ad_test_future.Take(),
              ::testing::FieldsAre(
                  ad.type, ad.creative_instance_id, ad.creative_set_id,
                  ad.campaign_id, ad.advertiser_id, ad.segment,
                  ConversionActionType::kViewThrough, ExtractedOrderInfo()));
}

TEST_F(BraveAdsConversionsTest,
       DoesNotCheckForConversionsOnRestoredTabOrderExtraction) {
  // Arrange
  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion =
      test::BuildCampaignConversion(ad.campaign_id, test::kMatchingUrlPattern,
                                    /*observation_window=*/base::Days(3));
  campaign_conversion.should_extract_id = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kClicked});

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};

  // `TabManager` creates the tab but never notifies `Conversions` for a
  // restored tab, unlike a genuine new navigation.
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/true,
                                          /*is_visible=*/true);

  // Act
  VerifyOnDidNotConvertAdExpectation();
  base::test::TestFuture<OrderIdExtractionRequestInfo,
                         OrderValueExtractionRequestInfo>
      order_extraction_patterns_test_future;
  GetConversions().MaybeGetOrderPatterns(
      test::kTabId, redirect_chain.back(), /*detected_language=*/std::nullopt,
      order_extraction_patterns_test_future.GetCallback());
  const auto [order_id_extraction_request, _] =
      order_extraction_patterns_test_future.Take();
  // No resource is loaded, so there is nothing usable to ask the renderer to
  // extract, which this test's own subject does not depend on.
  ASSERT_FALSE(order_id_extraction_request.should_extract);

  // Assert

  // Resolving extraction must not retroactively trigger the conversion
  // check that only a genuine navigation notification starts.
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));
}

TEST_F(
    BraveAdsConversionsTest,
    UsesTheCheckoutPagesOrderValueWhenTheThankYouPagesOwnExtractionFindsNothing) {
  // Arrange

  test::MockTokenGenerator(/*count=*/1);

  const AdInfo ad = test::BuildAd(mojom::AdType::kNotificationAd,
                                  /*use_random_uuids=*/true);
  CampaignConversionInfo campaign_conversion = test::BuildCampaignConversion(
      ad.campaign_id, /*thank_you_url_pattern=*/"https://foo.com/thank-you",
      /*observation_window=*/base::Days(3));
  campaign_conversion.checkout_url_pattern = "https://foo.com/checkout";
  campaign_conversion.should_extract_value = true;
  database::SaveCampaignConversions({campaign_conversion});
  test::RecordAdEvents(ad, {mojom::ConfirmationType::kServedImpression,
                            mojom::ConfirmationType::kViewedImpression});

  const GURL checkout_url("https://foo.com/checkout");
  const GURL thank_you_url("https://foo.com/thank-you");

  // The user reaches the checkout page first, where the order value
  // extracts successfully.
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, {checkout_url},
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, checkout_url, /*id_extraction_campaign_ids=*/{},
      /*value_extraction_campaign_ids=*/{ad.campaign_id},
      /*id_requested=*/false, /*id=*/std::nullopt, /*value_requested=*/true,
      /*value=*/"49.99", /*currency=*/"USD");

  // The user then reaches the thank you page; the conversion URL pattern
  // matches, so the check holds back pending this page's own extraction.
  VerifyOnDidNotConvertAdExpectation();
  ads_client_notifier_.NotifyTabDidChange(test::kTabId, {thank_you_url},
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  ASSERT_TRUE(base::test::RunUntil([this] { return !HasPendingTasks(); }));

  // Act

  // The thank you page's own extraction finds nothing.
  base::test::TestFuture<ConversionInfo> did_convert_ad_test_future;
  EXPECT_CALL(conversions_observer_mock_, OnDidConvertAd)
      .WillOnce(
          [&did_convert_ad_test_future](const ConversionInfo& conversion) {
            did_convert_ad_test_future.SetValue(conversion);
          });
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, thank_you_url, /*id_extraction_campaign_ids=*/{},
      /*value_extraction_campaign_ids=*/{ad.campaign_id},
      /*id_requested=*/false, /*id=*/std::nullopt, /*value_requested=*/true,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);

  // Assert

  // The conversion still attaches the checkout page's own order value, since
  // a missing field on the thank you page does not clear what the checkout
  // page already resolved.
  EXPECT_THAT(
      did_convert_ad_test_future.Take(),
      ::testing::FieldsAre(
          ad.type, ad.creative_instance_id, ad.creative_set_id, ad.campaign_id,
          ad.advertiser_id, ad.segment, ConversionActionType::kViewThrough,
          ExtractedOrderInfo{.value = "49.99", .currency = "USD"}));
}

TEST_F(BraveAdsConversionsTest,
       RetainsExtractedOrdersForAllCampaignsAndTabsAfterConversion) {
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
                              mojom::ConfirmationType::kClicked});

  // `ad_2` never gets a campaign conversion or a matching ad event, so it
  // never converts; its extracted order exists purely to prove
  // `ad_1`'s conversion leaves another campaign's cache entry alone.
  const AdInfo ad_2 = test::BuildAd(mojom::AdType::kNotificationAd,
                                    /*use_random_uuids=*/true);

  const std::vector<GURL> redirect_chain = {GURL("https://foo.com/bar")};

  // A different, non-matching URL, so the other tab's own conversion check
  // never finds `ad_1`'s campaign eligible; its extracted order exists purely
  // to prove `ad_1`'s conversion on the first tab leaves the same campaign's
  // entry on another tab alone.
  const std::vector<GURL> other_tab_redirect_chain = {
      GURL("https://unrelated.com/page")};

  // Act
  base::RunLoop run_loop;
  EXPECT_CALL(conversions_observer_mock_,
              OnDidConvertAd(::testing::FieldsAre(
                  ad_1.type, ad_1.creative_instance_id, ad_1.creative_set_id,
                  ad_1.campaign_id, ad_1.advertiser_id, ad_1.segment,
                  ConversionActionType::kClickThrough,
                  ExtractedOrderInfo{.id = "order-id-ad-1-tab-1"})))
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));

  ads_client_notifier_.NotifyTabDidChange(test::kTabId, redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/true);
  ads_client_notifier_.NotifyTabDidChange(test::kAnotherTabId,
                                          other_tab_redirect_chain,
                                          /*is_new_navigation=*/true,
                                          /*is_restoring=*/false,
                                          /*is_visible=*/false);

  // All three extracted orders coexist, written before either tab's own
  // asynchronous conversion check has resolved.
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad_1.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id-ad-1-tab-1", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kTabId, redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad_2.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id-ad-2-tab-1", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      test::kAnotherTabId, other_tab_redirect_chain.back(),
      /*id_extraction_campaign_ids=*/{ad_1.campaign_id},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"order-id-ad-1-tab-2", /*value_requested=*/false,
      /*value=*/std::nullopt, /*currency=*/std::nullopt);

  // `ad_1`'s own conversion check resolves once its extraction is already
  // cached, so it converts immediately rather than waiting further.
  run_loop.Run();

  // Assert

  // `ad_1`'s own cache entry on the converted tab is retained, so a
  // duplicate conversion would carry the same order details.
  std::optional<TabInfo> tab_1 =
      TabManager::GetInstance().MaybeGetForId(test::kTabId);
  ASSERT_TRUE(tab_1);
  const ExtractedOrderInfo* const ad_1_extracted_order = base::FindOrNull(
      tab_1->extracted_orders_by_campaign_id, ad_1.campaign_id);
  ASSERT_TRUE(ad_1_extracted_order);
  EXPECT_EQ("order-id-ad-1-tab-1", ad_1_extracted_order->id);

  // `ad_2`'s own cache entry on the same tab is retained.
  const ExtractedOrderInfo* const ad_2_extracted_order = base::FindOrNull(
      tab_1->extracted_orders_by_campaign_id, ad_2.campaign_id);
  ASSERT_TRUE(ad_2_extracted_order);
  EXPECT_EQ("order-id-ad-2-tab-1", ad_2_extracted_order->id);

  // `ad_1`'s own cache entry on the other tab is retained.
  std::optional<TabInfo> tab_2 =
      TabManager::GetInstance().MaybeGetForId(test::kAnotherTabId);
  ASSERT_TRUE(tab_2);
  const ExtractedOrderInfo* const ad_1_tab_2_extracted_order = base::FindOrNull(
      tab_2->extracted_orders_by_campaign_id, ad_1.campaign_id);
  ASSERT_TRUE(ad_1_tab_2_extracted_order);
  EXPECT_EQ("order-id-ad-1-tab-2", ad_1_tab_2_extracted_order->id);
}

}  // namespace brave_ads
