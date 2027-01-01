/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/browser/ads_service_impl.h"

#include <memory>
#include <utility>

#include "base/files/scoped_temp_dir.h"
#include "base/functional/function_ref.h"
#include "base/memory/raw_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/components/brave_ads/browser/test/fake_ads_service_delegate.h"
#include "brave/components/brave_ads/browser/test/fake_ads_tooltips_delegate.h"
#include "brave/components/brave_ads/browser/test/fake_bat_ads_service_factory.h"
#include "brave/components/brave_ads/browser/test/fake_device_id.h"
#include "brave/components/brave_ads/browser/test/fake_shutdown_monitor.h"
#include "brave/components/brave_ads/browser/test/fake_virtual_pref_provider_delegate.h"
#include "brave/components/brave_ads/browser/test/mock_resource_component.h"
#include "brave/components/brave_ads/core/browser/service/test/ads_service_waiter.h"
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#include "brave/components/brave_ads/core/public/prefs/pref_registry.h"
#include "brave/components/brave_policy/policy_initialization_waiter.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/components/brave_rewards/core/pref_registry.h"
#include "brave/components/ntp_background_images/common/pref_names.h"
#include "brave/components/sponsored_content/test/fake_sponsored_content_service.h"
#include "build/build_config.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "components/variations/pref_names.h"
#include "net/base/mock_network_change_notifier.h"
#include "net/base/network_change_notifier.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/idle/idle.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_ANDROID)
#include "brave/components/brave_rewards/core/features.h"
#endif  // BUILDFLAG(IS_ANDROID)

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/components/brave_ads/browser/test/fake_rewards_service.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads {

class BraveAdsAdsServiceImplTest : public testing::Test {
 public:
  void SetUp() override {
#if BUILDFLAG(IS_ANDROID)
    // `brave_rewards::features::kBraveRewards` is `DISABLED_BY_DEFAULT` on
    // `is_official_build=true` x86/x86_64 Android, which routes
    // `brave_rewards::IsSupported` through `IsDisabledByFeature` and prevents
    // the service from starting. Force-enable so Android matches the
    // non-Android path these tests were written against.
    scoped_feature_list_.InitAndEnableFeature(
        brave_rewards::features::kBraveRewards);
#endif  // BUILDFLAG(IS_ANDROID)

    ASSERT_TRUE(profile_dir_.CreateUniqueTempDir());

    RegisterProfilePrefs(prefs_.registry());
    brave_rewards::RegisterProfilePrefs(prefs_.registry());
    prefs_.registry()->RegisterBooleanPref(
        ntp_background_images::prefs::kNewTabPageShowBackgroundImage, true);

    RegisterLocalStatePrefs(local_state_.registry());
    local_state_.registry()->RegisterStringPref(
        variations::prefs::kVariationsCountry, "");

    auto device_id = std::make_unique<test::FakeDeviceId>();
    device_id_ = device_id.get();

    auto bat_ads_service_factory =
        std::make_unique<test::FakeBatAdsServiceFactory>();
    bat_ads_service_factory_ = bat_ads_service_factory.get();

    auto shutdown_monitor = std::make_unique<test::FakeShutdownMonitor>();
    shutdown_monitor_ = shutdown_monitor.get();

    auto delegate = std::make_unique<test::FakeAdsServiceDelegate>();
    delegate_ = delegate.get();

    ads_service_ = std::make_unique<AdsServiceImpl>(
        std::move(delegate), prefs_, local_state_,
        std::make_unique<brave_policy::PolicyInitializationWaiter>(
            /*policy_service=*/nullptr),
        /*http_client=*/nullptr,
        std::make_unique<test::FakeVirtualPrefProviderDelegate>(),
        /*channel_name=*/"foo", profile_dir_.GetPath(),
        std::make_unique<test::FakeAdsTooltipsDelegate>(), std::move(device_id),
        std::move(bat_ads_service_factory),
        std::make_unique<ApplicationStateMonitor>(),
        std::move(shutdown_monitor), mock_resource_component_,
        fake_sponsored_content_service_,
        /*history_service=*/nullptr,
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
        &rewards_service_,
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)
        /*host_content_settings_map=*/nullptr);
    ads_service_->Init();
  }

  void TearDown() override {
    // Null before reset to avoid `raw_ptr` dangling detection.
    device_id_ = nullptr;
    bat_ads_service_factory_ = nullptr;
    shutdown_monitor_ = nullptr;
    delegate_ = nullptr;
    ads_service_->Shutdown();
    ads_service_.reset();
  }

 protected:
  void Startup() {
    // Resolves the pending device-ID request, installing pref change registrars
    // and triggering the first `MaybeStartBatAdsService` evaluation.
    device_id_->Complete();
  }

  void Shutdown() { ads_service_->Shutdown(); }

  void ShowReminder(mojom::ReminderType mojom_reminder_type) {
    ads_service_->ShowReminder(mojom_reminder_type);
  }

  void OnNotificationAdShown(const std::string& placement_id) {
    ads_service_->OnNotificationAdShown(placement_id);
  }

  void OnNotificationAdClosed(const std::string& placement_id, bool by_user) {
    ads_service_->OnNotificationAdClosed(placement_id, by_user);
  }

  void OnNotificationAdClicked(const std::string& placement_id) {
    ads_service_->OnNotificationAdClicked(placement_id);
  }

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  void OnExternalWalletConnected() {
    ads_service_->OnExternalWalletConnected();
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

  void ClearData(ResultCallback callback) {
    ads_service_->ClearData(std::move(callback));
  }

  void TriggerSearchResultAdEvent(
      mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
      mojom::SearchResultAdEventType mojom_ad_event_type,
      ResultCallback callback) {
    ads_service_->TriggerSearchResultAdEvent(
        std::move(mojom_creative_ad), mojom_ad_event_type, std::move(callback));
  }

  void IsNetworkConnectionAvailable(base::OnceCallback<void(bool)> callback) {
    ads_service_->IsNetworkConnectionAvailable(std::move(callback));
  }

  void ParseAndSaveNewTabPageAds(base::DictValue dict,
                                 ResultCallback callback) {
    ads_service_->ParseAndSaveNewTabPageAds(std::move(dict),
                                            std::move(callback));
  }

  void NotifyBrowserWillShutdown() {
    shutdown_monitor_->NotifyAppTerminating();
  }

  void SimulateIdleState(ui::IdleState idle_state, base::TimeDelta idle_time) {
    ads_service_->ProcessIdleState(idle_state, idle_time);
  }

  // Blocks until every task already posted to the current sequence has run,
  // including tasks posted by production code from a pref change
  // notification (which cannot run synchronously; see
  // `AdsServiceImpl::OnAdsPrefChanged`).
  void FlushPendingTasks() {
    bool did_run = false;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindLambdaForTesting([&] { did_run = true; }));
    ASSERT_TRUE(base::test::RunUntil([&] { return did_run; }));
  }

  base::test::TaskEnvironment task_environment_;

  base::test::ScopedFeatureList scoped_feature_list_;

  base::ScopedTempDir profile_dir_;

  TestingPrefServiceSimple prefs_;
  TestingPrefServiceSimple local_state_;

  raw_ptr<test::FakeDeviceId> device_id_;  // Not owned.

  raw_ptr<test::FakeBatAdsServiceFactory>
      bat_ads_service_factory_;  // Not owned.

  raw_ptr<test::FakeShutdownMonitor> shutdown_monitor_;  // Not owned.

  raw_ptr<test::FakeAdsServiceDelegate> delegate_;  // Not owned.

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  test::FakeRewardsService rewards_service_;
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

  testing::NiceMock<test::MockResourceComponent> mock_resource_component_;
  sponsored_content::test::FakeSponsoredContentService
      fake_sponsored_content_service_;

  std::unique_ptr<AdsServiceImpl> ads_service_;
};

TEST_F(BraveAdsAdsServiceImplTest, ConstructorDoesNotRunStartupLogic) {
  // Arrange
  TestingPrefServiceSimple local_state;
  RegisterLocalStatePrefs(local_state.registry());
  local_state.registry()->RegisterStringPref(
      variations::prefs::kVariationsCountry, "");

  auto ads_service = std::make_unique<AdsServiceImpl>(
      std::make_unique<test::FakeAdsServiceDelegate>(), prefs_, local_state,
      std::make_unique<brave_policy::PolicyInitializationWaiter>(
          /*policy_service=*/nullptr),
      /*http_client=*/nullptr,
      std::make_unique<test::FakeVirtualPrefProviderDelegate>(),
      /*channel_name=*/"foo", profile_dir_.GetPath(),
      std::make_unique<test::FakeAdsTooltipsDelegate>(),
      std::make_unique<test::FakeDeviceId>(),
      std::make_unique<test::FakeBatAdsServiceFactory>(),
      std::make_unique<ApplicationStateMonitor>(),
      std::make_unique<test::FakeShutdownMonitor>(), mock_resource_component_,
      fake_sponsored_content_service_,
      /*history_service=*/nullptr,
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
      &rewards_service_,
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)
      /*host_content_settings_map=*/nullptr);

  ASSERT_FALSE(local_state.HasPrefPath(prefs::kFirstRunAt));
  ASSERT_FALSE(ads_service->IsIneligibleToStart());
  ASSERT_FALSE(ads_service->IsInitialized());

  // Act
  ads_service->Init();

  // Assert
  EXPECT_TRUE(local_state.HasPrefPath(prefs::kFirstRunAt));
}

TEST_F(BraveAdsAdsServiceImplTest, ServiceStartsWhenSponsoredAdsAreEnabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->launch_count());
}

TEST_F(BraveAdsAdsServiceImplTest, ServiceInitializesAfterStarting) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);

  // Assert
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
}

TEST_F(BraveAdsAdsServiceImplTest, ServiceStopsWhenInitializationFails) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();
  bat_ads_service_factory_->set_simulate_initialization_failure();

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->shutdown_count() == 1U; }));

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->launch_count());
  EXPECT_EQ(0U, bat_ads_service_factory_->initialize_count());
}

TEST_F(BraveAdsAdsServiceImplTest, ServiceDoesNotStartWhenAlreadyRunning) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());

  // Act
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->launch_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       ServiceDoesNotStartWhenShuttingDownBeforeStartupCompletes) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);

  // Act
  Shutdown();
  Startup();

  // Assert
  EXPECT_EQ(0U, bat_ads_service_factory_->launch_count());
}

TEST_F(BraveAdsAdsServiceImplTest, ServiceDoesNotStartAfterProfileShutdown) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();
  ASSERT_EQ(0U, bat_ads_service_factory_->launch_count());

  // Act
  Shutdown();
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);

  // Assert
  EXPECT_EQ(0U, bat_ads_service_factory_->launch_count());
}

TEST_F(BraveAdsAdsServiceImplTest, ServiceStopsWhenSponsoredAdsAreDisabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());

  // Assert
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  EXPECT_EQ(2U, bat_ads_service_factory_->launch_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       ClearsAdsDataWhenSponsoredAdsBecomeDisabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  // `ClearAdsPrefs` clears the whole `brave.brave_ads.*` prefix at once, so
  // checking this one pref is enough to tell whether the whole prefix was
  // cleared.
  prefs_.SetString(prefs::kDiagnosticId, "foo");
  test::AdsServiceWaiter waiter(*ads_service_);

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  waiter.WaitForOnDidClearAdsServiceData();

  // Assert
  EXPECT_FALSE(prefs_.HasPrefPath(prefs::kDiagnosticId));
  EXPECT_FALSE(prefs_.GetBoolean(prefs::kSponsoredEnabled));
}

TEST_F(
    BraveAdsAdsServiceImplTest,
    PreservesAdsDataWhenSponsoredAdsAreDisabledThenReenabledBeforeClearDataRuns) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  prefs_.SetString(prefs::kDiagnosticId, "foo");

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  // Toggled back before the posted clear task has a chance to run.
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  // Ensures `MaybeClearAdsData`'s posted task has had a
  // chance to (not) clear data before asserting.
  FlushPendingTasks();

  // Assert
  EXPECT_EQ("foo", prefs_.GetString(prefs::kDiagnosticId));
}

TEST_F(BraveAdsAdsServiceImplTest,
       DoesNotClearAdsDataWhenUnrelatedPrefChanges) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  prefs_.SetString(prefs::kDiagnosticId, "foo");

  // Act
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);

  // Assert
  EXPECT_EQ("foo", prefs_.GetString(prefs::kDiagnosticId));
}

TEST_F(BraveAdsAdsServiceImplTest,
       DoesNotClearAdsDataWhenSponsoredAdsAreEnabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();
  prefs_.SetString(prefs::kDiagnosticId, "foo");

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);

  // Assert
  EXPECT_EQ("foo", prefs_.GetString(prefs::kDiagnosticId));
}

TEST_F(BraveAdsAdsServiceImplTest,
       ServiceStartsAgainAfterSponsoredAdsAreDisabledThenReenabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);

  // Assert
  EXPECT_EQ(2U, bat_ads_service_factory_->launch_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       DoesNotCrashWhenServiceShutsDownBeforePendingClearDataTaskRuns) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Shutdown();

  // Assert
  EXPECT_FALSE(prefs_.GetBoolean(prefs::kSponsoredEnabled));
}

TEST_F(BraveAdsAdsServiceImplTest,
       InvalidatesFactoryWhenSponsoredAdsAreDisabledThenReenabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  const size_t invalidate_count_before_opt_out =
      bat_ads_service_factory_->invalidate_count();

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);

  // Assert
  EXPECT_EQ(invalidate_count_before_opt_out + 1,
            bat_ads_service_factory_->invalidate_count());
}

TEST_F(BraveAdsAdsServiceImplTest, InvalidatesFactoryOnProfileShutdown) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_EQ(0U, bat_ads_service_factory_->invalidate_count());

  // Act
  Shutdown();

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->invalidate_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       ServiceDoesNotStopWhenNewTabPageBackgroundImagesAreDisabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());

  // Act
  prefs_.SetBoolean(
      ntp_background_images::prefs::kNewTabPageShowBackgroundImage, false);

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->launch_count());
  EXPECT_EQ(0U, bat_ads_service_factory_->shutdown_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       DoesNotLaunchServiceWhenVariationsCountryChangesWhileAdsIsDisabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();
  ASSERT_EQ(0U, bat_ads_service_factory_->launch_count());

  // Act
  local_state_.SetString(variations::prefs::kVariationsCountry, "GB");

  // Assert
  EXPECT_EQ(0U, bat_ads_service_factory_->launch_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       DoesNotRestartServiceWhenVariationsCountryChangesWhileRunning) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());

  // Act
  local_state_.SetString(variations::prefs::kVariationsCountry, "GB");

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->launch_count());
  EXPECT_EQ(0U, bat_ads_service_factory_->shutdown_count());
}

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
TEST_F(BraveAdsAdsServiceImplTest,
       ServiceDoesNotRestartWhenNotificationAdsAreEnabledWhileAlreadyRunning) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());

  // Act
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->launch_count());
}

TEST_F(BraveAdsAdsServiceImplTest, ServiceStartsWhenUserHasJoinedBraveRewards) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);

  // Act
  Startup();

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->launch_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       DoesNotRegisterSponsoredContentComponentWhenNeitherAdUnitIsEnabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, false);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);

  // Act
  Startup();

  // Assert
  // The service still starts for any Brave Rewards user, but downloading
  // the component would be wasted with neither ad unit enabled to use it.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
  EXPECT_EQ(0U, fake_sponsored_content_service_.register_call_count());
}

TEST_F(
    BraveAdsAdsServiceImplTest,
    RegistersSponsoredContentComponentWhenSponsoredAdsBecomeEnabledWhileRunning) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, false);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
  ASSERT_EQ(0U, fake_sponsored_content_service_.register_call_count());

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);

  // Assert
  EXPECT_EQ(1U, fake_sponsored_content_service_.register_call_count());
}

TEST_F(
    BraveAdsAdsServiceImplTest,
    UnregistersSponsoredContentComponentWhenBothAdUnitsBecomeDisabledWhileRunning) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, false);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
  ASSERT_EQ(1U, fake_sponsored_content_service_.register_call_count());

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);

  // Assert
  EXPECT_EQ(1U, fake_sponsored_content_service_.unregister_call_count());
}

TEST_F(
    BraveAdsAdsServiceImplTest,
    ServiceDoesNotStopWhenNotificationAdsAreDisabledWhileSponsoredAdsAreEnabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
  Startup();
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());

  // Act
  prefs_.SetBoolean(prefs::kNotificationsEnabled, false);

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->launch_count());
  EXPECT_EQ(0U, bat_ads_service_factory_->shutdown_count());
}

TEST_F(
    BraveAdsAdsServiceImplTest,
    PreservesAdsDataWhenSponsoredAdsBecomeDisabledForBraveRewardsUserWhileServiceKeepsRunning) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  Startup();
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());
  // `ClearAdsPrefs` clears the whole `brave.brave_ads.*` prefix at once, so
  // checking this one pref is enough to tell whether the whole prefix was
  // cleared.
  prefs_.SetString(prefs::kDiagnosticId, "foo");

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  // Ensures `MaybeClearAdsData`'s posted task has had a
  // chance to (not) clear data before asserting.
  FlushPendingTasks();

  // Assert
  EXPECT_EQ("foo", prefs_.GetString(prefs::kDiagnosticId));
}

TEST_F(
    BraveAdsAdsServiceImplTest,
    PreservesAdsDataWhenBraveRewardsBecomesDisabledWhileSponsoredAdsRemainEnabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  Startup();
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());
  prefs_.SetString(prefs::kDiagnosticId, "foo");

  // Act
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, false);
  // Ensures `MaybeClearAdsData`'s posted task has had a
  // chance to (not) clear data before asserting.
  FlushPendingTasks();

  // Assert
  EXPECT_EQ("foo", prefs_.GetString(prefs::kDiagnosticId));
}

TEST_F(BraveAdsAdsServiceImplTest,
       ClearsAdsDataWhenBraveRewardsBecomesDisabledAndSponsoredAdsAreDisabled) {
  // Arrange
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());
  // `ClearAdsPrefs` clears the whole `brave.brave_ads.*` prefix at once, so
  // checking this one pref is enough to tell whether the whole prefix was
  // cleared.
  prefs_.SetString(prefs::kDiagnosticId, "foo");
  test::AdsServiceWaiter waiter(*ads_service_);

  // Act
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, false);
  waiter.WaitForOnDidClearAdsServiceData();

  // Assert
  EXPECT_FALSE(prefs_.HasPrefPath(prefs::kDiagnosticId));
}

TEST_F(
    BraveAdsAdsServiceImplTest,
    PreservesAdsDataWhenBraveRewardsIsDisabledThenRejoinedBeforeClearDataRuns) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  Startup();
  ASSERT_EQ(1U, bat_ads_service_factory_->launch_count());
  prefs_.SetString(prefs::kDiagnosticId, "foo");

  // Act
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, false);
  // Toggled back before the posted clear task has a chance to run.
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  // Ensures `MaybeClearAdsData`'s posted task has had a
  // chance to (not) clear data before asserting.
  FlushPendingTasks();

  // Assert
  EXPECT_EQ("foo", prefs_.GetString(prefs::kDiagnosticId));
}
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

TEST_F(BraveAdsAdsServiceImplTest,
       ServiceDoesNotStartForSponsoredAdsWhenRewardsIsDisabledByPolicy) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetManagedPref(brave_rewards::prefs::kDisabledByPolicy,
                        base::Value(true));

  // Act
  Startup();

  // Assert
  EXPECT_EQ(0U, bat_ads_service_factory_->launch_count());
}

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
TEST_F(BraveAdsAdsServiceImplTest,
       ServiceDoesNotStartForNotificationAdsWhenRewardsIsDisabledByPolicy) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
  prefs_.SetManagedPref(brave_rewards::prefs::kDisabledByPolicy,
                        base::Value(true));

  // Act
  Startup();

  // Assert
  EXPECT_EQ(0U, bat_ads_service_factory_->launch_count());
}

TEST_F(
    BraveAdsAdsServiceImplTest,
    ServiceDoesNotStartWhenUserHasJoinedBraveRewardsButRewardsIsDisabledByPolicy) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetManagedPref(brave_rewards::prefs::kDisabledByPolicy,
                        base::Value(true));

  // Act
  Startup();

  // Assert
  EXPECT_EQ(0U, bat_ads_service_factory_->launch_count());
}
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

TEST_F(BraveAdsAdsServiceImplTest,
       ProcessIdleStateNotifiesWhenUserBecomesIdle) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  // Act
  SimulateIdleState(ui::IdleState::IDLE_STATE_IDLE, base::Seconds(7));

  // Assert
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_idle_count() == 1U; }));
}

TEST_F(BraveAdsAdsServiceImplTest, ProcessIdleStateNotifiesWhenScreenLocks) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  // Act
  SimulateIdleState(ui::IdleState::IDLE_STATE_LOCKED, base::Seconds(0));

  // Assert
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_idle_count() == 1U; }));
}

TEST_F(BraveAdsAdsServiceImplTest, ProcessIdleStateDoesNotNotifyIdleTwice) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
  SimulateIdleState(ui::IdleState::IDLE_STATE_IDLE, base::Seconds(7));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_idle_count() == 1U; }));

  // Act: UNKNOWN must not corrupt `last_idle_state_`, or the repeated IDLE
  // below would be treated as a new transition and send a duplicate.
  SimulateIdleState(ui::IdleState::IDLE_STATE_UNKNOWN, base::Seconds(0));
  SimulateIdleState(ui::IdleState::IDLE_STATE_IDLE, base::Seconds(7));
  SimulateIdleState(ui::IdleState::IDLE_STATE_ACTIVE, base::Seconds(7));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_active_count() == 1U; }));

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->become_idle_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       ProcessIdleStateNotifiesWhenUserBecomesActive) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
  SimulateIdleState(ui::IdleState::IDLE_STATE_IDLE, base::Seconds(7));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_idle_count() == 1U; }));

  // Act
  SimulateIdleState(ui::IdleState::IDLE_STATE_ACTIVE, base::Seconds(7));

  // Assert
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_active_count() == 1U; }));
}

TEST_F(BraveAdsAdsServiceImplTest,
       ProcessIdleStateNotifiesWhenUserBecomesActiveAfterScreenLock) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
  SimulateIdleState(ui::IdleState::IDLE_STATE_LOCKED, base::Seconds(0));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_idle_count() == 1U; }));

  // Act
  SimulateIdleState(ui::IdleState::IDLE_STATE_ACTIVE, base::Seconds(42));

  // Assert
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_active_count() == 1U; }));
  EXPECT_TRUE(bat_ads_service_factory_->last_screen_was_locked());
}

TEST_F(BraveAdsAdsServiceImplTest,
       ProcessIdleStateDoesNotSetScreenWasLockedWhenActiveTransitionsFromIdle) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
  SimulateIdleState(ui::IdleState::IDLE_STATE_IDLE, base::Seconds(7));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_idle_count() == 1U; }));

  // Act
  SimulateIdleState(ui::IdleState::IDLE_STATE_ACTIVE, base::Seconds(7));

  // Assert
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_active_count() == 1U; }));
  EXPECT_FALSE(bat_ads_service_factory_->last_screen_was_locked());
}

TEST_F(BraveAdsAdsServiceImplTest,
       ProcessIdleStatePassesIdleTimeWhenUserBecomesActive) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
  SimulateIdleState(ui::IdleState::IDLE_STATE_IDLE, base::Seconds(7));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_idle_count() == 1U; }));

  // Act
  SimulateIdleState(ui::IdleState::IDLE_STATE_ACTIVE, base::Seconds(42));

  // Assert
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_active_count() == 1U; }));
  EXPECT_EQ(base::Seconds(42), bat_ads_service_factory_->last_idle_time());
}

TEST_F(BraveAdsAdsServiceImplTest, ProcessIdleStateDoesNotNotifyActiveTwice) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));
  SimulateIdleState(ui::IdleState::IDLE_STATE_IDLE, base::Seconds(7));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_idle_count() == 1U; }));
  SimulateIdleState(ui::IdleState::IDLE_STATE_ACTIVE, base::Seconds(7));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->become_active_count() == 1U; }));

  // Act: UNKNOWN must not corrupt `last_idle_state_`, or the repeated ACTIVE
  // below would be treated as a new transition and send a duplicate.
  SimulateIdleState(ui::IdleState::IDLE_STATE_UNKNOWN, base::Seconds(0));
  SimulateIdleState(ui::IdleState::IDLE_STATE_ACTIVE, base::Seconds(7));

  // Assert
  EXPECT_EQ(1U, bat_ads_service_factory_->become_active_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       ClearsNotificationAdsPrefWhenNotificationAdsAreDisabled) {
  // Arrange
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
  prefs_.SetList(prefs::kNotificationAds, base::ListValue().Append("foo"));

  // Act
  prefs_.SetBoolean(prefs::kNotificationsEnabled, false);

  // Assert
  EXPECT_THAT(prefs_.GetList(prefs::kNotificationAds), testing::IsEmpty());
}

TEST_F(BraveAdsAdsServiceImplTest,
       DoesNotClearNotificationAdsPrefWhenNotificationAdsAreEnabled) {
  // Arrange
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetList(prefs::kNotificationAds, base::ListValue().Append("foo"));

  // Act
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);

  // Assert
  EXPECT_THAT(prefs_.GetList(prefs::kNotificationAds),
              testing::Not(testing::IsEmpty()));
}

TEST_F(BraveAdsAdsServiceImplTest,
       ClearsNotificationAdsPrefOnBrowserWillShutdown) {
  // Arrange: the browser can start quitting well before `Shutdown()` runs for
  // this profile, so notification ads must be closed as soon as
  // `OnBrowserWillShutdown()` fires rather than only at `Shutdown()`.
  prefs_.SetList(prefs::kNotificationAds, base::ListValue().Append("foo"));

  // Act
  NotifyBrowserWillShutdown();

  // Assert
  EXPECT_THAT(prefs_.GetList(prefs::kNotificationAds), testing::IsEmpty());
}

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
TEST_F(BraveAdsAdsServiceImplTest,
       RegistersLanguageResourceComponentWhenNotificationAdsAreEnabled) {
  // Arrange: start the service via sponsored ads and wait for
  // initialization so `bat_ads_service_remote_` is bound.
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, false);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  EXPECT_CALL(mock_resource_component_, RegisterLanguageComponent);

  // Act
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
}

TEST_F(BraveAdsAdsServiceImplTest,
       UnregistersLanguageResourceComponentWhenNotificationAdsAreDisabled) {
  // Arrange: start with notification ads enabled so the language component
  // is already registered; service must be running before they are disabled.
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  EXPECT_CALL(mock_resource_component_, UnregisterLanguageComponent());

  // Act
  prefs_.SetBoolean(prefs::kNotificationsEnabled, false);
}
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

#if !BUILDFLAG(IS_ANDROID)
TEST_F(BraveAdsAdsServiceImplTest,
       UnregistersResourceComponentsWhenServiceBecomesIneligible) {
  // Arrange: start the service so resource components are registered; then
  // disable ads via policy to trigger unregistration.
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  EXPECT_CALL(mock_resource_component_, UnregisterCountryComponent());
  EXPECT_CALL(mock_resource_component_, UnregisterLanguageComponent());

  // Act
  prefs_.SetManagedPref(brave_rewards::prefs::kDisabledByPolicy,
                        base::Value(true));
}
#endif  // !BUILDFLAG(IS_ANDROID)

TEST_F(BraveAdsAdsServiceImplTest,
       ClearDataReportsFailureWhenBatAdsDisconnectsDuringShutdown) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  bat_ads_service_factory_->set_simulate_shutdown_disconnect();
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  base::test::TestFuture<bool> test_future;

  // Act
  ClearData(test_future.GetCallback());

  // Assert
  EXPECT_FALSE(test_future.Get());
}

TEST_F(BraveAdsAdsServiceImplTest, ClearDataClearsAdsPrefs) {
  // Arrange
  prefs_.SetString(prefs::kDiagnosticId, "foo");
  Startup();

  base::test::TestFuture<bool> test_future;

  // Act
  ClearData(test_future.GetCallback());
  ASSERT_TRUE(test_future.Get());

  // Assert
  EXPECT_FALSE(prefs_.HasPrefPath(prefs::kDiagnosticId));
}

TEST_F(BraveAdsAdsServiceImplTest,
       ClearDataPreservesSponsoredEnabledPrefWhenSponsoredAdsAreDisabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);
  Startup();

  base::test::TestFuture<bool> test_future;

  // Act
  ClearData(test_future.GetCallback());
  ASSERT_TRUE(test_future.Get());

  // Assert
  EXPECT_FALSE(prefs_.GetBoolean(prefs::kSponsoredEnabled));
}

TEST_F(BraveAdsAdsServiceImplTest,
       ClearDataPreservesSponsoredEnabledPrefWhenSponsoredAdsAreEnabled) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();

  base::test::TestFuture<bool> test_future;

  // Act
  ClearData(test_future.GetCallback());
  ASSERT_TRUE(test_future.Get());

  // Assert
  EXPECT_TRUE(prefs_.GetBoolean(prefs::kSponsoredEnabled));
}

TEST_F(BraveAdsAdsServiceImplTest,
       ClearDataDoesNotSetSponsoredEnabledPrefWhenUnset) {
  // Arrange
  Startup();

  base::test::TestFuture<bool> test_future;

  // Act
  ClearData(test_future.GetCallback());
  ASSERT_TRUE(test_future.Get());

  // Assert
  EXPECT_FALSE(prefs_.HasPrefPath(prefs::kSponsoredEnabled));
  EXPECT_TRUE(prefs_.GetBoolean(prefs::kSponsoredEnabled));
}

TEST_F(BraveAdsAdsServiceImplTest, DoNotTriggerInvalidSearchResultAdEvent) {
  // Arrange
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  base::test::TestFuture<bool> test_future;

  // Act
  TriggerSearchResultAdEvent(/*mojom_creative_ad=*/nullptr,
                             mojom::SearchResultAdEventType::kClicked,
                             test_future.GetCallback());

  // Assert
  EXPECT_FALSE(test_future.Get());
}

TEST_F(BraveAdsAdsServiceImplTest, IsNetworkConnectionAvailable) {
  net::test::ScopedMockNetworkChangeNotifier scoped_notifier;
  for (int type = net::NetworkChangeNotifier::CONNECTION_UNKNOWN;
       type <= net::NetworkChangeNotifier::CONNECTION_LAST; ++type) {
    if (type == net::NetworkChangeNotifier::CONNECTION_NONE) {
      continue;
    }
    // Arrange
    scoped_notifier.mock_network_change_notifier()->SetConnectionType(
        static_cast<net::NetworkChangeNotifier::ConnectionType>(type));

    // Act
    base::test::TestFuture<bool> test_future;
    IsNetworkConnectionAvailable(test_future.GetCallback());

    // Assert
    EXPECT_TRUE(test_future.Get());
  }
}

TEST_F(BraveAdsAdsServiceImplTest, IsNetworkConnectionUnavailable) {
  // Arrange
  net::test::ScopedMockNetworkChangeNotifier scoped_notifier;
  scoped_notifier.mock_network_change_notifier()->SetConnectionType(
      net::NetworkChangeNotifier::CONNECTION_NONE);

  // Act
  base::test::TestFuture<bool> test_future;
  IsNetworkConnectionAvailable(test_future.GetCallback());

  // Assert
  EXPECT_FALSE(test_future.Get());
}

#if !BUILDFLAG(IS_ANDROID)
TEST_F(BraveAdsAdsServiceImplTest, ShowReminderWhenAllowed) {
  // Arrange
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
  delegate_->set_can_show_notifications(true);

  // Act
  ShowReminder(mojom::ReminderType::kExternalWalletConnected);

  // Assert
  EXPECT_THAT(delegate_->last_shown_notification_ad_title(),
              testing::Optional(testing::Not(testing::IsEmpty())));
}

TEST_F(BraveAdsAdsServiceImplTest,
       DoNotShowReminderWhenNotificationAdsAreDisabled) {
  // Arrange
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, false);
  delegate_->set_can_show_notifications(true);

  // Act
  ShowReminder(mojom::ReminderType::kExternalWalletConnected);

  // Assert
  EXPECT_FALSE(delegate_->last_shown_notification_ad_placement_id());
}

TEST_F(BraveAdsAdsServiceImplTest,
       ClickingAReminderOpensItsTargetUrlAndClosesIt) {
  // Arrange
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
  delegate_->set_can_show_notifications(true);

  ShowReminder(mojom::ReminderType::kExternalWalletConnected);
  ASSERT_TRUE(delegate_->last_shown_notification_ad_placement_id());
  const std::string placement_id =
      *delegate_->last_shown_notification_ad_placement_id();

  // Act
  OnNotificationAdClicked(placement_id);

  // Assert
  ASSERT_TRUE(delegate_->last_opened_url());
  EXPECT_TRUE(delegate_->last_opened_url()->is_valid());
  EXPECT_THAT(delegate_->closed_notification_ad_ids(),
              testing::ElementsAre(placement_id));
}

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
TEST_F(BraveAdsAdsServiceImplTest,
       ClickingAReminderAfterConnectingAWalletOpensItsTargetUrlAndClosesIt) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
  delegate_->set_can_show_notifications(true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  OnExternalWalletConnected();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 2U; }));
  ASSERT_TRUE(delegate_->last_shown_notification_ad_placement_id());
  const std::string placement_id =
      *delegate_->last_shown_notification_ad_placement_id();

  // Act
  OnNotificationAdClicked(placement_id);

  // Assert
  EXPECT_THAT(delegate_->last_opened_url(),
              testing::Optional(GURL("https://support.brave.app/hc/en-us/"
                                     "articles/14648356808845")));
  EXPECT_THAT(delegate_->closed_notification_ad_ids(),
              testing::ElementsAre(placement_id));
}
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

TEST_F(BraveAdsAdsServiceImplTest,
       ClosingTheSamePlacementIdASecondTimeForwardsItAsANotificationAdEvent) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
  delegate_->set_can_show_notifications(true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  ShowReminder(mojom::ReminderType::kExternalWalletConnected);
  ASSERT_TRUE(delegate_->last_shown_notification_ad_placement_id());
  const std::string placement_id =
      *delegate_->last_shown_notification_ad_placement_id();

  // Act
  OnNotificationAdShown(placement_id);
  OnNotificationAdClosed(placement_id, /*by_user=*/true);
  OnNotificationAdClosed(placement_id, /*by_user=*/true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return bat_ads_service_factory_->trigger_notification_ad_event_count() ==
           1U;
  }));

  // Assert
  EXPECT_EQ(1U,
            bat_ads_service_factory_->trigger_notification_ad_event_count());
}

TEST_F(BraveAdsAdsServiceImplTest,
       ReminderEventsAreNotForwardedToTheAdsCoreAsAdEvents) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  prefs_.SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs_.SetBoolean(prefs::kNotificationsEnabled, true);
  delegate_->set_can_show_notifications(true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  ShowReminder(mojom::ReminderType::kExternalWalletConnected);
  ASSERT_TRUE(delegate_->last_shown_notification_ad_placement_id());
  const std::string placement_id =
      *delegate_->last_shown_notification_ad_placement_id();

  // Act
  OnNotificationAdShown(placement_id);
  OnNotificationAdClicked(placement_id);
  OnNotificationAdClosed(placement_id, /*by_user=*/true);

  // Arrives after the reminder's event, if any was forwarded.
  OnNotificationAdClosed("other_placement_id", /*by_user=*/true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return bat_ads_service_factory_->trigger_notification_ad_event_count() ==
           1U;
  }));

  // Assert
  EXPECT_EQ(1U,
            bat_ads_service_factory_->trigger_notification_ad_event_count());
}
#endif  // !BUILDFLAG(IS_ANDROID)

TEST_F(BraveAdsAdsServiceImplTest,
       ParseAndSaveNewTabPageAdsSucceedsWhenServiceIsNotRunning) {
  // Arrange
  ASSERT_EQ(0U, bat_ads_service_factory_->launch_count());

  // Act
  base::test::TestFuture<bool> test_future;
  ParseAndSaveNewTabPageAds(base::DictValue(), test_future.GetCallback());

  // Assert
  EXPECT_TRUE(test_future.Get());
}

TEST_F(
    BraveAdsAdsServiceImplTest,
    ParseAndSaveNewTabPageAdsSucceedsWhenServiceShutsDownBeforeReplyArrives) {
  // Arrange
  prefs_.SetBoolean(prefs::kSponsoredEnabled, true);
  Startup();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bat_ads_service_factory_->initialize_count() == 1U; }));

  base::test::TestFuture<bool> test_future;
  ParseAndSaveNewTabPageAds(base::DictValue(), test_future.GetCallback());

  // Act
  prefs_.SetBoolean(prefs::kSponsoredEnabled, false);

  // Assert
  EXPECT_TRUE(test_future.IsReady());
  EXPECT_TRUE(test_future.Get());
}

}  // namespace brave_ads
