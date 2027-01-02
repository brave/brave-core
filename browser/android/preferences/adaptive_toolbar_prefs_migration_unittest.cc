/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/android/shared_preferences/shared_preferences_manager.h"
#include "base/files/file_path.h"
#include "base/files/scoped_temp_dir.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/task_environment.h"
#include "chrome/browser/android/preferences/browser_prefs_android.h"
#include "chrome/browser/android/preferences/pref_names.h"
#include "chrome/browser/preferences/android/chrome_shared_preferences.h"
#include "chrome/common/chrome_constants.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace android {
namespace {

// AdaptiveToolbarButtonVariant::kAuto, as in browser_prefs_android.cc.
constexpr int kAdaptiveToolbarButtonVariantAuto = 5;

constexpr char kEnabledKey[] = "Chrome.AdaptiveToolbarCustomization.Enabled";
constexpr char kSettingKey[] = "Chrome.AdaptiveToolbarCustomization.Settings";

class AdaptiveToolbarPrefsMigrationTest : public testing::Test {
 protected:
  void SetUp() override {
    RegisterUserProfilePrefs(prefs_.registry());
    ASSERT_TRUE(user_data_dir_.CreateUniqueTempDir());
    initial_profile_path_ =
        user_data_dir_.GetPath().AppendASCII(chrome::kInitialProfile);
    ClearSharedPreferences();
  }

  void TearDown() override {
    // Runs the migrator's write reply, which clears the migrated keys.
    base::RunLoop run_loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, run_loop.QuitClosure());
    run_loop.Run();
    ClearSharedPreferences();
  }

  void ClearSharedPreferences() {
    shared_prefs_.RemoveKey(kEnabledKey);
    shared_prefs_.RemoveKey(kSettingKey);
  }

  base::test::TaskEnvironment task_environment_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  base::ScopedTempDir user_data_dir_;
  base::FilePath initial_profile_path_;
  base::android::SharedPreferencesManager shared_prefs_ =
      shared_preferences::GetChromeSharedPreferences();
};

// BraveAdaptiveToolbarPrefs answers with Brave's defaults (shortcut off; New
// tab, or Share on tablets) while the prefs hold no user value, so a stored
// value equal to upstream's registered default is still a user choice and has
// to be migrated.
TEST_F(AdaptiveToolbarPrefsMigrationTest, MigratesUpstreamDefaultValues) {
  ASSERT_TRUE(prefs_.GetBoolean(prefs::kAdaptiveToolbarCustomizationEnabled));
  ASSERT_EQ(kAdaptiveToolbarButtonVariantAuto,
            prefs_.GetInteger(prefs::kAdaptiveToolbarCustomizationSetting));
  shared_prefs_.WriteBoolean(kEnabledKey, true);
  shared_prefs_.WriteInt(kSettingKey, kAdaptiveToolbarButtonVariantAuto);

  MigrateSharedPreferencesToProfilePrefs(&prefs_, initial_profile_path_);

  EXPECT_TRUE(
      prefs_.GetUserPrefValue(prefs::kAdaptiveToolbarCustomizationEnabled));
  EXPECT_TRUE(prefs_.GetBoolean(prefs::kAdaptiveToolbarCustomizationEnabled));
  EXPECT_TRUE(
      prefs_.GetUserPrefValue(prefs::kAdaptiveToolbarCustomizationSetting));
  EXPECT_EQ(kAdaptiveToolbarButtonVariantAuto,
            prefs_.GetInteger(prefs::kAdaptiveToolbarCustomizationSetting));
}

}  // namespace
}  // namespace android
