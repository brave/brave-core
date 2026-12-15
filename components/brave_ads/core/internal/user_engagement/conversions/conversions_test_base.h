/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSIONS_TEST_BASE_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSIONS_TEST_BASE_H_

#include "base/functional/callback.h"
#include "base/types/optional_ref.h"
#include "brave/components/brave_ads/core/internal/common/test/test_base.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/actions/conversion_action_types.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/test/conversions_observer_mock.h"

namespace brave_ads {

class Conversions;
struct AdInfo;
namespace test {

class BraveAdsConversionsTestBase : public TestBase {
 public:
  BraveAdsConversionsTestBase(const BraveAdsConversionsTestBase&) = delete;
  BraveAdsConversionsTestBase& operator=(const BraveAdsConversionsTestBase&) =
      delete;

  ~BraveAdsConversionsTestBase() override;

  // TestBase:
  void SetUp() override;
  void TearDown() override;

 protected:
  BraveAdsConversionsTestBase();

  // Tests share the real `AdHandler`'s own `Conversions` instance, since it
  // observes the same `TabManager` singleton as this fixture's test
  // notifications -- a second, standalone instance would also react to
  // them and race the real one.
  Conversions& GetConversions();

  void VerifyOnDidConvertAdExpectation(
      const AdInfo& ad,
      ConversionActionType action_type,
      base::OnceClosure did_convert_ad_closure);

  void VerifyOnDidNotConvertAdExpectation();

  // Finds the recorded conversion ad event, the one for `campaign_id` if
  // given, and asserts it carries the given order flags.
  void VerifyConversionAdEventOrderFlagsExpectation(
      base::optional_ref<const std::string> campaign_id,
      bool has_order_id,
      bool has_order_value);

  ConversionsObserverMock conversions_observer_mock_;
};

}  // namespace test

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSIONS_TEST_BASE_H_
