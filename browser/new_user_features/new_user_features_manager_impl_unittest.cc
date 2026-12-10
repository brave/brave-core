/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/new_user_features/new_user_features_manager_impl.h"

#include "base/test/scoped_feature_list.h"
#include "brave/browser/new_user_features/features.h"
#include "brave/components/new_user_features/pref_names.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace new_user_features {

using features::kNewUserFeaturesTest;
using features::kNewUserFeaturesTestNewUserOnly;

class NewUserFeaturesManagerImplTest : public testing::Test {
 protected:
  void SetUp() override {
    prefs::RegisterLocalStatePrefs(local_state_.registry());
  }

  const base::DictValue& GetEnabledAtFirstRun() {
    return local_state_.GetDict(prefs::kEnabledAtFirstRun);
  }

  TestingPrefServiceSimple local_state_;
  base::test::ScopedFeatureList feature_list_;
};

TEST_F(NewUserFeaturesManagerImplTest, UnknownFeatureName) {
  NewUserFeaturesManagerImpl manager(local_state_, /*is_first_run=*/true);
  EXPECT_FALSE(manager.IsFeatureEnabled("UnknownFeature"));
}

TEST_F(NewUserFeaturesManagerImplTest, RecordsFeatureAtFirstRun) {
  feature_list_.InitAndEnableFeatureWithParameters(
      kNewUserFeaturesTest, {{kNewUserFeaturesTestNewUserOnly.name, "true"}});
  NewUserFeaturesManagerImpl manager(local_state_, /*is_first_run=*/true);

  EXPECT_EQ(GetEnabledAtFirstRun().FindBool(kNewUserFeaturesTest.name), true);
  EXPECT_TRUE(manager.IsFeatureEnabled(kNewUserFeaturesTest.name));
  EXPECT_TRUE(manager.IsFeatureEnabled(kNewUserFeaturesTest));
}

TEST_F(NewUserFeaturesManagerImplTest, StaysEnabledAfterFeatureDisabled) {
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        kNewUserFeaturesTest, {{kNewUserFeaturesTestNewUserOnly.name, "true"}});
    NewUserFeaturesManagerImpl manager(local_state_, /*is_first_run=*/true);
  }

  feature_list_.InitAndDisableFeature(kNewUserFeaturesTest);
  NewUserFeaturesManagerImpl manager(local_state_, /*is_first_run=*/false);
  EXPECT_TRUE(manager.IsFeatureEnabled(kNewUserFeaturesTest));
}

TEST_F(NewUserFeaturesManagerImplTest, NotRecordedWhenNotFirstRun) {
  feature_list_.InitAndEnableFeatureWithParameters(
      kNewUserFeaturesTest, {{kNewUserFeaturesTestNewUserOnly.name, "true"}});
  NewUserFeaturesManagerImpl manager(local_state_, /*is_first_run=*/false);

  EXPECT_TRUE(GetEnabledAtFirstRun().empty());
  EXPECT_FALSE(manager.IsFeatureEnabled(kNewUserFeaturesTest.name));
  EXPECT_FALSE(manager.IsFeatureEnabled(kNewUserFeaturesTest));
}

TEST_F(NewUserFeaturesManagerImplTest, NotRecordedWhenNewUserOnlyParamFalse) {
  feature_list_.InitAndEnableFeatureWithParameters(
      kNewUserFeaturesTest, {{kNewUserFeaturesTestNewUserOnly.name, "false"}});
  NewUserFeaturesManagerImpl manager(local_state_, /*is_first_run=*/true);

  EXPECT_TRUE(GetEnabledAtFirstRun().empty());
  // Enabled for everyone, regardless of first run.
  EXPECT_TRUE(manager.IsFeatureEnabled(kNewUserFeaturesTest.name));
}

TEST_F(NewUserFeaturesManagerImplTest, NotRecordedWhenFeatureDisabled) {
  feature_list_.InitAndDisableFeature(kNewUserFeaturesTest);
  NewUserFeaturesManagerImpl manager(local_state_, /*is_first_run=*/true);

  EXPECT_TRUE(GetEnabledAtFirstRun().empty());
  EXPECT_FALSE(manager.IsFeatureEnabled(kNewUserFeaturesTest.name));
}

}  // namespace new_user_features
