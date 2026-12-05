// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_shields/content/browser/ad_block_popup_navigation_throttle.h"

#include <memory>

#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/testing_pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/mock_navigation_handle.h"
#include "content/public/test/mock_navigation_throttle_registry.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/web_contents_tester.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace brave_shields {

class AdBlockPopupNavigationThrottleTest
    : public ChromeRenderViewHostTestHarness {
 public:
  AdBlockPopupNavigationThrottleTest()
      : ChromeRenderViewHostTestHarness(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();

    RegisterPrefsForAdBlockService(local_state_.registry());
    ASSERT_TRUE(profile_dir_.CreateUniqueTempDir());
    ad_block_service_ = std::make_unique<AdBlockService>(
        &local_state_, "en", nullptr,
        base::SingleThreadTaskRunner::GetCurrentDefault(), base::DoNothing(),
        profile_dir_.GetPath());

    HostContentSettingsMap::RegisterProfilePrefs(profile_prefs_.registry());
    host_content_settings_map_ = new HostContentSettingsMap(
        &profile_prefs_, false /* is_off_the_record */,
        false /* store_last_modified */, false /* restore_session */,
        false /* should_record_metrics */);
    settings_service_ = std::make_unique<BraveShieldsSettingsService>(
        *host_content_settings_map_, /*local_state=*/nullptr, &profile_prefs_);

    NavigateAndCommit(GURL("https://a.test/"));
    popup_ = CreateTestWebContents();
  }

  void TearDown() override {
    popup_.reset();
    settings_service_.reset();
    host_content_settings_map_->ShutdownOnUIThread();
    host_content_settings_map_.reset();
    ad_block_service_.reset();
    ChromeRenderViewHostTestHarness::TearDown();
  }

  // Makes `popup_` a window that the harness's page opened.
  void OpenPopup(WindowOpenDisposition disposition =
                     WindowOpenDisposition::kNewForegroundTab) {
    content::WebContentsTester::For(popup_.get())
        ->SetOriginalWindowOpenDisposition(disposition);
    AdBlockPopupNavigationThrottle::OnWindowOpened(popup_.get(), main_rfh());
  }

  void CommitInPopup(const GURL& url) {
    content::NavigationSimulator::NavigateAndCommitFromBrowser(popup_.get(),
                                                               url);
  }

  // Whether a navigation that `popup_` starts gets a throttle.
  bool AddsThrottle() {
    content::MockNavigationHandle handle(popup_.get());
    content::MockNavigationThrottleRegistry registry(
        &handle,
        content::MockNavigationThrottleRegistry::RegistrationMode::kHold);
    AdBlockPopupNavigationThrottle::MaybeCreateAndAdd(
        registry, ad_block_service_.get(), settings_service_.get(), nullptr);
    return registry.ContainsHeldThrottle("AdBlockPopupNavigationThrottle");
  }

 private:
  TestingPrefServiceSimple local_state_;
  sync_preferences::TestingPrefServiceSyncable profile_prefs_;
  base::ScopedTempDir profile_dir_;
  std::unique_ptr<AdBlockService> ad_block_service_;
  scoped_refptr<HostContentSettingsMap> host_content_settings_map_;
  std::unique_ptr<BraveShieldsSettingsService> settings_service_;
  std::unique_ptr<content::WebContents> popup_;
};

TEST_F(AdBlockPopupNavigationThrottleTest, CheckedWithinLifetime) {
  OpenPopup();
  EXPECT_TRUE(AddsThrottle());

  CommitInPopup(GURL("https://c.test/"));
  task_environment()->FastForwardBy(base::Seconds(10));
  EXPECT_TRUE(AddsThrottle());
}

TEST_F(AdBlockPopupNavigationThrottleTest, NotCheckedAfterLifetime) {
  OpenPopup();
  CommitInPopup(GURL("https://c.test/"));
  task_environment()->FastForwardBy(base::Seconds(11));
  EXPECT_FALSE(AddsThrottle());
}

// A window that goes 10 s without a page load is never checked again, even
// after it loads another page, like uBO.
TEST_F(AdBlockPopupNavigationThrottleTest, ExpiredWindowIsNotCheckedAgain) {
  OpenPopup();
  CommitInPopup(GURL("https://c.test/"));
  task_environment()->FastForwardBy(base::Seconds(11));
  ASSERT_FALSE(AddsThrottle());

  CommitInPopup(GURL("https://d.test/"));
  EXPECT_FALSE(AddsThrottle());

  // Nor after a page opens a URL in it.
  OpenPopup();
  EXPECT_FALSE(AddsThrottle());
}

TEST_F(AdBlockPopupNavigationThrottleTest, NotOpenedByAPage) {
  EXPECT_FALSE(AddsThrottle());

  CommitInPopup(GURL("https://c.test/"));
  EXPECT_FALSE(AddsThrottle());
}

// A middle-click or modifier-click tab has no original disposition.
TEST_F(AdBlockPopupNavigationThrottleTest, NoOriginalDisposition) {
  OpenPopup(WindowOpenDisposition::kUnknown);
  EXPECT_FALSE(AddsThrottle());
}

}  // namespace brave_shields
