/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/new_user_features/new_user_features_manager.h"

#include "base/feature_list.h"
#include "base/metrics/field_trial_params.h"
#include "base/test/scoped_feature_list.h"
#include "brave/components/new_user_features/pref_names.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace new_user_features {

namespace {

BASE_FEATURE(kTestNewUserFeature, base::FEATURE_DISABLED_BY_DEFAULT);
const base::FeatureParam<bool> kTestNewUserFeatureNewUserOnly{
    &kTestNewUserFeature, "new_user_only", false};

}  // namespace

class NewUserFeaturesManagerTest : public testing::Test {
 protected:
  void SetUp() override {
    prefs::RegisterLocalStatePrefs(local_state_.registry());
  }

  void SetEnabledAtFirstRun() {
    NewUserFeaturesManager::SetEnabledAtFirstRunForTesting(&local_state_,
                                                           kTestNewUserFeature);
  }

  bool IsFeatureEnabled(const base::FeatureParam<bool>* new_user_only_param) {
    return NewUserFeaturesManager::IsFeatureEnabled(
        &local_state_, kTestNewUserFeature, new_user_only_param);
  }

  TestingPrefServiceSimple local_state_;
  base::test::ScopedFeatureList feature_list_;
};

TEST_F(NewUserFeaturesManagerTest, DisabledFeature) {
  EXPECT_FALSE(IsFeatureEnabled(&kTestNewUserFeatureNewUserOnly));
  EXPECT_FALSE(IsFeatureEnabled(nullptr));
}

TEST_F(NewUserFeaturesManagerTest, EnabledAtFirstRunOverridesDisabledFeature) {
  SetEnabledAtFirstRun();
  EXPECT_TRUE(IsFeatureEnabled(&kTestNewUserFeatureNewUserOnly));
  EXPECT_TRUE(IsFeatureEnabled(nullptr));
}

TEST_F(NewUserFeaturesManagerTest, EnabledFeatureWithNewUserOnlyParamFalse) {
  feature_list_.InitAndEnableFeatureWithParameters(
      kTestNewUserFeature, {{kTestNewUserFeatureNewUserOnly.name, "false"}});
  EXPECT_TRUE(IsFeatureEnabled(&kTestNewUserFeatureNewUserOnly));
}

TEST_F(NewUserFeaturesManagerTest, EnabledFeatureWithNewUserOnlyParamTrue) {
  feature_list_.InitAndEnableFeatureWithParameters(
      kTestNewUserFeature, {{kTestNewUserFeatureNewUserOnly.name, "true"}});
  EXPECT_FALSE(IsFeatureEnabled(&kTestNewUserFeatureNewUserOnly));

  SetEnabledAtFirstRun();
  EXPECT_TRUE(IsFeatureEnabled(&kTestNewUserFeatureNewUserOnly));
}

TEST_F(NewUserFeaturesManagerTest, EnabledFeatureWithoutNewUserOnlyParam) {
  feature_list_.InitAndEnableFeature(kTestNewUserFeature);
  EXPECT_FALSE(IsFeatureEnabled(nullptr));

  SetEnabledAtFirstRun();
  EXPECT_TRUE(IsFeatureEnabled(nullptr));
}

}  // namespace new_user_features
