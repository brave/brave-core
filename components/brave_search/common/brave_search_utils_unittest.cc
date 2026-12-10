/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_search/common/brave_search_utils.h"

#include "base/test/scoped_feature_list.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_search/common/features.h"
#include "brave/components/brave_search/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/new_user_features/new_user_features_manager.h"
#include "brave/components/new_user_features/pref_names.h"
#endif

namespace brave_search {

class BraveSearchUtilsUnitTest : public testing::Test {
 public:
  BraveSearchUtilsUnitTest() {
#if BUILDFLAG(ENABLE_AI_CHAT)
    // Pin off so newtab_v1* expectations don't depend on the flag's default.
    // Tests needing it enabled override it via `feature_list_`.
    default_feature_list_.InitAndDisableFeature(
        ai_chat::features::kShowAIChatInputOnNewTabPage);
#endif
  }

 protected:
  void SetUp() override {
    local_state_.registry()->RegisterBooleanPref(
        prefs::kNewTabV1SourceEnabledAtFirstRun, false);
    local_state_.registry()->RegisterStringPref(prefs::kNewTabV1SourceSuffix,
                                                "");
#if BUILDFLAG(ENABLE_AI_CHAT)
    new_user_features::prefs::RegisterLocalStatePrefs(local_state_.registry());
    local_state_.registry()->RegisterStringPref(
        ai_chat::prefs::kNtpInputSourceSuffix, "");
#endif
  }

  TestingPrefServiceSimple local_state_;
#if BUILDFLAG(ENABLE_AI_CHAT)
  // Declared before `feature_list_` so it is destroyed after it.
  base::test::ScopedFeatureList default_feature_list_;
#endif
  base::test::ScopedFeatureList feature_list_;
};

TEST_F(BraveSearchUtilsUnitTest, IsAllowedHost) {
  EXPECT_TRUE(IsAllowedHost(GURL("https://safesearch.brave.com")));
  EXPECT_TRUE(IsAllowedHost(GURL("https://safesearch.bravesoftware.com")));
  EXPECT_TRUE(IsAllowedHost(GURL("https://search-dev-local.brave.com")));
  EXPECT_TRUE(IsAllowedHost(GURL("https://search.brave.com")));
  EXPECT_TRUE(IsAllowedHost(GURL("https://search.brave.software")));
  EXPECT_TRUE(IsAllowedHost(GURL("https://search.bravesoftware.com")));

  // not https
  EXPECT_FALSE(IsAllowedHost(GURL("http://safesearch.brave.com")));
  // not allowed domains
  EXPECT_FALSE(IsAllowedHost(GURL("https://earch.brave.com")));
  EXPECT_FALSE(IsAllowedHost(GURL("https://brave.com")));
  EXPECT_FALSE(IsAllowedHost(GURL("https://a.search.brave.com")));
  EXPECT_FALSE(IsAllowedHost(GURL("https://search.brave.com.au")));
}

TEST_F(BraveSearchUtilsUnitTest, AppendsNewTabSource) {
  const GURL url("https://search.brave.com/search?q=test");
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab",
            OverrideWithNewTabSource(url, &local_state_, false).spec());
}

TEST_F(BraveSearchUtilsUnitTest, AppendsNewTabV1Source) {
  feature_list_.InitAndEnableFeature(features::kSearchNewTabV1Source);
  const GURL url("https://search.brave.com/search?q=test");
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab_v1c",
            OverrideWithNewTabSource(url, &local_state_, true).spec());
  // Once enabled at first run, it stays enabled.
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab_v1c",
            OverrideWithNewTabSource(url, &local_state_, false).spec());
}

TEST_F(BraveSearchUtilsUnitTest, NewTabV1SourceNotEnabledAfterFirstRun) {
  feature_list_.InitAndEnableFeature(features::kSearchNewTabV1Source);
  const GURL url("https://search.brave.com/search?q=test");
  // The feature is only enabled for users who installed while it was enabled.
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab",
            OverrideWithNewTabSource(url, &local_state_, false).spec());
}

TEST_F(BraveSearchUtilsUnitTest, AppendsNewTabV1BSourceForExistingPref) {
  local_state_.SetBoolean(prefs::kNewTabV1SourceEnabledAtFirstRun, true);
  const GURL url("https://search.brave.com/search?q=test");
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab_v1b",
            OverrideWithNewTabSource(url, &local_state_, false).spec());
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab_v1b",
            OverrideWithNewTabSource(url, &local_state_, true).spec());
}

#if BUILDFLAG(ENABLE_AI_CHAT)
TEST_F(BraveSearchUtilsUnitTest, AppendsNewTabV2Source) {
  feature_list_.InitWithFeatures(
      /*enabled_features=*/{ai_chat::features::kShowAIChatInputOnNewTabPage},
      /*disabled_features=*/{});
  const GURL url("https://search.brave.com/search?q=test");
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab_v2b",
            OverrideWithNewTabSource(url, &local_state_, false).spec());
}

TEST_F(BraveSearchUtilsUnitTest, AppendsNewTabV2CSourceAtFirstRun) {
  feature_list_.InitAndEnableFeatureWithParameters(
      ai_chat::features::kShowAIChatInputOnNewTabPage, {{"day_zero", "true"}});
  new_user_features::NewUserFeaturesManager::SetEnabledAtFirstRunForTesting(
      &local_state_, ai_chat::features::kShowAIChatInputOnNewTabPage);
  const GURL url("https://search.brave.com/search?q=test");
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab_v2c",
            OverrideWithNewTabSource(url, &local_state_, true).spec());
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab_v2c",
            OverrideWithNewTabSource(url, &local_state_, false).spec());
}

TEST_F(BraveSearchUtilsUnitTest, NewTabV2SourceNotEnabledForExistingUsers) {
  feature_list_.InitAndEnableFeatureWithParameters(
      ai_chat::features::kShowAIChatInputOnNewTabPage, {{"day_zero", "true"}});
  const GURL url("https://search.brave.com/search?q=test");
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab",
            OverrideWithNewTabSource(url, &local_state_, false).spec());
}

TEST_F(BraveSearchUtilsUnitTest, AppendsNewTabV2BSourceForExistingPref) {
  new_user_features::NewUserFeaturesManager::SetEnabledAtFirstRunForTesting(
      &local_state_, ai_chat::features::kShowAIChatInputOnNewTabPage);
  const GURL url("https://search.brave.com/search?q=test");
  EXPECT_EQ("https://search.brave.com/search?q=test&source=newtab_v2b",
            OverrideWithNewTabSource(url, &local_state_, false).spec());
}
#endif

}  // namespace brave_search
