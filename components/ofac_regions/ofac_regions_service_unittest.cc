// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ofac_regions/ofac_regions_service.h"

#include "base/test/bind.h"
#include "base/values.h"
#include "brave/components/ofac_regions/pref_names.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ofac_regions {

class OfacRegionsServiceTest : public testing::Test {
 public:
  void SetUp() override {
    OfacRegionsService::RegisterLocalStatePrefs(local_state_.registry());
    service()->ResetForTesting();
  }

  void TearDown() override { service()->ResetForTesting(); }

 protected:
  OfacRegionsService* service() { return OfacRegionsService::GetInstance(); }

  TestingPrefServiceSimple local_state_;
};

TEST_F(OfacRegionsServiceTest, FallsBackToCompiledInListWhenUninitialized) {
  EXPECT_TRUE(service()->IsCountryCodeSanctioned("RU"));
  EXPECT_TRUE(service()->IsCountryCodeSanctioned("ru"));
  EXPECT_TRUE(service()->IsCountryCodeSanctioned("RUS"));
  EXPECT_TRUE(service()->IsCountryCodeSanctioned("643"));
  EXPECT_FALSE(service()->IsCountryCodeSanctioned("US"));
}

TEST_F(OfacRegionsServiceTest, UsesCompiledInListWhenPrefIsUnset) {
  service()->Initialize(&local_state_);

  EXPECT_TRUE(service()->IsCountryCodeSanctioned("CU"));
  EXPECT_FALSE(service()->IsCountryCodeSanctioned("CA"));
}

TEST_F(OfacRegionsServiceTest, LoadsPersistedListFromLocalState) {
  local_state_.SetList(prefs::kSanctionedCountries,
                       base::ListValue().Append("zz").Append("999"));

  service()->Initialize(&local_state_);

  EXPECT_TRUE(service()->IsCountryCodeSanctioned("ZZ"));
  EXPECT_TRUE(service()->IsCountryCodeSanctioned("999"));
  EXPECT_FALSE(service()->IsCountryCodeSanctioned("RU"));
}

TEST_F(OfacRegionsServiceTest, FallsBackToCompiledInListWhenPersistedListEmpty) {
  local_state_.SetList(prefs::kSanctionedCountries, base::ListValue());

  service()->Initialize(&local_state_);

  EXPECT_TRUE(service()->IsCountryCodeSanctioned("RU"));
}

TEST_F(OfacRegionsServiceTest, UpdateFromJsonReplacesPersistsAndNotifies) {
  service()->Initialize(&local_state_);

  int notification_count = 0;
  auto subscription = service()->AddOnRegionsUpdatedCallback(
      base::BindLambdaForTesting([&]() { ++notification_count; }));

  ASSERT_TRUE(service()->UpdateFromJson(
      R"json({"version": 1, "countries": ["kp", "PRK", "408"]})json"));

  EXPECT_EQ(notification_count, 1);
  EXPECT_TRUE(service()->IsCountryCodeSanctioned("KP"));
  EXPECT_TRUE(service()->IsCountryCodeSanctioned("PRK"));
  EXPECT_TRUE(service()->IsCountryCodeSanctioned("408"));
  EXPECT_FALSE(service()->IsCountryCodeSanctioned("RU"));

  const base::ListValue& stored =
      local_state_.GetList(prefs::kSanctionedCountries);
  EXPECT_EQ(stored.size(), 3u);

  ASSERT_TRUE(service()->UpdateFromJson(
      R"json({"version": 1, "countries": ["KP", "PRK", "408"]})json"));
  EXPECT_EQ(notification_count, 1);
}

TEST_F(OfacRegionsServiceTest, InvalidJsonPreservesExistingState) {
  service()->Initialize(&local_state_);
  ASSERT_TRUE(service()->UpdateFromJson(
      R"json({"version": 1, "countries": ["IR"]})json"));

  int notification_count = 0;
  auto subscription = service()->AddOnRegionsUpdatedCallback(
      base::BindLambdaForTesting([&]() { ++notification_count; }));

  EXPECT_FALSE(service()->UpdateFromJson("{invalid}"));
  EXPECT_FALSE(
      service()->UpdateFromJson(R"json({"version": 1, "countries": []})json"));

  EXPECT_EQ(notification_count, 0);
  EXPECT_TRUE(service()->IsCountryCodeSanctioned("IR"));
  EXPECT_FALSE(service()->IsCountryCodeSanctioned("RU"));
}

}  // namespace ofac_regions
