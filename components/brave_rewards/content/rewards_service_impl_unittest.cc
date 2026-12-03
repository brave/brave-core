/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_rewards/content/rewards_service_impl.h"

#include <memory>
#include <string>
#include <utility>

#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/notreached.h"
#include "base/run_loop.h"
#include "base/scoped_observation.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_policy/policy_initialization_waiter.h"
#include "brave/components/brave_rewards/content/rewards_p3a.h"
#include "brave/components/brave_rewards/content/rewards_service_observer.h"
#include "brave/components/brave_rewards/core/mojom/rewards.mojom.h"
#include "brave/components/brave_rewards/core/mojom/rewards_engine.mojom-test-utils.h"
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
class FakeRewardsEngine : public mojom::RewardsEngineInterceptorForTesting {
 public:
  FakeRewardsEngine() = default;
  ~FakeRewardsEngine() override { Disconnect(); }

  // Binds this fake engine to the given associated receiver and client remote.
  void Bind(
      mojo::PendingAssociatedReceiver<mojom::RewardsEngine> engine_receiver,
      mojo::PendingAssociatedRemote<mojom::RewardsEngineClient> client_remote) {
    Disconnect();
    connected_ = true;
    receiver_.Bind(std::move(engine_receiver));
    receiver_.set_disconnect_handler(base::BindOnce(
        &FakeRewardsEngine::OnDisconnected, base::Unretained(this)));
    client_.Bind(std::move(client_remote));
  }

  // Closes the engine Mojo endpoints and drops any pending callbacks.
  void Disconnect() {
    receiver_.reset();
    client_.reset();
    pending_initialize_callback_.Reset();
    pending_shutdown_callback_.Reset();
    connected_ = false;
  }

  // Controls whether Initialize completes immediately or stays pending.
  void set_defer_initialize(bool defer) { defer_initialize_ = defer; }

  // Controls whether Shutdown completes immediately or stays pending.
  void set_defer_shutdown(bool defer) { defer_shutdown_ = defer; }

  // Completes a deferred Initialize call with the given result.
  void CompleteInitialize(mojom::Result result = mojom::Result::OK) {
    ASSERT_TRUE(pending_initialize_callback_);
    std::move(pending_initialize_callback_).Run(result);
  }

  // Completes a deferred Shutdown call with the given result.
  void CompleteShutdown(mojom::Result result = mojom::Result::OK) {
    ASSERT_TRUE(pending_shutdown_callback_);
    std::move(pending_shutdown_callback_).Run(result);
  }

  // Runs the message loop until Initialize has been called at least
  // expected_count times.
  void WaitForInitialize(int expected_count = 1) {
    while (initialize_count_ < expected_count) {
      base::RunLoop run_loop;
      on_initialize_closure_ = run_loop.QuitClosure();
      run_loop.Run();
    }
  }

  // Runs the message loop until Shutdown has been called at least
  // expected_count times.
  void WaitForShutdown(int expected_count = 1) {
    while (shutdown_count_ < expected_count) {
      base::RunLoop run_loop;
      on_shutdown_closure_ = run_loop.QuitClosure();
      run_loop.Run();
    }
  }

  // Runs the message loop until the engine Mojo receiver disconnects.
  void WaitForDisconnect() {
    while (connected_) {
      base::RunLoop run_loop;
      on_disconnect_closure_ = run_loop.QuitClosure();
      run_loop.Run();
    }
  }

  // Returns whether the engine Mojo receiver is currently connected.
  bool is_connected() const { return connected_; }

  // Returns how many times Initialize was called.
  int initialize_count() const { return initialize_count_; }

  // Returns how many times CreateRewardsWallet was called.
  int create_wallet_count() const { return create_wallet_count_; }

  // Returns how many times Shutdown was called.
  int shutdown_count() const { return shutdown_count_; }

  // Returns the associated client remote for simulating engine-to-service
  // calls.
  mojo::AssociatedRemote<mojom::RewardsEngineClient>& client() {
    return client_;
  }

  void Initialize(InitializeCallback callback) override {
    ++initialize_count_;
    if (defer_initialize_) {
      pending_initialize_callback_ = std::move(callback);
    } else {
      std::move(callback).Run(mojom::Result::OK);
    }
    if (on_initialize_closure_) {
      std::move(on_initialize_closure_).Run();
    }
  }

  void CreateRewardsWallet(const std::string& country,
                           CreateRewardsWalletCallback callback) override {
    ++create_wallet_count_;
    std::move(callback).Run(mojom::CreateRewardsWalletResult::kSuccess);
  }

  void GetRewardsParameters(GetRewardsParametersCallback callback) override {
    std::move(callback).Run(mojom::RewardsParameters::New());
  }

  void GetExternalWallet(GetExternalWalletCallback callback) override {
    std::move(callback).Run(nullptr);
  }

  void Shutdown(ShutdownCallback callback) override {
    ++shutdown_count_;
    if (defer_shutdown_) {
      pending_shutdown_callback_ = std::move(callback);
    } else {
      std::move(callback).Run(mojom::Result::OK);
    }
    if (on_shutdown_closure_) {
      std::move(on_shutdown_closure_).Run();
    }
  }

 private:
  mojom::RewardsEngine* GetForwardingInterface() override { NOTREACHED(); }

  void OnDisconnected() {
    pending_initialize_callback_.Reset();
    pending_shutdown_callback_.Reset();
    connected_ = false;
    if (on_disconnect_closure_) {
      std::move(on_disconnect_closure_).Run();
    }
  }

  InitializeCallback pending_initialize_callback_;
  ShutdownCallback pending_shutdown_callback_;
  base::OnceClosure on_initialize_closure_;
  base::OnceClosure on_shutdown_closure_;
  base::OnceClosure on_disconnect_closure_;
  mojo::AssociatedReceiver<mojom::RewardsEngine> receiver_{this};
  mojo::AssociatedRemote<mojom::RewardsEngineClient> client_;
  bool connected_ = false;
  bool defer_initialize_ = false;
  bool defer_shutdown_ = false;
  int initialize_count_ = 0;
  int create_wallet_count_ = 0;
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

  // Simulates an unexpected utility process disconnect.
  void Disconnect() {
    receiver_.reset();
    engine_->Disconnect();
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

// Observer recording lifecycle callbacks emitted by RewardsServiceImpl.
class TestRewardsServiceObserver : public RewardsServiceObserver {
 public:
  void OnRewardsInitialized(RewardsService* rewards_service) override {
    ++initialized_count_;
    if (on_initialized_closure_) {
      std::move(on_initialized_closure_).Run();
    }
  }

  void OnCompleteReset(const bool success) override {
    ++complete_reset_count_;
    last_complete_reset_success_ = success;
  }

  // Runs the message loop until OnRewardsInitialized has been called at least
  // expected_count times.
  void WaitForInitialized(int expected_count = 1) {
    while (initialized_count_ < expected_count) {
      base::RunLoop run_loop;
      on_initialized_closure_ = run_loop.QuitClosure();
      run_loop.Run();
    }
  }

  // Returns how many times OnRewardsInitialized was called.
  int initialized_count() const { return initialized_count_; }

  // Returns how many times OnCompleteReset was called.
  int complete_reset_count() const { return complete_reset_count_; }

  // Returns the success value from the most recent OnCompleteReset call.
  bool last_complete_reset_success() const {
    return last_complete_reset_success_;
  }

 private:
  base::OnceClosure on_initialized_closure_;
  int initialized_count_ = 0;
  int complete_reset_count_ = 0;
  bool last_complete_reset_success_ = false;
};

}  // namespace

// Unit tests for RewardsServiceImpl lifecycle and support gating.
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
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)
  }

  void TearDown() override {
    observation_.Reset();
    if (service_) {
      service_->Shutdown();
      service_.reset();
    }
  }

 protected:
  // Creates a RewardsServiceImpl wired to the in-process fake engine factory.
  void CreateService(policy::PolicyService* policy_service = nullptr) {
    observation_.Reset();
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
    service_->SetBindEngineFactoryCallbackForTesting(base::BindRepeating(
        &FakeRewardsEngineFactory::Bind, base::Unretained(&engine_factory_)));
    observation_.Observe(service_.get());
  }

  // Flushes prior Mojo calls on the engine pipe by awaiting a round-trip.
  void FlushEngine() {
    base::test::TestFuture<mojom::RewardsParametersPtr> params_future;
    service_->GetRewardsParameters(params_future.GetCallback());
    ASSERT_TRUE(params_future.Wait());
  }

  content::BrowserTaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  base::ScopedTempDir profile_dir_;
  TestingPrefServiceSimple prefs_;
  FakeRewardsEngine engine_;
  FakeRewardsEngineFactory engine_factory_{&engine_};
  TestRewardsServiceObserver observer_;
  std::unique_ptr<RewardsServiceImpl> service_;
  base::ScopedObservation<RewardsService, RewardsServiceObserver> observation_{
      &observer_};
#if BUILDFLAG(IS_ANDROID)
  base::test::ScopedFeatureList scoped_feature_list_;
#endif
};

TEST_F(RewardsServiceImplTest, StartsEngineWhenEnabled) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();

  EXPECT_TRUE(service_->IsInitialized());
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);
  EXPECT_EQ(engine_.initialize_count(), 1);
}

TEST_F(RewardsServiceImplTest, DoesNotStartEngineWhenUnsupportedRegionAtStart) {
  brave_l10n::test::ScopedDefaultLocale locale("es_CU");
  base::HistogramTester histogram_tester;

  prefs_.SetBoolean(prefs::kEnabled, true);
  CreateService();
  service_->Init();

  EXPECT_EQ(engine_factory_.create_engine_count(), 0);
  EXPECT_FALSE(service_->IsInitialized());
  histogram_tester.ExpectTotalCount(p3a::kAdTypesEnabledHistogramName, 0);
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

  EXPECT_EQ(engine_factory_.create_engine_count(), 0);
  EXPECT_FALSE(service_->IsInitialized());

  observation_.Reset();
  service_->Shutdown();
  service_.reset();
}

TEST_F(RewardsServiceImplTest, CoalescesConcurrentStopEngineCalls) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  base::HistogramTester startup_histograms;

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();
  FlushEngine();
  EXPECT_FALSE(
      startup_histograms.GetAllSamples(p3a::kTipsSentHistogramName).empty());

  base::HistogramTester stop_histograms;
  base::test::TestFuture<mojom::Result> stop_future_1;
  base::test::TestFuture<mojom::Result> stop_future_2;
  service_->StopEngine(stop_future_1.GetCallback());
  service_->StopEngine(stop_future_2.GetCallback());

  EXPECT_EQ(stop_future_1.Get(), mojom::Result::OK);
  EXPECT_EQ(stop_future_2.Get(), mojom::Result::OK);
  EXPECT_EQ(engine_.shutdown_count(), 1);
  engine_.WaitForDisconnect();
  EXPECT_FALSE(engine_.is_connected());
  stop_histograms.ExpectTotalCount(p3a::kTipsSentHistogramName, 0);
}

TEST_F(RewardsServiceImplTest, FailsPendingCreateRewardsWalletOnStopEngine) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  engine_.set_defer_initialize(true);

  CreateService();
  service_->Init();

  base::test::TestFuture<mojom::CreateRewardsWalletResult> wallet_future;
  service_->CreateRewardsWallet("US", wallet_future.GetCallback());
  engine_.WaitForInitialize();
  EXPECT_FALSE(service_->IsInitialized());

  base::test::TestFuture<mojom::Result> stop_future;
  service_->StopEngine(stop_future.GetCallback());

  EXPECT_EQ(stop_future.Get(), mojom::Result::OK);
  EXPECT_EQ(wallet_future.Get(), mojom::CreateRewardsWalletResult::kUnexpected);
  EXPECT_FALSE(service_->IsInitialized());
}

TEST_F(RewardsServiceImplTest, RestartsEngineAfterDisconnectWhileRunning) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();
  EXPECT_TRUE(service_->IsInitialized());
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);

  engine_factory_.Disconnect();
  task_environment_.FastForwardBy(base::Seconds(9));
  EXPECT_FALSE(service_->IsInitialized());
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);

  task_environment_.FastForwardBy(base::Seconds(1));
  observer_.WaitForInitialized(2);
  EXPECT_TRUE(service_->IsInitialized());
  EXPECT_EQ(engine_factory_.create_engine_count(), 2);
  EXPECT_EQ(engine_.initialize_count(), 2);
}

TEST_F(RewardsServiceImplTest, DoesNotRestartAfterDisconnectWhileStopping) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  engine_.set_defer_shutdown(true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();

  base::test::TestFuture<mojom::Result> stop_future;
  service_->StopEngine(stop_future.GetCallback());
  engine_.WaitForShutdown();

  engine_factory_.Disconnect();
  EXPECT_EQ(stop_future.Get(), mojom::Result::FAILED);
  EXPECT_FALSE(service_->IsInitialized());

  task_environment_.FastForwardBy(base::Seconds(15));
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);
  EXPECT_FALSE(service_->IsInitialized());
}

TEST_F(RewardsServiceImplTest, IgnoresLateInitializeDuringStopEngine) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  engine_.set_defer_initialize(true);
  engine_.set_defer_shutdown(true);

  CreateService();
  service_->Init();
  engine_.WaitForInitialize();
  EXPECT_FALSE(service_->IsInitialized());

  base::test::TestFuture<mojom::Result> stop_future;
  service_->StopEngine(stop_future.GetCallback());
  engine_.WaitForShutdown();

  engine_.CompleteInitialize(mojom::Result::OK);
  task_environment_.FastForwardBy(base::Seconds(1));
  EXPECT_FALSE(service_->IsInitialized());
  EXPECT_EQ(observer_.initialized_count(), 0);

  engine_.CompleteShutdown(mojom::Result::OK);
  EXPECT_EQ(stop_future.Get(), mojom::Result::OK);
  EXPECT_FALSE(service_->IsInitialized());
  EXPECT_EQ(observer_.initialized_count(), 0);
}

TEST_F(RewardsServiceImplTest,
       RejectsCreateRewardsWalletWhileStoppingAndAfterShutdown) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  engine_.set_defer_shutdown(true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();

  base::test::TestFuture<mojom::Result> stop_future;
  service_->StopEngine(stop_future.GetCallback());
  engine_.WaitForShutdown();

  base::test::TestFuture<mojom::CreateRewardsWalletResult>
      stopping_wallet_future;
  service_->CreateRewardsWallet("US", stopping_wallet_future.GetCallback());
  EXPECT_EQ(stopping_wallet_future.Get(),
            mojom::CreateRewardsWalletResult::kUnexpected);
  EXPECT_EQ(engine_.create_wallet_count(), 0);

  engine_.CompleteShutdown(mojom::Result::OK);
  EXPECT_EQ(stop_future.Get(), mojom::Result::OK);

  service_->Shutdown();

  base::test::TestFuture<mojom::CreateRewardsWalletResult>
      shutdown_wallet_future;
  service_->CreateRewardsWallet("US", shutdown_wallet_future.GetCallback());
  EXPECT_EQ(shutdown_wallet_future.Get(),
            mojom::CreateRewardsWalletResult::kUnexpected);
  EXPECT_EQ(engine_.create_wallet_count(), 0);

  observation_.Reset();
  service_.reset();
}

TEST_F(RewardsServiceImplTest, FlushesPendingCreateRewardsWalletOnShutdown) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  engine_.set_defer_initialize(true);

  CreateService();
  service_->Init();

  base::test::TestFuture<mojom::CreateRewardsWalletResult> wallet_future;
  service_->CreateRewardsWallet("US", wallet_future.GetCallback());
  engine_.WaitForInitialize();
  EXPECT_FALSE(wallet_future.IsReady());

  service_->Shutdown();
  EXPECT_TRUE(wallet_future.IsReady());
  EXPECT_EQ(wallet_future.Get(), mojom::CreateRewardsWalletResult::kUnexpected);

  observation_.Reset();
  service_.reset();
}

TEST_F(RewardsServiceImplTest, CoalescesConcurrentCompleteResetCalls) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  engine_.set_defer_shutdown(true);
  base::HistogramTester startup_histograms;

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();
  FlushEngine();
  EXPECT_FALSE(
      startup_histograms.GetAllSamples(p3a::kTipsSentHistogramName).empty());

  base::HistogramTester reset_histograms;
  base::test::TestFuture<bool> reset_future_1;
  base::test::TestFuture<bool> reset_future_2;
  service_->CompleteReset(reset_future_1.GetCallback());
  service_->CompleteReset(reset_future_2.GetCallback());
  engine_.WaitForShutdown();

  engine_.CompleteShutdown(mojom::Result::OK);
  EXPECT_TRUE(reset_future_1.Get());
  EXPECT_TRUE(reset_future_2.Get());
  EXPECT_EQ(engine_.shutdown_count(), 1);
  EXPECT_EQ(observer_.complete_reset_count(), 1);
  EXPECT_TRUE(observer_.last_complete_reset_success());
  EXPECT_FALSE(service_->IsInitialized());
  reset_histograms.ExpectTotalCount(p3a::kTipsSentHistogramName, 1);
}

TEST_F(RewardsServiceImplTest, FailsPendingCompleteResetOnShutdown) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  engine_.set_defer_shutdown(true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();

  base::test::TestFuture<bool> reset_future;
  service_->CompleteReset(reset_future.GetCallback());
  engine_.WaitForShutdown();
  EXPECT_FALSE(reset_future.IsReady());

  service_->Shutdown();
  EXPECT_TRUE(reset_future.IsReady());
  EXPECT_FALSE(reset_future.Get());
  EXPECT_EQ(observer_.complete_reset_count(), 0);

  observation_.Reset();
  service_.reset();
}

TEST_F(RewardsServiceImplTest, FailsPendingStopEngineOnShutdown) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  engine_.set_defer_shutdown(true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();

  base::test::TestFuture<mojom::Result> stop_future;
  service_->StopEngine(stop_future.GetCallback());
  engine_.WaitForShutdown();
  EXPECT_FALSE(stop_future.IsReady());

  service_->Shutdown();
  EXPECT_TRUE(stop_future.IsReady());
  EXPECT_EQ(stop_future.Get(), mojom::Result::FAILED);

  observation_.Reset();
  service_.reset();
}

TEST_F(RewardsServiceImplTest, CompleteResetJoinsInFlightStopEngine) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);
  engine_.set_defer_shutdown(true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();

  base::test::TestFuture<mojom::Result> stop_future;
  base::test::TestFuture<mojom::CreateRewardsWalletResult> wallet_future;
  service_->StopEngine(base::BindOnce(
      [](RewardsServiceImpl* service,
         base::OnceCallback<void(mojom::Result)> stop_cb,
         base::OnceCallback<void(mojom::CreateRewardsWalletResult)> wallet_cb,
         mojom::Result result) {
        service->CreateRewardsWallet("US", std::move(wallet_cb));
        std::move(stop_cb).Run(result);
      },
      service_.get(), stop_future.GetCallback(), wallet_future.GetCallback()));
  engine_.WaitForShutdown();

  base::test::TestFuture<bool> reset_future;
  service_->CompleteReset(reset_future.GetCallback());
  EXPECT_EQ(engine_.shutdown_count(), 1);

  engine_.CompleteShutdown(mojom::Result::OK);
  EXPECT_EQ(stop_future.Get(), mojom::Result::OK);
  EXPECT_EQ(wallet_future.Get(), mojom::CreateRewardsWalletResult::kUnexpected);
  EXPECT_TRUE(reset_future.Get());
  EXPECT_EQ(observer_.complete_reset_count(), 1);
  EXPECT_TRUE(observer_.last_complete_reset_success());
  EXPECT_EQ(engine_.create_wallet_count(), 0);
}

TEST_F(RewardsServiceImplTest, StopEngineCancelsPendingRestartAfterDisconnect) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);

  engine_factory_.Disconnect();
  task_environment_.FastForwardBy(base::Seconds(5));
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);

  base::test::TestFuture<mojom::Result> stop_future;
  service_->StopEngine(stop_future.GetCallback());
  EXPECT_EQ(stop_future.Get(), mojom::Result::OK);

  task_environment_.FastForwardBy(base::Seconds(10));
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);
  EXPECT_FALSE(service_->IsInitialized());
}

TEST_F(RewardsServiceImplTest,
       CompleteResetCancelsPendingRestartAfterDisconnect) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);

  engine_factory_.Disconnect();
  task_environment_.FastForwardBy(base::Seconds(5));
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);

  base::test::TestFuture<bool> reset_future;
  service_->CompleteReset(reset_future.GetCallback());
  EXPECT_TRUE(reset_future.Get());

  task_environment_.FastForwardBy(base::Seconds(10));
  EXPECT_EQ(engine_factory_.create_engine_count(), 1);
  EXPECT_FALSE(service_->IsInitialized());
}

TEST_F(RewardsServiceImplTest, ShutdownWithInFlightClientRequestDoesNotCrash) {
  brave_l10n::test::ScopedDefaultLocale locale("en_US");
  prefs_.SetBoolean(prefs::kEnabled, true);

  CreateService();
  service_->Init();
  observer_.WaitForInitialized();

  engine_.client()->CreatorPrefixStoreContains("test", base::DoNothing());
  engine_.client().FlushForTesting();

  service_->Shutdown();
  observation_.Reset();
  service_.reset();
}

}  // namespace brave_rewards
