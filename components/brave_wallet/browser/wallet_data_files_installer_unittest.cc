/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/wallet_data_files_installer.h"

#include <optional>
#include <utility>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_path_override.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "brave/components/brave_component_updater/browser/mock_on_demand_updater.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/brave_wallet_constants.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service_delegate.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/tx_service.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "components/component_updater/component_updater_paths.h"
#include "components/component_updater/mock_component_updater_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "components/update_client/crx_update_item.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

#define FPL(x) FILE_PATH_LITERAL(x)

namespace brave_wallet {

namespace {

constexpr char kComponentId[] = "bbckkcdiepaecefgfnibemejliemjnio";

class MockWalletDataFilesInstallerDelegateImpl
    : public WalletDataFilesInstallerDelegate {
 public:
  MockWalletDataFilesInstallerDelegateImpl() = default;

  explicit MockWalletDataFilesInstallerDelegateImpl(
      component_updater::ComponentUpdateService* cus)
      : cus_(cus) {}

  ~MockWalletDataFilesInstallerDelegateImpl() override = default;

  component_updater::ComponentUpdateService* GetComponentUpdater() override {
    return cus_.get();
  }

 private:
  raw_ptr<component_updater::ComponentUpdateService> cus_;
};

class MockBraveWalletServiceDelegateImpl
    : public TestBraveWalletServiceDelegate {
 public:
  MockBraveWalletServiceDelegateImpl() = default;
  ~MockBraveWalletServiceDelegateImpl() override = default;

  using GetImportInfoCallback =
      BraveWalletServiceDelegate::GetImportInfoCallback;
  void GetImportInfoFromExternalWallet(
      mojom::ExternalWalletType type,
      const std::string& password,
      GetImportInfoCallback callback) override {
    std::move(callback).Run(
        base::ok(ImportInfo({kMnemonicDivideCruise, false, 1})));
  }
};

}  // namespace

class WalletDataFilesInstallerUnitTest : public testing::Test {
 public:
  WalletDataFilesInstallerUnitTest()
      : task_environment_(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  ~WalletDataFilesInstallerUnitTest() override = default;

  void SetUp() override {
    // Other wallet tests can unlock the process-wide installer or populate the
    // registry before this fixture runs.
    installer().Reset();
    registry()->ResetForTesting();

    RegisterProfilePrefs(prefs_.registry());
    RegisterLocalStatePrefs(local_state_.registry());
    RegisterProfilePrefsForMigration(prefs_.registry());
    RegisterLocalStatePrefsForMigration(local_state_.registry());

    brave_wallet_service_ = std::make_unique<BraveWalletService>(
        url_loader_factory_.GetSafeWeakWrapper(),
        std::make_unique<MockBraveWalletServiceDelegateImpl>(), &prefs_,
        &local_state_);

    cus_ = std::make_unique<component_updater::MockComponentUpdateService>();
    installer().SetDelegate(
        std::make_unique<MockWalletDataFilesInstallerDelegateImpl>(cus_.get()));

    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [&](const network::ResourceRequest& request) {
          url_loader_factory_.ClearResponses();
          url_loader_factory_.AddResponse(request.url.spec(), "",
                                          net::HTTP_REQUEST_TIMEOUT);
        }));

    base::PathService::Get(component_updater::DIR_COMPONENT_USER,
                           &install_dir_);
    install_dir_ = install_dir_.AppendASCII(kWalletBaseDirectory);
    base::CreateDirectory(install_dir_);
  }

  void TearDown() override {
    installer().Reset();
    registry()->ResetForTesting();
  }

  void WriteCoingeckoIdsMapToFile() {
    const std::string coingecko_ids_map_json = R"({
      "0xa": {
        "0x7f5c764cbc14f9669b88837ca1490cca17c31607": "usd-coin"
      }
    })";
    ASSERT_TRUE(base::WriteFile(install_dir().Append(FPL("coingecko-ids.json")),
                                coingecko_ids_map_json));
  }

  KeyringService* keyring_service() {
    return brave_wallet_service_->keyring_service();
  }

  void CreateWallet() {
    base::test::TestFuture<const std::optional<std::string>&> future;
    keyring_service()->CreateWallet(kTestWalletPassword, future.GetCallback());
    ASSERT_TRUE(future.Get());
    ASSERT_FALSE(future.Get()->empty());
  }

  void RestoreWallet() {
    base::test::TestFuture<bool> future;
    keyring_service()->RestoreWallet(kMnemonicDivideCruise, kTestWalletPassword,
                                     false, future.GetCallback());
    ASSERT_TRUE(future.Get());
  }

  bool UnlockWallet(const std::string& password) {
    base::test::TestFuture<bool> future;
    keyring_service()->Unlock(password, future.GetCallback());
    return future.Take();
  }

  void ImportFromExternalWallet() {
    base::test::TestFuture<bool, const std::optional<std::string>&> future;
    brave_wallet_service_->ImportFromExternalWallet(
        mojom::ExternalWalletType::MetaMask, kTestWalletPassword,
        kTestWalletPassword, future.GetCallback());
    ASSERT_TRUE(future.Get<0>());
    ASSERT_FALSE(future.Get<1>());
  }

  PrefService* local_state() { return &local_state_; }
  base::FilePath install_dir() { return install_dir_; }
  component_updater::MockComponentUpdateService* updater() {
    return cus_.get();
  }

  WalletDataFilesInstaller& installer() {
    return WalletDataFilesInstaller::GetInstance();
  }
  BlockchainRegistry* registry() { return BlockchainRegistry::GetInstance(); }

  void SetOnDemandInstallCallbackWithComponentReady(
      const base::FilePath& path) {
    EXPECT_CALL(on_demand_updater_, EnsureInstalled(kComponentId, testing::_))
        .WillOnce([path, this](const std::string& id,
                               component_updater::Callback callback) {
          // Unblock CreateWallet once the component is registered.
          installer().OnComponentReady(path);
        });
  }

  void SetOnDemandInstallCallbackWithComponentUpdateError() {
    update_client::CrxUpdateItem item;
    item.id = kComponentId;
    item.state = update_client::ComponentState::kUpdateError;
    EXPECT_CALL(on_demand_updater_, EnsureInstalled(kComponentId, testing::_))
        .WillOnce([=, this](const std::string& id,
                            component_updater::Callback callback) {
          installer().OnEvent(item);
        });
  }

 protected:
  // Only for proving that nothing happens (absence checks). Use
  // WaitForComponentRegistered() / WaitForRegistryPopulated() to wait for
  // something to happen.
  void RunUntilIdle() { task_environment_.RunUntilIdle(); }

  // Set by the RegisterComponent() mock actions in the tests.
  bool component_registered_ = false;

  [[nodiscard]] bool WaitForComponentRegistered() {
    return base::test::RunUntil([this] { return component_registered_; });
  }

  [[nodiscard]] bool WaitForRegistryPopulated() {
    return base::test::RunUntil(
        [this] { return !registry()->IsEmptyForTesting(); });
  }

 private:
  base::ScopedPathOverride scoped_path_override_{
      component_updater::DIR_COMPONENT_USER};
  base::test::TaskEnvironment task_environment_;
  brave_component_updater::MockOnDemandUpdater on_demand_updater_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;
  network::TestURLLoaderFactory url_loader_factory_;
  std::unique_ptr<BraveWalletService> brave_wallet_service_;
  std::unique_ptr<component_updater::MockComponentUpdateService> cus_;
  base::FilePath install_dir_;
};

TEST_F(WalletDataFilesInstallerUnitTest,
       MaybeRegisterWalletDataFilesComponent_NoRegisterWithoutWallets) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_)).Times(0);
  installer().MaybeRegisterWalletDataFilesComponent(updater(), local_state());
  RunUntilIdle();
}

TEST_F(WalletDataFilesInstallerUnitTest,
       MaybeRegisterWalletDataFilesComponent_RegisterWithWallets) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::DoAll(testing::Assign(&component_registered_, true),
                               testing::Return(true)));
  // Mimic created wallets.
  local_state()->SetTime(kBraveWalletLastUnlockTime, base::Time::Now());
  installer().MaybeRegisterWalletDataFilesComponent(updater(), local_state());
  ASSERT_TRUE(WaitForComponentRegistered());
}

// Startup registration must not parse lists until the wallet is unlocked.
TEST_F(WalletDataFilesInstallerUnitTest,
       StartupComponentReady_DefersParsingUntilUnlock) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::DoAll(testing::Assign(&component_registered_, true),
                               testing::Return(true)));
  local_state()->SetTime(kBraveWalletLastUnlockTime, base::Time::Now());
  installer().MaybeRegisterWalletDataFilesComponent(updater(), local_state());
  ASSERT_TRUE(WaitForComponentRegistered());

  WriteCoingeckoIdsMapToFile();
  installer().OnComponentReady(install_dir());
  // Absence check: parsing must not start before unlock.
  RunUntilIdle();
  EXPECT_TRUE(registry()->IsEmptyForTesting());

  installer().OnWalletUnlocked();
  ASSERT_TRUE(WaitForRegistryPopulated());
}

TEST_F(WalletDataFilesInstallerUnitTest,
       UnlockBeforeComponentReady_ParsesWhenReady) {
  installer().OnWalletUnlocked();
  EXPECT_TRUE(registry()->IsEmptyForTesting());

  WriteCoingeckoIdsMapToFile();
  installer().OnComponentReady(install_dir());
  ASSERT_TRUE(WaitForRegistryPopulated());
}

// KeyringService::Unlock (not a direct OnWalletUnlocked call) is what
// production uses after startup deferral.
TEST_F(WalletDataFilesInstallerUnitTest, KeyringUnlock_ParsesDeferredLists) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::DoAll(testing::Assign(&component_registered_, true),
                               testing::Return(true)));
  local_state()->SetTime(kBraveWalletLastUnlockTime, base::Time::Now());
  installer().MaybeRegisterWalletDataFilesComponent(updater(), local_state());
  ASSERT_TRUE(WaitForComponentRegistered());

  WriteCoingeckoIdsMapToFile();
  installer().OnComponentReady(install_dir());
  // Absence check: parsing must not start before unlock.
  RunUntilIdle();
  EXPECT_TRUE(registry()->IsEmptyForTesting());

  // Restore without the on-demand path so parsing stays deferred until unlock.
  base::test::TestFuture<bool> restore_future;
  keyring_service()->RestoreWalletAsync(kMnemonicDivideCruise,
                                        kTestWalletPassword, false,
                                        restore_future.GetCallback());
  ASSERT_TRUE(restore_future.Get());
  keyring_service()->Lock();
  EXPECT_TRUE(registry()->IsEmptyForTesting());

  EXPECT_FALSE(UnlockWallet("wrong-password"));
  // Absence check: a failed unlock must not trigger parsing.
  RunUntilIdle();
  EXPECT_TRUE(registry()->IsEmptyForTesting());

  EXPECT_TRUE(UnlockWallet(kTestWalletPassword));
  ASSERT_TRUE(WaitForRegistryPopulated());
  EXPECT_EQ(registry()->GetCoingeckoId(
                "0xa", "0x7f5c764cbc14f9669b88837ca1490cca17c31607"),
            "usd-coin");
}

TEST_F(WalletDataFilesInstallerUnitTest, OnDemandInstallAndParsing_EmptyPath) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::Return(true));
  SetOnDemandInstallCallbackWithComponentReady(base::FilePath());
  CreateWallet();

  EXPECT_TRUE(registry()->IsEmptyForTesting());
}

TEST_F(WalletDataFilesInstallerUnitTest,
       OnDemandInstallAndParsing_FileNotFound) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::Return(true));
  SetOnDemandInstallCallbackWithComponentReady(install_dir());
  CreateWallet();

  EXPECT_TRUE(registry()->IsEmptyForTesting());
}

// This test case covers: 1) Normal JSON file parsing, 2) Parse JSON file
// failed, 3) Cannot find file. CreateWallet should be done still with.
// CreateWallet call should be resolved, and blockchain registry will have
// data where parsing is successful.
TEST_F(WalletDataFilesInstallerUnitTest,
       OnDemandInstallAndParsing_ParseJsonFiles) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::Return(true));
  SetOnDemandInstallCallbackWithComponentReady(install_dir());

  WriteCoingeckoIdsMapToFile();
  ASSERT_TRUE(
      base::WriteFile(install_dir().Append(FPL("contract-map.json")), "bad"));

  const std::string restricted_list_json = R"({
    "addresses": [
      "0xb9ef770b6a5e12e45983c5d80545258aa38f3b78"
    ]
  })";
  ASSERT_TRUE(base::WriteFile(
      install_dir().AppendASCII(BlockchainRegistry::kRestrictedAddressFileName),
      restricted_list_json));

  CreateWallet();

  EXPECT_FALSE(registry()->IsEmptyForTesting());
  EXPECT_TRUE(registry()->GetPrepopulatedNetworks().empty());
  EXPECT_EQ(registry()->GetCoingeckoId(
                "0xa", "0x7f5c764cbc14f9669b88837ca1490cca17c31607"),
            "usd-coin");
  EXPECT_TRUE(registry()->IsRestrictedAddress(
      "0xb9ef770b6a5e12e45983c5d80545258aa38f3b78"));
}

TEST_F(WalletDataFilesInstallerUnitTest,
       OnDemandInstallAndParsing_InstallFail) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::Return(true));
  SetOnDemandInstallCallbackWithComponentUpdateError();
  CreateWallet();

  // Absence check: nothing may be parsed after the install error.
  RunUntilIdle();
  EXPECT_TRUE(registry()->IsEmptyForTesting());
}

TEST_F(WalletDataFilesInstallerUnitTest,
       RestoreAfterStartupRegistration_ParsesOnDemand) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .WillOnce(testing::DoAll(testing::Assign(&component_registered_, true),
                               testing::Return(true)));
  local_state()->SetTime(kBraveWalletLastUnlockTime, base::Time::Now());
  installer().MaybeRegisterWalletDataFilesComponent(updater(), local_state());
  ASSERT_TRUE(WaitForComponentRegistered());

  WriteCoingeckoIdsMapToFile();
  installer().OnComponentReady(install_dir());
  // Absence check: parsing must not start before restore.
  RunUntilIdle();
  EXPECT_TRUE(registry()->IsEmptyForTesting());

  RestoreWallet();
  EXPECT_FALSE(registry()->IsEmptyForTesting());
}

TEST_F(WalletDataFilesInstallerUnitTest,
       OnDemandInstallAndParsing_RestoreWallet) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::Return(true));
  SetOnDemandInstallCallbackWithComponentReady(install_dir());
  WriteCoingeckoIdsMapToFile();

  RestoreWallet();

  EXPECT_FALSE(keyring_service()->GetAllAccountInfos().empty());

  EXPECT_FALSE(registry()->IsEmptyForTesting());
  EXPECT_EQ(registry()->GetCoingeckoId(
                "0xa", "0x7f5c764cbc14f9669b88837ca1490cca17c31607"),
            "usd-coin");
}

TEST_F(WalletDataFilesInstallerUnitTest,
       OnDemandInstallAndParsing_RestoreWallet_Restricted) {
  // Test that if we have a restricted list, we should not create any accounts
  // under those addresses. In this case, we add both of the test account
  // addresses to the restricted list. This ensures that the restricted loading
  // strongly happens-before we create the set of restored accounts.

  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::Return(true));
  SetOnDemandInstallCallbackWithComponentReady(install_dir());
  WriteCoingeckoIdsMapToFile();

  const std::string restricted_list_json = R"({
    "addresses": [
      "0xf81229fe54d8a20fbc1e1e2a3451d1c7489437db",
      "brg44hdsehzapvs8beqzvkq4egwevs3fre6ze2eno6s8"
    ]
  })";
  ASSERT_TRUE(base::WriteFile(
      install_dir().AppendASCII(BlockchainRegistry::kRestrictedAddressFileName),
      restricted_list_json));

  base::test::TestFuture<bool> future;

  keyring_service()->RestoreWallet(kMnemonicDivideCruise, kTestWalletPassword,
                                   false, future.GetCallback());

  // We treat restricted addresses as an invalid mnemonic.
  auto success = future.Take();
  EXPECT_FALSE(success);
  EXPECT_TRUE(keyring_service()->GetAllAccountInfos().empty());

  EXPECT_FALSE(registry()->IsEmptyForTesting());
  EXPECT_EQ(registry()->GetCoingeckoId(
                "0xa", "0x7f5c764cbc14f9669b88837ca1490cca17c31607"),
            "usd-coin");
}

TEST_F(WalletDataFilesInstallerUnitTest,
       OnDemandInstallAndParsing_ImportFromExternalWallet) {
  EXPECT_CALL(*updater(), RegisterComponent(testing::_))
      .Times(1)
      .WillOnce(testing::Return(true));
  SetOnDemandInstallCallbackWithComponentReady(install_dir());
  WriteCoingeckoIdsMapToFile();

  ImportFromExternalWallet();
  EXPECT_FALSE(registry()->IsEmptyForTesting());
  EXPECT_EQ(registry()->GetCoingeckoId(
                "0xa", "0x7f5c764cbc14f9669b88837ca1490cca17c31607"),
            "usd-coin");
}

}  // namespace brave_wallet
