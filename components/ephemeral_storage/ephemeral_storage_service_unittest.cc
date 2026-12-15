/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ephemeral_storage/ephemeral_storage_service.h"

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/values.h"
#include "brave/components/brave_shields/core/browser/brave_shields_p3a.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_shields/core/common/shields_settings.mojom-shared.h"
#include "brave/components/content_settings/core/browser/brave_content_settings_pref_provider.h"
#include "brave/components/ephemeral_storage/ephemeral_storage_pref_names.h"
#include "brave/components/ephemeral_storage/ephemeral_storage_types.h"
#include "build/build_config.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/prefs/testing_pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_browser_context.h"
#include "net/base/features.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

using testing::_;

namespace ephemeral_storage {
namespace {

class ScopedVerifyAndClearExpectations {
 public:
  explicit ScopedVerifyAndClearExpectations(void* mock_obj)
      : mock_obj_(mock_obj) {}
  ~ScopedVerifyAndClearExpectations() {
    testing::Mock::VerifyAndClearExpectations(mock_obj_);
  }

 private:
  raw_ptr<void> mock_obj_;
};

class MockDelegate : public EphemeralStorageServiceDelegate {
 public:
  // EphemeralStorageServiceDelegate:
  MOCK_METHOD(void,
              CleanupTLDEphemeralArea,
              (const TLDEphemeralAreaKey& key),
              (override));
  MOCK_METHOD(void,
              CleanupTLDBrowsingHistory,
              (const TLDEphemeralAreaKey& key),
              (override));
  MOCK_METHOD(void,
              CleanupFirstPartyStorageArea,
              (const TLDEphemeralAreaKey& key),
              (override));
  MOCK_METHOD(void,
              RegisterFirstWindowOpenedCallback,
              (base::OnceClosure callback),
              (override));
  MOCK_METHOD(bool,
              IsShieldsDisabledOnAnyHostMatchingDomainOf,
              (const GURL& url),
              (const override));
  MOCK_METHOD(void,
              PrepareTabsForFirstPartyStorageCleanup,
              (const std::vector<std::string>& ephemeral_domains,
               const bool enforced_by_user),
              (override));
  MOCK_METHOD(std::optional<brave_shields::mojom::AutoShredMode>,
              GetAutoShredMode,
              (const GURL& url),
              (override));
  MOCK_METHOD(std::optional<base::ListValue>,
              GetCleanupOnStartupUrls,
              (),
              (override));
#if BUILDFLAG(IS_ANDROID)
  MOCK_METHOD(void, TriggerCurrentAppStateNotification, (), (override));
#endif
  MOCK_METHOD(bool, IsShredBrowsingHistoryEnabled, (), (override));

  void ExpectRegisterFirstWindowOpenedCallback(base::OnceClosure callback,
                                               bool trigger_callback) {
    EXPECT_CALL(*this, RegisterFirstWindowOpenedCallback(_))
        .WillOnce([this, trigger_callback](base::OnceClosure callback) {
          if (trigger_callback) {
            std::move(callback).Run();
          } else {
            first_window_opened_callback_ = std::move(callback);
          }
        });
  }

  void TriggerFirstWindowOpenedCallback() {
    ASSERT_TRUE(first_window_opened_callback_);
    std::move(first_window_opened_callback_).Run();
  }

 private:
  base::OnceClosure first_window_opened_callback_;
};

class MockObserver : public EphemeralStorageServiceObserver {
 public:
  // EphemeralStorageServiceObserver:
  MOCK_METHOD(void,
              OnCleanupTLDEphemeralArea,
              (const TLDEphemeralAreaKey& key),
              (override));
};

// Stands in for a profile: a browser context with its own prefs and
// HostContentSettingsMap.
class TestContext {
 public:
  explicit TestContext(bool is_off_the_record = false) {
    HostContentSettingsMap::RegisterProfilePrefs(prefs_.registry());
    prefs_.registry()->RegisterListPref(kFirstPartyStorageOriginsToCleanup);
    browser_context_.set_is_off_the_record(is_off_the_record);
    user_prefs::UserPrefs::Set(&browser_context_, &prefs_);
    host_content_settings_map_ = base::MakeRefCounted<HostContentSettingsMap>(
        &prefs_, is_off_the_record, /*store_last_modified=*/false,
        /*restore_session=*/false, /*should_record_metrics=*/false);
  }
  ~TestContext() { host_content_settings_map_->ShutdownOnUIThread(); }

  content::BrowserContext* browser_context() { return &browser_context_; }
  sync_preferences::TestingPrefServiceSyncable* prefs() { return &prefs_; }
  HostContentSettingsMap* host_content_settings_map() {
    return host_content_settings_map_.get();
  }

 private:
  // Outlives the browser context, which keeps a pointer to it.
  sync_preferences::TestingPrefServiceSyncable prefs_;
  content::TestBrowserContext browser_context_;
  scoped_refptr<HostContentSettingsMap> host_content_settings_map_;
};

}  // namespace

class EphemeralStorageServiceTest : public testing::Test {
 public:
  enum class ExpectFirstWindowOpenedCallback {
    kTrigger,
    kDontTrigger,
  };

  EphemeralStorageServiceTest()
      : task_environment_(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {
    // Pin the keepalive tests rely on rather than the feature's default.
    keepalive_feature_list_.InitAndEnableFeatureWithParameters(
        net::features::kBraveEphemeralStorageKeepAlive,
        {{"BraveEphemeralStorageKeepAliveTimeInSeconds", "30"}});
  }
  ~EphemeralStorageServiceTest() override = default;

  void SetUp() override {
    service_ = CreateEphemeralStorageService(context_, mock_delegate_,
                                             &mock_observer_);
  }

  void TearDown() override { ShutdownEphemeralStorageService(service_); }

  content::BrowserContext* browser_context() {
    return context_.browser_context();
  }
  PrefService* prefs() { return context_.prefs(); }
  HostContentSettingsMap* host_content_settings_map() {
    return context_.host_content_settings_map();
  }

  static std::unique_ptr<EphemeralStorageService> CreateEphemeralStorageService(
      TestContext& context,
      raw_ptr<MockDelegate>& mock_delegate_ptr,
      MockObserver* observer,
      std::optional<ExpectFirstWindowOpenedCallback>
          expect_first_window_opened_callback =
              ExpectFirstWindowOpenedCallback::kTrigger) {
    auto mock_delegate = std::make_unique<testing::StrictMock<MockDelegate>>();
    if (expect_first_window_opened_callback) {
      mock_delegate->ExpectRegisterFirstWindowOpenedCallback(
          base::OnceClosure(), expect_first_window_opened_callback ==
                                   ExpectFirstWindowOpenedCallback::kTrigger);
    }
    mock_delegate_ptr = mock_delegate.get();
    auto service = std::make_unique<EphemeralStorageService>(
        context.browser_context(), context.host_content_settings_map(),
        std::move(mock_delegate));
    if (observer) {
      service->AddObserver(observer);
    }
    return service;
  }

  void ShutdownEphemeralStorageService(
      std::unique_ptr<EphemeralStorageService>& service) {
    ASSERT_TRUE(service);
    mock_delegate_ = nullptr;
    service->Shutdown();
    service.reset();
  }

 protected:
  base::test::ScopedFeatureList keepalive_feature_list_;
  // TestBrowserContext requires the UI thread.
  content::BrowserTaskEnvironment task_environment_;
  TestContext context_;
  testing::StrictMock<MockObserver> mock_observer_;
  std::unique_ptr<EphemeralStorageService> service_;
  raw_ptr<MockDelegate> mock_delegate_ = nullptr;
  base::OnceClosure first_window_opened_callback_;
};

TEST_F(EphemeralStorageServiceTest, EphemeralCleanup) {
  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));
  // Create tld ephemeral lifetime.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
  // No callbacks should be called while the keepalive is active.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
        .WillRepeatedly(
            []() -> std::optional<base::ListValue> { return std::nullopt; });
    service_->TLDEphemeralLifetimeDestroyed(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
        StorageCleanupMode::kDefault);
    task_environment_.FastForwardBy(base::Seconds(10));
  }

  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));
  // Reopen tld ephemeral lifetime while the keepalive is active.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));

  // Again, no callbacks should be called while the keepalive is active.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    service_->TLDEphemeralLifetimeDestroyed(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
        StorageCleanupMode::kDefault);
    task_environment_.FastForwardBy(base::Seconds(20));
  }

  // Callbacks should be called after the timeout (10+20=30 seconds).
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    const auto key =
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);
    EXPECT_CALL(mock_observer_, OnCleanupTLDEphemeralArea(key));
    EXPECT_CALL(*mock_delegate_, CleanupTLDEphemeralArea(key));
    task_environment_.FastForwardBy(base::Seconds(10));
  }
}

#if BUILDFLAG(IS_ANDROID)
// Regression test: TriggerCurrentAppStateNotification() can be invoked (e.g.
// a JNI call from Activity lifecycle code racing with profile teardown)
// after Shutdown() has already reset delegate_ to null, while the
// KeyedService object itself is still alive. It must no-op instead of
// dereferencing the null delegate_.
TEST_F(EphemeralStorageServiceTest,
       TriggerCurrentAppStateNotificationAfterShutdownDoesNotCrash) {
  mock_delegate_ = nullptr;
  service_->Shutdown();

  // delegate_ is null at this point but service_ is still alive (it isn't
  // reset/destroyed like ShutdownEphemeralStorageService() would do).
  service_->TriggerCurrentAppStateNotification();
}
#endif  // BUILDFLAG(IS_ANDROID)

// Regression test: CleanupTLDFirstPartyStorage() can be invoked from a
// tab-bound caller (BraveShieldsTabHelper) racing with profile teardown,
// after Shutdown() has already reset delegate_ to null, while the
// KeyedService object itself is still alive. It must no-op instead of
// dereferencing the null delegate_.
TEST_F(EphemeralStorageServiceTest,
       CleanupTLDFirstPartyStorageAfterShutdownDoesNotCrash) {
  // kBraveShredFeature is disabled by default outside Android/iOS; enable it
  // so this call reaches the delegate_ use instead of returning early at the
  // feature check.
  base::test::ScopedFeatureList scoped_feature_list;
  scoped_feature_list.InitAndEnableFeature(
      brave_shields::features::kBraveShredFeature);

  mock_delegate_ = nullptr;
  service_->Shutdown();

  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());
  // delegate_ is null at this point but service_ is still alive (it isn't
  // reset/destroyed like ShutdownEphemeralStorageService() would do).
  service_->CleanupTLDFirstPartyStorage(url, storage_partition_config,
                                        /*enforced_by_user=*/true);
}

TEST_F(EphemeralStorageServiceTest,
       EphemeralCleanupNonDefaultStoragePartition) {
  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());
  const auto second_storage_partition_config =
      content::StoragePartitionConfig::Create(
          browser_context(), "partition_domain", "partition_name", false);
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));
  // Create tld ephemeral lifetime.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));
  // Create tld ephemeral lifetime in a different storage partition.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, second_storage_partition_config));

  // Callbacks should be called after the timeout, but only for the first
  // storage partition.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    const auto key =
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    EXPECT_CALL(mock_observer_, OnCleanupTLDEphemeralArea(key));
    EXPECT_CALL(*mock_delegate_, CleanupTLDEphemeralArea(key));
    EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
        .WillRepeatedly(
            []() -> std::optional<base::ListValue> { return std::nullopt; });
    service_->TLDEphemeralLifetimeDestroyed(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
        StorageCleanupMode::kDefault);
    task_environment_.FastForwardBy(base::Seconds(30));
  }

  // Trigger the cleanup for the second storage partition.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    const auto key =
        TLDEphemeralAreaKey::CreateForURL(url, second_storage_partition_config);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    EXPECT_CALL(mock_observer_, OnCleanupTLDEphemeralArea(key));
    EXPECT_CALL(*mock_delegate_, CleanupTLDEphemeralArea(key));
    service_->TLDEphemeralLifetimeDestroyed(
        TLDEphemeralAreaKey::CreateForURL(url, second_storage_partition_config),
        false, StorageCleanupMode::kDefault);
    task_environment_.FastForwardBy(base::Seconds(30));
  }
}

class EphemeralStorageServiceNoKeepAliveTest
    : public EphemeralStorageServiceTest {
 public:
  EphemeralStorageServiceNoKeepAliveTest() {
    scoped_feature_list_.InitAndDisableFeature(
        net::features::kBraveEphemeralStorageKeepAlive);
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

TEST_F(EphemeralStorageServiceNoKeepAliveTest, ImmediateCleanup) {
  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));
  // Create tld ephemeral lifetime.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));

  // Callbacks should be called right after the TLD is destroyed.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    const auto key =
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    EXPECT_CALL(mock_observer_, OnCleanupTLDEphemeralArea(key));
    EXPECT_CALL(*mock_delegate_, CleanupTLDEphemeralArea(key));
    service_->TLDEphemeralLifetimeDestroyed(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
        StorageCleanupMode::kDefault);
  }
}

TEST_F(EphemeralStorageServiceTest, IsScheduledForCleanupEmptyList) {
  EXPECT_FALSE(service_->IsScheduledForCleanup("a.com"));
}

TEST_F(EphemeralStorageServiceTest, IsScheduledForCleanupMatchesStringEntry) {
  {
    ScopedListPrefUpdate pref_update(prefs(),
                                     kFirstPartyStorageOriginsToCleanup);
    pref_update->Append(GURL("https://a.com").spec());
  }

  EXPECT_TRUE(service_->IsScheduledForCleanup("a.com"));
  EXPECT_FALSE(service_->IsScheduledForCleanup("b.com"));
}

TEST_F(EphemeralStorageServiceTest, IsScheduledForCleanupMatchesDictEntry) {
  {
    ScopedListPrefUpdate pref_update(prefs(),
                                     kFirstPartyStorageOriginsToCleanup);
    pref_update->Append(base::Value(base::DictValue()
                                        .Set("u", GURL("https://a.com").spec())
                                        .Set("pd", "partition_domain")
                                        .Set("pn", "partition_name")));
  }

  EXPECT_TRUE(service_->IsScheduledForCleanup("a.com"));
}

TEST_F(EphemeralStorageServiceTest,
       IsScheduledForCleanupIgnoresMalformedEntries) {
  {
    ScopedListPrefUpdate pref_update(prefs(),
                                     kFirstPartyStorageOriginsToCleanup);
    // Neither a string nor a dict.
    pref_update->Append(base::Value(42));
    // Dict missing the required "pd"/"pn" fields.
    pref_update->Append(
        base::Value(base::DictValue().Set("u", "https://b.com/")));
    // Invalid URL string.
    pref_update->Append(base::Value(std::string()));
    // The one well-formed entry we expect to find.
    pref_update->Append(GURL("https://a.com").spec());
  }

  EXPECT_TRUE(service_->IsScheduledForCleanup("a.com"));
  EXPECT_FALSE(service_->IsScheduledForCleanup("b.com"));
}

TEST_F(EphemeralStorageServiceTest,
       IsScheduledForCleanupOffTheRecordAlwaysFalse) {
  TestContext otr_env(/*is_off_the_record=*/true);
  auto otr_service = CreateEphemeralStorageService(
      otr_env, mock_delegate_, &mock_observer_, std::nullopt);

  {
    ScopedListPrefUpdate pref_update(otr_env.prefs(),
                                     kFirstPartyStorageOriginsToCleanup);
    pref_update->Append(GURL("https://a.com").spec());
  }

  EXPECT_FALSE(otr_service->IsScheduledForCleanup("a.com"));

  ShutdownEphemeralStorageService(otr_service);
}

class EphemeralStorageServiceForgetFirstPartyTest
    : public EphemeralStorageServiceTest {
 public:
  EphemeralStorageServiceForgetFirstPartyTest() {
    scoped_feature_list_.InitAndEnableFeature(
        net::features::kBraveForgetFirstPartyStorage);
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

TEST_F(EphemeralStorageServiceForgetFirstPartyTest, CleanupFirstPartyStorage) {
  struct TestCase {
    bool shields_enabled;
    bool forget_first_party;
    bool should_cleanup;
  } constexpr kTestCases[] = {
      {.shields_enabled = false,
       .forget_first_party = false,
       .should_cleanup = false},
      {.shields_enabled = true,
       .forget_first_party = false,
       .should_cleanup = false},
      {.shields_enabled = true,
       .forget_first_party = true,
       .should_cleanup = true},
      {.shields_enabled = false,
       .forget_first_party = true,
       .should_cleanup = false},
  };

  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());

  for (const auto& test_case : kTestCases) {
    SCOPED_TRACE(testing::Message()
                 << test_case.shields_enabled << test_case.forget_first_party
                 << test_case.should_cleanup);
    host_content_settings_map()->SetContentSettingDefaultScope(
        url, url, ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE,
        test_case.forget_first_party ? CONTENT_SETTING_BLOCK
                                     : CONTENT_SETTING_ALLOW);

    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    service_->TLDEphemeralLifetimeCreated(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);

    {
      ScopedVerifyAndClearExpectations verify(mock_delegate_);
      ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
      const auto key =
          TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);
      EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
          .WillOnce(testing::Return(std::nullopt));
      EXPECT_CALL(mock_observer_, OnCleanupTLDEphemeralArea(key));
      EXPECT_CALL(*mock_delegate_, CleanupTLDEphemeralArea(key))
          .Times(test_case.shields_enabled);
      EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(key))
          .Times(test_case.should_cleanup);
      EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
          .WillRepeatedly(
              []() -> std::optional<base::ListValue> { return std::nullopt; });
      service_->TLDEphemeralLifetimeDestroyed(
          TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config),
          !test_case.shields_enabled, StorageCleanupMode::kDefault);
      EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(),
                test_case.should_cleanup ? 1u : 0u);
      task_environment_.FastForwardBy(base::Seconds(30));
    }

    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  }
}

TEST_F(EphemeralStorageServiceForgetFirstPartyTest, CleanupOnRestart) {
  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());

  host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE,
      CONTENT_SETTING_BLOCK);

  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));
  // Create tld ephemeral lifetime.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
  EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));

  // Make sure prefs is filled with the origin to cleanup.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    service_->TLDEphemeralLifetimeDestroyed(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
        StorageCleanupMode::kDefault);
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 1u);
  }

  // Simulate a browser restart. No cleanup should happen at construction.
  {
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    ShutdownEphemeralStorageService(service_);

    service_ = CreateEphemeralStorageService(context_, mock_delegate_,
                                             &mock_observer_);
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 1u);
  }

  // Cleanup should happen in 5 seconds after the startup.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    const auto key =
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled()).Times(0);
    EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(key));
    EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
        .WillRepeatedly(
            []() -> std::optional<base::ListValue> { return std::nullopt; });
    task_environment_.FastForwardBy(base::Seconds(5));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  }
}

// A host without a registrable domain must be stored as its own origin, not as
// a scheme prepended to the ephemeral storage domain (which is already a
// serialized origin for such hosts).
TEST_F(EphemeralStorageServiceForgetFirstPartyTest,
       CleanupHostWithoutRegistrableDomain) {
  const GURL url("http://localhost:9000/path");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());
  const auto key =
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);
  ASSERT_EQ("http://localhost:9000", key.storage_domain);

  host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE,
      CONTENT_SETTING_BLOCK);

  EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
      .WillRepeatedly(
          []() -> std::optional<base::ListValue> { return std::nullopt; });
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(GURL("http://localhost:9000")))
      .Times(2)
      .WillRepeatedly(testing::Return(std::nullopt));
  service_->TLDEphemeralLifetimeCreated(key);
  service_->TLDEphemeralLifetimeDestroyed(key, false,
                                          StorageCleanupMode::kDefault);

  const auto& areas_to_cleanup =
      prefs()->GetList(kFirstPartyStorageOriginsToCleanup);
  ASSERT_EQ(areas_to_cleanup.size(), 1u);
  EXPECT_EQ(areas_to_cleanup.front().GetString(), "http://localhost:9000/");
  EXPECT_TRUE(service_->IsScheduledForCleanup("http://localhost:9000"));
  EXPECT_FALSE(service_->IsScheduledForCleanup("https://localhost:9000"));

  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    EXPECT_CALL(mock_observer_, OnCleanupTLDEphemeralArea(key));
    EXPECT_CALL(*mock_delegate_, CleanupTLDEphemeralArea(key));
    EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(key));
    task_environment_.FastForwardBy(base::Seconds(30));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  }
}

#if BUILDFLAG(IS_ANDROID)

TEST_F(EphemeralStorageServiceForgetFirstPartyTest, CleanupOnAppStateChange) {
  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());

  host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE,
      CONTENT_SETTING_BLOCK);

  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));
  // Create tld ephemeral lifetime.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
  EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));

  // Make sure prefs is filled with the origin to cleanup.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    service_->TLDEphemeralLifetimeDestroyed(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
        StorageCleanupMode::kDefault);
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 1u);
  }

  // Simulate a browser lifecycle change. Service stays alive and the
  // FirstWindowOpenedCallback must be registered on app status change. No
  // cleanup should happen at app state change.
  {
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);

    // Make sure that the FirstWindowOpenedCallback is registered on app state
    // change.
    mock_delegate_->ExpectRegisterFirstWindowOpenedCallback(
        base::OnceClosure(), false /* trigger_callback */);

    EXPECT_CALL(*mock_delegate_, TriggerCurrentAppStateNotification)
        .WillOnce(testing::Return());
    // Simulate app state change.
    service_->TriggerCurrentAppStateNotification();

    // The FirstWindowOpenedCallback should be triggered when app becomes
    // active.
    mock_delegate_->TriggerFirstWindowOpenedCallback();

    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 1u);
  }

  // Cleanup should happen in 5 seconds after the startup.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    const auto key =
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled()).Times(0);
    EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(key));
    EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
        .WillRepeatedly(
            []() -> std::optional<base::ListValue> { return std::nullopt; });
    task_environment_.FastForwardBy(base::Seconds(5));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  }
}

#endif  // BUILDFLAG(IS_ANDROID)

TEST_F(EphemeralStorageServiceForgetFirstPartyTest,
       PreventCleanupOnSessionRestore) {
  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());

  host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE,
      CONTENT_SETTING_BLOCK);

  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));
  // Create tld ephemeral lifetime.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
  EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));

  service_->TLDEphemeralLifetimeDestroyed(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
      StorageCleanupMode::kDefault);
  EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 1u);

  // Simulate a browser restart. No cleanup should happen at construction.
  {
    ShutdownEphemeralStorageService(service_);
    service_ = CreateEphemeralStorageService(context_, mock_delegate_,
                                             &mock_observer_);
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 1u);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    service_->TLDEphemeralLifetimeCreated(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  }

  // Cleanup should NOT happen in 5 seconds after the startup.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
        .WillRepeatedly(
            []() -> std::optional<base::ListValue> { return std::nullopt; });
    task_environment_.FastForwardBy(base::Seconds(5));
  }
}

TEST_F(EphemeralStorageServiceForgetFirstPartyTest,
       PreventCleanupOnSessionRestoreWithMultipleStoragePartitions) {
  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());
  const auto second_storage_partition_config =
      content::StoragePartitionConfig::Create(
          browser_context(), "partition_domain", "partition_name", false);

  host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE,
      CONTENT_SETTING_BLOCK);

  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .Times(2)
      .WillRepeatedly(testing::Return(std::nullopt));
  // Create tld ephemeral lifetime.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, second_storage_partition_config));
  EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillRepeatedly(testing::Return(std::nullopt));

  service_->TLDEphemeralLifetimeDestroyed(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
      StorageCleanupMode::kDefault);
  service_->TLDEphemeralLifetimeDestroyed(
      TLDEphemeralAreaKey::CreateForURL(url, second_storage_partition_config),
      false, StorageCleanupMode::kDefault);
  EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 2u);

  // Simulate a browser restart. No cleanup should happen at construction.
  {
    ShutdownEphemeralStorageService(service_);
    service_ = CreateEphemeralStorageService(context_, mock_delegate_,
                                             &mock_observer_);
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 2u);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    service_->TLDEphemeralLifetimeCreated(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 1u);
  }

  // Cleanup should happen only for the second storage partition in 5 seconds
  // after the startup.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    const auto key =
        TLDEphemeralAreaKey::CreateForURL(url, second_storage_partition_config);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));

    EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled()).Times(0);
    EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(key));
    EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
        .WillRepeatedly(
            []() -> std::optional<base::ListValue> { return std::nullopt; });
    task_environment_.FastForwardBy(base::Seconds(5));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  }
}

TEST_F(EphemeralStorageServiceForgetFirstPartyTest,
       PreventCleanupIfNoWindowsOpened) {
  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());

  host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE,
      CONTENT_SETTING_BLOCK);

  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));
  // Create tld ephemeral lifetime.
  service_->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
  EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);

  // Make sure prefs is filled with the origin to cleanup.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));

    service_->TLDEphemeralLifetimeDestroyed(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
        StorageCleanupMode::kDefault);
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 1u);
  }

  // Simulate a browser restart. No cleanup should happen at construction.
  {
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    ShutdownEphemeralStorageService(service_);

    service_ = CreateEphemeralStorageService(
        context_, mock_delegate_, &mock_observer_,
        ExpectFirstWindowOpenedCallback::kDontTrigger);
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 1u);
  }

  // Cleanup should NOT happen in 5 seconds after the startup.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    task_environment_.FastForwardBy(base::Seconds(5));
  }

  // Trigger the first window opened callback.
  mock_delegate_->TriggerFirstWindowOpenedCallback();

  // Cleanup should happen in the next 5 seconds after the window is opened.
  {
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
    const auto key =
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled()).Times(0);
    EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(key));
    EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
        .WillRepeatedly(
            []() -> std::optional<base::ListValue> { return std::nullopt; });
    task_environment_.FastForwardBy(base::Seconds(5));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
  }
}

TEST_F(EphemeralStorageServiceForgetFirstPartyTest, OffTheRecordSkipsPrefs) {
  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());

  MockDelegate* default_profile_delegate = mock_delegate_;
  EXPECT_CALL(*default_profile_delegate, GetCleanupOnStartupUrls())
      .WillRepeatedly(
          []() -> std::optional<base::ListValue> { return std::nullopt; });

  TestContext otr_env(/*is_off_the_record=*/true);

  auto otr_service = CreateEphemeralStorageService(
      otr_env, mock_delegate_, &mock_observer_, std::nullopt);
  otr_env.host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE,
      CONTENT_SETTING_BLOCK);

  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url)).Times(0);
  // Create tld ephemeral lifetime.
  otr_service->TLDEphemeralLifetimeCreated(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
  EXPECT_EQ(otr_env.prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(),
            0u);
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
      .WillOnce(testing::Return(std::nullopt));

  otr_service->TLDEphemeralLifetimeDestroyed(
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config), false,
      StorageCleanupMode::kDefault);
  EXPECT_EQ(otr_env.prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(),
            0u);

  // Simulate a browser restart. No cleanup should happen at all.
  {
    ShutdownEphemeralStorageService(otr_service);
    otr_service = CreateEphemeralStorageService(otr_env, mock_delegate_,
                                                &mock_observer_, std::nullopt);
    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    task_environment_.FastForwardBy(base::Seconds(5));
  }

  ShutdownEphemeralStorageService(otr_service);
}

class EphemeralStorageServiceAutoShredForgetFirstPartyTest
    : public EphemeralStorageServiceTest {
 public:
  EphemeralStorageServiceAutoShredForgetFirstPartyTest() = default;
  void SetUp() override {
    scoped_feature_list_.InitWithFeatureStates({
        {net::features::kBraveForgetFirstPartyStorage, true},
        {brave_shields::features::kBraveShredFeature, true},
    });
    brave_shields::RegisterShieldsP3ALocalPrefs(local_state_.registry());
    brave_shields::RegisterShieldsP3AProfilePrefs(context_.prefs()->registry());
    EphemeralStorageServiceTest::SetUp();
    brave_shields_settings_service_ =
        std::make_unique<brave_shields::BraveShieldsSettingsService>(
            *host_content_settings_map(), &local_state_, prefs());
  }

  brave_shields::BraveShieldsSettingsService* brave_shields_settings_service() {
    return brave_shields_settings_service_.get();
  }

  // Recreates the service to simulate a restart, which schedules the startup
  // cleanup using the current state of prefs.
  void RestartServiceAndScheduleStartupCleanup() {
    ShutdownEphemeralStorageService(service_);
    service_ = CreateEphemeralStorageService(
        context_, mock_delegate_, &mock_observer_,
        ExpectFirstWindowOpenedCallback::kTrigger);
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
  TestingPrefServiceSimple local_state_;
  std::unique_ptr<brave_shields::BraveShieldsSettingsService>
      brave_shields_settings_service_;
};

TEST_F(EphemeralStorageServiceAutoShredForgetFirstPartyTest,
       CleanupFirstPartyStorage) {
  struct TestCase {
    const char* name;
    bool shields_enabled;
    bool forget_first_party;
    std::optional<brave_shields::mojom::AutoShredMode> auto_shred_mode;
    size_t cleanup_list_size;
    size_t cleanup_list_size_after_wait;
    bool should_cleanup_ephemeral_area;
    bool should_cleanup_1p_storage;
    bool should_call_observer;
    StorageCleanupMode cleanup_source;
    int is_shred_browsing_history_calls;
    std::optional<bool> is_shred_browsing_history_result;
    int cleanup_browsing_history_calls;
  } constexpr kTestCases[] = {
      {.name = "Case: Shields disabled, no forget first party",
       .shields_enabled = false,
       .forget_first_party = false,
       .auto_shred_mode = std::nullopt,
       .cleanup_list_size = 0,
       .cleanup_list_size_after_wait = 0,
       .should_cleanup_ephemeral_area = false,
       .should_cleanup_1p_storage = false,
       .should_call_observer = true,
       .cleanup_source = StorageCleanupMode::kDefault,
       .is_shred_browsing_history_calls = 0,
       .is_shred_browsing_history_result = std::nullopt,
       .cleanup_browsing_history_calls = 0},
      {.name = "Case: Shields enabled, no forget first party",
       .shields_enabled = true,
       .forget_first_party = false,
       .auto_shred_mode = std::nullopt,
       .cleanup_list_size = 0,
       .cleanup_list_size_after_wait = 0,
       .should_cleanup_ephemeral_area = true,
       .should_cleanup_1p_storage = false,
       .should_call_observer = true,
       .cleanup_source = StorageCleanupMode::kDefault,
       .is_shred_browsing_history_calls = 0,
       .is_shred_browsing_history_result = std::nullopt,
       .cleanup_browsing_history_calls = 0},
      {.name = "Case: Shields enabled, forget first party, no AutoShred",
       .shields_enabled = true,
       .forget_first_party = true,
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::NEVER,
       .cleanup_list_size = 0,
       .cleanup_list_size_after_wait = 0,
       .should_cleanup_ephemeral_area = true,
       .should_cleanup_1p_storage = false,
       .should_call_observer = true,
       .cleanup_source = StorageCleanupMode::kDefault,
       .is_shred_browsing_history_calls = 0,
       .is_shred_browsing_history_result = std::nullopt,
       .cleanup_browsing_history_calls = 0},
      {.name = "Case: Shields enabled, ManualShred, skip Browsing History",
       .shields_enabled = true,
       .forget_first_party = true,
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::NEVER,
       .cleanup_list_size = 0,
       .cleanup_list_size_after_wait = 0,
       .should_cleanup_ephemeral_area = true,
       .should_cleanup_1p_storage = true,
       .should_call_observer = true,
       .cleanup_source = StorageCleanupMode::kImmediateShred,
       .is_shred_browsing_history_calls = 1,
       .is_shred_browsing_history_result = false,
       .cleanup_browsing_history_calls = 0},
      {.name = "Case: Shields enabled, ManualShred, clean Browsing History",
       .shields_enabled = true,
       .forget_first_party = true,
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::NEVER,
       .cleanup_list_size = 0,
       .cleanup_list_size_after_wait = 0,
       .should_cleanup_ephemeral_area = true,
       .should_cleanup_1p_storage = true,
       .should_call_observer = true,
       .cleanup_source = StorageCleanupMode::kImmediateShred,
       .is_shred_browsing_history_calls = 1,
       .is_shred_browsing_history_result = true,
       .cleanup_browsing_history_calls = 1},
      {.name = "Case: Shields disabled, ManualShred, clean Browsing History",
       .shields_enabled = false,
       .forget_first_party = true,
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::NEVER,
       .cleanup_list_size = 0,
       .cleanup_list_size_after_wait = 0,
       .should_cleanup_ephemeral_area = true,
       .should_cleanup_1p_storage = true,
       .should_call_observer = true,
       .cleanup_source = StorageCleanupMode::kImmediateShred,
       .is_shred_browsing_history_calls = 1,
       .is_shred_browsing_history_result = true,
       .cleanup_browsing_history_calls = 1},
      {.name = "Case: Shields enabled, no forget first party, AutoShred "
               "LAST_TAB_CLOSED",
       .shields_enabled = true,
       .forget_first_party = true,
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::LAST_TAB_CLOSED,
       .cleanup_list_size = 1,
       .cleanup_list_size_after_wait = 0,
       .should_cleanup_ephemeral_area = true,
       .should_cleanup_1p_storage = true,
       .should_call_observer = true,
       .cleanup_source = StorageCleanupMode::kDefault,
       .is_shred_browsing_history_calls = 1,
       .is_shred_browsing_history_result = true,
       .cleanup_browsing_history_calls = 1},
      {.name = "Case: Shields enabled, no forget first party, AutoShred "
               "LAST_TAB_CLOSED",
       .shields_enabled = true,
       .forget_first_party = false,
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::LAST_TAB_CLOSED,
       .cleanup_list_size = 1,
       .cleanup_list_size_after_wait = 0,
       .should_cleanup_ephemeral_area = true,
       .should_cleanup_1p_storage = true,
       .should_call_observer = true,
       .cleanup_source = StorageCleanupMode::kDefault,
       .is_shred_browsing_history_calls = 1,
       .is_shred_browsing_history_result = true,
       .cleanup_browsing_history_calls = 1},
      {
          .name =
              "Case: Shields enabled, forget first party, AutoShred APP_EXIT",
          .shields_enabled = true,
          .forget_first_party = true,
          .auto_shred_mode = brave_shields::mojom::AutoShredMode::APP_EXIT,
          .cleanup_list_size = 1,
          .cleanup_list_size_after_wait = 1,
          .should_cleanup_ephemeral_area = false,
          .should_cleanup_1p_storage = false,
          .should_call_observer = false,
          .cleanup_source = StorageCleanupMode::kOnExitShred,
          .is_shred_browsing_history_calls = 1,
          .is_shred_browsing_history_result = false,
          .cleanup_browsing_history_calls = 0,
      },
  };

  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());

  for (const auto& test_case : kTestCases) {
    SCOPED_TRACE(testing::Message() << test_case.name);

    brave_shields_settings_service()->SetForgetFirstPartyStorageEnabled(
        test_case.forget_first_party, url);

    prefs()->ClearPref(content_settings::kBraveRemember1PStorageMigration);
    content_settings::BravePrefProvider provider(prefs(), false /* incognito */,
                                                 true /* store_last_modified */,
                                                 false /* restore_session */);

    if (test_case.auto_shred_mode) {
      brave_shields_settings_service()->SetAutoShredMode(
          test_case.auto_shred_mode.value(), url);
    }

    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(std::nullopt));
    service_->TLDEphemeralLifetimeCreated(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);

    {
      ScopedVerifyAndClearExpectations verify(mock_delegate_);
      ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
      const auto key =
          TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);
      if (!test_case.is_shred_browsing_history_result.has_value()) {
        EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled())
            .Times(test_case.is_shred_browsing_history_calls);
      } else {
        EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled())
            .Times(test_case.is_shred_browsing_history_calls)
            .WillRepeatedly(testing::Return(
                test_case.is_shred_browsing_history_result.value()));
      }
      EXPECT_CALL(*mock_delegate_, CleanupTLDBrowsingHistory)
          .Times(test_case.cleanup_browsing_history_calls);

      EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
          .WillOnce(testing::Return(test_case.auto_shred_mode));
      EXPECT_CALL(mock_observer_, OnCleanupTLDEphemeralArea(key))
          .Times(test_case.should_call_observer);
      EXPECT_CALL(*mock_delegate_, CleanupTLDEphemeralArea(key))
          .Times(test_case.should_cleanup_ephemeral_area);
      EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(key))
          .Times(test_case.should_cleanup_1p_storage);
      EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
          .WillRepeatedly(
              []() -> std::optional<base::ListValue> { return std::nullopt; });
      service_->TLDEphemeralLifetimeDestroyed(
          TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config),
          !test_case.shields_enabled, test_case.cleanup_source);
      EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(),
                test_case.cleanup_list_size);
      task_environment_.FastForwardBy(base::Seconds(30));
      EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(),
                test_case.cleanup_list_size_after_wait);
    }
    provider.ShutdownOnUIThread();
  }
}

TEST_F(EphemeralStorageServiceAutoShredForgetFirstPartyTest, CleanupOnRestart) {
  struct TestCase {
    const char* name;
    std::optional<brave_shields::mojom::AutoShredMode> auto_shred_mode;
    bool forget_first_party;
    bool saved_to_cleanup_list;
    int on_cleanup_tld_ephemeral_calls;
    int cleanup_tld_ephemeral_calls;
    int cleanup_first_party_calls;
    StorageCleanupMode cleanup_source;
    int is_shred_browsing_history_calls;
    std::optional<bool> is_shred_browsing_history_result;
    int cleanup_browsing_history_calls;
  } constexpr kTestCases[] = {
      {.name = "Simple forgetful mode",
       .auto_shred_mode = std::nullopt,
       .forget_first_party = true,
       .saved_to_cleanup_list = true,
       .on_cleanup_tld_ephemeral_calls = 0,
       .cleanup_tld_ephemeral_calls = 0,
       .cleanup_first_party_calls = 1,
       .cleanup_source = StorageCleanupMode::kDefault,
       .is_shred_browsing_history_calls = 0,
       .is_shred_browsing_history_result = std::nullopt,
       .cleanup_browsing_history_calls = 0},
      {.name = "AutoShred: APP_EXIT mode",
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::APP_EXIT,
       .forget_first_party = true,
       .saved_to_cleanup_list = true,
       .on_cleanup_tld_ephemeral_calls = 0,
       .cleanup_tld_ephemeral_calls = 0,
       .cleanup_first_party_calls = 1,
       .cleanup_source = StorageCleanupMode::kOnExitShred,
       .is_shred_browsing_history_calls = 1,
       .is_shred_browsing_history_result = true,
       .cleanup_browsing_history_calls = 1},
      {.name = "AutoShred: APP_EXIT mode, Cleanup Browser History disabled",
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::APP_EXIT,
       .forget_first_party = true,
       .saved_to_cleanup_list = true,
       .on_cleanup_tld_ephemeral_calls = 0,
       .cleanup_tld_ephemeral_calls = 0,
       .cleanup_first_party_calls = 1,
       .cleanup_source = StorageCleanupMode::kOnExitShred,
       .is_shred_browsing_history_calls = 1,
       .is_shred_browsing_history_result = false,
       .cleanup_browsing_history_calls = 0},
      {.name = "AutoShred: LAST_TAB_CLOSED mode",
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::LAST_TAB_CLOSED,
       .forget_first_party = false,
       .saved_to_cleanup_list = true,
       .on_cleanup_tld_ephemeral_calls = 0,
       .cleanup_tld_ephemeral_calls = 0,
       .cleanup_first_party_calls = 1,
       .cleanup_source = StorageCleanupMode::kDefault,
       .is_shred_browsing_history_calls = 1,
       .is_shred_browsing_history_result = true,
       .cleanup_browsing_history_calls = 1},
      {.name =
           "AutoShred: LAST_TAB_CLOSED mode, Cleanup Browser History disabled",
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::LAST_TAB_CLOSED,
       .forget_first_party = false,
       .saved_to_cleanup_list = true,
       .on_cleanup_tld_ephemeral_calls = 0,
       .cleanup_tld_ephemeral_calls = 0,
       .cleanup_first_party_calls = 1,
       .cleanup_source = StorageCleanupMode::kDefault,
       .is_shred_browsing_history_calls = 1,
       .is_shred_browsing_history_result = false,
       .cleanup_browsing_history_calls = 0},
      {.name = "AutoShred: NEVER mode",
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::NEVER,
       .forget_first_party = false,
       .saved_to_cleanup_list = false,
       .on_cleanup_tld_ephemeral_calls = 0,
       .cleanup_tld_ephemeral_calls = 0,
       .cleanup_first_party_calls = 0,
       .cleanup_source = StorageCleanupMode::kDefault,
       .is_shred_browsing_history_calls = 0,
       .is_shred_browsing_history_result = std::nullopt,
       .cleanup_browsing_history_calls = 0},
  };

  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());

  for (const auto& test_case : kTestCases) {
    SCOPED_TRACE(testing::Message() << test_case.name);

    brave_shields_settings_service()->SetForgetFirstPartyStorageEnabled(
        test_case.forget_first_party, url);

    prefs()->ClearPref(content_settings::kBraveRemember1PStorageMigration);
    content_settings::BravePrefProvider provider(prefs(), false /* incognito */,
                                                 true /* store_last_modified */,
                                                 false /* restore_session */);

    if (test_case.auto_shred_mode) {
      brave_shields_settings_service()->SetAutoShredMode(
          test_case.auto_shred_mode.value(), url);
    }

    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(test_case.auto_shred_mode));
    // Create tld ephemeral lifetime.
    service_->TLDEphemeralLifetimeCreated(
        TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config));
    EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(), 0u);
    // Make sure prefs is filled with the origin to cleanup.
    {
      ScopedVerifyAndClearExpectations verify(mock_delegate_);
      ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);

      EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
          .WillOnce(testing::Return(test_case.auto_shred_mode));

      EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled())
          .Times(test_case.is_shred_browsing_history_calls);
      EXPECT_CALL(*mock_delegate_, CleanupTLDBrowsingHistory).Times(0);

      service_->TLDEphemeralLifetimeDestroyed(
          TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config),
          false, test_case.cleanup_source);
      EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(),
                test_case.saved_to_cleanup_list ? 1u : 0u);
    }

    // Simulate a browser restart. No cleanup should happen at construction.
    {
      ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
      ShutdownEphemeralStorageService(service_);

      service_ = CreateEphemeralStorageService(
          context_, mock_delegate_, &mock_observer_,
          ExpectFirstWindowOpenedCallback::kTrigger);
      ScopedVerifyAndClearExpectations verify(mock_delegate_);
      EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(),
                test_case.saved_to_cleanup_list ? 1u : 0u);
    }

    // Cleanup should happen in 5 seconds or immediately after the startup.
    {
      ScopedVerifyAndClearExpectations verify(mock_delegate_);
      ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);
      const auto key =
          TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);

      if (test_case.auto_shred_mode !=
          brave_shields::mojom::AutoShredMode::NEVER) {
        EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
            .WillOnce(testing::Return(test_case.auto_shred_mode));
      }

      if (!test_case.is_shred_browsing_history_result.has_value()) {
        EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled())
            .Times(test_case.is_shred_browsing_history_calls);
      } else {
        EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled())
            .Times(test_case.is_shred_browsing_history_calls)
            .WillRepeatedly(testing::Return(
                test_case.is_shred_browsing_history_result.value()));
      }
      EXPECT_CALL(*mock_delegate_, CleanupTLDBrowsingHistory)
          .Times(test_case.cleanup_browsing_history_calls);

      EXPECT_CALL(mock_observer_, OnCleanupTLDEphemeralArea(key))
          .Times(test_case.on_cleanup_tld_ephemeral_calls);
      EXPECT_CALL(*mock_delegate_, CleanupTLDEphemeralArea(key))
          .Times(test_case.cleanup_tld_ephemeral_calls);
      EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(key))
          .Times(test_case.cleanup_first_party_calls);
      EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
          .WillRepeatedly(
              []() -> std::optional<base::ListValue> { return std::nullopt; });
      if (test_case.auto_shred_mode ==
          brave_shields::mojom::AutoShredMode::APP_EXIT) {
        service_->ScheduleFirstPartyStorageAreasCleanupOnStartup();
      }
      task_environment_.FastForwardBy(base::Seconds(5));
      EXPECT_EQ(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).size(),
                0u);
    }
    provider.ShutdownOnUIThread();
  }
}

TEST_F(EphemeralStorageServiceAutoShredForgetFirstPartyTest,
       CleanupOnStartupUrlsFromDelegate) {
  struct TestCase {
    const char* name;
    std::optional<brave_shields::mojom::AutoShredMode> auto_shred_mode;
    std::optional<bool> is_shred_browsing_history_result;
    int cleanup_browsing_history_calls;
  } constexpr kTestCases[] = {
      {.name = "AutoShred: APP_EXIT, browsing history shred enabled",
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::APP_EXIT,
       .is_shred_browsing_history_result = true,
       .cleanup_browsing_history_calls = 1},
      {.name = "AutoShred: APP_EXIT, browsing history shred disabled",
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::APP_EXIT,
       .is_shred_browsing_history_result = false,
       .cleanup_browsing_history_calls = 0},
      {.name = "AutoShred: NEVER",
       .auto_shred_mode = brave_shields::mojom::AutoShredMode::NEVER,
       .is_shred_browsing_history_result = std::nullopt,
       .cleanup_browsing_history_calls = 0},
      {.name = "AutoShred: no mode",
       .auto_shred_mode = std::nullopt,
       .is_shred_browsing_history_result = std::nullopt,
       .cleanup_browsing_history_calls = 0},
  };

  const GURL url("https://a.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());
  const auto key =
      TLDEphemeralAreaKey::CreateForURL(url, storage_partition_config);

  for (const auto& test_case : kTestCases) {
    SCOPED_TRACE(testing::Message() << test_case.name);
    RestartServiceAndScheduleStartupCleanup();

    ScopedVerifyAndClearExpectations verify(mock_delegate_);
    ScopedVerifyAndClearExpectations verify_observer(&mock_observer_);

    // The url is not in the prefs cleanup list, the delegate is the only
    // source of it.
    EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
        .WillOnce([spec = url.spec()]() -> std::optional<base::ListValue> {
          return base::ListValue().Append(spec);
        });
    EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(key));
    EXPECT_CALL(*mock_delegate_, GetAutoShredMode(url))
        .WillOnce(testing::Return(test_case.auto_shred_mode));
    if (test_case.is_shred_browsing_history_result.has_value()) {
      EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled())
          .WillOnce(testing::Return(
              test_case.is_shred_browsing_history_result.value()));
    } else {
      EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled()).Times(0);
    }
    EXPECT_CALL(*mock_delegate_, CleanupTLDBrowsingHistory(key))
        .Times(test_case.cleanup_browsing_history_calls);

    task_environment_.FastForwardBy(base::Seconds(5));
  }
}

TEST_F(EphemeralStorageServiceAutoShredForgetFirstPartyTest,
       CleanupOnStartupDoesntCleanupDelegateUrlTwice) {
  const GURL pref_url("https://a.com");
  const GURL delegate_url("https://b.com");
  const auto storage_partition_config =
      content::StoragePartitionConfig::CreateDefault(browser_context());
  const auto pref_key =
      TLDEphemeralAreaKey::CreateForURL(pref_url, storage_partition_config);
  const auto delegate_key =
      TLDEphemeralAreaKey::CreateForURL(delegate_url, storage_partition_config);

  prefs()->SetList(kFirstPartyStorageOriginsToCleanup,
                   base::ListValue().Append(pref_url.spec()));
  RestartServiceAndScheduleStartupCleanup();

  ScopedVerifyAndClearExpectations verify(mock_delegate_);
  // The delegate reports a url which is already in the prefs cleanup list.
  EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
      .WillOnce([pref_spec = pref_url.spec(),
                 delegate_spec =
                     delegate_url.spec()]() -> std::optional<base::ListValue> {
        return base::ListValue().Append(pref_spec).Append(delegate_spec);
      });
  EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(pref_key));
  EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea(delegate_key));
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(pref_url))
      .WillOnce(testing::Return(brave_shields::mojom::AutoShredMode::APP_EXIT));
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode(delegate_url))
      .WillOnce(testing::Return(brave_shields::mojom::AutoShredMode::APP_EXIT));
  EXPECT_CALL(*mock_delegate_, IsShredBrowsingHistoryEnabled())
      .Times(2)
      .WillRepeatedly(testing::Return(false));

  task_environment_.FastForwardBy(base::Seconds(5));
  EXPECT_TRUE(prefs()->GetList(kFirstPartyStorageOriginsToCleanup).empty());
}

TEST_F(EphemeralStorageServiceAutoShredForgetFirstPartyTest,
       CleanupOnStartupIgnoresInvalidDelegateUrls) {
  ScopedVerifyAndClearExpectations verify(mock_delegate_);
  EXPECT_CALL(*mock_delegate_, GetCleanupOnStartupUrls())
      .WillOnce([]() -> std::optional<base::ListValue> {
        return base::ListValue()
            .Append("")
            .Append("not a url")
            .Append(42)
            .Append(base::DictValue().Set("u", "https://a.com/"));
      });
  EXPECT_CALL(*mock_delegate_, CleanupFirstPartyStorageArea).Times(0);
  EXPECT_CALL(*mock_delegate_, GetAutoShredMode).Times(0);

  task_environment_.FastForwardBy(base::Seconds(5));
}

}  // namespace ephemeral_storage
