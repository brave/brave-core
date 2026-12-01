/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <components/sync/service/sync_prefs_unittest.cc>

namespace syncer {
namespace {

TEST_F(SyncPrefsTest, AIChatPrefName) {
  EXPECT_STREQ(
      SyncPrefs::GetPrefNameForTypeForTesting(UserSelectableType::kAIChat),
      prefs::internal::kSyncAIChat);
}

TEST_F(SyncPrefsTest, BraveNewsPrefName) {
  EXPECT_STREQ(
      SyncPrefs::GetPrefNameForTypeForTesting(UserSelectableType::kBraveNews),
      prefs::internal::kSyncBraveNews);
}

TEST_F(SyncPrefsTest, BraveNewsIsNotSelectedByDefault) {
  EXPECT_FALSE(pref_service_.GetBoolean(prefs::internal::kSyncBraveNews));
}

}  // namespace
}  // namespace syncer
