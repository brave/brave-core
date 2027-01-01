// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_shields/content/browser/ad_block_popup_navigation_throttle.h"

#include <memory>

#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/testing_pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/mock_navigation_handle.h"
#include "content/public/test/mock_navigation_throttle_registry.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "content/public/test/web_contents_tester.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace brave_shields {

namespace {

class TestDelegate : public AdBlockPopupNavigationThrottle::Delegate {
 public:
  void PrepareRetry(const AdBlockPopupOpener&,
                    content::NavigationHandle&) override {}
  void OnPopupBlocked(content::WeakDocumentPtr,
                      content::NavigationHandle&) override {}
};

}  // namespace

class AdBlockPopupNavigationThrottleTest
    : public content::RenderViewHostTestHarness {
 public:
  static constexpr auto kCandidateLifetime =
      AdBlockPopupNavigationThrottle::kCandidateLifetime;

  AdBlockPopupNavigationThrottleTest()
      : content::RenderViewHostTestHarness(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  void SetUp() override {
    content::RenderViewHostTestHarness::SetUp();

    RegisterPrefsForAdBlockService(local_state_.registry());
    ad_block_service_ = std::make_unique<AdBlockService>(
        &local_state_, "en", nullptr,
        base::SingleThreadTaskRunner::GetCurrentDefault(), base::DoNothing(),
        browser_context()->GetPath());

    HostContentSettingsMap::RegisterProfilePrefs(profile_prefs_.registry());
    settings_map_ = base::MakeRefCounted<HostContentSettingsMap>(
        &profile_prefs_, /*is_off_the_record=*/false,
        /*store_last_modified=*/false, /*restore_session=*/false,
        /*should_record_metrics=*/false);
    settings_service_ = std::make_unique<BraveShieldsSettingsService>(
        *settings_map_, &local_state_, &profile_prefs_);

    NavigateAndCommit(GURL("https://a.test/"));
    popup_ = CreateTestWebContents();
  }

  void TearDown() override {
    popup_.reset();
    settings_service_.reset();
    settings_map_->ShutdownOnUIThread();
    settings_map_.reset();
    ad_block_service_.reset();
    content::RenderViewHostTestHarness::TearDown();
  }

  // Makes `popup_` a window that the harness's page opened.
  void OpenPopup(WindowOpenDisposition disposition =
                     WindowOpenDisposition::kNewForegroundTab) {
    content::WebContentsTester::For(popup_.get())
        ->SetOriginalWindowOpenDisposition(disposition);
    AdBlockPopupNavigationThrottle::OnWindowOpened(*popup_, *main_rfh(),
                                                   *settings_map_);
  }

  void CommitInPopup(const GURL& url) {
    content::NavigationSimulator::NavigateAndCommitFromBrowser(popup_.get(),
                                                               url);
  }

  void CommitSameDocumentInPopup(const GURL& url) {
    content::NavigationSimulator::CreateRendererInitiated(
        url, popup_->GetPrimaryMainFrame())
        ->CommitSameDocument();
  }

  // Whether a navigation that `popup_` starts gets a throttle.
  bool AddsThrottle() {
    content::MockNavigationHandle handle(popup_.get());
    content::MockNavigationThrottleRegistry registry(
        &handle,
        content::MockNavigationThrottleRegistry::RegistrationMode::kHold);
    AdBlockPopupNavigationThrottle::MaybeCreateAndAdd(
        registry, ad_block_service_.get(), settings_service_.get(),
        std::make_unique<TestDelegate>());
    return !registry.throttles().empty();
  }

 private:
  TestingPrefServiceSimple local_state_;
  sync_preferences::TestingPrefServiceSyncable profile_prefs_;
  scoped_refptr<HostContentSettingsMap> settings_map_;
  std::unique_ptr<BraveShieldsSettingsService> settings_service_;
  std::unique_ptr<AdBlockService> ad_block_service_;
  std::unique_ptr<content::WebContents> popup_;
};

TEST_F(AdBlockPopupNavigationThrottleTest, CheckedWithinLifetime) {
  OpenPopup();
  EXPECT_TRUE(AddsThrottle());

  task_environment()->FastForwardBy(kCandidateLifetime / 2);
  CommitInPopup(GURL("https://c.test/"));
  task_environment()->FastForwardBy(kCandidateLifetime);
  EXPECT_TRUE(AddsThrottle());
}

TEST_F(AdBlockPopupNavigationThrottleTest, InitialBlankWindowExpires) {
  OpenPopup();
  task_environment()->FastForwardBy(kCandidateLifetime + base::Seconds(1));
  EXPECT_FALSE(AddsThrottle());
}

TEST_F(AdBlockPopupNavigationThrottleTest, HistoryChangeDoesNotRenewLifetime) {
  OpenPopup();
  CommitInPopup(GURL("https://c.test/"));
  task_environment()->FastForwardBy(kCandidateLifetime + base::Seconds(1));
  CommitSameDocumentInPopup(GURL("https://c.test/#section"));
  EXPECT_FALSE(AddsThrottle());
}

TEST_F(AdBlockPopupNavigationThrottleTest, NotCheckedAfterLifetime) {
  OpenPopup();
  CommitInPopup(GURL("https://c.test/"));
  task_environment()->FastForwardBy(kCandidateLifetime + base::Seconds(1));
  EXPECT_FALSE(AddsThrottle());
}

// Like uBO, loading another page cannot revive an expired window.
TEST_F(AdBlockPopupNavigationThrottleTest, ExpiredWindowIsNotCheckedAgain) {
  OpenPopup();
  CommitInPopup(GURL("https://c.test/"));
  task_environment()->FastForwardBy(kCandidateLifetime + base::Seconds(1));
  ASSERT_FALSE(AddsThrottle());

  CommitInPopup(GURL("https://d.test/"));
  EXPECT_FALSE(AddsThrottle());

  // Nor after a page opens a URL in it.
  OpenPopup();
  EXPECT_FALSE(AddsThrottle());
}

TEST_F(AdBlockPopupNavigationThrottleTest, LateCommitDoesNotReviveCandidate) {
  OpenPopup();
  ASSERT_TRUE(AddsThrottle());
  task_environment()->FastForwardBy(kCandidateLifetime + base::Seconds(1));

  // No throttle registration between expiry and commit, as with a slow load
  // or a page activation.
  CommitInPopup(GURL("https://c.test/"));
  EXPECT_FALSE(AddsThrottle());
}

TEST_F(AdBlockPopupNavigationThrottleTest, ExpiredBlankWindowStaysExpired) {
  OpenPopup();
  task_environment()->FastForwardBy(kCandidateLifetime + base::Seconds(1));
  ASSERT_FALSE(AddsThrottle());

  // Another open notification before the first navigation commits.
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
