/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/safe_browsing/download_protection/download_protection_delegate_android.h"

#include "base/files/file_path.h"
#include "chrome/test/base/testing_profile.h"
#include "components/prefs/pref_service.h"
#include "components/safe_browsing/core/common/safe_browsing_prefs.h"
#include "content/public/browser/file_system_access_write_item.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace safe_browsing {

TEST(BraveDownloadProtectionDelegateAndroidTest, ApkCheckOff) {
  content::BrowserTaskEnvironment task_environment;
  TestingProfile profile;
  profile.GetPrefs()->SetBoolean(prefs::kSafeBrowsingEnabled, true);

  content::FileSystemAccessWriteItem item;
  item.target_file_path = base::FilePath(FILE_PATH_LITERAL("app.apk"));
  item.browser_context = &profile;

  DownloadProtectionDelegateAndroid delegate;
  delegate.SetNextShouldSampleForTesting(true);
  EXPECT_FALSE(delegate.MayCheckFileSystemAccessWrite(&item));
}

}  // namespace safe_browsing
