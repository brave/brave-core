/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions_test_base.h"

#include <algorithm>
#include <utility>

#include "base/test/gmock_callback_support.h"
#include "base/test/test_future.h"
#include "brave/components/brave_ads/core/internal/ads_core/ads_core_util.h"
#include "brave/components/brave_ads/core/internal/common/test/test_base.h"
#include "brave/components/brave_ads/core/internal/tabs/extracted_order_info.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_builder.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_events_database_table_test_util.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/test/ad_event_test_util.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversion/conversion_info.h"  // IWYU pragma: keep
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/ad_units/ad_info.h"

namespace brave_ads::test {

BraveAdsConversionsTestBase::BraveAdsConversionsTestBase() = default;

BraveAdsConversionsTestBase::~BraveAdsConversionsTestBase() = default;

Conversions& BraveAdsConversionsTestBase::GetConversions() {
  return GetAdHandler().GetConversionsForTesting();
}

void BraveAdsConversionsTestBase::SetUp() {
  TestBase::SetUp();

  GetConversions().AddObserver(&conversions_observer_mock_);
}

void BraveAdsConversionsTestBase::TearDown() {
  GetConversions().RemoveObserver(&conversions_observer_mock_);

  TestBase::TearDown();
}

void BraveAdsConversionsTestBase::VerifyOnDidConvertAdExpectation(
    const AdInfo& ad,
    ConversionActionType action_type,
    base::OnceClosure did_convert_ad_closure) {
  EXPECT_CALL(
      conversions_observer_mock_,
      OnDidConvertAd(/*conversion=*/::testing::FieldsAre(
          ad.type, ad.creative_instance_id, ad.creative_set_id, ad.campaign_id,
          ad.advertiser_id, ad.segment, action_type, ExtractedOrderInfo())))
      .WillOnce(base::test::RunOnceClosure(std::move(did_convert_ad_closure)));
}

void BraveAdsConversionsTestBase::VerifyOnDidNotConvertAdExpectation() {
  EXPECT_CALL(conversions_observer_mock_, OnDidConvertAd).Times(0);
}

void BraveAdsConversionsTestBase::VerifyConversionAdEventOrderFlagsExpectation(
    base::optional_ref<const std::string> campaign_id,
    bool has_order_id,
    bool has_order_value) {
  base::test::TestFuture<bool, AdEventList> get_all_test_future;
  test::GetAll(get_all_test_future.GetCallback<bool, const AdEventList&>());
  const auto [success, ad_events] = get_all_test_future.Take();
  ASSERT_TRUE(success);

  const auto iter = std::ranges::find_if(
      ad_events, [&campaign_id](const AdEventInfo& ad_event) {
        return ad_event.confirmation_type ==
                   mojom::ConfirmationType::kConversion &&
               (!campaign_id || ad_event.campaign_id == *campaign_id);
      });
  ASSERT_NE(ad_events.cend(), iter);
  EXPECT_EQ(has_order_id, iter->has_order_id);
  EXPECT_EQ(has_order_value, iter->has_order_value);
}

}  // namespace brave_ads::test
