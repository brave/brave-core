/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_rewards/content/rewards_service_impl.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_policy/policy_initialization_waiter.h"
#include "brave/components/brave_rewards/content/rewards_p3a.h"
#include "brave/components/brave_rewards/core/mojom/rewards.mojom.h"
#include "brave/components/brave_rewards/core/mojom/rewards_engine.mojom.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/components/brave_rewards/core/pref_registry.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/l10n/common/test/scoped_default_locale.h"
#include "brave/components/services/bat_rewards/public/interfaces/rewards_engine_factory.mojom.h"
#include "build/build_config.h"
#include "components/policy/core/common/mock_policy_service.h"
#include "components/policy/core/common/policy_namespace.h"
#include "components/policy/core/common/policy_service.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "components/regional_capabilities/regional_capabilities_prefs.h"
#include "content/public/test/browser_task_environment.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "mojo/public/cpp/bindings/pending_associated_receiver.h"
#include "mojo/public/cpp/bindings/pending_associated_remote.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "net/base/net_errors.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#endif

#if BUILDFLAG(IS_ANDROID)
#include "base/test/scoped_feature_list.h"
#include "brave/components/brave_rewards/core/features.h"
#endif

namespace brave_rewards {

namespace {

using ::testing::_;
using ::testing::Return;

// In-process fake RewardsEngine for unit testing RewardsServiceImpl lifecycle.
class FakeRewardsEngine : public mojom::RewardsEngine {
 public:
  FakeRewardsEngine() = default;
  ~FakeRewardsEngine() override { receiver_.reset(); }

  // Binds this fake engine to the given associated receiver and client remote.
  void Bind(
      mojo::PendingAssociatedReceiver<mojom::RewardsEngine> engine_receiver,
      mojo::PendingAssociatedRemote<mojom::RewardsEngineClient> client_remote) {
    receiver_.reset();
    client_.reset();
    connected_ = true;
    receiver_.Bind(std::move(engine_receiver));
    receiver_.set_disconnect_handler(base::BindOnce(
        &FakeRewardsEngine::OnDisconnected, base::Unretained(this)));
    client_.Bind(std::move(client_remote));
  }

  // Controls whether Initialize completes immediately or stays pending.
  void set_defer_initialize(bool defer) { defer_initialize_ = defer; }

  // Returns whether the engine Mojo receiver is currently connected.
  bool is_connected() const { return connected_; }

  // Returns how many times Initialize was called.
  int initialize_count() const { return initialize_count_; }

  // Returns how many times Shutdown was called.
  int shutdown_count() const { return shutdown_count_; }

  void Initialize(InitializeCallback callback) override {
    ++initialize_count_;
    if (defer_initialize_) {
      pending_initialize_callback_ = std::move(callback);
      return;
    }
    std::move(callback).Run(mojom::Result::OK);
  }

  void GetEnvironment(GetEnvironmentCallback callback) override {
    std::move(callback).Run(mojom::Environment::kStaging);
  }

  void CreateRewardsWallet(const std::string& country,
                           CreateRewardsWalletCallback callback) override {
    std::move(callback).Run(mojom::CreateRewardsWalletResult::kSuccess);
  }

  void GetRewardsParameters(GetRewardsParametersCallback callback) override {
    std::move(callback).Run(mojom::RewardsParameters::New());
  }

  void FetchUICards(FetchUICardsCallback callback) override {
    std::move(callback).Run(std::nullopt);
  }

  void GetPublisherMinVisitTime(
      GetPublisherMinVisitTimeCallback callback) override {
    std::move(callback).Run(0);
  }

  void GetPublisherMinVisits(GetPublisherMinVisitsCallback callback) override {
    std::move(callback).Run(0);
  }

  void GetReconcileStamp(GetReconcileStampCallback callback) override {
    std::move(callback).Run(0);
  }

  void SetPublisherExclude(const std::string& publisher_key,
                           mojom::PublisherExclude exclude,
                           SetPublisherExcludeCallback callback) override {
    std::move(callback).Run(mojom::Result::OK);
  }

  void RestorePublishers(RestorePublishersCallback callback) override {
    std::move(callback).Run(mojom::Result::OK);
  }

  void SetPublisherMinVisitTime(int32_t min_visit_time) override {}

  void SetPublisherMinVisits(int32_t min_visits) override {}

  void GetBalanceReport(mojom::ActivityMonth month,
                        int32_t year,
                        GetBalanceReportCallback callback) override {
    std::move(callback).Run(mojom::Result::OK, nullptr);
  }

  void NotifyPublisherPageVisit(uint64_t tab_id,
                                mojom::VisitDataPtr visit_data,
                                const std::string& publisher_blob) override {}

  void GetPublisherBanner(const std::string& publisher_id,
                          GetPublisherBannerCallback callback) override {
    std::move(callback).Run(nullptr);
  }

  void OneTimeTip(const std::string& publisher_id,
                  double amount,
                  OneTimeTipCallback callback) override {
    std::move(callback).Run(mojom::Result::OK);
  }

  void RemoveRecurringTip(const std::string& publisher_key,
                          RemoveRecurringTipCallback callback) override {
    std::move(callback).Run(mojom::Result::OK);
  }

  void GetCreationStamp(GetCreationStampCallback callback) override {
    std::move(callback).Run(0);
  }

  void GetRewardsInternalsInfo(
      GetRewardsInternalsInfoCallback callback) override {
    std::move(callback).Run(mojom::RewardsInternalsInfo::New());
  }

  void SaveRecurringTip(mojom::RecurringTipPtr info,
                        SaveRecurringTipCallback callback) override {
    std::move(callback).Run(mojom::Result::OK);
  }

  void SendContribution(const std::string& publisher_id,
                        double amount,
                        bool set_monthly,
                        SendContributionCallback callback) override {
    std::move(callback).Run(true);
  }

  void GetRecurringTips(GetRecurringTipsCallback callback) override {
    std::move(callback).Run({});
  }

  void GetOneTimeTips(GetOneTimeTipsCallback callback) override {
    std::move(callback).Run({});
  }

  void GetActivityInfoList(uint32_t start,
                           uint32_t limit,
                           mojom::ActivityInfoFilterPtr filter,
                           GetActivityInfoListCallback callback) override {
    std::move(callback).Run({});
  }

  void GetPublishersVisitedCount(
      GetPublishersVisitedCountCallback callback) override {
    std::move(callback).Run(0);
  }

  void GetExcludedList(GetExcludedListCallback callback) override {
    std::move(callback).Run({});
  }

  void RefreshPublisher(const std::string& publisher_key,
                        RefreshPublisherCallback callback) override {
    std::move(callback).Run(mojom::PublisherStatus::NOT_VERIFIED);
  }

  void StartContributionsForTesting() override {}

  void IsPublisherRegistered(const std::string& publisher_id,
                             IsPublisherRegisteredCallback callback) override {
    std::move(callback).Run(false);
  }

  void GetPublisherInfo(const std::string& publisher_key,
                        GetPublisherInfoCallback callback) override {
    std::move(callback).Run(mojom::Result::NOT_FOUND, nullptr);
  }

  void GetPublisherPanelInfo(const std::string& publisher_key,
                             GetPublisherPanelInfoCallback callback) override {
    std::move(callback).Run(mojom::Result::NOT_FOUND, nullptr);
  }

  void SavePublisherInfo(uint64_t window_id,
                         mojom::PublisherInfoPtr publisher_info,
                         SavePublisherInfoCallback callback) override {
    std::move(callback).Run(mojom::Result::OK);
  }

  void GetShareURL(const base::flat_map<std::string, std::string>& args,
                   GetShareURLCallback callback) override {
    std::move(callback).Run("");
  }

  void FetchBalance(FetchBalanceCallback callback) override {
    std::move(callback).Run(nullptr);
  }

  void GetExternalWallet(GetExternalWalletCallback callback) override {
    std::move(callback).Run(nullptr);
  }

  void BeginExternalWalletLogin(
      const std::string& wallet_type,
      BeginExternalWalletLoginCallback callback) override {
    std::move(callback).Run(nullptr);
  }

  void ConnectExternalWallet(
      const std::string& wallet_type,
      const base::flat_map<std::string, std::string>& args,
      ConnectExternalWalletCallback callback) override {
    std::move(callback).Run(mojom::ConnectExternalWalletResult::kSuccess);
  }

  void GetAllContributions(GetAllContributionsCallback callback) override {
    std::move(callback).Run({});
  }

  void Shutdown(ShutdownCallback callback) override {
    ++shutdown_count_;
    std::move(callback).Run(mojom::Result::OK);
  }

  void GetEventLogs(GetEventLogsCallback callback) override {
    std::move(callback).Run({});
  }

  void GetRewardsWallet(GetRewardsWalletCallback callback) override {
    std::move(callback).Run(nullptr);
  }

 private:
  void OnDisconnected() { connected_ = false; }

  InitializeCallback pending_initialize_callback_;
  mojo::AssociatedReceiver<mojom::RewardsEngine> receiver_{this};
  mojo::AssociatedRemote<mojom::RewardsEngineClient> client_;
  bool connected_ = false;
  bool defer_initialize_ = false;
  int initialize_count_ = 0;
  int shutdown_count_ = 0;
};

// In-process fake RewardsEngineFactory backed by FakeRewardsEngine.
class FakeRewardsEngineFactory : public mojom::RewardsEngineFactory {
 public:
  explicit FakeRewardsEngineFactory(FakeRewardsEngine* engine)
      : engine_(engine) {}
  ~FakeRewardsEngineFactory() override = default;

  // Binds this factory to the given pending receiver.
  void Bind(mojo::PendingReceiver<mojom::RewardsEngineFactory> receiver) {
    receiver_.reset();
    receiver_.Bind(std::move(receiver));
  }

  // Returns how many times CreateRewardsEngine was called.
  int create_engine_count() const { return create_engine_count_; }

  void CreateRewardsEngine(
      mojo::PendingAssociatedReceiver<mojom::RewardsEngine> engine_receiver,
      mojo::PendingAssociatedRemote<mojom::RewardsEngineClient> client_remote,
      mojom::RewardsEngineOptionsPtr options,
      CreateRewardsEngineCallback callback) override {
    ++create_engine_count_;
    engine_->Bind(std::move(engine_receiver), std::move(client_remote));
    std::move(callback).Run();
  }

 private:
  raw_ptr<FakeRewardsEngine> engine_;
  mojo::Receiver<mojom::RewardsEngineFactory> receiver_{this};
  int create_engine_count_ = 0;
};

}  // namespace

// Unit tests for RewardsServiceImpl support gating and lifecycle transitions.
class RewardsServiceImplTest : public ::testing::Test {
 public:
  RewardsServiceImplTest() = default;
  ~RewardsServiceImplTest() override = default;

  void SetUp() override {
#if BUILDFLAG(IS_ANDROID)
    scoped_feature_list_.InitAndEnableFeature(features::kBraveRewards);
#endif
    ASSERT_TRUE(profile_dir_.CreateUniqueTempDir());

    RegisterProfilePrefs(prefs_.registry());
    prefs_.registry()->RegisterIntegerPref(
        regional_capabilities::prefs::kCountryIDAtInstall, 0);
#if BUILDFLAG(ENABLE_BRAVE_ADS)
    prefs_.registry()->RegisterBooleanPref(
        brave_ads::prefs::kNotificationsEnabled, false);
    prefs_.registry()->RegisterBooleanPref(brave_ads::prefs::kSponsoredEnabled,
                                           false);
#endif
  }

  void TearDown() override {
    if (service_) {
      service_->Shutdown();
      service_.reset();
    }
  }

 protected:
  // Creates a RewardsServiceImpl wired to the in-process fake engine factory.
  void CreateService(policy::PolicyService* policy_service = nullptr) {
    auto waiter = std::make_unique<brave_policy::PolicyInitializationWaiter>(
        policy_service);
    service_ = std::make_unique<RewardsServiceImpl>(
        &prefs_, profile_dir_.GetPath(), /*favicon_service=*/nullptr,
        /*os_crypt=*/nullptr, std::move(waiter), RequestImageCallback(),
        CancelImageRequestCallback(), /*storage_partition=*/nullptr
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
        ,
        /*brave_wallet_service=*/nullptr
#endif
    );
    service_->SetEngineEnvForTesting();
    service_->ForTestingSetBindEngineFactoryCallback(base::BindRepeating(
        &FakeRewardsEngineFactory::Bind, base::Unretained(&engine_factory_)));
  }

  content::BrowserTaskEnvironment task_environment_;
  base::ScopedTempDir profile_dir_;
  TestingPrefServiceSimple prefs_;
  FakeRewardsEngine engine_;
  FakeRewardsEngineFactory engine_factory_{&engine_};
  std::unique_ptr<RewardsServiceImpl> service_;
#if BUILDFLAG(IS_ANDROID)
  base::test::ScopedFeatureList scoped_feature_list_;
#endif
};

TEST_F(RewardsServiceImplTest, DoesNotStartEngineWhenUnsupportedRegionAtStart) {
  brave_l10n::test::ScopedDefaultLocale locale("es_CU");
  base::HistogramTester histogram_tester;

  prefs_.SetBoolean(prefs::kEnabled, true);
  CreateService();
  service_->Init();

  EXPECT_EQ(engine_factory_.create_engine_count(), 0);
  EXPECT_FALSE(service_->IsInitialized());
  histogram_tester.ExpectTotalCount(p3a::kAdTypesEnabledHistogramName, 0);

  base::test::TestFuture<mojom::CreateRewardsWalletResult> wallet_future;
  service_->CreateRewardsWallet("US", wallet_future.GetCallback());
  EXPECT_EQ(wallet_future.Get(), mojom::CreateRewardsWalletResult::kUnexpected);
  EXPECT_EQ(engine_factory_.create_engine_count(), 0);
}

TEST_F(RewardsServiceImplTest, DoesNotStartEngineWhenDisabledByPolicyAtStart) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  prefs_.SetManagedPref(prefs::kDisabledByPolicy, base::Value(true));

  CreateService();
  service_->Init();

  EXPECT_EQ(engine_factory_.create_engine_count(), 0);
  EXPECT_FALSE(service_->IsInitialized());
  EXPECT_TRUE(service_->GetCountryCode().empty());
  EXPECT_TRUE(service_->GetExternalWalletProviders().empty());
  EXPECT_TRUE(service_->GetExternalWalletType().empty());

  base::test::TestFuture<std::vector<std::string>> countries_future;
  service_->GetAvailableCountries(countries_future.GetCallback());
  EXPECT_TRUE(countries_future.Get().empty());

  base::test::TestFuture<mojom::CreateRewardsWalletResult> wallet_future;
  service_->CreateRewardsWallet("US", wallet_future.GetCallback());
  EXPECT_EQ(wallet_future.Get(), mojom::CreateRewardsWalletResult::kUnexpected);
  EXPECT_EQ(engine_factory_.create_engine_count(), 0);
}

TEST_F(RewardsServiceImplTest, DefersStartUntilPolicyInitialized) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);

  policy::MockPolicyService mock_policy_service;
  policy::PolicyService::Observer* policy_observer = nullptr;
  EXPECT_CALL(mock_policy_service,
              IsInitializationComplete(policy::POLICY_DOMAIN_CHROME))
      .WillOnce(Return(false));
  EXPECT_CALL(mock_policy_service, AddObserver(policy::POLICY_DOMAIN_CHROME, _))
      .WillOnce(
          [&](policy::PolicyDomain, policy::PolicyService::Observer* observer) {
            policy_observer = observer;
          });
  EXPECT_CALL(mock_policy_service,
              RemoveObserver(policy::POLICY_DOMAIN_CHROME, _))
      .WillOnce(
          [&](policy::PolicyDomain, policy::PolicyService::Observer* observer) {
            EXPECT_EQ(observer, policy_observer);
            policy_observer = nullptr;
          });

  CreateService(&mock_policy_service);
  service_->Init();

  ASSERT_NE(policy_observer, nullptr);
  EXPECT_EQ(engine_factory_.create_engine_count(), 0);

  prefs_.SetManagedPref(prefs::kDisabledByPolicy, base::Value(true));
  policy_observer->OnPolicyServiceInitialized(policy::POLICY_DOMAIN_CHROME);

  base::test::TestFuture<mojom::CreateRewardsWalletResult> wallet_future;
  service_->CreateRewardsWallet("US", wallet_future.GetCallback());
  EXPECT_EQ(wallet_future.Get(), mojom::CreateRewardsWalletResult::kUnexpected);
  EXPECT_EQ(engine_factory_.create_engine_count(), 0);
  EXPECT_FALSE(service_->IsInitialized());

  service_->Shutdown();
  service_.reset();
}

TEST_F(RewardsServiceImplTest, StopsEngineWhenDisabledByPolicyDynamically) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  base::HistogramTester startup_histograms;

  CreateService();
  service_->Init();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return service_->IsInitialized() &&
           !startup_histograms.GetAllSamples(p3a::kTipsSentHistogramName)
                .empty();
  }));

  EXPECT_EQ(engine_factory_.create_engine_count(), 1);
  EXPECT_EQ(engine_.initialize_count(), 1);

  base::HistogramTester histogram_tester;
  prefs_.SetManagedPref(prefs::kDisabledByPolicy, base::Value(true));

  EXPECT_FALSE(service_->IsInitialized());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return engine_.shutdown_count() == 1 && !engine_.is_connected();
  }));

  histogram_tester.ExpectTotalCount(p3a::kTipsSentHistogramName, 0);

  base::test::TestFuture<mojom::RewardsParametersPtr> params_future;
  service_->GetRewardsParameters(params_future.GetCallback());
  EXPECT_FALSE(params_future.Get());

  base::test::TestFuture<mojom::CreateRewardsWalletResult> wallet_future;
  service_->CreateRewardsWallet("US", wallet_future.GetCallback());
  EXPECT_EQ(wallet_future.Get(), mojom::CreateRewardsWalletResult::kUnexpected);
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);

  auto request = mojom::UrlRequest::New();
  request->url = "https://example.com/";
  base::test::TestFuture<mojom::UrlResponsePtr> url_future;
  static_cast<mojom::RewardsEngineClient*>(service_.get())
      ->LoadURL(std::move(request), url_future.GetCallback());
  auto response = url_future.Take();
  ASSERT_TRUE(response);
  EXPECT_EQ(response->status_code, -1);
  EXPECT_EQ(response->error, net::ErrorToString(net::ERR_ABORTED));
}

TEST_F(RewardsServiceImplTest, RestartsEngineWhenPolicyReEnables) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);

  CreateService();
  service_->Init();
  ASSERT_TRUE(base::test::RunUntil([&] { return service_->IsInitialized(); }));

  prefs_.SetManagedPref(prefs::kDisabledByPolicy, base::Value(true));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return engine_.shutdown_count() == 1; }));
  EXPECT_FALSE(service_->IsInitialized());

  prefs_.RemoveManagedPref(prefs::kDisabledByPolicy);
  ASSERT_TRUE(base::test::RunUntil([&] { return service_->IsInitialized(); }));
  EXPECT_EQ(engine_factory_.create_engine_count(), 2);
}

TEST_F(RewardsServiceImplTest, StopsEngineWhenRegionBecomesUnsupported) {
  brave_l10n::test::ScopedDefaultLocale us_locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);

  CreateService();
  service_->Init();
  ASSERT_TRUE(base::test::RunUntil([&] { return service_->IsInitialized(); }));

  {
    brave_l10n::test::ScopedDefaultLocale cu_locale("es_CU");
    service_->OnSupportStatusChanged();

    EXPECT_FALSE(service_->IsInitialized());
    ASSERT_TRUE(
        base::test::RunUntil([&] { return engine_.shutdown_count() == 1; }));

    base::test::TestFuture<mojom::CreateRewardsWalletResult> wallet_future;
    service_->CreateRewardsWallet("US", wallet_future.GetCallback());
    EXPECT_EQ(wallet_future.Get(),
              mojom::CreateRewardsWalletResult::kUnexpected);
    EXPECT_EQ(engine_factory_.create_engine_count(), 1);
  }
}

TEST_F(RewardsServiceImplTest,
       FailsPendingCreateRewardsWalletWhenDisabledDuringStartup) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  engine_.set_defer_initialize(true);

  CreateService();
  service_->Init();

  base::test::TestFuture<mojom::CreateRewardsWalletResult> wallet_future;
  service_->CreateRewardsWallet("US", wallet_future.GetCallback());
  ASSERT_TRUE(
      base::test::RunUntil([&] { return engine_.initialize_count() == 1; }));
  EXPECT_FALSE(service_->IsInitialized());

  prefs_.SetManagedPref(prefs::kDisabledByPolicy, base::Value(true));

  EXPECT_EQ(wallet_future.Get(), mojom::CreateRewardsWalletResult::kUnexpected);
  EXPECT_FALSE(service_->IsInitialized());
}

}  // namespace brave_rewards
