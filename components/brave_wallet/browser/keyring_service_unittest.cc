/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/keyring_service.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "base/base64.h"
#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/containers/span_writer.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_writer.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/bind.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/test/mock_callback.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/test/values_test_util.h"
#include "base/time/time.h"
#include "brave/components/brave_wallet/browser/account_discovery_manager.h"
#include "brave/components/brave_wallet/browser/bip39.h"
#include "brave/components/brave_wallet/browser/bitcoin/bitcoin_hd_keyring.h"
#include "brave/components/brave_wallet/browser/bitcoin/bitcoin_test_utils.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/brave_wallet_constants.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/ethereum_keyring.h"
#include "brave/components/brave_wallet/browser/fil_transaction.h"
#include "brave/components/brave_wallet/browser/filecoin_keyring.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/json_rpc_service_test_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service_migrations.h"
#include "brave/components/brave_wallet/browser/keyring_service_prefs.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_import_keyring.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_keyring.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/tx_service.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/dev_buildflags.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/encoding_utils.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "brave/components/brave_wallet/common/test_utils.h"  // IWYU pragma: keep
#include "components/grit/brave_components_strings.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "crypto/random.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"

using base::test::ParseJsonDict;
using base::test::TestFuture;
using ::testing::_;
using ::testing::AnyNumber;
using ::testing::ByRef;
using ::testing::ElementsAre;
using ::testing::ElementsAreArray;
using ::testing::Eq;
using ::testing::NiceMock;
using ::testing::Truly;

namespace brave_wallet {

namespace {

constexpr char kPasswordBrave[] = "brave";
constexpr char kPasswordBrave123[] = "brave123";

class MockBraveWalletServiceDelegate : public TestBraveWalletServiceDelegate {
 public:
  MockBraveWalletServiceDelegate() = default;
  ~MockBraveWalletServiceDelegate() override = default;

  MOCK_METHOD(void,
              ResetPermissionsForAccount,
              (const mojom::AccountIdPtr& account_id),
              (override));
};

struct ImportData {
  const char* network;
  const char* name;
  const char* import_payload;
  const char* address;
  const char* private_key;
};

std::string GenerateEthImportPayload(std::string_view private_key_hex) {
  return base::StrCat({"0x", private_key_hex});
}

std::string GenerateFilImportPayload(std::string_view private_key_hex) {
  base::DictValue json_payload;
  json_payload.Set("Type", "secp256k1");
  json_payload.Set("PrivateKey",
                   base::Base64Encode(test::HexToArray<32>(private_key_hex)));
  return base::HexEncode(*base::WriteJson(json_payload));
}

std::string GenerateBtcImportPayload(std::string_view private_key_hex) {
  // version(4) || depth(1) || parent_fingerprint(4) || index(4) ||
  // chain(32) || key(33)
  std::array<uint8_t, 78> buf;
  auto span_writer = base::SpanWriter(base::span(buf));
  span_writer.WriteU32BigEndian(0x04b2430c);     // zprv
  span_writer.WriteU8BigEndian(0);               // depth
  span_writer.Write(std::array<uint8_t, 4>());   // parent_fingerprint
  span_writer.WriteU32BigEndian(0);              // index
  span_writer.Write(std::array<uint8_t, 32>());  // chain
  span_writer.WriteU8BigEndian(0);
  span_writer.Write(test::HexToArray<32>(private_key_hex));

  CHECK_EQ(span_writer.remaining(), 0u);
  return Base58EncodeWithCheck(buf);
}

void WaitForPostedTask() {
  base::RunLoop run_loop;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, run_loop.QuitClosure());
  run_loop.Run();
}

}  // namespace

class TestKeyringServiceObserver : public mojom::KeyringServiceObserver {
 public:
  explicit TestKeyringServiceObserver(KeyringService& service) {
    service.AddObserver(observer_receiver_.BindNewPipeAndPassRemote());
  }
  ~TestKeyringServiceObserver() override = default;

  MOCK_METHOD(void, AutoLockMinutesChanged, (), (override));
  MOCK_METHOD(void, WalletCreated, (), (override));
  MOCK_METHOD(void, WalletRestored, (), (override));
  MOCK_METHOD(void, WalletReset, (), (override));
  MOCK_METHOD(void, Locked, (), (override));
  MOCK_METHOD(void, Unlocked, (), (override));
  MOCK_METHOD(void, BackedUp, (), (override));
  MOCK_METHOD(void,
              SelectedWalletAccountChanged,
              (mojom::AccountInfoPtr account),
              (override));
  MOCK_METHOD(void,
              SelectedDappAccountChanged,
              (mojom::CoinType coin, mojom::AccountInfoPtr account),
              (override));
  MOCK_METHOD(void, AccountsChanged, (), (override));
  MOCK_METHOD(void,
              AccountsAdded,
              (std::vector<mojom::AccountInfoPtr> accounts),
              (override));

  void WaitAndVerify() {
    // Delivers all observer messages already sent by the service.
    observer_receiver_.FlushForTesting();
    testing::Mock::VerifyAndClearExpectations(this);
  }

 private:
  mojo::Receiver<mojom::KeyringServiceObserver> observer_receiver_{this};
};

class KeyringServiceUnitTest : public testing::Test {
 public:
  KeyringServiceUnitTest()
      : task_environment_(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {
    // Bitcoin HD, import and hardware keyrings are used throughout.
    scoped_btc_features_.InitWithFeatures(
        {features::kBraveWalletBitcoinFeature,
         features::kBraveWalletBitcoinImportFeature,
         features::kBraveWalletBitcoinLedgerFeature},
        {});
  }
  ~KeyringServiceUnitTest() override = default;

 protected:
  void SetUp() override {
    RegisterProfilePrefs(prefs_.registry());
    RegisterProfilePrefsForMigration(prefs_.registry());
    RegisterLocalStatePrefs(local_state_.registry());
    RegisterLocalStatePrefsForMigration(local_state_.registry());

    network_manager_ = std::make_unique<NetworkManager>(&prefs_);
    json_rpc_service_ = std::make_unique<JsonRpcService>(
        url_loader_factory_.GetSafeWeakWrapper(), network_manager_.get(),
        &prefs_, nullptr);
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
  }

  void SetInterceptor(const std::string& content) {
    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [&, content](const network::ResourceRequest& request) {
          url_loader_factory_.ClearResponses();
          url_loader_factory_.AddResponse(request.url.spec(), content);
        }));
  }

  AccountUtils GetAccountUtils(KeyringService* service) {
    return AccountUtils(service);
  }

  PrefService* GetPrefs() { return &prefs_; }

  PrefService* GetLocalState() { return &local_state_; }

  JsonRpcService* json_rpc_service() { return json_rpc_service_.get(); }

  network::TestURLLoaderFactory& url_loader_factory() {
    return url_loader_factory_;
  }

  scoped_refptr<network::SharedURLLoaderFactory> shared_url_loader_factory() {
    return url_loader_factory_.GetSafeWeakWrapper();
  }

  std::string GetStringPrefForKeyring(const std::string& key,
                                      mojom::KeyringId keyring_id) {
    const base::Value* value = GetPrefForKeyring(GetPrefs(), key, keyring_id);
    if (!value) {
      return std::string();
    }

    return value->GetString();
  }

  static std::optional<std::string> GetWalletMnemonic(
      const std::string& password,
      KeyringService* service) {
    TestFuture<const std::optional<std::string>&> future;
    service->GetWalletMnemonic(password, future.GetCallback());
    return future.Take();
  }

  static bool ValidatePassword(KeyringService* service,
                               const std::string& password) {
    TestFuture<bool> future;
    service->ValidatePassword(password, future.GetCallback());
    return future.Get();
  }

  static mojom::RecoverWalletResult VerifyMnemonicForRecovery(
      KeyringService* service,
      const std::string& mnemonic,
      bool is_legacy_eth_seed_format) {
    TestFuture<mojom::RecoverWalletResult> future;
    service->VerifyMnemonicForRecovery(mnemonic, is_legacy_eth_seed_format,
                                       future.GetCallback());
    return future.Get();
  }

  static mojom::RecoverWalletResult RecoverWallet(
      KeyringService* service,
      const std::string& mnemonic,
      const std::string& new_password,
      bool is_legacy_eth_seed_format,
      bool allow_imported_account_removal) {
    TestFuture<mojom::RecoverWalletResult> future;
    service->RecoverWallet(mnemonic, new_password, is_legacy_eth_seed_format,
                           allow_imported_account_removal,
                           future.GetCallback());
    return future.Get();
  }

  static bool SetSelectedAccount(KeyringService* service,
                                 const mojom::AccountIdPtr& account_id) {
    TestFuture<bool> future;
    service->SetSelectedAccount(account_id.Clone(), future.GetCallback());
    return future.Get();
  }

  static bool SetAccountName(KeyringService* service,
                             mojom::AccountIdPtr account_id,
                             const std::string& name) {
    TestFuture<bool> future;
    service->SetAccountName(std::move(account_id), name, future.GetCallback());
    return future.Get();
  }

  static std::vector<std::string> GetHiddenAccounts(KeyringService* service) {
    std::vector<std::string> account_unique_keys;
    base::test::TestFuture<std::vector<mojom::AccountInfoPtr>> future;
    service->GetHiddenAccounts(future.GetCallback());
    auto accounts = future.Take();
    account_unique_keys.clear();
    for (const auto& account : accounts) {
      account_unique_keys.push_back(account->account_id->unique_key);
    }
    return account_unique_keys;
  }

  static bool AddHiddenAccount(KeyringService* service,
                               mojom::AccountIdPtr account_id) {
    base::test::TestFuture<bool> future;
    service->AddHiddenAccount(std::move(account_id), future.GetCallback());
    return future.Get();
  }

  static bool RemoveHiddenAccounts(
      KeyringService* service,
      std::vector<mojom::AccountIdPtr> account_ids) {
    base::test::TestFuture<bool> future;
    service->RemoveHiddenAccounts(std::move(account_ids), future.GetCallback());
    return future.Get();
  }

  static bool RemoveAccount(KeyringService* service,
                            const mojom::AccountIdPtr& account_id,
                            const std::string& password) {
    base::test::TestFuture<bool> future;
    service->RemoveAccount(account_id.Clone(), password, future.GetCallback());
    return future.Get();
  }

  static std::optional<std::string> EncodePrivateKeyForExport(
      KeyringService* service,
      mojom::AccountIdPtr account_id,
      const std::string& password = kPasswordBrave) {
    TestFuture<const std::optional<std::string>&> future;
    service->EncodePrivateKeyForExport(std::move(account_id), password,
                                       future.GetCallback());
    return future.Take();
  }

  static mojom::AccountInfoPtr ImportFilecoinAccount(
      KeyringService* service,
      const std::string& account_name,
      const std::string& private_key_hex,
      const std::string& network) {
    TestFuture<mojom::AccountInfoPtr> future;
    service->ImportFilecoinAccount(account_name, private_key_hex, network,
                                   future.GetCallback());
    return future.Take();
  }

  static mojom::AccountInfoPtr ImportEthereumAccount(
      KeyringService* service,
      const std::string& name,
      const std::string& private_key) {
    TestFuture<mojom::AccountInfoPtr> future;
    service->ImportEthereumAccount(name, private_key, future.GetCallback());
    return future.Take();
  }

  static mojom::AccountInfoPtr ImportSolanaAccount(
      KeyringService* service,
      const std::string& name,
      const std::string& private_key) {
    TestFuture<mojom::AccountInfoPtr> future;
    service->ImportSolanaAccount(name, private_key, future.GetCallback());
    return future.Take();
  }

  static mojom::AccountInfoPtr ImportPolkadotAccount(
      KeyringService* service,
      const std::string& account_name,
      const std::string& json_export,
      const std::string& password,
      const std::string& network) {
    base::test::TestFuture<mojom::AccountInfoPtr> test_future;
    service->ImportPolkadotAccount(account_name, json_export, password, network,
                                   test_future.GetCallback());
    return test_future.Take();
  }

  static mojom::AccountInfoPtr ImportEthereumAccountFromJson(
      KeyringService* service,
      const std::string& name,
      const std::string& password,
      const std::string& json) {
    TestFuture<mojom::AccountInfoPtr> future;
    service->ImportEthereumAccountFromJson(name, password, json,
                                           future.GetCallback());
    return future.Take();
  }

  static std::optional<std::string> CreateWallet(KeyringService* service,
                                                 const std::string& password) {
    TestFuture<const std::optional<std::string>&> future;
    service->CreateWallet(password, future.GetCallback());
    return future.Take();
  }

  static bool RestoreWallet(KeyringService* service,
                            const std::string& mnemonic,
                            const std::string& password,
                            bool is_legacy_brave_wallet) {
    TestFuture<bool> future;
    service->RestoreWallet(mnemonic, password, is_legacy_brave_wallet,
                           future.GetCallback());
    return future.Get();
  }

  static mojom::AccountInfoPtr AddAccount(KeyringService* service,
                                          mojom::CoinType coin,
                                          mojom::KeyringId keyring_id,
                                          const std::string& name) {
    return service->AddAccountSync(coin, keyring_id, name);
  }

  static void ImportFilecoinAccounts(
      KeyringService* service,
      TestKeyringServiceObserver* observer,
      const std::vector<ImportData>& imported_accounts,
      mojom::KeyringId keyring_id) {
    EXPECT_CALL(*observer, WalletCreated()).Times(0);

    for (const auto& imported_account : imported_accounts) {
      auto account = ImportFilecoinAccount(service, imported_account.name,
                                           imported_account.import_payload,
                                           imported_account.network);
      ASSERT_TRUE(account);
      EXPECT_EQ(account->address, imported_account.address);

      auto payload = EncodePrivateKeyForExport(
          service, MakeAccountId(mojom::CoinType::FIL, keyring_id,
                                 mojom::AccountKind::kImported,
                                 imported_account.address));
      ASSERT_TRUE(payload);
      EXPECT_EQ(imported_account.import_payload, *payload);

      EXPECT_EQ(account, service->GetSelectedWalletAccount());
    }
    observer->WaitAndVerify();
  }

  static bool IsWalletBackedUp(KeyringService* service) {
    TestFuture<bool> future;
    service->IsWalletBackedUp(future.GetCallback());
    return future.Get();
  }

  static bool Unlock(KeyringService* service, const std::string& password) {
    TestFuture<bool> future;
    service->Unlock(password, future.GetCallback());
    return future.Get();
  }

  static int32_t GetAutoLockMinutes(KeyringService* service) {
    TestFuture<int32_t> future;
    service->GetAutoLockMinutes(future.GetCallback());
    return future.Get();
  }

  static bool SetAutoLockMinutes(KeyringService* service, int32_t minutes) {
    TestFuture<bool> future;
    service->SetAutoLockMinutes(minutes, future.GetCallback());
    return future.Get();
  }

  static bool IsStrongPassword(KeyringService* service,
                               const std::string& password) {
    TestFuture<bool> future;
    service->IsStrongPassword(password, future.GetCallback());
    return future.Get();
  }

  static std::optional<std::string> GetChecksumEthAddress(
      KeyringService* service,
      const std::string& address) {
    TestFuture<const std::optional<std::string>&> future;
    service->GetChecksumEthAddress(address, future.GetCallback());
    return future.Take();
  }

  bool SetNetwork(const std::string& chain_id, mojom::CoinType coin) {
    return json_rpc_service_->SetNetwork(chain_id, coin, std::nullopt);
  }

  static bool Lock(KeyringService* service) {
    service->Lock();
    return service->IsLockedSync();
  }

  mojom::AccountInfoPtr FirstSolAccount(KeyringService* service) {
    return std::ranges::find_if(service->GetAllAccountsSync()->accounts,
                                [](auto& acc) {
                                  return acc->account_id->coin ==
                                         mojom::CoinType::SOL;
                                })
        ->Clone();
  }

  mojom::AccountInfoPtr FirstAdaAccount(KeyringService* service) {
    return std::ranges::find_if(service->GetAllAccountsSync()->accounts,
                                [](auto& acc) {
                                  return acc->account_id->coin ==
                                         mojom::CoinType::ADA;
                                })
        ->Clone();
  }

  base::test::TaskEnvironment task_environment_;

 private:
  base::test::ScopedFeatureList scoped_btc_features_;

  sync_preferences::TestingPrefServiceSyncable prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;
  network::TestURLLoaderFactory url_loader_factory_;
  std::unique_ptr<NetworkManager> network_manager_;
  std::unique_ptr<JsonRpcService> json_rpc_service_;
  base::ScopedTempDir temp_dir_;
};  // namespace brave_wallet

TEST_F(KeyringServiceUnitTest, CreateWalletWithMnemonic) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  base::test::TestFuture<const std::optional<std::string>&> future;
  service.CreateWalletWithMnemonic(kMnemonicDivideCruise, kPasswordBrave,
                                   future.GetCallback());
  auto mnemonic = future.Take();
  ASSERT_TRUE(mnemonic);
  EXPECT_EQ(*mnemonic, kMnemonicDivideCruise);
  EXPECT_EQ(GetWalletMnemonic(kPasswordBrave, &service), kMnemonicDivideCruise);
}

TEST_F(KeyringServiceUnitTest, CreateWallet_DoubleCall) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  TestFuture<const std::optional<std::string>&> future1;
  service.CreateWallet(kTestWalletPassword, future1.GetCallback());

  TestFuture<const std::optional<std::string>&> future2;
  // Does not DCHECK and fails with no mnemonic.
  service.CreateWallet(kTestWalletPassword, future2.GetCallback());
  EXPECT_EQ(future2.Get(), std::nullopt);

  auto mnemonic = future1.Take();
  ASSERT_TRUE(mnemonic);
  EXPECT_TRUE(bip39::IsValidMnemonic(*mnemonic));
}

TEST_F(KeyringServiceUnitTest, SetPrefForKeyring) {
  SetPrefForKeyring(GetPrefs(), "pref1", base::Value("123"),
                    mojom::KeyringId::kDefault);
  const auto& keyrings_pref = GetPrefs()->GetDict(kBraveWalletKeyrings);
  const std::string* value =
      keyrings_pref.FindStringByDottedPath("default.pref1");
  ASSERT_NE(value, nullptr);
  EXPECT_EQ(*value, "123");
  SetPrefForKeyring(GetPrefs(), "pref1", base::Value(),
                    mojom::KeyringId::kDefault);
  ASSERT_EQ(nullptr, GetPrefs()
                         ->GetDict(kBraveWalletKeyrings)
                         .FindStringByDottedPath("default.pref1"));

  EXPECT_EQ(keyrings_pref.FindByDottedPath("default.pref2"), nullptr);
  EXPECT_EQ(keyrings_pref.FindByDottedPath("keyring2.pref1"), nullptr);
}

TEST_F(KeyringServiceUnitTest, UnlockResumesDefaultKeyring) {
  std::string salt;
  base::DictValue mnemonic;
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    ASSERT_TRUE(CreateWallet(&service, "brave"));
    ASSERT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                           mojom::KeyringId::kDefault, "Account2"));

    salt = GetPrefs()->GetString(kBraveWalletEncryptorSalt);
    mnemonic = GetPrefs()->GetDict(kBraveWalletMnemonic).Clone();
  }
  {
    // KeyringService is now destructed, simulating relaunch
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    EXPECT_TRUE(Unlock(&service, "brave"));
    ASSERT_FALSE(service.IsLockedSync());

    EXPECT_EQ(GetPrefs()->GetString(kBraveWalletEncryptorSalt), salt);
    EXPECT_EQ(GetPrefs()->GetDict(kBraveWalletMnemonic), mnemonic);
    EXPECT_EQ(
        2u,
        service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault).size());
  }
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    // wrong password
    EXPECT_FALSE(Unlock(&service, "brave123"));
    ASSERT_TRUE(service.IsLockedSync());
    // empty password
    EXPECT_FALSE(Unlock(&service, ""));
    ASSERT_TRUE(service.IsLockedSync());
  }
}

TEST_F(KeyringServiceUnitTest, LockDuringWalletCreationDropsWallet) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  TestFuture<const std::optional<std::string>&> created;
  service.CreateWallet(kPasswordBrave, created.GetCallback());
  // The wallet counts as created only once default accounts are added.
  ASSERT_FALSE(service.IsWalletCreatedSync());
  ASSERT_FALSE(created.IsReady());

  service.Lock();
  EXPECT_FALSE(created.Get());
  EXPECT_FALSE(service.IsWalletCreatedSync());
  EXPECT_TRUE(GetAccountUtils(&service).AllEthAccounts().empty());
  EXPECT_FALSE(GetPrefs()->HasPrefPath(kBraveWalletMnemonic));

  // Partially written wallet must not be unlockable.
  EXPECT_FALSE(Unlock(&service, kPasswordBrave));

  // Wallet can be created again.
  EXPECT_TRUE(CreateWallet(&service, kPasswordBrave));
  EXPECT_EQ(1u, GetAccountUtils(&service).AllEthAccounts().size());
}

TEST_F(KeyringServiceUnitTest, CreateWalletRestrictedAddressWithZCash) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};
  BlockchainRegistry::ScopedRestrictedAddressesForTesting scoped_restricted(
      {base::ToLowerASCII("0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db")});
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  TestFuture<const std::optional<std::string>&> created;
  service.CreateWalletWithMnemonic(kMnemonicDivideCruise, kPasswordBrave,
                                   created.GetCallback());
  EXPECT_FALSE(created.Get());
  EXPECT_FALSE(service.IsWalletCreatedSync());
}

TEST_F(KeyringServiceUnitTest, UnlockResumesNewKeyring) {
  std::string first_sol_account_address;
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    ASSERT_TRUE(CreateWallet(&service, kTestWalletPassword));
    auto all_sol_accounts = GetAccountUtils(&service).AllSolAccounts();
    ASSERT_EQ(1u, all_sol_accounts.size());
    first_sol_account_address = all_sol_accounts[0]->address;
  }

  {
    ScopedDictPrefUpdate keyrings_update(GetPrefs(), kBraveWalletKeyrings);
    // Remove whole Solana keyring.
    keyrings_update.Get().Remove("solana");
  }

  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    EXPECT_TRUE(Unlock(&service, kTestWalletPassword));

    // After restart  Solana looks like a 'new' coin with no accounts.
    EXPECT_EQ(0u, GetAccountUtils(&service).AllSolAccounts().size());

    EXPECT_TRUE(GetAccountUtils(&service).EnsureSolAccount(0));

    auto all_sol_accounts = GetAccountUtils(&service).AllSolAccounts();
    ASSERT_EQ(1u, all_sol_accounts.size());
    // Created account matches default created account which means same mnemonic
    // is used for Solana keyring.
    EXPECT_EQ(first_sol_account_address, all_sol_accounts[0]->address);
  }

  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    EXPECT_TRUE(Unlock(&service, kTestWalletPassword));

    // Still works after another restart.
    auto all_sol_accounts = GetAccountUtils(&service).AllSolAccounts();
    ASSERT_EQ(1u, all_sol_accounts.size());
    EXPECT_EQ(first_sol_account_address, all_sol_accounts[0]->address);
  }
}

TEST_F(KeyringServiceUnitTest, GenerateMnemonic) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  base::test::TestFuture<const std::optional<std::string>&> mnemonic_future;

  // 12 words mnemonic.
  service.GenerateMnemonic(12, mnemonic_future.GetCallback());
  auto mnemonic = mnemonic_future.Take();
  ASSERT_TRUE(mnemonic);
  EXPECT_EQ(12u, base::SplitString(*mnemonic, " ", base::KEEP_WHITESPACE,
                                   base::SPLIT_WANT_NONEMPTY)
                     .size());

  // 24 words mnemonic.
  service.GenerateMnemonic(24, mnemonic_future.GetCallback());
  mnemonic = mnemonic_future.Take();
  ASSERT_TRUE(mnemonic);
  EXPECT_EQ(24u, base::SplitString(*mnemonic, " ", base::KEEP_WHITESPACE,
                                   base::SPLIT_WANT_NONEMPTY)
                     .size());

  // Invalid mnemonic lengths.
  const int invalid_lens[] = {0, 1, 4, 100, INT32_MAX};
  for (int x : invalid_lens) {
    service.GenerateMnemonic(x, mnemonic_future.GetCallback());
    EXPECT_FALSE(mnemonic_future.Take());
  }

  // Generate 100 mnemonics and check if they are unique.
  std::vector<std::string> mnemonics;
  for (int i = 0; i < 100; i++) {
    service.GenerateMnemonic(12, mnemonic_future.GetCallback());
    mnemonic = mnemonic_future.Take();
    ASSERT_TRUE(mnemonic);
    mnemonics.push_back(*mnemonic);
  }
  EXPECT_EQ(base::MakeFlatSet<std::string>(mnemonics).size(), 100u);
}

TEST_F(KeyringServiceUnitTest, GetWalletMnemonic) {
  // Needed to skip unnecessary migration in CreateEncryptorForKeyring.
  GetPrefs()->SetBoolean(kBraveWalletKeyringEncryptionKeysMigrated, true);
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  // no pref exists yet
  EXPECT_EQ(GetWalletMnemonic(kPasswordBrave, &service), std::nullopt);

  AccountUtils(&service).CreateWallet(kMnemonicDivideCruise, kPasswordBrave);
  EXPECT_EQ(GetWalletMnemonic(kPasswordBrave, &service), kMnemonicDivideCruise);

  // Lock service
  service.Lock();
  ASSERT_TRUE(service.IsLockedSync());
  EXPECT_EQ(GetWalletMnemonic(kPasswordBrave, &service), std::nullopt);

  // unlock with wrong password
  ASSERT_FALSE(Unlock(&service, kPasswordBrave123));
  ASSERT_TRUE(service.IsLockedSync());

  EXPECT_EQ(GetWalletMnemonic(kPasswordBrave, &service), std::nullopt);

  ASSERT_TRUE(Unlock(&service, kPasswordBrave));
  ASSERT_FALSE(service.IsLockedSync());

  // Can only get mnemonic when password is correct.
  EXPECT_EQ(GetWalletMnemonic(kPasswordBrave123, &service), std::nullopt);
  EXPECT_EQ(GetWalletMnemonic(kPasswordBrave, &service), kMnemonicDivideCruise);
}

TEST_F(KeyringServiceUnitTest, ValidatePassword) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  EXPECT_TRUE(ValidatePassword(&service, "brave"));
  EXPECT_FALSE(service.IsLockedSync());
  EXPECT_FALSE(ValidatePassword(&service, "brave123"));
  EXPECT_FALSE(service.IsLockedSync());

  service.Lock();
  EXPECT_TRUE(ValidatePassword(&service, "brave"));
}

TEST_F(KeyringServiceUnitTest, LockAndUnlock) {
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    // No encryptor but there is no keyring created so they should be unlocked.
    // And Lock() has no effect here.
    service.Lock();
    EXPECT_FALSE(service.IsLockedSync());
  }
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    NiceMock<TestKeyringServiceObserver> observer(service);
    auto mnemonic = bip39::GenerateMnemonic(crypto::RandBytesAsVector(16));
    ASSERT_TRUE(mnemonic);
    AccountUtils(&service).CreateWallet(*mnemonic, kPasswordBrave);
    ASSERT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                           mojom::KeyringId::kDefault, "ETH Account 1"));
    EXPECT_FALSE(service.IsLockedSync());
    ASSERT_TRUE(AddAccount(&service, mojom::CoinType::FIL,
                           mojom::KeyringId::kFilecoin, "FIL Account 1"));
    ASSERT_TRUE(AddAccount(&service, mojom::CoinType::SOL,
                           mojom::KeyringId::kSolana, "SOL Account 1"));
    EXPECT_FALSE(service.IsLockedSync());

    EXPECT_CALL(observer, Locked());
    service.Lock();
    observer.WaitAndVerify();
    EXPECT_TRUE(service.IsLockedSync());
    EXPECT_FALSE(
        service.GetKeyring<EthereumKeyring>(mojom::KeyringId::kDefault));
    EXPECT_FALSE(
        service.GetKeyring<FilecoinKeyring>(mojom::KeyringId::kFilecoin));
    EXPECT_FALSE(service.GetKeyring<SolanaKeyring>(mojom::KeyringId::kSolana));

    EXPECT_CALL(observer, Unlocked()).Times(0);
    EXPECT_FALSE(Unlock(&service, "abc"));
    observer.WaitAndVerify();
    EXPECT_TRUE(service.IsLockedSync());

    EXPECT_CALL(observer, Unlocked());
    EXPECT_TRUE(Unlock(&service, "brave"));
    observer.WaitAndVerify();
    EXPECT_FALSE(service.IsLockedSync());
  }
}

TEST_F(KeyringServiceUnitTest, RecordsUsageMetrics) {
  base::HistogramTester histogram_tester;

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  histogram_tester.ExpectTotalCount(kWalletUsageDailyHistogramName, 0);
  histogram_tester.ExpectTotalCount(kWalletUsageWeeklyHistogramName, 0);
  histogram_tester.ExpectTotalCount(kWalletUsageMonthlyHistogramName, 0);

  auto mnemonic = bip39::GenerateMnemonic(crypto::RandBytesAsVector(16));
  ASSERT_TRUE(mnemonic);
  AccountUtils(&service).CreateWallet(*mnemonic, kPasswordBrave);
  histogram_tester.ExpectUniqueSample(kWalletUsageDailyHistogramName, 1, 1);
  histogram_tester.ExpectUniqueSample(kWalletUsageWeeklyHistogramName, 1, 1);
  histogram_tester.ExpectUniqueSample(kWalletUsageMonthlyHistogramName, 1, 1);

  ASSERT_TRUE(Lock(&service));

  // Failed unlock attempt doesn't record usage.
  EXPECT_FALSE(Unlock(&service, kPasswordBrave123));
  histogram_tester.ExpectUniqueSample(kWalletUsageDailyHistogramName, 1, 1);
  histogram_tester.ExpectUniqueSample(kWalletUsageWeeklyHistogramName, 1, 1);
  histogram_tester.ExpectUniqueSample(kWalletUsageMonthlyHistogramName, 1, 1);

  EXPECT_TRUE(Unlock(&service, kPasswordBrave));
  histogram_tester.ExpectUniqueSample(kWalletUsageDailyHistogramName, 1, 2);
  histogram_tester.ExpectUniqueSample(kWalletUsageWeeklyHistogramName, 1, 2);
  histogram_tester.ExpectUniqueSample(kWalletUsageMonthlyHistogramName, 1, 2);
}

TEST_F(KeyringServiceUnitTest, Reset) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));
  NiceMock<TestKeyringServiceObserver> observer(service);

  ASSERT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                         mojom::KeyringId::kDefault, "Account 1"));
  // Trigger account number saving
  service.Lock();

  EXPECT_TRUE(GetPrefs()->HasPrefPath(kBraveWalletKeyrings));
  EXPECT_TRUE(GetPrefs()->HasPrefPath(kBraveWalletEncryptorSalt));
  EXPECT_TRUE(GetPrefs()->HasPrefPath(kBraveWalletMnemonic));
  EXPECT_TRUE(GetPrefs()->HasPrefPath(kBraveWalletLegacyEthSeedFormat));

  EXPECT_CALL(observer, WalletReset());
  base::MockCallback<base::RepeatingClosure> wallet_reset_callback;
  EXPECT_CALL(wallet_reset_callback, Run).Times(1);
  service.set_wallet_reset_cb(wallet_reset_callback.Get());
  service.Reset();
  EXPECT_FALSE(GetPrefs()->HasPrefPath(kBraveWalletKeyrings));
  EXPECT_FALSE(GetPrefs()->HasPrefPath(kBraveWalletEncryptorSalt));
  EXPECT_FALSE(GetPrefs()->HasPrefPath(kBraveWalletMnemonic));
  EXPECT_FALSE(GetPrefs()->HasPrefPath(kBraveWalletLegacyEthSeedFormat));
  EXPECT_FALSE(service.GetKeyring<EthereumKeyring>(mojom::KeyringId::kDefault));
  EXPECT_FALSE(service.encryptor_);
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, BackupComplete) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  EXPECT_FALSE(IsWalletBackedUp(&service));

  service.NotifyWalletBackupComplete();

  EXPECT_TRUE(IsWalletBackedUp(&service));

  service.Reset();

  EXPECT_FALSE(IsWalletBackedUp(&service));
}

TEST_F(KeyringServiceUnitTest, AccountMetasForKeyring_PolkadotDisabled) {
  base::test::ScopedFeatureList feature_list;

  feature_list.InitAndDisableFeature(features::kBraveWalletPolkadotFeature);

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));
  EXPECT_FALSE(AddAccount(&service, mojom::CoinType::DOT,
                          mojom::KeyringId::kPolkadotMainnet, "PolkadotAcc1"));
}

TEST_F(KeyringServiceUnitTest, AccountMetasForKeyring_PolkadotEnabled) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));
  EXPECT_TRUE(AddAccount(&service, mojom::CoinType::DOT,
                         mojom::KeyringId::kPolkadotMainnet, "PolkadotAcc1"));
  EXPECT_TRUE(AddAccount(&service, mojom::CoinType::DOT,
                         mojom::KeyringId::kPolkadotMainnet, "PolkadotAcc2"));

  EXPECT_EQ(*GetPrefForKeyring(GetPrefs(), kAccountMetas,
                               mojom::KeyringId::kPolkadotMainnet),
            base::test::ParseJson(R"(
  [
    {
        "account_index" : "0",
        "account_address": "1UC3h7uQVraXVhGhfPqmk6F7syCLrxMSVbJBuQqW7R8SHdK",
        "account_name": "PolkadotAcc1"
    },
    {
        "account_index" : "1",
        "account_address": "15YL2X3M7ovYs7moKsdp4GiLxuKHf3gPjFjZryLZSE7oTmX4",
        "account_name": "PolkadotAcc2"
    }
  ]
  )"));
}

TEST_F(KeyringServiceUnitTest, AccountMetasForKeyring) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));
  EXPECT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                         mojom::KeyringId::kDefault, "AccountETH"));
  EXPECT_TRUE(AddAccount(&service, mojom::CoinType::SOL,
                         mojom::KeyringId::kSolana, "AccountSOL"));
  EXPECT_TRUE(AddAccount(&service, mojom::CoinType::FIL,
                         mojom::KeyringId::kFilecoin, "AccountFIL"));
  EXPECT_TRUE(AddAccount(&service, mojom::CoinType::FIL,
                         mojom::KeyringId::kFilecoinTestnet, "AccountFILTest"));

  EXPECT_EQ(
      *GetPrefForKeyring(GetPrefs(), kAccountMetas, mojom::KeyringId::kDefault),
      base::test::ParseJson(R"(
  [
    {
        "account_index" : "0",
        "account_address": "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db",
        "account_name": "Account 1"
    },
    {
        "account_index" : "1",
        "account_address": "0x00c0f72E601C31DEb7890612cB92Ac0Fb7090EB0",
        "account_name": "AccountETH"
    }
  ]
  )"));

  EXPECT_EQ(
      *GetPrefForKeyring(GetPrefs(), kAccountMetas, mojom::KeyringId::kSolana),
      base::test::ParseJson(R"(
  [
    {
        "account_index" : "0",
        "account_address": "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8",
        "account_name": "Solana Account 1"
    },
    {
        "account_index" : "1",
        "account_address": "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV",
        "account_name": "AccountSOL"
    }
  ]
  )"));

  EXPECT_EQ(*GetPrefForKeyring(GetPrefs(), kAccountMetas,
                               mojom::KeyringId::kFilecoin),
            base::test::ParseJson(R"(
  [
    {
        "account_index" : "0",
        "account_address": "f1qjidlytseoouzfhsgzczf3ettbhuaezorczeava",
        "account_name": "AccountFIL"
    }
  ]
  )"));

  EXPECT_EQ(*GetPrefForKeyring(GetPrefs(), kAccountMetas,
                               mojom::KeyringId::kFilecoinTestnet),
            base::test::ParseJson(R"(
  [
    {
      "account_index" : "0",
      "account_address": "t1dca7adhz5lbvin5n3qlw67munu6xhn5fpb77nly",
      "account_name": "AccountFILTest"
    }
  ]
  )"));
}

TEST_F(KeyringServiceUnitTest, MigrateDerivedAccountIndex) {
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));
  }

  SetPrefForKeyring(GetPrefs(), kAccountMetas, base::test::ParseJson(R"(
  {
    "m/44'/60'/0'/0/0": {
        "account_address": "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db",
        "account_name": "Account 1"
    },
    "m/44'/60'/0'/0/1": {
        "account_address": "0x00c0f72E601C31DEb7890612cB92Ac0Fb7090EB0",
        "account_name": "AccountETH"
    }
  })"),
                    mojom::KeyringId::kDefault);

  SetPrefForKeyring(GetPrefs(), kAccountMetas, base::test::ParseJson(R"(
  {
    "m/44'/501'/0'/0'": {
        "account_address": "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8",
        "account_name": "Solana Account 1"
    },
    "m/44'/501'/1'/0'": {
        "account_address": "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV",
        "account_name": "AccountSOL"
    }
  })"),
                    mojom::KeyringId::kSolana);

  SetPrefForKeyring(GetPrefs(), kAccountMetas, base::test::ParseJson(R"(
  {
    "m/44'/461'/0'/0/0": {
        "account_address": "f1qjidlytseoouzfhsgzczf3ettbhuaezorczeava",
        "account_name": "AccountFIL"
    }
  })"),
                    mojom::KeyringId::kFilecoin);

  SetPrefForKeyring(GetPrefs(), kAccountMetas, base::test::ParseJson(R"(
  {
    "m/44'/1'/0'/0/0": {
      "account_address": "t1dca7adhz5lbvin5n3qlw67munu6xhn5fpb77nly",
      "account_name": "AccountFILTest"
    }
  })"),
                    mojom::KeyringId::kFilecoinTestnet);

  MigrateDerivedAccountIndex(GetPrefs());

  EXPECT_EQ(
      *GetPrefForKeyring(GetPrefs(), kAccountMetas, mojom::KeyringId::kDefault),
      base::test::ParseJson(R"(
  [
    {
        "account_index" : "0",
        "account_address": "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db",
        "account_name": "Account 1"
    },
    {
        "account_index" : "1",
        "account_address": "0x00c0f72E601C31DEb7890612cB92Ac0Fb7090EB0",
        "account_name": "AccountETH"
    }
  ]
  )"));

  EXPECT_EQ(
      *GetPrefForKeyring(GetPrefs(), kAccountMetas, mojom::KeyringId::kSolana),
      base::test::ParseJson(R"(
  [
    {
        "account_index" : "0",
        "account_address": "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8",
        "account_name": "Solana Account 1"
    },
    {
        "account_index" : "1",
        "account_address": "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV",
        "account_name": "AccountSOL"
    }
  ]
  )"));

  EXPECT_EQ(*GetPrefForKeyring(GetPrefs(), kAccountMetas,
                               mojom::KeyringId::kFilecoin),
            base::test::ParseJson(R"(
  [
    {
        "account_index" : "0",
        "account_address": "f1qjidlytseoouzfhsgzczf3ettbhuaezorczeava",
        "account_name": "AccountFIL"
    }
  ]
  )"));

  EXPECT_EQ(*GetPrefForKeyring(GetPrefs(), kAccountMetas,
                               mojom::KeyringId::kFilecoinTestnet),
            base::test::ParseJson(R"(
  [
    {
      "account_index" : "0",
      "account_address": "t1dca7adhz5lbvin5n3qlw67munu6xhn5fpb77nly",
      "account_name": "AccountFILTest"
    }
  ]
  )"));

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  const auto& accounts = service.GetAllAccountInfos();
  ASSERT_EQ(accounts.size(), 6u);
  EXPECT_EQ(accounts[0]->address, "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db");
  EXPECT_EQ(accounts[1]->address, "0x00c0f72E601C31DEb7890612cB92Ac0Fb7090EB0");
  EXPECT_EQ(accounts[2]->address, "f1qjidlytseoouzfhsgzczf3ettbhuaezorczeava");
  EXPECT_EQ(accounts[3]->address, "t1dca7adhz5lbvin5n3qlw67munu6xhn5fpb77nly");
  EXPECT_EQ(accounts[4]->address,
            "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8");
  EXPECT_EQ(accounts[5]->address,
            "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV");
}

TEST_F(KeyringServiceUnitTest, CreateAndRestoreWallet) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  NiceMock<TestKeyringServiceObserver> observer(service);

  EXPECT_CALL(observer, WalletRestored()).Times(0);
  EXPECT_CALL(observer, WalletCreated());
  std::optional<std::string> mnemonic_to_be_restored =
      CreateWallet(&service, "brave");
  ASSERT_TRUE(mnemonic_to_be_restored.has_value());
  observer.WaitAndVerify();

  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
  std::vector<mojom::AccountInfoPtr> solana_account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kSolana);
  ASSERT_EQ(account_infos.size(), 1u);
  EXPECT_EQ(account_infos[0], service.GetSelectedEthereumDappAccount());
  ASSERT_EQ(solana_account_infos.size(), 1u);
  EXPECT_EQ(solana_account_infos[0], service.GetSelectedWalletAccount());
  EXPECT_EQ(solana_account_infos[0], service.GetSelectedSolanaDappAccount());

  EXPECT_FALSE(account_infos[0]->address.empty());
  const std::string address0 = account_infos[0]->address;
  EXPECT_EQ(account_infos[0]->name, "Account 1");

  service.Reset();

  auto verify_restore_wallet = base::BindLambdaForTesting(
      [&mnemonic_to_be_restored, &service, &address0] {
        EXPECT_TRUE(
            RestoreWallet(&service, *mnemonic_to_be_restored, "brave1", false));
        {
          std::vector<mojom::AccountInfoPtr> account_infos =
              service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
          ASSERT_EQ(account_infos.size(), 1u);
          EXPECT_EQ(account_infos[0], service.GetSelectedEthereumDappAccount());
          EXPECT_EQ(account_infos[0]->address, address0);
          EXPECT_EQ(account_infos[0]->name, "Account 1");
        }

        {
          std::vector<mojom::AccountInfoPtr> account_infos =
              service.GetAccountInfosForKeyring(
                  mojom::KeyringId::kFilecoinTestnet);
          EXPECT_EQ(account_infos.size(), 0u);
        }

        {
          std::vector<mojom::AccountInfoPtr> account_infos =
              service.GetAccountInfosForKeyring(mojom::KeyringId::kFilecoin);
          EXPECT_EQ(account_infos.size(), 0u);
        }

        {
          std::vector<mojom::AccountInfoPtr> account_infos =
              service.GetAccountInfosForKeyring(mojom::KeyringId::kSolana);
          ASSERT_EQ(account_infos.size(), 1u);
          EXPECT_EQ(account_infos[0], service.GetSelectedWalletAccount());
          EXPECT_EQ(account_infos[0], service.GetSelectedSolanaDappAccount());
        }
      });
  observer.WaitAndVerify();

  EXPECT_CALL(observer, WalletRestored());
  EXPECT_CALL(observer, WalletCreated()).Times(0);
  verify_restore_wallet.Run();
  observer.WaitAndVerify();

  // Restore twice consecutively should succeed and be just an unlock with only
  // one account
  EXPECT_CALL(observer, WalletCreated()).Times(0);
  EXPECT_CALL(observer, WalletRestored()).Times(0);
  EXPECT_CALL(observer, Unlocked());
  verify_restore_wallet.Run();
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, VerifyMnemonicForRecovery) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  EXPECT_EQ(VerifyMnemonicForRecovery(&service, kMnemonicDivideCruise, false),
            mojom::RecoverWalletResult::kInternalError);

  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));
  EXPECT_EQ(VerifyMnemonicForRecovery(&service, kMnemonicDivideCruise, false),
            mojom::RecoverWalletResult::kInternalError);

  service.Lock();
  EXPECT_EQ(VerifyMnemonicForRecovery(&service, "invalid mnemonic", false),
            mojom::RecoverWalletResult::kInvalidMnemonic);
  EXPECT_EQ(VerifyMnemonicForRecovery(&service, kMnemonicAbandonAbandon, false),
            mojom::RecoverWalletResult::kMnemonicMismatch);
  EXPECT_EQ(VerifyMnemonicForRecovery(&service, kMnemonicDivideCruise, true),
            mojom::RecoverWalletResult::kInvalidMnemonic);
  EXPECT_EQ(VerifyMnemonicForRecovery(&service, kMnemonicDivideCruise, false),
            mojom::RecoverWalletResult::kSuccess);

  EXPECT_TRUE(service.IsLockedSync());
  EXPECT_TRUE(ValidatePassword(&service, "old password"));
}

TEST_F(KeyringServiceUnitTest, RecoverWalletWithNewPassword) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));

  auto second_account = AddAccount(&service, mojom::CoinType::ETH,
                                   mojom::KeyringId::kDefault, "Second");
  ASSERT_TRUE(second_account);
  auto imported_account = ImportEthereumAccount(
      &service, "Imported",
      "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5");
  ASSERT_TRUE(imported_account);

  std::vector<mojom::HardwareWalletAccountPtr> hardware_accounts;
  hardware_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0x1111111111111111111111111111111111111111", "m/44'/60'/1'/0/0",
      "Ledger", mojom::HardwareVendor::kLedger, "device1",
      mojom::KeyringId::kDefault));
  auto added_hardware_accounts =
      service.AddHardwareAccountsSync(std::move(hardware_accounts));
  ASSERT_EQ(added_hardware_accounts.size(), 1u);

  ASSERT_TRUE(SetSelectedAccount(&service, imported_account->account_id));
  service.Lock();

  EXPECT_EQ(
      RecoverWallet(&service, "invalid mnemonic", "new password", false, false),
      mojom::RecoverWalletResult::kInvalidMnemonic);
  EXPECT_EQ(RecoverWallet(&service, kMnemonicAbandonAbandon, "new password",
                          false, false),
            mojom::RecoverWalletResult::kMnemonicMismatch);
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password", true,
                          false),
            mojom::RecoverWalletResult::kInvalidMnemonic);
  EXPECT_TRUE(service.IsLockedSync());
  auto all_accounts = service.GetAllAccountsSync();
  EXPECT_EQ(std::ranges::count_if(all_accounts->accounts,
                                  [](const auto& account) {
                                    return account->account_id->keyring_id ==
                                           mojom::KeyringId::kDefault;
                                  }),
            4u);
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, false),
            mojom::RecoverWalletResult::kImportedAccountsPresent);

  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, true),
            mojom::RecoverWalletResult::kSuccess);
  EXPECT_FALSE(service.IsLockedSync());
  EXPECT_FALSE(ValidatePassword(&service, "old password"));
  EXPECT_TRUE(ValidatePassword(&service, "new password"));

  all_accounts = service.GetAllAccountsSync();
  std::erase_if(all_accounts->accounts, [](const auto& account) {
    return account->account_id->keyring_id != mojom::KeyringId::kDefault;
  });
  auto& accounts = all_accounts->accounts;
  ASSERT_EQ(accounts.size(), 3u);
  EXPECT_EQ(accounts[0]->account_id->kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(accounts[1], second_account);
  EXPECT_EQ(accounts[2], added_hardware_accounts[0]);
  EXPECT_EQ(service.GetSelectedWalletAccount(), accounts[0]);
}

TEST_F(KeyringServiceUnitTest, RecoverWalletWithSamePasswordUnlocks) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));
  auto imported_account = ImportEthereumAccount(
      &service, "Imported",
      "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5");
  ASSERT_TRUE(imported_account);
  const auto salt = GetPrefs()->GetString(kBraveWalletEncryptorSalt);
  const auto encrypted_mnemonic =
      GetPrefs()->GetDict(kBraveWalletMnemonic).Clone();

  for (bool allow_imported_account_removal : {false, true}) {
    SCOPED_TRACE(allow_imported_account_removal);
    service.Lock();

    NiceMock<TestKeyringServiceObserver> observer(service);
    EXPECT_CALL(observer, Unlocked());
    EXPECT_CALL(observer, AccountsChanged()).Times(0);
    EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "old password",
                            false, allow_imported_account_removal),
              mojom::RecoverWalletResult::kSuccess);
    observer.WaitAndVerify();

    EXPECT_FALSE(service.IsLockedSync());
    EXPECT_TRUE(ValidatePassword(&service, "old password"));
    EXPECT_EQ(GetPrefs()->GetString(kBraveWalletEncryptorSalt), salt);
    EXPECT_EQ(GetPrefs()->GetDict(kBraveWalletMnemonic), encrypted_mnemonic);
    EXPECT_TRUE(std::ranges::contains(service.GetAllAccountsSync()->accounts,
                                      imported_account));
  }
}

TEST_F(KeyringServiceUnitTest,
       RecoverWalletWithSamePasswordRejectsLegacyFormatForStandardWallet) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));
  service.Lock();

  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "old password", true,
                          false),
            mojom::RecoverWalletResult::kInvalidMnemonic);
  EXPECT_TRUE(service.IsLockedSync());
  EXPECT_TRUE(ValidatePassword(&service, "old password"));
}

TEST_F(KeyringServiceUnitTest,
       RecoverWalletWithSamePasswordRejectsStandardFormatForLegacyWallet) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicGalleryEqual, "old password", true));
  service.Lock();

  EXPECT_EQ(RecoverWallet(&service, kMnemonicGalleryEqual, "old password",
                          false, false),
            mojom::RecoverWalletResult::kMnemonicMismatch);
  EXPECT_TRUE(service.IsLockedSync());
  EXPECT_TRUE(ValidatePassword(&service, "old password"));
}

TEST_F(KeyringServiceUnitTest, RecoverWalletRequiresLockedExistingWallet) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, true),
            mojom::RecoverWalletResult::kInternalError);
  EXPECT_FALSE(service.IsWalletCreatedSync());

  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, true),
            mojom::RecoverWalletResult::kInternalError);
  EXPECT_TRUE(ValidatePassword(&service, "old password"));
}

TEST_F(KeyringServiceUnitTest, RecoverWalletNotifiesObservers) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));
  ASSERT_FALSE(service.IsWalletBackedUpSync());
  service.Lock();

  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, Unlocked());
  EXPECT_CALL(observer, BackedUp());
  EXPECT_CALL(observer, WalletCreated()).Times(0);
  EXPECT_CALL(observer, WalletRestored()).Times(0);
  EXPECT_CALL(observer, WalletReset()).Times(0);
  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, false),
            mojom::RecoverWalletResult::kSuccess);
  observer.WaitAndVerify();
  EXPECT_TRUE(service.IsWalletBackedUpSync());
}

TEST_F(KeyringServiceUnitTest, RecoverWalletRemovesBitcoinAndPolkadotImports) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));

  ASSERT_TRUE(service.ImportBitcoinAccountSync(
      "Btc import", kBtcMainnetImportAccount0, mojom::kBitcoinMainnet));

  auto dot_account = AddAccount(&service, mojom::CoinType::DOT,
                                mojom::KeyringId::kPolkadotMainnet, "Dot");
  ASSERT_TRUE(dot_account);
  TestFuture<const std::optional<std::string>&> export_future;
  service.EncodePolkadotKeyForExport(dot_account->account_id.Clone(),
                                     "old password", "export_pwd",
                                     export_future.GetCallback());
  auto json_export = export_future.Get();
  ASSERT_TRUE(json_export);
  ASSERT_TRUE(ImportPolkadotAccount(&service, "Dot import", *json_export,
                                    "export_pwd", mojom::kPolkadotMainnet));

  service.Lock();
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, false),
            mojom::RecoverWalletResult::kImportedAccountsPresent);
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, true),
            mojom::RecoverWalletResult::kSuccess);

  for (const auto& account : service.GetAllAccountsSync()->accounts) {
    EXPECT_NE(account->account_id->kind, mojom::AccountKind::kImported)
        << account->account_id->unique_key;
  }
  for (auto keyring_id :
       {mojom::KeyringId::kBitcoinImport, mojom::KeyringId::kPolkadotImport}) {
    const auto* imported_accounts =
        GetPrefForKeyringList(GetPrefs(), kImportedAccounts, keyring_id);
    EXPECT_TRUE(!imported_accounts || imported_accounts->empty());
  }
}

TEST_F(KeyringServiceUnitTest, RecoverWalletResetsImportedAccountPermissions) {
  testing::StrictMock<MockBraveWalletServiceDelegate> delegate;
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  service.SetDelegate(&delegate);
  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));

  auto eth_import = ImportEthereumAccount(
      &service, "Eth import",
      "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5");
  ASSERT_TRUE(eth_import);
  auto btc_import = service.ImportBitcoinAccountSync(
      "Btc import", kBtcMainnetImportAccount0, mojom::kBitcoinMainnet);
  ASSERT_TRUE(btc_import);
  service.Lock();

  // Rejected recovery must not touch permissions.
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, false),
            mojom::RecoverWalletResult::kImportedAccountsPresent);
  testing::Mock::VerifyAndClearExpectations(&delegate);

  EXPECT_CALL(delegate,
              ResetPermissionsForAccount(Eq(ByRef(eth_import->account_id))));
  EXPECT_CALL(delegate,
              ResetPermissionsForAccount(Eq(ByRef(btc_import->account_id))));
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, true),
            mojom::RecoverWalletResult::kSuccess);
}

TEST_F(KeyringServiceUnitTest,
       RecoverWalletResetsPermissionsForImportsOnDisabledKeyrings) {
  mojom::AccountIdPtr dot_account_id;
  {
    base::test::ScopedFeatureList enabled_feature;
    enabled_feature.InitAndEnableFeature(features::kBraveWalletPolkadotFeature);
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    ASSERT_TRUE(
        RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));

    auto dot_account = AddAccount(&service, mojom::CoinType::DOT,
                                  mojom::KeyringId::kPolkadotMainnet, "Dot");
    ASSERT_TRUE(dot_account);
    TestFuture<const std::optional<std::string>&> export_future;
    service.EncodePolkadotKeyForExport(dot_account->account_id.Clone(),
                                       "old password", "export_pwd",
                                       export_future.GetCallback());
    auto json_export = export_future.Get();
    ASSERT_TRUE(json_export);
    auto imported =
        ImportPolkadotAccount(&service, "Dot import", *json_export,
                              "export_pwd", mojom::kPolkadotMainnet);
    ASSERT_TRUE(imported);
    dot_account_id = imported->account_id.Clone();
  }

  // The keyring is disabled at recovery time, but its imported accounts are
  // still wiped from prefs, so their permissions must be reset as well.
  base::test::ScopedFeatureList disabled_feature;
  disabled_feature.InitAndDisableFeature(features::kBraveWalletPolkadotFeature);
  testing::StrictMock<MockBraveWalletServiceDelegate> delegate;
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  service.SetDelegate(&delegate);
  service.Lock();

  EXPECT_CALL(delegate, ResetPermissionsForAccount(Eq(ByRef(dot_account_id))));
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, true),
            mojom::RecoverWalletResult::kSuccess);
}

TEST_F(KeyringServiceUnitTest, DefaultSolanaAccountCreated) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_NE(CreateWallet(&service, "brave"), std::nullopt);

  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kSolana);
  ASSERT_EQ(account_infos.size(), 1u);
  EXPECT_FALSE(account_infos[0]->address.empty());
  EXPECT_EQ(account_infos[0]->name, "Solana Account 1");
}

TEST_F(KeyringServiceUnitTest, DefaultSolanaAccountRestored) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));

  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kSolana);
  ASSERT_EQ(account_infos.size(), 1u);
  EXPECT_FALSE(account_infos[0]->address.empty());
  EXPECT_EQ(account_infos[0]->name, "Solana Account 1");
}

TEST_F(KeyringServiceUnitTest, AddAccount) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_NE(CreateWallet(&service, "brave"), std::nullopt);
  EXPECT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                         mojom::KeyringId::kDefault, "Account5566"));

  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
  ASSERT_EQ(account_infos.size(), 2u);
  EXPECT_FALSE(account_infos[0]->address.empty());
  EXPECT_EQ(account_infos[0]->name, "Account 1");
  EXPECT_FALSE(account_infos[1]->address.empty());
  EXPECT_EQ(account_infos[1]->name, "Account5566");
}

TEST_F(KeyringServiceUnitTest, ImportedAccounts) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, "brave"));
  for (const std::string invalid_private_key :
       {"0x", "0x0", "0", "0x123abc", "123abc", "", "invalid"}) {
    EXPECT_FALSE(ImportEthereumAccount(&service, "invalid account",
                                       invalid_private_key));
  }

  const struct {
    const char* name;
    const char* private_key;
    const char* address;
    const char* encoded_private_key;
  } imported_accounts[] = {
      {
          "Imported account1",
          "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5",
          "0xDc06aE500aD5ebc5972A0D8Ada4733006E905976",
          "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5",
      },
      {
          "Imported account2",
          "cca1e9643efc5468789366e4fb682dba57f2e97540981095bc6d9a962309d912",
          "0x6D59205FADC892333cb945AD563e74F83f3dBA95",
          "cca1e9643efc5468789366e4fb682dba57f2e97540981095bc6d9a962309d912",
      },
      {
          "Imported account3",
          "0xddc33eef7cc4c5170c3ba4021cc22fd888856cf8bf846f48db6d11d15efcd652",
          "0xeffF78040EdeF86A9be71ce89c74A35C4cd5D2eA",
          "ddc33eef7cc4c5170c3ba4021cc22fd888856cf8bf846f48db6d11d15efcd652",
      }};
  for (const auto& account : imported_accounts) {
    auto imported_account =
        ImportEthereumAccount(&service, account.name, account.private_key);
    ASSERT_TRUE(imported_account);
    EXPECT_EQ(account.address, imported_account->address);

    auto private_key = EncodePrivateKeyForExport(
        &service,
        MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                      mojom::AccountKind::kDerived, account.address));
    ASSERT_TRUE(private_key);
    EXPECT_EQ(account.encoded_private_key, private_key);
  }

  NiceMock<TestKeyringServiceObserver> observer(service);

  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_FALSE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported, ""),
      kPasswordBrave));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_FALSE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported,
                    imported_accounts[1].address),
      kPasswordBrave123));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported,
                    imported_accounts[1].address),
      kPasswordBrave));
  observer.WaitAndVerify();

  // remove invalid address
  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_FALSE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported, "0xxxxxxxxxx0"),
      kPasswordBrave));

  auto account_infos = GetAccountUtils(&service).AllEthAccounts();
  ASSERT_EQ(account_infos.size(), 3u);
  EXPECT_FALSE(account_infos[0]->address.empty());
  EXPECT_EQ(account_infos[0]->name, "Account 1");
  EXPECT_EQ(account_infos[0]->account_id->kind, mojom::AccountKind::kDerived);
  // imported accounts
  EXPECT_EQ(account_infos[1]->address, imported_accounts[0].address);
  EXPECT_EQ(account_infos[1]->name, imported_accounts[0].name);
  EXPECT_EQ(account_infos[1]->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(account_infos[2]->address, imported_accounts[2].address);
  EXPECT_EQ(account_infos[2]->name, imported_accounts[2].name);
  EXPECT_EQ(account_infos[2]->account_id->kind, mojom::AccountKind::kImported);

  service.Lock();
  // cannot get private key when locked
  auto private_key = EncodePrivateKeyForExport(
      &service, MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                              mojom::AccountKind::kImported,
                              imported_accounts[0].address));
  EXPECT_FALSE(private_key);

  EXPECT_TRUE(Unlock(&service, "brave"));

  account_infos = GetAccountUtils(&service).AllEthAccounts();
  // Imported accounts should be restored
  ASSERT_EQ(account_infos.size(), 3u);
  EXPECT_EQ(account_infos[1]->address, imported_accounts[0].address);
  EXPECT_EQ(account_infos[1]->name, imported_accounts[0].name);
  EXPECT_EQ(account_infos[1]->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(account_infos[2]->address, imported_accounts[2].address);
  EXPECT_EQ(account_infos[2]->name, imported_accounts[2].name);
  EXPECT_EQ(account_infos[2]->account_id->kind, mojom::AccountKind::kImported);

  // Unlocked but with wrong password won't get private key.
  EXPECT_FALSE(EncodePrivateKeyForExport(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported,
                    imported_accounts[0].address),
      kPasswordBrave123));

  // private key should also be available now
  private_key = EncodePrivateKeyForExport(
      &service, MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                              mojom::AccountKind::kImported,
                              imported_accounts[0].address));
  ASSERT_TRUE(private_key);
  EXPECT_EQ(imported_accounts[0].private_key, *private_key);

  // Imported accounts should also be restored in default keyring
  auto* default_keyring =
      service.GetKeyring<EthereumKeyring>(mojom::KeyringId::kDefault);
  ASSERT_TRUE(default_keyring);
  EXPECT_EQ(default_keyring->GetImportedAccountsForTesting().size(), 2u);

  const base::Value* imported_accounts_value = GetPrefForKeyring(
      GetPrefs(), kImportedAccounts, mojom::KeyringId::kDefault);
  ASSERT_TRUE(imported_accounts_value);
  ASSERT_FALSE(imported_accounts_value->GetList().empty());
  EXPECT_EQ(*imported_accounts_value->GetList()[0].GetDict().FindString(
                kAccountAddress),
            imported_accounts[0].address);
  // private key is encrypted
  const base::DictValue* encrypted_private_key_dict =
      imported_accounts_value->GetList()[0].GetDict().FindDict(
          "encrypted_private_key");
  ASSERT_TRUE(encrypted_private_key_dict);
  const base::DictValue encrypted_private_key =
      encrypted_private_key_dict->Clone();

  std::vector<uint8_t> private_key0;
  ASSERT_TRUE(
      base::HexStringToBytes(imported_accounts[0].private_key, &private_key0));
  ASSERT_TRUE(encrypted_private_key.FindString("ciphertext"));
  EXPECT_NE(*encrypted_private_key.FindString("ciphertext"),
            base::Base64Encode(private_key0));
}

TEST_F(KeyringServiceUnitTest, ImportedAccounts_InvalidPrivateKeys) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, "brave"));

  struct TestCase {
    std::string private_key_hex;
    bool valid;
  };

  // https://en.bitcoin.it/wiki/Secp256k1
  // https://en.bitcoin.it/wiki/Private_key "Range of valid ECDSA private keys"
  TestCase test_cases[] = {
      // 1 - Valid
      {"0000000000000000000000000000000000000000000000000000000000000001",
       true},

      // 0 - Invalid
      {"0000000000000000000000000000000000000000000000000000000000000000",
       false},
      // n of Secp256k1 - Invalid
      {"fffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141",
       false},
      // max - Invalid
      {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
       false},
  };

  base::test::TestFuture<mojom::AccountInfoPtr> future;
  for (auto& test_case : test_cases) {
    auto payload = GenerateEthImportPayload(test_case.private_key_hex);
    SCOPED_TRACE(test_case.private_key_hex + " " + payload);
    service.ImportEthereumAccount(payload, payload, future.GetCallback());
    EXPECT_EQ(test_case.valid, !!future.Take());
  }

  for (auto& test_case : test_cases) {
    auto payload = GenerateFilImportPayload(test_case.private_key_hex);
    SCOPED_TRACE(test_case.private_key_hex + " " + payload);
    service.ImportFilecoinAccount(payload, payload, mojom::kFilecoinMainnet,
                                  future.GetCallback());

    EXPECT_EQ(test_case.valid, !!future.Take());
  }

  for (auto& test_case : test_cases) {
    auto payload = GenerateBtcImportPayload(test_case.private_key_hex);
    SCOPED_TRACE(test_case.private_key_hex + " " + payload);
    service.ImportBitcoinAccount(payload, payload, mojom::kBitcoinMainnet,
                                 future.GetCallback());

    EXPECT_EQ(test_case.valid, !!future.Take());
  }
}

TEST_F(KeyringServiceUnitTest, ImportedAccountFromJson) {
  const std::string json(
      R"({
          "address":"b14ab53e38da1c172f877dbc6d65e4a1b0474c3c",
          "crypto" : {
              "cipher" : "aes-128-ctr",
              "cipherparams" : {
                  "iv" : "cecacd85e9cb89788b5aab2f93361233"
              },
              "ciphertext" : "c52682025b1e5d5c06b816791921dbf439afe7a053abb9fac19f38a57499652c",
              "kdf" : "scrypt",
              "kdfparams" : {
                  "dklen" : 32,
                  "n" : 262144,
                  "p" : 1,
                  "r" : 8,
                  "salt" : "dc9e4a98886738bd8aae134a1f89aaa5a502c3fbd10e336136d4d5fe47448ad6"
              },
              "mac" : "27b98c8676dc6619d077453b38db645a4c7c17a3e686ee5adaf53c11ac1b890e"
          },
          "id" : "7e59dc02-8d42-409d-b29a-a8a0f862cc81",
          "version" : 3
      })");
  const std::string expected_private_key =
      "efca4cdd31923b50f4214af5d2ae10e7ac45a5019e9431cc195482d707485378";
  const std::string expected_address =
      "0xB14Ab53E38DA1C172f877DBC6d65e4a1B0474C3c";

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  EXPECT_FALSE(ImportEthereumAccountFromJson(&service, "Imported 1",
                                             "wrong password", json));

  EXPECT_FALSE(ImportEthereumAccountFromJson(&service, "Imported 1", "testtest",
                                             "{crypto: 123}"));

  auto account =
      ImportEthereumAccountFromJson(&service, "Imported 1", "testtest", json);
  ASSERT_TRUE(account);
  EXPECT_EQ(account->address, expected_address);

  service.Lock();
  EXPECT_TRUE(Unlock(&service, "brave"));

  // check restore by getting private key
  auto private_key = EncodePrivateKeyForExport(
      &service, MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                              mojom::AccountKind::kImported, expected_address));
  ASSERT_TRUE(private_key);
  EXPECT_EQ(expected_private_key, *private_key);

  // private key is encrypted
  const base::Value* imported_accounts_value = GetPrefForKeyring(
      GetPrefs(), kImportedAccounts, mojom::KeyringId::kDefault);
  ASSERT_TRUE(imported_accounts_value);
  ASSERT_FALSE(imported_accounts_value->GetList().empty());
  const base::DictValue* encrypted_private_key_dict =
      imported_accounts_value->GetList()[0].GetDict().FindDict(
          "encrypted_private_key");
  ASSERT_TRUE(encrypted_private_key_dict);
  const base::DictValue encrypted_private_key =
      encrypted_private_key_dict->Clone();

  std::vector<uint8_t> private_key_bytes;
  ASSERT_TRUE(base::HexStringToBytes(expected_private_key, &private_key_bytes));
  ASSERT_TRUE(encrypted_private_key.FindString("ciphertext"));
  EXPECT_NE(*encrypted_private_key.FindString("ciphertext"),
            base::Base64Encode(private_key_bytes));
}

TEST_F(KeyringServiceUnitTest, EncodePrivateKeyForExport) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));

  // Can't get private key with wrong password.
  EXPECT_FALSE(EncodePrivateKeyForExport(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived,
                    "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db"),
      kPasswordBrave123));

  std::optional<std::string> private_key = EncodePrivateKeyForExport(
      &service, MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                              mojom::AccountKind::kDerived,
                              "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db"));
  ASSERT_TRUE(private_key.has_value());
  EXPECT_EQ(*private_key,
            "919af8081ce2a02d9650bf3e10ffb6b7cbadbb1dca749122d7d982cdb6cbcc50");

  // account not added yet
  EXPECT_FALSE(EncodePrivateKeyForExport(
      &service, MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                              mojom::AccountKind::kDerived,
                              "0x00c0f72E601C31DEb7890612cB92Ac0Fb7090EB0")));
  ASSERT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                         mojom::KeyringId::kDefault, "Account 2"));

  private_key = EncodePrivateKeyForExport(
      &service, MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                              mojom::AccountKind::kDerived,
                              "0x00c0f72E601C31DEb7890612cB92Ac0Fb7090EB0"));
  ASSERT_TRUE(private_key.has_value());
  EXPECT_EQ(*private_key,
            "17c31fdade7d84f22462f398df300405a76fc11b1fe5a9e286dc8c3b0913e31c");

  EXPECT_FALSE(EncodePrivateKeyForExport(
      &service, MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                              mojom::AccountKind::kDerived, "")));
  EXPECT_FALSE(EncodePrivateKeyForExport(
      &service, MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                              mojom::AccountKind::kDerived, "0x123")));

  // Other keyrings
  // Wrong password.
  EXPECT_FALSE(EncodePrivateKeyForExport(
      &service,
      MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                    mojom::AccountKind::kDerived,
                    "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"),
      kPasswordBrave123));
  private_key = EncodePrivateKeyForExport(
      &service, MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                              mojom::AccountKind::kDerived,
                              "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"));
  ASSERT_TRUE(private_key.has_value());
  EXPECT_EQ(*private_key,
            "LNWjgQq8NhxWTUhz9jAD7koZfsKDwdJuLmVHyMxfjaFAamqXbtyUd3TcYQV2vPeRoM"
            "58gw7Ez8qsvKSZee6KdUQ");

  // Polkadot keyring fails.
  {
    base::test::ScopedFeatureList feature_list{
        features::kBraveWalletPolkadotFeature};
    KeyringService keyring_service(json_rpc_service(), GetPrefs(),
                                   GetLocalState());
    ASSERT_TRUE(
        RestoreWallet(&keyring_service, kMnemonicDivideCruise, "brave", false));
    auto* polkadot_keyring = keyring_service.GetKeyring<PolkadotKeyring>(
        mojom::KeyringId::kPolkadotMainnet);
    ASSERT_TRUE(polkadot_keyring);
    auto polkadot_account_2 =
        AddAccount(&keyring_service, mojom::CoinType::DOT,
                   mojom::KeyringId::kPolkadotMainnet, "Polkadot Account 2");
    ASSERT_TRUE(polkadot_account_2);
    EXPECT_FALSE(EncodePrivateKeyForExport(
        &keyring_service, polkadot_account_2->account_id.Clone()));
  }
}

TEST_F(KeyringServiceUnitTest, EncodePolkadotPrivateKeyForExport) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));

  auto* polkadot_keyring =
      service.GetKeyring<PolkadotKeyring>(mojom::KeyringId::kPolkadotMainnet);
  auto* polkadot_keyring_testnet =
      service.GetKeyring<PolkadotKeyring>(mojom::KeyringId::kPolkadotTestnet);
  ASSERT_TRUE(polkadot_keyring);
  ASSERT_TRUE(polkadot_keyring_testnet);

  {
    std::array<uint8_t, 24> nonce_bytes;
    nonce_bytes.fill(2);
    std::array<uint8_t, 32> seed_bytes;
    seed_bytes.fill(32);
    polkadot_keyring->SetRandBytesForTesting(seed_bytes, nonce_bytes);
    polkadot_keyring_testnet->SetRandBytesForTesting(seed_bytes, nonce_bytes);
  }

  // Account 1.
  {
    auto polkadot_account =
        AddAccount(&service, mojom::CoinType::DOT,
                   mojom::KeyringId::kPolkadotMainnet, "Polkadot Account");
    ASSERT_TRUE(polkadot_account);

    TestFuture<const std::optional<std::string>&> future1;
    service.EncodePolkadotKeyForExport(polkadot_account->account_id.Clone(),
                                       kPasswordBrave123, "encryptpassword",
                                       future1.GetCallback());
    EXPECT_FALSE(future1.Get().has_value());

    TestFuture<const std::optional<std::string>&> future2;
    service.EncodePolkadotKeyForExport(polkadot_account->account_id.Clone(),
                                       kPasswordBrave, "encryptpassword",
                                       future2.GetCallback());
    auto polkadot_private_key = future2.Get();
    ASSERT_TRUE(polkadot_private_key.has_value());
    EXPECT_EQ(
        polkadot_keyring->EncodePrivateKeyForExport(
            polkadot_account->account_id->account_index, "encryptpassword"),
        *polkadot_private_key);
  }

  // Account 2.
  {
    auto polkadot_account_2 =
        AddAccount(&service, mojom::CoinType::DOT,
                   mojom::KeyringId::kPolkadotMainnet, "Polkadot Account 2");
    ASSERT_TRUE(polkadot_account_2);
    TestFuture<const std::optional<std::string>&> future3;
    service.EncodePolkadotKeyForExport(polkadot_account_2->account_id.Clone(),
                                       kPasswordBrave, "encryptpassword",
                                       future3.GetCallback());
    auto polkadot_private_key2 = future3.Get();
    ASSERT_TRUE(polkadot_private_key2.has_value());
    EXPECT_EQ(
        polkadot_keyring->EncodePrivateKeyForExport(
            polkadot_account_2->account_id->account_index, "encryptpassword"),
        *polkadot_private_key2);
  }

  // Testnet.
  {
    auto testnet_account = AddAccount(&service, mojom::CoinType::DOT,
                                      mojom::KeyringId::kPolkadotTestnet,
                                      "Polkadot Testnet Account");
    ASSERT_TRUE(testnet_account);
    TestFuture<const std::optional<std::string>&> future4;
    service.EncodePolkadotKeyForExport(testnet_account->account_id.Clone(),
                                       kPasswordBrave, "encryptpassword",
                                       future4.GetCallback());
    auto testnet_private_key = future4.Get();
    ASSERT_TRUE(testnet_private_key.has_value());
    EXPECT_EQ(
        polkadot_keyring_testnet->EncodePrivateKeyForExport(
            testnet_account->account_id->account_index, "encryptpassword"),
        *testnet_private_key);
  }
}

TEST_F(KeyringServiceUnitTest, SetDefaultKeyringDerivedAccountMeta) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  NiceMock<TestKeyringServiceObserver> observer(service);

  const std::string updated_name = "Updated";

  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  // no keyring yet
  EXPECT_FALSE(SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived,
                    "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db"),
      updated_name));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AccountsChanged());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));
  AddAccount(&service, mojom::CoinType::ETH, mojom::KeyringId::kDefault,
             "New Account");
  observer.WaitAndVerify();

  auto account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
  ASSERT_EQ(2u, account_infos.size());
  EXPECT_EQ("Account 1", account_infos[0]->name);
  EXPECT_EQ("New Account", account_infos[1]->name);
  const std::string address2 = account_infos[1]->address;

  // empty address
  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_FALSE(SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived, ""),
      updated_name));
  observer.WaitAndVerify();

  // empty name
  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_FALSE(SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived, address2),
      ""));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived, address2),
      updated_name));
  observer.WaitAndVerify();

  account_infos = service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
  ASSERT_EQ(2u, account_infos.size());
  EXPECT_EQ("Account 1", account_infos[0]->name);
  EXPECT_EQ(updated_name, account_infos[1]->name);
}

TEST_F(KeyringServiceUnitTest, SetDefaultKeyringImportedAccountName) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  NiceMock<TestKeyringServiceObserver> observer(service);

  ASSERT_TRUE(CreateWallet(&service, kPasswordBrave));

  const struct {
    const char* name;
    const char* private_key;
    const char* address;
  } imported_accounts[] = {
      {"Imported account1",
       "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5",
       "0xDc06aE500aD5ebc5972A0D8Ada4733006E905976"},
      {"Imported account2",
       "cca1e9643efc5468789366e4fb682dba57f2e97540981095bc6d9a962309d912",
       "0x6D59205FADC892333cb945AD563e74F83f3dBA95"},
      {"Imported account3",
       "ddc33eef7cc4c5170c3ba4021cc22fd888856cf8bf846f48db6d11d15efcd652",
       "0xeffF78040EdeF86A9be71ce89c74A35C4cd5D2eA"}};

  const std::string kUpdatedName = "Updated imported account 2";

  // Fail when no imported accounts.
  EXPECT_FALSE(SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported,
                    imported_accounts[1].address),
      kUpdatedName));

  // Add import accounts.
  for (const auto& account : imported_accounts) {
    EXPECT_CALL(observer, AccountsChanged());
    auto imported_account =
        ImportEthereumAccount(&service, account.name, account.private_key);
    ASSERT_TRUE(imported_account);
    EXPECT_EQ(account.address, imported_account->address);
    observer.WaitAndVerify();
  }

  // Empty address should fail.
  EXPECT_FALSE(SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported, ""),
      kUpdatedName));

  // Empty name should fail.
  EXPECT_FALSE(SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported,
                    imported_accounts[1].address),
      ""));

  // Update second imported account's name.
  EXPECT_TRUE(SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported,
                    imported_accounts[1].address),
      kUpdatedName));

  // Private key of imported accounts should not be changed.
  for (const auto& imported_account : imported_accounts) {
    auto private_key = EncodePrivateKeyForExport(
        &service,
        MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                      mojom::AccountKind::kImported, imported_account.address));
    ASSERT_TRUE(private_key);
    EXPECT_EQ(imported_account.private_key, *private_key);
  }

  auto account_infos = GetAccountUtils(&service).AllEthAccounts();

  // Only second imported account's name is updated.
  ASSERT_EQ(account_infos.size(), 4u);
  EXPECT_FALSE(account_infos[0]->address.empty());
  EXPECT_EQ(account_infos[0]->name, "Account 1");
  EXPECT_EQ(account_infos[0]->account_id->kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(account_infos[1]->address, imported_accounts[0].address);
  EXPECT_EQ(account_infos[1]->name, imported_accounts[0].name);
  EXPECT_EQ(account_infos[1]->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(account_infos[2]->address, imported_accounts[1].address);
  EXPECT_EQ(account_infos[2]->name, kUpdatedName);
  EXPECT_EQ(account_infos[2]->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(account_infos[3]->address, imported_accounts[2].address);
  EXPECT_EQ(account_infos[3]->name, imported_accounts[2].name);
  EXPECT_EQ(account_infos[3]->account_id->kind, mojom::AccountKind::kImported);
}

TEST_F(KeyringServiceUnitTest, RestoreLegacyBraveWallet) {
  const char* mnemonic24 =
      "cushion pitch impact album daring marine much annual budget social "
      "clarify balance rose almost area busy among bring hidden bind later "
      "capable pulp laundry";
  const char* mnemonic12 = kMnemonicDripCaution;
  BraveWalletService brave_wallet_service(
      shared_url_loader_factory(), TestBraveWalletServiceDelegate::Create(),
      GetPrefs(), GetLocalState());
  KeyringService& service = *brave_wallet_service.keyring_service();
  auto verify_restore_wallet = base::BindLambdaForTesting(
      [&service](const char* mnemonic, const char* address, bool is_legacy,
                 bool expect_result) {
        service.Reset();
        EXPECT_EQ(expect_result,
                  RestoreWallet(&service, mnemonic, "brave1", is_legacy));
        if (expect_result) {
          std::vector<mojom::AccountInfoPtr> account_infos =
              service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
          ASSERT_EQ(account_infos.size(), 1u);
          EXPECT_EQ(account_infos[0]->address, address);
          EXPECT_EQ(account_infos[0]->name, "Account 1");

          // Test lock & unlock to check if it read the right
          // legacy_brave_wallet pref so it will use the right seed
          service.Lock();
          EXPECT_TRUE(Unlock(&service, "brave1"));
          account_infos.clear();
          account_infos =
              service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
          ASSERT_EQ(account_infos.size(), 1u);
          EXPECT_EQ(account_infos[0]->address, address);
        }
      });
  verify_restore_wallet.Run(
      mnemonic24, "0xea3C17c81E3baC3472d163b2c8b12ddDAa027874", true, true);
  verify_restore_wallet.Run(
      mnemonic24, "0xe026eBd81C1A64807F9Cbf21d89a67211eF48717", false, true);
  // brave legacy mnemonic can only be 24 words
  verify_restore_wallet.Run(mnemonic12, "", true, false);
  verify_restore_wallet.Run(
      mnemonic12, "0x084DCb94038af1715963F149079cE011C4B22961", false, true);
}

TEST_F(KeyringServiceUnitTest, HardwareAccounts) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  SetNetwork(mojom::kFilecoinMainnet, mojom::CoinType::FIL);

  NiceMock<TestKeyringServiceObserver> observer(service);

  // Wallet is unlocked when there is no accounts of any types.
  EXPECT_FALSE(service.IsLockedSync());

  // TODO(apaymyshev): make this follow ui behavior when all accounts in batch
  // have same coin/keyring.

  // We don't need to create wallet to use hardwareaccounts
  std::vector<mojom::HardwareWalletAccountPtr> new_accounts;
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0x111", "m/44'/60'/1'/0/0", "name 1", mojom::HardwareVendor::kLedger,
      "device1", mojom::KeyringId::kDefault));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0x264", "m/44'/461'/0'/0/0", "name 2", mojom::HardwareVendor::kLedger,
      "device1", mojom::KeyringId::kFilecoin));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0xEA0", "m/44'/60'/2'/0/0", "name 3", mojom::HardwareVendor::kLedger,
      "device2", mojom::KeyringId::kDefault));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0xFIL", "m/44'/461'/2'/0/0", "filecoin 1",
      mojom::HardwareVendor::kLedger, "device2", mojom::KeyringId::kFilecoin));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0x222", "m/44'/60'/3'/0/0", "name 4", mojom::HardwareVendor::kLedger,
      "device1", mojom::KeyringId::kDefault));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0xFILTEST", "m/44'/1'/2'/0/0", "filecoin testnet 1",
      mojom::HardwareVendor::kLedger, "device2",
      mojom::KeyringId::kFilecoinTestnet));
  const auto new_accounts_func = [&] {
    std::vector<mojom::HardwareWalletAccountPtr> result;
    for (auto& a : new_accounts) {
      result.push_back(a->Clone());
    }
    return result;
  };

  std::vector<mojom::HardwareWalletAccountPtr> accounts;
  std::ranges::transform(new_accounts, std::back_inserter(accounts),
                         [](const auto& account) { return account.Clone(); });

  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_TRUE(service.AddHardwareAccountsSync(new_accounts_func()).empty());
  observer.WaitAndVerify();

  AccountUtils(&service).CreateWallet(kMnemonicDivideCruise, kPasswordBrave);
  service.Lock();
  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_TRUE(service.AddHardwareAccountsSync(new_accounts_func()).empty());
  observer.WaitAndVerify();

  Unlock(&service, kPasswordBrave);

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_FALSE(service.AddHardwareAccountsSync(new_accounts_func()).empty());
  observer.WaitAndVerify();

  // ETH and FIL have hardware accounts
  EXPECT_FALSE(service.IsLockedSync());

  // First added hw account is selected.
  EXPECT_EQ(service.GetSelectedWalletAccount()->address, "0x111");
  EXPECT_EQ(service.GetSelectedEthereumDappAccount()->address, "0x111");
  EXPECT_EQ(service.GetSelectedSolanaDappAccount()->address,
            "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8");

  // Wallet is unlocked when the user has only hardware accounts
  EXPECT_FALSE(service.IsLockedSync());
  observer.WaitAndVerify();

  for (const auto& account : accounts) {
    std::string keyring_id_pref_key;
    if (account->keyring_id == mojom::KeyringId::kDefault) {
      keyring_id_pref_key = "default";
    } else if (account->keyring_id == mojom::KeyringId::kFilecoin) {
      keyring_id_pref_key = "filecoin";
    } else if (account->keyring_id == mojom::KeyringId::kFilecoinTestnet) {
      keyring_id_pref_key = "filecoin_testnet";
    } else if (account->keyring_id == mojom::KeyringId::kSolana) {
      keyring_id_pref_key = "solana";
    }
    auto path = keyring_id_pref_key + ".hardware." + account->device_id +
                ".account_metas." + account->address;
    ASSERT_TRUE(
        GetPrefs()->GetDict(kBraveWalletKeyrings).FindByDottedPath(path));
  }
  {
    // Checking Default keyring accounts
    auto account_infos = GetAccountUtils(&service).AllEthAccounts();

    ASSERT_EQ(account_infos.size(), 4u);

    EXPECT_EQ(account_infos[1]->address, "0x111");
    EXPECT_EQ(account_infos[1]->name, "name 1");
    EXPECT_EQ(account_infos[1]->account_id->kind,
              mojom::AccountKind::kHardware);
    ASSERT_TRUE(account_infos[1]->hardware);
    EXPECT_EQ(account_infos[1]->hardware->device_id, "device1");
    EXPECT_EQ(account_infos[1]->account_id->coin, mojom::CoinType::ETH);

    EXPECT_EQ(account_infos[2]->address, "0x222");
    EXPECT_EQ(account_infos[2]->name, "name 4");
    EXPECT_EQ(account_infos[2]->account_id->kind,
              mojom::AccountKind::kHardware);
    ASSERT_TRUE(account_infos[2]->hardware);
    EXPECT_EQ(account_infos[2]->hardware->device_id, "device1");
    EXPECT_EQ(account_infos[2]->account_id->coin, mojom::CoinType::ETH);

    EXPECT_EQ(account_infos[3]->address, "0xEA0");
    EXPECT_EQ(account_infos[3]->name, "name 3");
    EXPECT_EQ(account_infos[3]->account_id->kind,
              mojom::AccountKind::kHardware);
    ASSERT_TRUE(account_infos[3]->hardware);
    EXPECT_EQ(account_infos[3]->hardware->device_id, "device2");
    EXPECT_EQ(account_infos[3]->account_id->coin, mojom::CoinType::ETH);
  }
  {
    // Checking Filecoin keyring accounts
    auto account_infos = GetAccountUtils(&service).AllFilAccounts();
    ASSERT_EQ(account_infos.size(), 2u);

    EXPECT_EQ(account_infos[0]->address, "0x264");
    EXPECT_EQ(account_infos[0]->name, "name 2");
    EXPECT_EQ(account_infos[0]->account_id->kind,
              mojom::AccountKind::kHardware);
    ASSERT_TRUE(account_infos[0]->hardware);
    EXPECT_EQ(account_infos[0]->hardware->device_id, "device1");
    EXPECT_EQ(account_infos[0]->account_id->coin, mojom::CoinType::FIL);

    EXPECT_EQ(account_infos[1]->address, "0xFIL");
    EXPECT_EQ(account_infos[1]->name, "filecoin 1");
    EXPECT_EQ(account_infos[1]->account_id->kind,
              mojom::AccountKind::kHardware);
    ASSERT_TRUE(account_infos[1]->hardware);
    EXPECT_EQ(account_infos[1]->hardware->device_id, "device2");
    EXPECT_EQ(account_infos[1]->account_id->coin, mojom::CoinType::FIL);
  }
  {
    // Checking Filecoin keyring testnet accounts
    auto account_infos = GetAccountUtils(&service).AllFilTestAccounts();
    ASSERT_EQ(account_infos.size(), 1u);

    EXPECT_EQ(account_infos[0]->address, "0xFILTEST");
    EXPECT_EQ(account_infos[0]->name, "filecoin testnet 1");
    EXPECT_EQ(account_infos[0]->account_id->kind,
              mojom::AccountKind::kHardware);
    ASSERT_TRUE(account_infos[0]->hardware);
    EXPECT_EQ(account_infos[0]->hardware->device_id, "device2");
    EXPECT_EQ(account_infos[0]->account_id->coin, mojom::CoinType::FIL);
  }

  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_FALSE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kHardware, ""),
      ""));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kHardware, "0x111"),
      ""));
  observer.WaitAndVerify();

  ASSERT_FALSE(
      GetPrefs()
          ->GetDict(kBraveWalletKeyrings)
          .FindByDottedPath("default.hardware.device1.account_metas.0x111"));

  ASSERT_FALSE(
      GetPrefs()
          ->GetDict(kBraveWalletKeyrings)
          .FindByDottedPath("default.hardware.device1.account_metas.0x264"));

  ASSERT_TRUE(
      GetPrefs()
          ->GetDict(kBraveWalletKeyrings)
          .FindByDottedPath("default.hardware.device2.account_metas.0xEA0"));

  ASSERT_TRUE(
      GetPrefs()
          ->GetDict(kBraveWalletKeyrings)
          .FindByDottedPath("filecoin.hardware.device2.account_metas.0xFIL"));

  ASSERT_TRUE(
      GetPrefs()
          ->GetDict(kBraveWalletKeyrings)
          .FindByDottedPath(
              "filecoin_testnet.hardware.device2.account_metas.0xFILTEST"));

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kHardware, "0xEA0"),
      ""));
  observer.WaitAndVerify();

  auto account_infos = GetAccountUtils(&service).AllEthAccounts();
  ASSERT_EQ(account_infos.size(), size_t(2));

  EXPECT_EQ(account_infos[1]->address, "0x222");
  EXPECT_EQ(account_infos[1]->name, "name 4");
  EXPECT_EQ(account_infos[1]->account_id->kind, mojom::AccountKind::kHardware);
  ASSERT_TRUE(account_infos[1]->hardware);
  EXPECT_EQ(account_infos[1]->hardware->device_id, "device1");
  EXPECT_EQ(account_infos[1]->account_id->coin, mojom::CoinType::ETH);

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kHardware, "0x222"),
      ""));
  observer.WaitAndVerify();

  ASSERT_FALSE(
      GetPrefs()
          ->GetDict(kBraveWalletKeyrings)
          .FindByDottedPath("default.hardware.device2.account_metas.0xEA0"));

  ASSERT_FALSE(GetPrefs()
                   ->GetDict(kBraveWalletKeyrings)
                   .FindByDottedPath("default.hardware.device2"));

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                    mojom::AccountKind::kHardware, "0xFIL"),
      ""));
  observer.WaitAndVerify();

  ASSERT_FALSE(
      GetPrefs()
          ->GetDict(kBraveWalletKeyrings)
          .FindByDottedPath("filecoin.hardware.device2.account_metas.0xFIL"));

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
                    mojom::AccountKind::kHardware, "0xFILTEST"),
      ""));
  observer.WaitAndVerify();
  ASSERT_FALSE(
      GetPrefs()
          ->GetDict(kBraveWalletKeyrings)
          .FindByDottedPath(
              "filecoin_testnet.hardware.device2.account_metas.0xFILTEST"));
}

TEST_F(KeyringServiceUnitTest, AutoLock) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  service.SetAutolockEnabled(true);
  std::optional<std::string> mnemonic = CreateWallet(&service, "brave");
  ASSERT_TRUE(mnemonic.has_value());
  ASSERT_FALSE(service.IsLockedSync());

  // Should not be locked yet after 9 minutes
  task_environment_.FastForwardBy(base::Minutes(9));
  ASSERT_FALSE(service.IsLockedSync());

  // After the 10th minute, it should be locked
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(service.IsLockedSync());
  // Locking after it is auto locked won't cause a crash
  service.Lock();
  ASSERT_TRUE(service.IsLockedSync());

  // Unlocking will reset the timer
  EXPECT_TRUE(Unlock(&service, "brave"));
  ASSERT_FALSE(service.IsLockedSync());
  task_environment_.FastForwardBy(base::Minutes(10));
  ASSERT_TRUE(service.IsLockedSync());

  // Locking before the timer fires won't cause any problems after the
  // timer fires.
  EXPECT_TRUE(Unlock(&service, "brave"));
  ASSERT_FALSE(service.IsLockedSync());
  task_environment_.FastForwardBy(base::Minutes(1));
  service.Lock();
  ASSERT_TRUE(service.IsLockedSync());
  task_environment_.FastForwardBy(base::Minutes(4));
  ASSERT_TRUE(service.IsLockedSync());

  // Restoring keyring will auto lock too
  service.Reset();
  ASSERT_TRUE(RestoreWallet(&service, *mnemonic, "brave", false));
  ASSERT_FALSE(service.IsLockedSync());
  task_environment_.FastForwardBy(base::Minutes(11));
  ASSERT_TRUE(service.IsLockedSync());

  // Changing the auto lock pref should reset the timer
  EXPECT_TRUE(Unlock(&service, "brave"));
  ASSERT_FALSE(service.IsLockedSync());
  task_environment_.FastForwardBy(base::Minutes(4));
  GetPrefs()->SetInteger(kBraveWalletAutoLockMinutes, 3);
  task_environment_.FastForwardBy(base::Minutes(2));
  EXPECT_FALSE(service.IsLockedSync());
  task_environment_.FastForwardBy(base::Minutes(1));
  EXPECT_TRUE(service.IsLockedSync());

  // Changing the auto lock pref should reset the timer even if higher
  // for simplicity of logic
  EXPECT_TRUE(Unlock(&service, "brave"));
  ASSERT_FALSE(service.IsLockedSync());
  task_environment_.FastForwardBy(base::Minutes(2));
  EXPECT_FALSE(service.IsLockedSync());
  GetPrefs()->SetInteger(kBraveWalletAutoLockMinutes, 10);
  task_environment_.FastForwardBy(base::Minutes(9));
  EXPECT_FALSE(service.IsLockedSync());
  task_environment_.FastForwardBy(base::Minutes(1));
  EXPECT_TRUE(service.IsLockedSync());
}

TEST_F(KeyringServiceUnitTest, NotifyUserInteraction) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  service.SetAutolockEnabled(true);
  ASSERT_TRUE(CreateWallet(&service, "brave"));
  ASSERT_FALSE(service.IsLockedSync());

  // Notifying of user interaction should keep the wallet unlocked
  task_environment_.FastForwardBy(base::Minutes(9));
  service.NotifyUserInteraction();
  task_environment_.FastForwardBy(base::Minutes(1));
  service.NotifyUserInteraction();
  task_environment_.FastForwardBy(base::Minutes(9));
  ASSERT_FALSE(service.IsLockedSync());
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(service.IsLockedSync());
}

TEST_F(KeyringServiceUnitTest, SelectAddedAccount) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  AddAccount(&service, mojom::CoinType::ETH, mojom::KeyringId::kDefault,
             "eth acc 1");
  AddAccount(&service, mojom::CoinType::ETH, mojom::KeyringId::kDefault,
             "eth acc 2");
  auto last_eth = AddAccount(&service, mojom::CoinType::ETH,
                             mojom::KeyringId::kDefault, "eth acc 3");

  AddAccount(&service, mojom::CoinType::SOL, mojom::KeyringId::kSolana,
             "sol acc 1");
  AddAccount(&service, mojom::CoinType::SOL, mojom::KeyringId::kSolana,
             "sol acc 2");
  auto last_sol = AddAccount(&service, mojom::CoinType::SOL,
                             mojom::KeyringId::kSolana, "sol acc 3");

  // Last added eth account becomes selected for eth dapp.
  ASSERT_EQ(service.GetSelectedEthereumDappAccount(), last_eth);

  // Last added sol account becomes selected for sol dapp.
  ASSERT_EQ(service.GetSelectedSolanaDappAccount(), last_sol);

  // Last added account becomes selected.
  ASSERT_EQ(service.GetSelectedWalletAccount(), last_sol);
}

TEST_F(KeyringServiceUnitTest, SelectAddedFilecoinAccount) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  AddAccount(&service, mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
             "fil acc 1");
  AddAccount(&service, mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
             "fil acc 2");
  AddAccount(&service, mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
             "fil acc 3");

  AddAccount(&service, mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
             "fil acc 1");
  AddAccount(&service, mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
             "fil acc 2");
  auto last_fil = AddAccount(&service, mojom::CoinType::FIL,
                             mojom::KeyringId::kFilecoinTestnet, "fil acc 3");

  ASSERT_EQ(service.GetSelectedWalletAccount(), last_fil);
}

TEST_F(KeyringServiceUnitTest, SelectImportedFilecoinAccount) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));
  ASSERT_FALSE(service.IsLockedSync());

  ImportFilecoinAccount(&service, "fil m acc 1",
                        "7b2254797065223a22736563703235366b31222c22507269766174"
                        "654b6579223a224169776f6a344469323155316844776835735348"
                        "434d7a37342b346c45303472376e5349454d706d6258493d227d",
                        mojom::kFilecoinMainnet);

  auto imported = ImportFilecoinAccount(
      &service, "fil m acc 1",
      "7b2254797065223a22736563703235366b31222c22507269766174"
      "654b6579223a226376414367502f53344f3274796c4f42466a6348"
      "33583154373677696661456c6646435057612b6a474a453d227d",
      mojom::kFilecoinMainnet);

  ASSERT_EQ(service.GetSelectedWalletAccount(), imported);

  ImportFilecoinAccount(&service, "fil t acc 2",
                        "7b2254797065223a22736563703235366b31222c22507269766174"
                        "654b6579223a226376414367502f53344f3274796c4f42466a6348"
                        "33583154373677696661456c6646435057612b6a474a453d227d",
                        mojom::kFilecoinTestnet);

  imported = ImportFilecoinAccount(
      &service, "fil t acc 2",
      "7b2254797065223a22736563703235366b31222c22507269766174"
      "654b6579223a224169776f6a344469323155316844776835735348"
      "434d7a37342b346c45303472376e5349454d706d6258493d227d",
      mojom::kFilecoinTestnet);

  ASSERT_EQ(service.GetSelectedWalletAccount(), imported);
}

TEST_F(KeyringServiceUnitTest, SelectImportedAccount) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  ImportEthereumAccount(
      &service, "Best Evil Son",
      "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5");

  auto imported = ImportEthereumAccount(
      &service, "Best Evil Son 2",
      "5b48615b7e43d015c3de46cbe9bc01bff9e106277a91bd44a55f9c4b1a268314");

  ASSERT_EQ(service.GetSelectedWalletAccount(), imported);
}

TEST_F(KeyringServiceUnitTest, SelectHardwareAccount) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  std::vector<mojom::HardwareWalletAccountPtr> new_accounts;
  std::string hardware_account1 = "0x1111111111111111111111111111111111111111";
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      hardware_account1, "m/44'/60'/1'/0/0", "name 1",
      mojom::HardwareVendor::kLedger, "device1", mojom::KeyringId::kDefault));
  std::string hardware_account2 = "0x2222222222222222222222222222222222222222";
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      hardware_account2, "m/44'/60'/1'/0/0", "name 2",
      mojom::HardwareVendor::kLedger, "device1", mojom::KeyringId::kDefault));

  auto imported = service.AddHardwareAccountsSync(std::move(new_accounts));
  ASSERT_FALSE(imported.empty());

  // First account gets selected.
  ASSERT_EQ(service.GetSelectedWalletAccount(), imported.front());
}

TEST_F(KeyringServiceUnitTest, AddHardwareAccounts_RestrictedAddress) {
  KeyringService keyring_service(json_rpc_service(), GetPrefs(),
                                 GetLocalState());
  AccountUtils(&keyring_service)
      .CreateWallet(kMnemonicDivideCruise, kPasswordBrave);

  const std::string restricted_eth_address =
      "0xb9ef770b6a5e12e45983c5d80545258aa38f3b78";
  const std::string restricted_sol_address =
      "FepMPR8vahkJ98Fr22VKbfHU4f4PTAyi18PDZN2NooPb";
  const std::string restricted_fil_address =
      "f1abjxfbp274xpdqcpuaykwkfb43omjotacm2p3za";
  const std::string restricted_dot_address =
      "14E5nqKAp3oAJcmzgZhUD2RcptBeUBScxKHgJKU4HPNcKVf3";
  const std::string valid_eth_address =
      "0x1111111111111111111111111111111111111111";

  // Update restricted list with restricted addresses
  BlockchainRegistry::ScopedRestrictedAddressesForTesting scoped_hw_restricted({
      base::ToLowerASCII(restricted_eth_address),
      base::ToLowerASCII(restricted_sol_address),
      base::ToLowerASCII(restricted_fil_address),
      base::ToLowerASCII(restricted_dot_address),
  });

  // Test: Ethereum restricted address should be rejected
  {
    std::vector<mojom::HardwareWalletAccountPtr> accounts;
    accounts.push_back(mojom::HardwareWalletAccount::New(
        restricted_eth_address, "m/44'/60'/0'/0/0", "Restricted ETH",
        mojom::HardwareVendor::kLedger, "device1", mojom::KeyringId::kDefault));
    auto result = keyring_service.AddHardwareAccountsSync(std::move(accounts));
    EXPECT_TRUE(result.empty())
        << "Restricted Ethereum address should be rejected";
  }

  // Test: Solana restricted address should be rejected
  {
    std::vector<mojom::HardwareWalletAccountPtr> accounts;
    accounts.push_back(mojom::HardwareWalletAccount::New(
        restricted_sol_address, "m/44'/501'/0'/0'", "Restricted SOL",
        mojom::HardwareVendor::kLedger, "device1", mojom::KeyringId::kSolana));
    auto result = keyring_service.AddHardwareAccountsSync(std::move(accounts));
    EXPECT_TRUE(result.empty())
        << "Restricted Solana address should be rejected";
  }

  // Test: Filecoin restricted address should be rejected
  {
    std::vector<mojom::HardwareWalletAccountPtr> accounts;
    accounts.push_back(mojom::HardwareWalletAccount::New(
        restricted_fil_address, "m/44'/461'/0'/0/0", "Restricted FIL",
        mojom::HardwareVendor::kLedger, "device1",
        mojom::KeyringId::kFilecoin));
    auto result = keyring_service.AddHardwareAccountsSync(std::move(accounts));
    EXPECT_TRUE(result.empty())
        << "Restricted Filecoin address should be rejected";
  }

  // Test: Polkadot restricted address should be rejected
  {
    std::vector<mojom::HardwareWalletAccountPtr> accounts;
    accounts.push_back(mojom::HardwareWalletAccount::New(
        restricted_dot_address, "//0", "Restricted DOT",
        mojom::HardwareVendor::kLedger, "device1",
        mojom::KeyringId::kPolkadotMainnet));
    auto result = keyring_service.AddHardwareAccountsSync(std::move(accounts));
    EXPECT_TRUE(result.empty())
        << "Restricted Polkadot address should be rejected";
  }

  // Test: Valid Ethereum address should be accepted
  {
    std::vector<mojom::HardwareWalletAccountPtr> accounts;
    accounts.push_back(mojom::HardwareWalletAccount::New(
        valid_eth_address, "m/44'/60'/0'/0/0", "Valid ETH",
        mojom::HardwareVendor::kLedger, "device1", mojom::KeyringId::kDefault));
    auto result = keyring_service.AddHardwareAccountsSync(std::move(accounts));
    ASSERT_FALSE(result.empty()) << "Valid Ethereum address should be accepted";
    EXPECT_EQ(result[0]->address, valid_eth_address);
  }

  // Test: Mixed accounts - one restricted, one valid (restricted should be
  // filtered out)
  {
    std::vector<mojom::HardwareWalletAccountPtr> accounts;
    accounts.push_back(mojom::HardwareWalletAccount::New(
        restricted_eth_address, "m/44'/60'/0'/0/0", "Restricted ETH",
        mojom::HardwareVendor::kLedger, "device1", mojom::KeyringId::kDefault));
    accounts.push_back(mojom::HardwareWalletAccount::New(
        valid_eth_address, "m/44'/60'/1'/0/0", "Valid ETH",
        mojom::HardwareVendor::kLedger, "device1", mojom::KeyringId::kDefault));
    auto result = keyring_service.AddHardwareAccountsSync(std::move(accounts));
    ASSERT_EQ(result.size(), 1u) << "Only valid address should be added";
    EXPECT_EQ(result[0]->address, valid_eth_address);
  }
}

TEST_F(KeyringServiceUnitTest, ImportEthereumAccount_RestrictedAddress) {
  KeyringService keyring_service(json_rpc_service(), GetPrefs(),
                                 GetLocalState());
  ASSERT_TRUE(CreateWallet(&keyring_service, "brave"));

  // Use a known private key that generates a known address from existing tests.
  const std::string known_private_key =
      "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5";

  // First, import to get the actual address, then add it to restricted list.
  auto first_import = ImportEthereumAccount(&keyring_service, "Test Account",
                                            known_private_key);
  ASSERT_TRUE(first_import);
  const std::string address_to_restrict = first_import->address;

  // Remove the account first.
  EXPECT_TRUE(RemoveAccount(&keyring_service, first_import->account_id.Clone(),
                            "brave"));

  // Update restricted list with the address.
  BlockchainRegistry::ScopedRestrictedAddressesForTesting
      scoped_eth_import_restricted({base::ToLowerASCII(address_to_restrict)});

  // Test: Import with Restricted address should fail.
  auto result = ImportEthereumAccount(&keyring_service, "Restricted Account",
                                      known_private_key);
  EXPECT_FALSE(result) << "Restricted Ethereum address should be rejected";

  // Test: Import with different private key (non-restricted address) should
  // succeed.
  const std::string valid_private_key =
      "cca1e9643efc5468789366e4fb682dba57f2e97540981095bc6d9a962309d912";
  auto valid_result = ImportEthereumAccount(&keyring_service, "Valid Account",
                                            valid_private_key);
  EXPECT_TRUE(valid_result)
      << "Non-restricted Ethereum address should be accepted";
}

TEST_F(KeyringServiceUnitTest, ImportSolanaAccount_RestrictedAddress) {
  KeyringService keyring_service(json_rpc_service(), GetPrefs(),
                                 GetLocalState());
  ASSERT_TRUE(CreateWallet(&keyring_service, "brave"));

  // Use a known private key from existing tests.
  const std::string known_private_key =
      "sCzwsBKmKtk5Hgb4YUJAduQ5nmJq4GTyzCXhrKonAGaexa83MgSZuTSMS6TSZTndnC"
      "YbQtaJQKLXET9jVjepWXe";
  const std::string known_address =
      "C5ukMV73nk32h52MjxtnZXTrrr7rupD9CTDDRnYYDRYQ";

  // First, import to get the actual address, then add it to restricted list.
  auto first_import =
      ImportSolanaAccount(&keyring_service, "Test Account", known_private_key);
  ASSERT_TRUE(first_import);
  const std::string address_to_restrict = first_import->address;

  // Remove the account first.
  EXPECT_TRUE(RemoveAccount(&keyring_service, first_import->account_id.Clone(),
                            "brave"));

  // Update restricted list with the address
  BlockchainRegistry::ScopedRestrictedAddressesForTesting
      scoped_sol_import_restricted({base::ToLowerASCII(address_to_restrict)});

  // Test: Import with Restricted address should fail
  auto result = ImportSolanaAccount(&keyring_service, "Restricted Account",
                                    known_private_key);
  EXPECT_FALSE(result) << "Restricted Solana address should be rejected";
}

TEST_F(KeyringServiceUnitTest, ImportFilecoinAccount_RestrictedAddress) {
  KeyringService keyring_service(json_rpc_service(), GetPrefs(),
                                 GetLocalState());
  ASSERT_TRUE(CreateWallet(&keyring_service, "brave"));

  const std::string restricted_address =
      "f1abjxfbp274xpdqcpuaykwkfb43omjotacm2p3za";

  // Use a known private key from existing tests (Filecoin testnet SECP256K1).
  const std::string known_private_key =
      "7b2254797065223a22736563703235366b31222c22507269766174654b6579223a2257"
      "6b4545645a45794235364b5168512b453338786a7663464c2b545a4842464e732b696a"
      "58533535794b383d227d";
  const std::string known_address = "t1h4n7rphclbmwyjcp6jrdiwlfcuwbroxy3jvg33q";

  // First, import to get the actual address, then add it to restricted list.
  auto first_import =
      ImportFilecoinAccount(&keyring_service, "Test Account", known_private_key,
                            mojom::kFilecoinTestnet);
  ASSERT_TRUE(first_import);
  const std::string address_to_restrict = first_import->address;

  // Remove the account first.
  EXPECT_TRUE(RemoveAccount(&keyring_service, first_import->account_id.Clone(),
                            "brave"));

  // Update restricted list with the address.
  BlockchainRegistry::ScopedRestrictedAddressesForTesting
      scoped_fil_import_restricted({base::ToLowerASCII(address_to_restrict)});

  // Test: Import with Restricted address should fail
  auto result =
      ImportFilecoinAccount(&keyring_service, "Restricted Account",
                            known_private_key, mojom::kFilecoinTestnet);
  EXPECT_FALSE(result) << "Restricted Filecoin address should be rejected";
}

TEST_F(KeyringServiceUnitTest, ImportPolkadotAccount_RestrictedAddress) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto hd_account =
      AddAccount(&service, mojom::CoinType::DOT,
                 mojom::KeyringId::kPolkadotMainnet, "Polkadot HD Account");
  ASSERT_TRUE(hd_account);

  TestFuture<const std::optional<std::string>&> export_future;
  service.EncodePolkadotKeyForExport(hd_account->account_id.Clone(),
                                     kPasswordBrave, "export_pwd",
                                     export_future.GetCallback());
  auto json_export = export_future.Get();
  ASSERT_TRUE(json_export);

  auto first_import =
      ImportPolkadotAccount(&service, "Imported Polkadot", *json_export,
                            "export_pwd", mojom::kPolkadotMainnet);

  ASSERT_TRUE(first_import);

  auto* keyring = service.GetKeyring<PolkadotImportKeyring>(
      mojom::KeyringId::kPolkadotImport);
  ASSERT_TRUE(keyring);

  const auto address_to_restrict =
      keyring->GetAccountAddress(first_import->account_id->account_index);
  ASSERT_TRUE(address_to_restrict.has_value());
  EXPECT_FALSE(address_to_restrict->empty());

  // Remove the account first.
  EXPECT_TRUE(RemoveAccount(&service, first_import->account_id.Clone(),
                            kPasswordBrave));

  // Update restricted list with the address.
  BlockchainRegistry::ScopedRestrictedAddressesForTesting
      scoped_dot_import_restricted({base::ToLowerASCII(*address_to_restrict)});

  auto result =
      ImportPolkadotAccount(&service, "Imported Polkadot", *json_export,
                            "export_pwd", mojom::kPolkadotMainnet);
  EXPECT_FALSE(result);
}

TEST_F(KeyringServiceUnitTest, CreateDefaultAccountsForSelectedNetworks) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  AccountUtils(&service).CreateWallet(kMnemonicDivideCruise, kPasswordBrave);
  EXPECT_FALSE(service.IsLockedSync());

  base::test::TestFuture<std::optional<std::vector<mojom::AccountInfoPtr>>>
      future;

  std::vector<mojom::AddAccountArgsPtr> account_args;
  service.CreateDefaultAccountsForSelectedNetworks(std::move(account_args),
                                                   future.GetCallback());
  auto account_infos = future.Take();
  ASSERT_TRUE(account_infos.has_value());
  EXPECT_TRUE(account_infos->empty());

  account_args.clear();
  account_args.push_back(mojom::AddAccountArgs::New(
      mojom::CoinType::FIL, mojom::KeyringId::kFilecoin, "Filecoin Account 1"));
  account_args.push_back(mojom::AddAccountArgs::New(
      mojom::CoinType::DOT, mojom::KeyringId::kPolkadotMainnet,
      "Polkadot Mainnet Account 1"));

  EXPECT_EQ(service.GetAllAccountInfos().size(), 2u);

  service.CreateDefaultAccountsForSelectedNetworks(std::move(account_args),
                                                   future.GetCallback());
  account_infos = future.Take();
  ASSERT_TRUE(account_infos.has_value());
  EXPECT_EQ(account_infos->size(), 2u);

  // 2 defaults (ETH, SOL) + our 2 added accounts.
  EXPECT_EQ(service.GetAllAccountInfos().size(), 4u);

  for (const auto& account_info : account_infos.value()) {
    EXPECT_TRUE(service.FindAccount(account_info->account_id));
  }
}

TEST_F(KeyringServiceUnitTest, FindAccountByUniqueKey) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  AccountUtils(&service).CreateWallet(kMnemonicDivideCruise, kPasswordBrave);

  const auto& accounts = service.GetAllAccountInfos();
  ASSERT_FALSE(accounts.empty());
  for (const auto& account : accounts) {
    EXPECT_EQ(service.FindAccountByUniqueKey(account->account_id->unique_key),
              account);
  }

  EXPECT_FALSE(service.FindAccountByUniqueKey(""));
  EXPECT_FALSE(service.FindAccountByUniqueKey("unknown_unique_key"));
}

TEST_F(KeyringServiceUnitTest, AddHDAccountForKeyring_RestrictedAddress) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};

  // Restrict the first mainnet account this mnemonic actually derives.
  auto polkadot_seed = bip39::MnemonicToEntropyToSeed(kMnemonicDivideCruise);
  ASSERT_TRUE(polkadot_seed);
  PolkadotKeyring preview_keyring(
      base::span(*polkadot_seed).first<kPolkadotSeedSize>(),
      mojom::KeyringId::kPolkadotMainnet,
      base::BindRepeating([](const std::string&) { return true; }));
  auto dot_address = preview_keyring.AddNewHDAccount(0);
  ASSERT_TRUE(dot_address);

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  AccountUtils(&service).CreateWallet(kMnemonicDivideCruise, kPasswordBrave);

  // ETH/SOL already have the default account, so the next derived addresses
  // are restricted. FIL/DOT have no default account yet.
  BlockchainRegistry::ScopedRestrictedAddressesForTesting scoped_hd_restricted(
      {base::ToLowerASCII("0x00c0f72E601C31DEb7890612cB92Ac0Fb7090EB0"),
       base::ToLowerASCII("JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV"),
       base::ToLowerASCII("f1qjidlytseoouzfhsgzczf3ettbhuaezorczeava"),
       base::ToLowerASCII(*dot_address)});

  EXPECT_FALSE(AddAccount(&service, mojom::CoinType::ETH,
                          mojom::KeyringId::kDefault, "Account 2"));
  EXPECT_FALSE(AddAccount(&service, mojom::CoinType::SOL,
                          mojom::KeyringId::kSolana, "Account 2"));
  EXPECT_FALSE(AddAccount(&service, mojom::CoinType::FIL,
                          mojom::KeyringId::kFilecoin, "Account 1"));
  EXPECT_FALSE(AddAccount(&service, mojom::CoinType::DOT,
                          mojom::KeyringId::kPolkadotMainnet, "Account 1"));
}

TEST_F(KeyringServiceUnitTest,
       CreateDefaultAccountsForSelectedNetworks_RestrictedAddress) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};

  BlockchainRegistry::ScopedRestrictedAddressesForTesting
      scoped_default_restricted(
          {base::ToLowerASCII("f1qjidlytseoouzfhsgzczf3ettbhuaezorczeava"),
           base::ToLowerASCII(
               "1UC3h7uQVraXVhGhfPqmk6F7syCLrxMSVbJBuQqW7R8SHdK")});

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  NiceMock<TestKeyringServiceObserver> observer(service);

  AccountUtils(&service).CreateWallet(kMnemonicDivideCruise, kPasswordBrave);
  EXPECT_FALSE(service.IsLockedSync());

  base::test::TestFuture<std::optional<std::vector<mojom::AccountInfoPtr>>>
      future;

  std::vector<mojom::AddAccountArgsPtr> account_args;
  service.CreateDefaultAccountsForSelectedNetworks(std::move(account_args),
                                                   future.GetCallback());
  auto account_infos = future.Take();
  ASSERT_TRUE(account_infos.has_value());
  EXPECT_TRUE(account_infos->empty());

  account_args.clear();
  account_args.push_back(mojom::AddAccountArgs::New(
      mojom::CoinType::FIL, mojom::KeyringId::kFilecoin, "Filecoin Account 1"));
  account_args.push_back(mojom::AddAccountArgs::New(
      mojom::CoinType::DOT, mojom::KeyringId::kPolkadotMainnet,
      "Polkadot Mainnet Account 1"));

  EXPECT_EQ(service.GetAllAccountInfos().size(), 2u);

  service.CreateDefaultAccountsForSelectedNetworks(std::move(account_args),
                                                   future.GetCallback());
  account_infos = future.Take();
  ASSERT_FALSE(account_infos.has_value());

  // Should be entirely cleared as the keyring itself should be reset.
  EXPECT_TRUE(service.GetAllAccountInfos().empty());
  EXPECT_CALL(observer, WalletReset());
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, SetSelectedAccount_CardanoEnabled) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletCardanoFeature};

  const mojom::AccountInfoPtr empty_account;

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  SetNetwork(mojom::kFilecoinTestnet, mojom::CoinType::FIL);

  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto first_account = GetAccountUtils(&service).EnsureEthAccount(0);

  auto first_sol_account = GetAccountUtils(&service).EnsureSolAccount(0);
  auto first_ada_account = GetAccountUtils(&service).EnsureAdaAccount(0);
  auto second_ada_account = GetAccountUtils(&service).EnsureAdaAccount(1);

  auto second_account = GetAccountUtils(&service).EnsureEthAccount(1);

  ASSERT_TRUE(first_sol_account);
  ASSERT_TRUE(second_account);

  // This does not depend on being locked
  EXPECT_TRUE(Lock(&service));

  // Added account is selected.
  EXPECT_EQ(second_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(second_account, service.GetSelectedEthereumDappAccount());
  EXPECT_EQ(first_sol_account, service.GetSelectedSolanaDappAccount());
  EXPECT_EQ(second_ada_account, service.GetSelectedCardanoDappAccount());

  NiceMock<TestKeyringServiceObserver> observer(service);

  // Can select SOL account. dApp selections don't change.
  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(first_sol_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, first_sol_account->account_id));
  EXPECT_EQ(first_sol_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(second_account, service.GetSelectedEthereumDappAccount());
  EXPECT_EQ(first_sol_account, service.GetSelectedSolanaDappAccount());
  EXPECT_EQ(second_ada_account, service.GetSelectedCardanoDappAccount());

  observer.WaitAndVerify();

  // Select back to ETH. dApp selections don't change.
  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(second_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, second_account->account_id));
  EXPECT_EQ(second_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(second_account, service.GetSelectedEthereumDappAccount());
  EXPECT_EQ(first_sol_account, service.GetSelectedSolanaDappAccount());
  EXPECT_EQ(second_ada_account, service.GetSelectedCardanoDappAccount());
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, SetSelectedAccount_PolkadotDappSupportEnabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletPolkadotFeature,
        {{"polkadot_dapp_support", "true"}}},
       {features::kBraveWalletCardanoFeature, {}}},
      {});

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto first_account = GetAccountUtils(&service).EnsureEthAccount(0);
  auto first_sol_account = GetAccountUtils(&service).EnsureSolAccount(0);
  auto first_ada_account = GetAccountUtils(&service).EnsureAdaAccount(0);
  auto second_ada_account = GetAccountUtils(&service).EnsureAdaAccount(1);
  auto first_dot_account = GetAccountUtils(&service).EnsureDotAccount(0);
  auto second_dot_account = GetAccountUtils(&service).EnsureDotAccount(1);
  auto second_account = GetAccountUtils(&service).EnsureEthAccount(1);
  ASSERT_TRUE(first_account);
  ASSERT_TRUE(first_sol_account);
  ASSERT_TRUE(first_ada_account);
  ASSERT_TRUE(second_ada_account);
  ASSERT_TRUE(first_dot_account);
  ASSERT_TRUE(second_dot_account);
  ASSERT_TRUE(second_account);

  EXPECT_EQ(second_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(second_account, service.GetSelectedEthereumDappAccount());
  EXPECT_EQ(first_sol_account, service.GetSelectedSolanaDappAccount());
  EXPECT_EQ(second_ada_account, service.GetSelectedCardanoDappAccount());
  EXPECT_EQ(second_dot_account, service.GetSelectedPolkadotDappAccount());

  NiceMock<TestKeyringServiceObserver> observer(service);

  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(first_dot_account))));
  EXPECT_CALL(observer,
              SelectedDappAccountChanged(mojom::CoinType::DOT,
                                         Eq(std::ref(first_dot_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::ETH, _))
      .Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::SOL, _))
      .Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::ADA, _))
      .Times(0);

  // Select the first DOT account. No other accounts should be disturbed.
  EXPECT_TRUE(SetSelectedAccount(&service, first_dot_account->account_id));
  EXPECT_EQ(first_dot_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(second_account, service.GetSelectedEthereumDappAccount());
  EXPECT_EQ(first_sol_account, service.GetSelectedSolanaDappAccount());
  EXPECT_EQ(second_ada_account, service.GetSelectedCardanoDappAccount());
  EXPECT_EQ(first_dot_account, service.GetSelectedPolkadotDappAccount());
  observer.WaitAndVerify();

  EXPECT_EQ(first_dot_account->account_id->unique_key,
            GetPrefs()->GetString(kBraveWalletSelectedDotDappAccount));
  EXPECT_EQ(second_ada_account->account_id->unique_key,
            GetPrefs()->GetString(kBraveWalletSelectedAdaDappAccount));
  EXPECT_EQ(second_account->account_id->unique_key,
            GetPrefs()->GetString(kBraveWalletSelectedEthDappAccount));
  EXPECT_EQ(first_sol_account->account_id->unique_key,
            GetPrefs()->GetString(kBraveWalletSelectedSolDappAccount));

  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(first_ada_account))));
  EXPECT_CALL(observer,
              SelectedDappAccountChanged(mojom::CoinType::ADA,
                                         Eq(std::ref(first_ada_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::DOT, _))
      .Times(0);

  // Selecting a Cardano account shouldn't interfere with our DOT selection.
  EXPECT_TRUE(SetSelectedAccount(&service, first_ada_account->account_id));
  EXPECT_EQ(first_ada_account, service.GetSelectedCardanoDappAccount());
  EXPECT_EQ(first_dot_account, service.GetSelectedPolkadotDappAccount());
  observer.WaitAndVerify();

  EXPECT_EQ(first_dot_account->account_id->unique_key,
            GetPrefs()->GetString(kBraveWalletSelectedDotDappAccount));
  EXPECT_EQ(first_ada_account->account_id->unique_key,
            GetPrefs()->GetString(kBraveWalletSelectedAdaDappAccount));

  auto all_accounts = service.GetAllAccountsSync();
  EXPECT_EQ(second_account, all_accounts->eth_dapp_selected_account);
  EXPECT_EQ(first_sol_account, all_accounts->sol_dapp_selected_account);
  EXPECT_EQ(first_ada_account, all_accounts->ada_dapp_selected_account);
  EXPECT_EQ(first_dot_account, all_accounts->dot_dapp_selected_account);
}

TEST_F(KeyringServiceUnitTest, SetSelectedAccount_PolkadotDappSupportDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletPolkadotFeature,
        {{"polkadot_dapp_support", "false"}}}},
      {});

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto first_account = GetAccountUtils(&service).EnsureEthAccount(0);
  auto dot_account = GetAccountUtils(&service).EnsureDotAccount(0);
  ASSERT_TRUE(dot_account);

  NiceMock<TestKeyringServiceObserver> observer(service);

  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, dot_account->account_id));
  EXPECT_EQ(dot_account, service.GetSelectedWalletAccount());
  EXPECT_FALSE(service.GetSelectedPolkadotDappAccount());
  EXPECT_EQ(first_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  EXPECT_TRUE(
      GetPrefs()->GetString(kBraveWalletSelectedDotDappAccount).empty());
}

TEST_F(KeyringServiceUnitTest, SetSelectedAccount_CardanoDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeatures({}, {features::kBraveWalletCardanoFeature});

  const mojom::AccountInfoPtr empty_account;

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  SetNetwork(mojom::kFilecoinTestnet, mojom::CoinType::FIL);

  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto first_account = GetAccountUtils(&service).EnsureEthAccount(0);
  auto first_sol_account = GetAccountUtils(&service).EnsureSolAccount(0);

  auto second_account = GetAccountUtils(&service).EnsureEthAccount(1);

  ASSERT_TRUE(first_account);
  ASSERT_TRUE(first_sol_account);
  ASSERT_TRUE(second_account);

  // This does not depend on being locked
  EXPECT_TRUE(Lock(&service));

  // Added account is selected.
  EXPECT_EQ(second_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(second_account, service.GetSelectedEthereumDappAccount());
  EXPECT_EQ(first_sol_account, service.GetSelectedSolanaDappAccount());

  NiceMock<TestKeyringServiceObserver> observer(service);

  // Can select SOL account. dApp selections don't change.
  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(first_sol_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, first_sol_account->account_id));
  EXPECT_EQ(first_sol_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(second_account, service.GetSelectedEthereumDappAccount());
  EXPECT_EQ(first_sol_account, service.GetSelectedSolanaDappAccount());

  observer.WaitAndVerify();

  // Select back to ETH. dApp selections don't change.
  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(second_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, second_account->account_id));
  EXPECT_EQ(second_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(second_account, service.GetSelectedEthereumDappAccount());
  EXPECT_EQ(first_sol_account, service.GetSelectedSolanaDappAccount());
  observer.WaitAndVerify();

  // Selecting currently selected account does not trigger notifications.
  EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, second_account->account_id));
  EXPECT_EQ(second_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(second_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  // Setting account to a valid address works
  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(first_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(
                            mojom::CoinType::ETH, Eq(std::ref(first_account))));
  EXPECT_TRUE(SetSelectedAccount(&service, first_account->account_id));
  EXPECT_EQ(first_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(first_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  // Setting account to a non-existing account doesn't work
  EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_FALSE(SetSelectedAccount(
      &service, MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                              mojom::AccountKind::kDerived,
                              "0xf83C3cBfF68086F276DD4f87A82DF73B57b21559")));
  EXPECT_EQ(first_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(first_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  // Can import only when unlocked.
  // Then check that the account can be set to an imported account.
  EXPECT_TRUE(Unlock(&service, "brave"));
  auto imported_account = ImportEthereumAccount(
      &service, "Best Evil Son",
      // 0xDc06aE500aD5ebc5972A0D8Ada4733006E905976
      "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5");
  ASSERT_TRUE(imported_account);
  EXPECT_EQ(imported_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(imported_account, service.GetSelectedEthereumDappAccount());
  EXPECT_TRUE(Lock(&service));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, imported_account->account_id));
  observer.WaitAndVerify();
  EXPECT_EQ(imported_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(imported_account, service.GetSelectedEthereumDappAccount());

  // Removing the imported account resets account selection to first eth acc.
  EXPECT_TRUE(Unlock(&service, "brave"));
  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(first_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(
                            mojom::CoinType::ETH, Eq(std::ref(first_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::SOL, _))
      .Times(0);
  EXPECT_TRUE(
      RemoveAccount(&service, imported_account->account_id, kPasswordBrave));
  EXPECT_TRUE(Lock(&service));
  EXPECT_EQ(first_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(first_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  // Can set hardware account
  EXPECT_TRUE(Unlock(&service, "brave"));
  std::vector<mojom::HardwareWalletAccountPtr> new_accounts;
  std::string hardware_account = "0x1111111111111111111111111111111111111111";
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      hardware_account, "m/44'/60'/1'/0/0", "name 1",
      mojom::HardwareVendor::kLedger, "device1", mojom::KeyringId::kDefault));
  auto hw_accounts = service.AddHardwareAccountsSync(std::move(new_accounts));
  ASSERT_FALSE(hw_accounts.empty());
  auto hw_account = hw_accounts[0]->Clone();
  EXPECT_EQ(hw_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(hw_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, hw_account->account_id));
  observer.WaitAndVerify();

  // Can set Filecoin account
  EXPECT_CALL(observer, SelectedWalletAccountChanged(_));
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  auto fil_imported_account = ImportFilecoinAccount(
      &service, "Imported Filecoin account 1",
      // t1h4n7rphclbmwyjcp6jrdiwlfcuwbroxy3jvg33q
      "7b2254797065223a22736563703235366b31222c22507269766174654b6579223a2257"
      "6b4545645a45794235364b5168512b453338786a7663464c2b545a4842464e732b696a"
      "58533535794b383d227d",
      mojom::kFilecoinTestnet);
  ASSERT_TRUE(fil_imported_account);
  EXPECT_EQ(fil_imported_account->address,
            "t1h4n7rphclbmwyjcp6jrdiwlfcuwbroxy3jvg33q");
  EXPECT_EQ(fil_imported_account, service.GetSelectedWalletAccount());
  observer.WaitAndVerify();

  EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, fil_imported_account->account_id));
  observer.WaitAndVerify();
  EXPECT_EQ(fil_imported_account, service.GetSelectedWalletAccount());

  // Can set Solana account
  auto sol_imported_account = ImportSolanaAccount(
      &service, "Imported Account 1",
      // C5ukMV73nk32h52MjxtnZXTrrr7rupD9CTDDRnYYDRYQ
      "sCzwsBKmKtk5Hgb4YUJAduQ5nmJq4GTyzCXhrKonAGaexa83MgSZuTSMS6TSZTndnC"
      "YbQtaJQKLXET9jVjepWXe");
  ASSERT_TRUE(sol_imported_account);
  EXPECT_EQ(sol_imported_account->address,
            "C5ukMV73nk32h52MjxtnZXTrrr7rupD9CTDDRnYYDRYQ");
  EXPECT_EQ(sol_imported_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(sol_imported_account, service.GetSelectedSolanaDappAccount());
  observer.WaitAndVerify();

  // Selecting sol account doesn't change eth dapp.
  EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::ETH, _))
      .Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::SOL, _))
      .Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, sol_imported_account->account_id));
  EXPECT_EQ(sol_imported_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(sol_imported_account, service.GetSelectedSolanaDappAccount());
  EXPECT_EQ(hw_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  // Selecting fil account doesn't change eth and sol dapp accounts.
  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(fil_imported_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(_, _)).Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, fil_imported_account->account_id));
  observer.WaitAndVerify();

  // Removing currently selected account switches selection to first eth
  // account.
  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(first_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(
                            mojom::CoinType::ETH, Eq(std::ref(first_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::SOL, _))
      .Times(0);
  EXPECT_TRUE(RemoveAccount(&service, fil_imported_account->account_id,
                            kPasswordBrave));
  EXPECT_EQ(first_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(first_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  // Select hw account.
  EXPECT_CALL(observer, SelectedWalletAccountChanged(Eq(std::ref(hw_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::ETH,
                                                   Eq(std::ref(hw_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::SOL, _))
      .Times(0);
  EXPECT_TRUE(SetSelectedAccount(&service, hw_account->account_id));
  EXPECT_EQ(hw_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(hw_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  // Remove selected hw account - switch to first eth account.
  EXPECT_CALL(observer,
              SelectedWalletAccountChanged(Eq(std::ref(first_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(
                            mojom::CoinType::ETH, Eq(std::ref(first_account))));
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::SOL, _))
      .Times(0);
  EXPECT_TRUE(RemoveAccount(&service, hw_account->account_id, ""));
  EXPECT_EQ(first_account, service.GetSelectedWalletAccount());
  EXPECT_EQ(first_account, service.GetSelectedEthereumDappAccount());
  observer.WaitAndVerify();

  // Removing selected sol account falls back to first available sol account.
  EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
  EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::ETH, _))
      .Times(0);
  EXPECT_CALL(observer,
              SelectedDappAccountChanged(mojom::CoinType::SOL,
                                         Eq(std::ref(first_sol_account))));
  EXPECT_TRUE(RemoveAccount(&service, sol_imported_account->account_id,
                            kPasswordBrave));
  EXPECT_EQ(first_sol_account, service.GetSelectedSolanaDappAccount());
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, AddAccountsWithDefaultName) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));
  ASSERT_FALSE(service.IsLockedSync());

  ASSERT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                         mojom::KeyringId::kDefault, "AccountAAAAH"));

  service.AddAccountsWithDefaultName(mojom::CoinType::ETH,
                                     mojom::KeyringId::kDefault, 3);

  auto account_infos = GetAccountUtils(&service).AllEthAccounts();
  ASSERT_EQ(account_infos.size(), 5u);
  EXPECT_FALSE(account_infos[0]->address.empty());
  EXPECT_EQ(account_infos[0]->name, "Account 1");
  EXPECT_EQ(account_infos[1]->name, "AccountAAAAH");
  EXPECT_EQ(account_infos[2]->name, "Account 3");
  EXPECT_EQ(account_infos[3]->name, "Account 4");
  EXPECT_EQ(account_infos[4]->name, "Account 5");
}

TEST_F(KeyringServiceUnitTest, SignMessageByDefaultKeyring) {
  // HDKeyringUnitTest.SignMessage already tests the correctness of signature
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));
  ASSERT_FALSE(service.IsLockedSync());

  auto account1 = GetAccountUtils(&service).EthAccountId(0);

  const std::vector<uint8_t> message = {0xde, 0xad, 0xbe, 0xef};
  EXPECT_TRUE(service.SignMessageByDefaultKeyring(account1, message, false)
                  .has_value());

  // message is 0x
  EXPECT_TRUE(
      service
          .SignMessageByDefaultKeyring(account1, std::vector<uint8_t>(), false)
          .has_value());

  // not a valid account in this wallet
  auto invalid_account = GetAccountUtils(&service).EthUnkownAccountId();
  EXPECT_EQ(
      service.SignMessageByDefaultKeyring(invalid_account, message, false)
          .error(),
      l10n_util::GetStringFUTF8(IDS_BRAVE_WALLET_SIGN_MESSAGE_INVALID_ADDRESS,
                                base::ASCIIToUTF16(invalid_account->address)));

  // Cannot sign message when locked
  service.Lock();
  EXPECT_EQ(
      service.SignMessageByDefaultKeyring(account1, message, false).error(),
      l10n_util::GetStringUTF8(IDS_BRAVE_WALLET_SIGN_MESSAGE_UNLOCK_FIRST));
}

TEST_F(KeyringServiceUnitTest, GetSetAutoLockMinutes) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  NiceMock<TestKeyringServiceObserver> observer(service);

  EXPECT_EQ(10, GetAutoLockMinutes(&service));

  EXPECT_CALL(observer, AutoLockMinutesChanged());
  EXPECT_TRUE(SetAutoLockMinutes(&service, 7));
  EXPECT_EQ(7, GetAutoLockMinutes(&service));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AutoLockMinutesChanged());
  EXPECT_TRUE(SetAutoLockMinutes(&service, 3));
  EXPECT_EQ(3, GetAutoLockMinutes(&service));
  observer.WaitAndVerify();

  // Out of bound values cannot be set
  EXPECT_CALL(observer, AutoLockMinutesChanged()).Times(0);
  EXPECT_FALSE(SetAutoLockMinutes(&service, kAutoLockMinutesMin - 1));
  EXPECT_EQ(3, GetAutoLockMinutes(&service));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AutoLockMinutesChanged()).Times(0);
  EXPECT_FALSE(SetAutoLockMinutes(&service, kAutoLockMinutesMax + 1));
  EXPECT_EQ(3, GetAutoLockMinutes(&service));
  observer.WaitAndVerify();

  // Bound values can be set
  EXPECT_CALL(observer, AutoLockMinutesChanged());
  EXPECT_TRUE(SetAutoLockMinutes(&service, kAutoLockMinutesMin));
  EXPECT_EQ(kAutoLockMinutesMin, GetAutoLockMinutes(&service));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AutoLockMinutesChanged());
  EXPECT_TRUE(SetAutoLockMinutes(&service, kAutoLockMinutesMax));
  EXPECT_EQ(kAutoLockMinutesMax, GetAutoLockMinutes(&service));
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, SetAccountName_HardwareAccounts) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, "brave"));

  std::vector<mojom::HardwareWalletAccountPtr> new_accounts;
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0x111", "m/44'/60'/1'/0/0", "name 1", mojom::HardwareVendor::kLedger,
      "device1", mojom::KeyringId::kDefault));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0x264", "m/44'/461'/0'/0/0", "name 2", mojom::HardwareVendor::kLedger,
      "device1", mojom::KeyringId::kFilecoin));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0xEA0", "m/44'/60'/2'/0/0", "name 3", mojom::HardwareVendor::kLedger,
      "device2", mojom::KeyringId::kDefault));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0xFIL", "m/44'/461'/2'/0/0", "filecoin 1",
      mojom::HardwareVendor::kLedger, "device2", mojom::KeyringId::kFilecoin));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0x222", "m/44'/60'/3'/0/0", "name 4", mojom::HardwareVendor::kLedger,
      "device1", mojom::KeyringId::kDefault));
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0xFILTEST", "m/44'/1'/2'/0/0", "filecoin testnet 1",
      mojom::HardwareVendor::kLedger, "device2",
      mojom::KeyringId::kFilecoinTestnet));

  service.AddHardwareAccountsSync(std::move(new_accounts));

  SetAccountName(&service,
                 MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                               mojom::AccountKind::kHardware, "0x111"),
                 "name 1 changed");
  SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                    mojom::AccountKind::kHardware, "0xFIL"),
      "filecoin 1 changed");
  SetAccountName(
      &service,
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
                    mojom::AccountKind::kHardware, "0xFILTEST"),
      "filecoin testnet 1 changed");

  auto account_infos = GetAccountUtils(&service).AllEthAccounts();
  ASSERT_GE(account_infos.size(), 2u);
  EXPECT_FALSE(account_infos[1]->address.empty());
  EXPECT_EQ(account_infos[1]->name, "name 1 changed");

  account_infos = GetAccountUtils(&service).AllFilAccounts();
  ASSERT_GE(account_infos.size(), 2u);
  EXPECT_FALSE(account_infos[1]->address.empty());
  EXPECT_EQ(account_infos[1]->name, "filecoin 1 changed");

  account_infos = GetAccountUtils(&service).AllFilTestAccounts();
  ASSERT_GE(account_infos.size(), 1u);
  EXPECT_FALSE(account_infos[0]->address.empty());
  EXPECT_EQ(account_infos[0]->name, "filecoin testnet 1 changed");
}

TEST_F(KeyringServiceUnitTest, HiddenAccounts) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletAccountHidingFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  NiceMock<TestKeyringServiceObserver> observer(service);
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto first_account_id = GetAccountUtils(&service).EthAccountId(0);
  auto first_sol_account = GetAccountUtils(&service).EnsureSolAccount(0);
  ASSERT_TRUE(first_sol_account);
  auto first_sol_account_id = first_sol_account->account_id.Clone();
  EXPECT_CALL(observer, AccountsChanged());
  auto second_account = AddAccount(&service, mojom::CoinType::ETH,
                                   mojom::KeyringId::kDefault, "Account 2");
  ASSERT_TRUE(second_account);
  observer.WaitAndVerify();
  EXPECT_CALL(observer, AccountsChanged());
  auto second_sol_account =
      AddAccount(&service, mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                 "Solana Account 2");
  ASSERT_TRUE(second_sol_account);
  observer.WaitAndVerify();

  auto second_account_id = second_account->account_id.Clone();
  auto second_sol_account_id = second_sol_account->account_id.Clone();
  EXPECT_FALSE(service.CanHideAccount(*first_account_id));
  EXPECT_TRUE(service.CanHideAccount(*second_account_id));
  EXPECT_FALSE(service.CanHideAccount(*first_sol_account_id));
  EXPECT_TRUE(service.CanHideAccount(*second_sol_account_id));

  // Test case: The first account for default ETH keyring cannot be hidden.
  {
    auto hidden_accounts = GetHiddenAccounts(&service);
    EXPECT_TRUE(hidden_accounts.empty());

    EXPECT_CALL(observer, AccountsChanged()).Times(0);
    EXPECT_FALSE(AddHiddenAccount(&service, first_account_id.Clone()));
    observer.WaitAndVerify();

    hidden_accounts = GetHiddenAccounts(&service);
    EXPECT_TRUE(hidden_accounts.empty());
  }

  // Test case: The first account for non-default-ETH keyrings cannot be hidden.
  {
    EXPECT_CALL(observer, AccountsChanged()).Times(0);
    EXPECT_FALSE(AddHiddenAccount(&service, first_sol_account_id.Clone()));
    observer.WaitAndVerify();

    EXPECT_TRUE(GetHiddenAccounts(&service).empty());
  }

  // Test case: Hide a non-first derived account.
  {
    EXPECT_CALL(observer, AccountsChanged());
    EXPECT_TRUE(AddHiddenAccount(&service, second_account_id.Clone()));
    observer.WaitAndVerify();

    const auto hidden_accounts = GetHiddenAccounts(&service);
    EXPECT_THAT(hidden_accounts, ElementsAre(second_account_id->unique_key));
    EXPECT_FALSE(std::ranges::any_of(
        service.GetAllAccountsSync()->accounts, [&](const auto& account_info) {
          return account_info->account_id->unique_key ==
                 second_account_id->unique_key;
        }));
  }

  // Test case: Duplicate hide request is a no-op.
  {
    EXPECT_CALL(observer, AccountsChanged()).Times(0);
    EXPECT_TRUE(AddHiddenAccount(&service, second_account_id.Clone()));
    observer.WaitAndVerify();
    EXPECT_THAT(GetHiddenAccounts(&service),
                ElementsAre(second_account_id->unique_key));
  }

  // Test case: Imported account cannot be hidden.
  {
    EXPECT_CALL(observer, AccountsChanged());
    auto imported_account = ImportEthereumAccount(
        &service, "Imported account",
        GenerateEthImportPayload("7d7dc5f71eb29dc58f8b07c4f962d01d12ca6a8f95fdb"
                                 "0720fbc72d4c6f6cdd7"));
    ASSERT_TRUE(imported_account);
    observer.WaitAndVerify();

    EXPECT_CALL(observer, AccountsChanged()).Times(0);
    EXPECT_FALSE(
        AddHiddenAccount(&service, imported_account->account_id.Clone()));
    EXPECT_FALSE(service.CanHideAccount(*imported_account->account_id));
    observer.WaitAndVerify();
  }

  // Test case: Hardware account cannot be hidden.
  {
    std::vector<mojom::HardwareWalletAccountPtr> new_accounts;
    new_accounts.push_back(mojom::HardwareWalletAccount::New(
        "0x111", "m/44'/60'/1'/0/0", "Ledger 1", mojom::HardwareVendor::kLedger,
        "device1", mojom::KeyringId::kDefault));
    EXPECT_CALL(observer, AccountsChanged());
    auto hardware_accounts =
        service.AddHardwareAccountsSync(std::move(new_accounts));
    ASSERT_EQ(hardware_accounts.size(), 1u);
    observer.WaitAndVerify();

    EXPECT_CALL(observer, AccountsChanged()).Times(0);
    EXPECT_FALSE(
        AddHiddenAccount(&service, hardware_accounts[0]->account_id.Clone()));
    EXPECT_FALSE(service.CanHideAccount(*hardware_accounts[0]->account_id));
    observer.WaitAndVerify();
  }

  // Test case: Unknown account cannot be hidden.
  {
    auto unknown_account_id = GetAccountUtils(&service).EthUnkownAccountId();
    EXPECT_FALSE(service.CanHideAccount(*unknown_account_id));
    EXPECT_CALL(observer, AccountsChanged()).Times(0);
    EXPECT_FALSE(AddHiddenAccount(&service, std::move(unknown_account_id)));
    observer.WaitAndVerify();
  }

  // Test case: Unhide a previously hidden account.
  {
    EXPECT_CALL(observer, AccountsChanged());
    std::vector<mojom::AccountIdPtr> account_ids_to_restore;
    account_ids_to_restore.push_back(second_account_id.Clone());
    EXPECT_TRUE(
        RemoveHiddenAccounts(&service, std::move(account_ids_to_restore)));
    observer.WaitAndVerify();
    EXPECT_TRUE(GetHiddenAccounts(&service).empty());
    EXPECT_TRUE(std::ranges::any_of(
        service.GetAllAccountsSync()->accounts, [&](const auto& account_info) {
          return account_info->account_id->unique_key ==
                 second_account_id->unique_key;
        }));
  }

  // Test case: Unhide absent account still succeeds without notifying
  // observers.
  {
    EXPECT_CALL(observer, AccountsChanged()).Times(0);
    std::vector<mojom::AccountIdPtr> account_ids_to_restore;
    account_ids_to_restore.push_back(second_account_id.Clone());
    EXPECT_TRUE(
        RemoveHiddenAccounts(&service, std::move(account_ids_to_restore)));
    observer.WaitAndVerify();
    EXPECT_TRUE(GetHiddenAccounts(&service).empty());
  }

  // Test case: Hide several accounts and restore them in one request.
  {
    EXPECT_CALL(observer, AccountsChanged());
    EXPECT_TRUE(AddHiddenAccount(&service, second_account_id.Clone()));
    observer.WaitAndVerify();

    EXPECT_CALL(observer, AccountsChanged());
    EXPECT_TRUE(AddHiddenAccount(&service, second_sol_account_id.Clone()));
    observer.WaitAndVerify();

    const auto hidden_accounts = GetHiddenAccounts(&service);
    EXPECT_EQ(hidden_accounts.size(), 2u);
    EXPECT_TRUE(
        std::ranges::any_of(hidden_accounts, [&](const auto& unique_key) {
          return unique_key == second_account_id->unique_key;
        }));
    EXPECT_TRUE(
        std::ranges::any_of(hidden_accounts, [&](const auto& unique_key) {
          return unique_key == second_sol_account_id->unique_key;
        }));

    std::vector<mojom::AccountIdPtr> account_ids_to_restore;
    account_ids_to_restore.push_back(second_account_id.Clone());
    account_ids_to_restore.push_back(second_sol_account_id.Clone());
    EXPECT_CALL(observer, AccountsChanged());
    EXPECT_TRUE(
        RemoveHiddenAccounts(&service, std::move(account_ids_to_restore)));
    observer.WaitAndVerify();
    EXPECT_TRUE(GetHiddenAccounts(&service).empty());
  }
}

TEST_F(KeyringServiceUnitTest, AddHiddenAccountResetsAccountPermissions) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletAccountHidingFeature};
  testing::StrictMock<MockBraveWalletServiceDelegate> delegate;
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  service.SetDelegate(&delegate);
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto account = AddAccount(&service, mojom::CoinType::ETH,
                            mojom::KeyringId::kDefault, "Account 2");
  ASSERT_TRUE(account);

  EXPECT_CALL(delegate,
              ResetPermissionsForAccount(Eq(ByRef(account->account_id))));
  EXPECT_TRUE(AddHiddenAccount(&service, account->account_id.Clone()));
}

TEST_F(KeyringServiceUnitTest, RemoveImportedAccountResetsAccountPermissions) {
  testing::StrictMock<MockBraveWalletServiceDelegate> delegate;
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  service.SetDelegate(&delegate);
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto account = ImportEthereumAccount(
      &service, "Imported account",
      GenerateEthImportPayload("7d7dc5f71eb29dc58f8b07c4f962d01d12ca6a8f95fdb"
                               "0720fbc72d4c6f6cdd7"));
  ASSERT_TRUE(account);

  EXPECT_CALL(delegate,
              ResetPermissionsForAccount(Eq(ByRef(account->account_id))));
  EXPECT_TRUE(RemoveAccount(&service, account->account_id, kPasswordBrave));
}

TEST_F(KeyringServiceUnitTest, RemoveHardwareAccountResetsAccountPermissions) {
  testing::StrictMock<MockBraveWalletServiceDelegate> delegate;
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  service.SetDelegate(&delegate);
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  std::vector<mojom::HardwareWalletAccountPtr> new_accounts;
  new_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0x111", "m/44'/60'/1'/0/0", "Ledger 1", mojom::HardwareVendor::kLedger,
      "device1", mojom::KeyringId::kDefault));
  auto accounts = service.AddHardwareAccountsSync(std::move(new_accounts));
  ASSERT_EQ(accounts.size(), 1u);

  EXPECT_CALL(delegate,
              ResetPermissionsForAccount(Eq(ByRef(accounts[0]->account_id))));
  EXPECT_TRUE(RemoveAccount(&service, accounts[0]->account_id, ""));
}

TEST_F(KeyringServiceUnitTest, HiddenAccountsFeatureDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndDisableFeature(
      features::kBraveWalletAccountHidingFeature);
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto account = AddAccount(&service, mojom::CoinType::ETH,
                            mojom::KeyringId::kDefault, "Account 2");
  ASSERT_TRUE(account);

  EXPECT_FALSE(service.CanHideAccount(*account->account_id));
  EXPECT_FALSE(AddHiddenAccount(&service, account->account_id.Clone()));
  EXPECT_TRUE(GetHiddenAccounts(&service).empty());

  std::vector<mojom::AccountIdPtr> account_ids_to_restore;
  account_ids_to_restore.push_back(account->account_id.Clone());
  EXPECT_FALSE(
      RemoveHiddenAccounts(&service, std::move(account_ids_to_restore)));
}

TEST_F(KeyringServiceUnitTest, HiddenAccounts_AccountSelection) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletAccountHidingFeature, {}},
       {features::kBraveWalletCardanoFeature, {}},
       {features::kBraveWalletPolkadotFeature,
        {{"polkadot_dapp_support", "true"}}}},
      {});

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto first_account_id = GetAccountUtils(&service).EthAccountId(0);
  auto first_sol_account = GetAccountUtils(&service).EnsureSolAccount(0);
  ASSERT_TRUE(first_sol_account);
  auto first_sol_account_id = first_sol_account->account_id.Clone();
  auto first_ada_account = GetAccountUtils(&service).EnsureAdaAccount(0);
  ASSERT_TRUE(first_ada_account);
  auto first_ada_account_id = first_ada_account->account_id.Clone();
  auto second_sol_account =
      AddAccount(&service, mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                 "Solana Account 2");
  ASSERT_TRUE(second_sol_account);
  auto second_sol_account_id = second_sol_account->account_id.Clone();
  auto second_ada_account =
      AddAccount(&service, mojom::CoinType::ADA,
                 mojom::KeyringId::kCardanoMainnet, "Cardano Account 2");
  ASSERT_TRUE(second_ada_account);
  auto second_ada_account_id = second_ada_account->account_id.Clone();
  auto first_dot_account = GetAccountUtils(&service).EnsureDotAccount(0);
  ASSERT_TRUE(first_dot_account);
  auto first_dot_account_id = first_dot_account->account_id.Clone();
  auto second_dot_account =
      AddAccount(&service, mojom::CoinType::DOT,
                 mojom::KeyringId::kPolkadotMainnet, "Polkadot Account 2");
  ASSERT_TRUE(second_dot_account);
  auto second_dot_account_id = second_dot_account->account_id.Clone();

  auto second_account = AddAccount(&service, mojom::CoinType::ETH,
                                   mojom::KeyringId::kDefault, "Account 2");
  ASSERT_TRUE(second_account);
  auto second_account_id = second_account->account_id.Clone();

  // Test case: Selected ADA dapp account falls back to first visible account.
  {
    NiceMock<TestKeyringServiceObserver> observer(service);

    ASSERT_TRUE(service.GetSelectedCardanoDappAccount());
    EXPECT_EQ(second_ada_account_id->unique_key,
              service.GetSelectedCardanoDappAccount()->account_id->unique_key);

    EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
    EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::ETH, _))
        .Times(0);
    EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::SOL, _))
        .Times(0);
    EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::DOT, _))
        .Times(0);
    EXPECT_CALL(observer,
                SelectedDappAccountChanged(mojom::CoinType::ADA,
                                           Eq(std::ref(first_ada_account))));
    EXPECT_CALL(observer, AccountsChanged());
    EXPECT_TRUE(AddHiddenAccount(&service, second_ada_account_id.Clone()));
    observer.WaitAndVerify();

    ASSERT_TRUE(service.GetSelectedCardanoDappAccount());
    EXPECT_EQ(first_ada_account_id->unique_key,
              service.GetSelectedCardanoDappAccount()->account_id->unique_key);

    // Hiding an ADA account must not disturb the DOT selection.
    ASSERT_TRUE(service.GetSelectedPolkadotDappAccount());
    EXPECT_EQ(second_dot_account_id->unique_key,
              service.GetSelectedPolkadotDappAccount()->account_id->unique_key);
  }

  // Test case: Selected DOT dapp account falls back to first visible account.
  {
    NiceMock<TestKeyringServiceObserver> observer(service);

    ASSERT_TRUE(service.GetSelectedPolkadotDappAccount());
    EXPECT_EQ(second_dot_account_id->unique_key,
              service.GetSelectedPolkadotDappAccount()->account_id->unique_key);

    EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
    EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::ETH, _))
        .Times(0);
    EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::SOL, _))
        .Times(0);
    EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::ADA, _))
        .Times(0);
    EXPECT_CALL(observer,
                SelectedDappAccountChanged(mojom::CoinType::DOT,
                                           Eq(std::ref(first_dot_account))));
    EXPECT_CALL(observer, AccountsChanged());
    EXPECT_TRUE(AddHiddenAccount(&service, second_dot_account_id.Clone()));
    observer.WaitAndVerify();

    ASSERT_TRUE(service.GetSelectedPolkadotDappAccount());
    EXPECT_EQ(first_dot_account_id->unique_key,
              service.GetSelectedPolkadotDappAccount()->account_id->unique_key);

    // Hiding a DOT account must not disturb the ADA selection.
    ASSERT_TRUE(service.GetSelectedCardanoDappAccount());
    EXPECT_EQ(first_ada_account_id->unique_key,
              service.GetSelectedCardanoDappAccount()->account_id->unique_key);
  }

  // Test case: Selected SOL dapp account falls back to first visible account.
  {
    NiceMock<TestKeyringServiceObserver> observer(service);

    ASSERT_TRUE(service.GetSelectedSolanaDappAccount());
    EXPECT_EQ(second_sol_account_id->unique_key,
              service.GetSelectedSolanaDappAccount()->account_id->unique_key);

    EXPECT_CALL(observer, SelectedWalletAccountChanged(_)).Times(0);
    EXPECT_CALL(observer, SelectedDappAccountChanged(mojom::CoinType::ETH, _))
        .Times(0);
    EXPECT_CALL(observer,
                SelectedDappAccountChanged(mojom::CoinType::SOL,
                                           Eq(std::ref(first_sol_account))));
    EXPECT_CALL(observer, AccountsChanged());
    EXPECT_TRUE(AddHiddenAccount(&service, second_sol_account_id.Clone()));
    observer.WaitAndVerify();

    ASSERT_TRUE(service.GetSelectedSolanaDappAccount());
    EXPECT_EQ(first_sol_account_id->unique_key,
              service.GetSelectedSolanaDappAccount()->account_id->unique_key);
  }

  // Test case: Selected wallet account is switched when it becomes hidden.
  {
    NiceMock<TestKeyringServiceObserver> observer(service);

    ASSERT_TRUE(SetSelectedAccount(&service, second_account_id.Clone()));
    ASSERT_TRUE(service.GetSelectedWalletAccount());
    EXPECT_EQ(second_account_id->unique_key,
              service.GetSelectedWalletAccount()->account_id->unique_key);

    EXPECT_CALL(observer, AccountsChanged());
    EXPECT_TRUE(AddHiddenAccount(&service, second_account_id.Clone()));
    observer.WaitAndVerify();

    ASSERT_TRUE(service.GetSelectedWalletAccount());
    EXPECT_EQ(first_account_id->unique_key,
              service.GetSelectedWalletAccount()->account_id->unique_key);
    ASSERT_TRUE(service.GetSelectedEthereumDappAccount());
    EXPECT_EQ(first_account_id->unique_key,
              service.GetSelectedEthereumDappAccount()->account_id->unique_key);
  }
}

TEST_F(KeyringServiceUnitTest, SetDefaultKeyringHardwareAccountName) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, "brave"));

  const struct {
    const char* address;
    const char* derivation_path;
    const char* name;
    mojom::HardwareVendor vendor;
    const char* device_id;
    const mojom::KeyringId keyring_id;
    mojom::CoinType coin;
  } hardware_accounts[] = {
      {"0x111", "m/44'/60'/1'/0/0", "name 1", mojom::HardwareVendor::kLedger,
       "device1", mojom::KeyringId::kDefault, mojom::CoinType::ETH},
      {"0x264", "m/44'/60'/2'/0/0", "name 2", mojom::HardwareVendor::kLedger,
       "device1", mojom::KeyringId::kDefault, mojom::CoinType::ETH},
      {"0xEA0", "m/44'/60'/3'/0/0", "name 3", mojom::HardwareVendor::kLedger,
       "device2", mojom::KeyringId::kDefault, mojom::CoinType::ETH}};

  std::vector<mojom::HardwareWalletAccountPtr> new_accounts;
  for (const auto& it : hardware_accounts) {
    new_accounts.push_back(mojom::HardwareWalletAccount::New(
        it.address, it.derivation_path, it.name, it.vendor, it.device_id,
        it.keyring_id));
  }

  const std::string kUpdatedName = "Updated ledger account 2";

  // Fail when no hardware accounts.
  EXPECT_FALSE(SetAccountName(
      &service,
      MakeAccountId(hardware_accounts[1].coin, hardware_accounts[1].keyring_id,
                    mojom::AccountKind::kHardware,
                    hardware_accounts[1].address),
      kUpdatedName));

  service.AddHardwareAccountsSync(std::move(new_accounts));

  // Empty address should fail.
  EXPECT_FALSE(SetAccountName(
      &service,
      MakeAccountId(hardware_accounts[1].coin, hardware_accounts[1].keyring_id,
                    mojom::AccountKind::kHardware, ""),
      kUpdatedName));

  // Empty name should fail.
  EXPECT_FALSE(SetAccountName(
      &service,
      MakeAccountId(hardware_accounts[1].coin, hardware_accounts[1].keyring_id,
                    mojom::AccountKind::kHardware,
                    hardware_accounts[1].address),
      ""));

  NiceMock<TestKeyringServiceObserver> observer(service);

  // Update second hardware account's name.
  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(SetAccountName(
      &service,
      MakeAccountId(hardware_accounts[1].coin, hardware_accounts[1].keyring_id,
                    mojom::AccountKind::kHardware,
                    hardware_accounts[1].address),
      kUpdatedName));
  observer.WaitAndVerify();

  // Only second hardware account's name is updated.
  auto account_infos = GetAccountUtils(&service).AllEthAccounts();

  ASSERT_EQ(account_infos.size(), 4u);
  EXPECT_FALSE(account_infos[0]->address.empty());
  EXPECT_EQ(account_infos[0]->name, "Account 1");
  EXPECT_FALSE(account_infos[0]->hardware);
  EXPECT_EQ(account_infos[1]->address, hardware_accounts[0].address);
  EXPECT_EQ(account_infos[1]->name, hardware_accounts[0].name);
  EXPECT_TRUE(account_infos[1]->hardware);
  EXPECT_EQ(account_infos[2]->address, hardware_accounts[1].address);
  EXPECT_EQ(account_infos[2]->name, kUpdatedName);
  EXPECT_TRUE(account_infos[2]->hardware);
  EXPECT_EQ(account_infos[3]->address, hardware_accounts[2].address);
  EXPECT_EQ(account_infos[3]->name, hardware_accounts[2].name);
  EXPECT_TRUE(account_infos[3]->hardware);
}

TEST_F(KeyringServiceUnitTest, IsStrongPassword) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  // Strong password that meets the length requirement passes
  EXPECT_TRUE(IsStrongPassword(&service, "LDKH66BJbLsHQPEAK@4_zak*"));
  // Character requirement can be lowercase
  EXPECT_TRUE(IsStrongPassword(&service, "663@4_*a"));
  // Character requirement can be uppercase
  EXPECT_TRUE(IsStrongPassword(&service, "663@4_*A"));
  // Character requirement can be all numbers
  EXPECT_TRUE(IsStrongPassword(&service, "663456456546546"));
  // Character requirement can be all letters
  EXPECT_TRUE(IsStrongPassword(&service, "qwertyuiop"));
  // Space is ok for non alphanumeric requirement
  EXPECT_TRUE(IsStrongPassword(&service, "LDKH66BJbLsH QPEAK4zak"));
  // Password length less than 8 characters should fail
  EXPECT_FALSE(IsStrongPassword(&service, "a7_&YF"));
  // Empty password is not accepted
  EXPECT_FALSE(IsStrongPassword(&service, ""));
}

TEST_F(KeyringServiceUnitTest, GetChecksumEthAddress) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  EXPECT_EQ(GetChecksumEthAddress(&service,
                                  "0x0D8775F648430679A709E98D2B0CB6250D2887EF"),
            "0x0D8775F648430679A709E98d2b0Cb6250d2887EF");

  EXPECT_EQ(GetChecksumEthAddress(&service,
                                  "0x0d8775f648430679a709e98d2b0cb6250d2887ef"),
            "0x0D8775F648430679A709E98d2b0Cb6250d2887EF");

  EXPECT_EQ(GetChecksumEthAddress(&service,
                                  "0x0D8775F648430679A709E98d2b0Cb6250d2887EF"),
            "0x0D8775F648430679A709E98d2b0Cb6250d2887EF");

  EXPECT_EQ(GetChecksumEthAddress(&service,
                                  "0x0000000000000000000000000000000000000000"),
            "0x0000000000000000000000000000000000000000");

  // Invalid input
  EXPECT_FALSE(GetChecksumEthAddress(&service, ""));
  EXPECT_FALSE(GetChecksumEthAddress(&service, "0"));
  EXPECT_FALSE(GetChecksumEthAddress(&service, "0x"));
  EXPECT_FALSE(GetChecksumEthAddress(&service, "hello"));
}

TEST_F(KeyringServiceUnitTest, SignTransactionByFilecoinKeyring) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  SetNetwork(mojom::kFilecoinTestnet, mojom::CoinType::FIL);

  auto transaction = FilTransaction::FromTxData(
      false,
      mojom::FilTxData::New("1", "2", "3", "4", "5",
                            "t1h5tg3bhp5r56uzgjae2373znti6ygq4agkx4hzq", "6"));
  ASSERT_TRUE(transaction);

  auto yet_unknown_account =
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
                    mojom::AccountKind::kImported,
                    "t1h4n7rphclbmwyjcp6jrdiwlfcuwbroxy3jvg33q");
  ASSERT_FALSE(service.SignTransactionByFilecoinKeyring(yet_unknown_account,
                                                        transaction.value()));

  ASSERT_TRUE(CreateWallet(&service, "brave"));

  auto imported_account = ImportFilecoinAccount(
      &service, "Imported Filecoin account 1",
      // t1h4n7rphclbmwyjcp6jrdiwlfcuwbroxy3jvg33q
      "7b2254797065223a22736563703235366b31222c22507269766174654b6579223a2257"
      "6b4545645a45794235364b5168512b453338786a7663464c2b545a4842464e732b696a"
      "58533535794b383d227d",
      mojom::kFilecoinTestnet);
  ASSERT_TRUE(imported_account);
  EXPECT_EQ(imported_account->address,
            "t1h4n7rphclbmwyjcp6jrdiwlfcuwbroxy3jvg33q");

  auto result = service.SignTransactionByFilecoinKeyring(
      imported_account->account_id, transaction.value());
  ASSERT_TRUE(result);
  std::string expected_result =
      R"({
      "Message": {
        "From": "t1h4n7rphclbmwyjcp6jrdiwlfcuwbroxy3jvg33q",
        "GasFeeCap": "3",
        "GasLimit": 4,
        "GasPremium": "2",
        "Method": 0,
        "Nonce": 1,
        "Params": "",
        "To": "t1h5tg3bhp5r56uzgjae2373znti6ygq4agkx4hzq",
        "Value": "6",
        "Version": 0
      },
      "Signature": {
        "Data": "nbzCnsLhMGfRUmjiGP4y6Y+PxpXpGgPEPEujf8filC0tbyN8ntEril1x7cCZWpWyDUFM/VhEWaaCPgHlOQkh1AA=",
        "Type": 1
      }
    })";
  EXPECT_EQ(ParseJsonDict(*result), ParseJsonDict(expected_result));
}

TEST_F(KeyringServiceUnitTest, AddFilecoinAccounts) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  {
    ASSERT_TRUE(CreateWallet(&service, "brave"));
    ASSERT_TRUE(AddAccount(&service, mojom::CoinType::FIL,
                           mojom::KeyringId::kFilecoinTestnet, "FIL account1"));
    service.Reset();
  }

  ASSERT_TRUE(CreateWallet(&service, "brave"));

  ASSERT_TRUE(ImportEthereumAccount(
      &service, "Imported account1",
      "d118a12a1e3b595d7d9e5599370df4ddc58d246a3ae4a795597e50eb6a32afb5"));

  ASSERT_TRUE(AddAccount(&service, mojom::CoinType::FIL,
                         mojom::KeyringId::kFilecoin, "FIL account1"));
  ASSERT_TRUE(AddAccount(&service, mojom::CoinType::FIL,
                         mojom::KeyringId::kFilecoinTestnet,
                         "FIL testnet account 1"));
  ASSERT_TRUE(AddAccount(&service, mojom::CoinType::FIL,
                         mojom::KeyringId::kFilecoinTestnet,
                         "FIL testnet account 2"));

  // Lock and unlock won't fired created event again
  service.Lock();
  EXPECT_TRUE(Unlock(&service, "brave"));

  // FIL keyring already exists
  auto last_added_account =
      AddAccount(&service, mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                 "FIL account2");
  ASSERT_TRUE(last_added_account);

  auto account_infos = GetAccountUtils(&service).AllFilAccounts();
  ASSERT_EQ(account_infos.size(), 2u);
  EXPECT_EQ(account_infos[0]->name, "FIL account1");
  EXPECT_EQ(account_infos[0]->account_id->kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(account_infos[1]->name, "FIL account2");
  EXPECT_EQ(account_infos[1]->account_id->kind, mojom::AccountKind::kDerived);

  account_infos = GetAccountUtils(&service).AllFilTestAccounts();
  ASSERT_EQ(account_infos.size(), 2u);
  EXPECT_EQ(account_infos[0]->name, "FIL testnet account 1");
  EXPECT_EQ(account_infos[0]->account_id->kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(account_infos[1]->name, "FIL testnet account 2");
  EXPECT_EQ(account_infos[1]->account_id->kind, mojom::AccountKind::kDerived);

  EXPECT_EQ(last_added_account, service.GetSelectedWalletAccount());
}

TEST_F(KeyringServiceUnitTest, ImportFilecoinAccounts) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, "brave"));

  const std::vector<ImportData> imported_testnet_accounts = {
      {mojom::kFilecoinTestnet, "Imported Filecoin account 1",
       "7b2254797065223a22736563703235366b31222c2250726976"
       "6174654b6579223a22576b4"
       "545645a45794235364b5168512b453338786a7663464c2b545"
       "a4842464e732b696a585335"
       "35794b383d227d",
       "t1h4n7rphclbmwyjcp6jrdiwlfcuwbroxy3jvg33q",
       "WkEEdZEyB56KQhQ+E38xjvcFL+TZHBFNs+ijXS55yK8="},
      {mojom::kFilecoinTestnet, "Imported Filecoin account 2",
       "7b2254797065223a22736563703235366b31222c2250726976"
       "6174654b6579223a22774d5"
       "267766730734d6a764657356e32515472705a5658414c596a7"
       "44d7036725156714d52535a"
       "6a482f513d227d",
       "t1par4kjqybnejlyuvpa3rodmluidq34ba6muafda",
       "wMRgvg0sMjvFW5n2QTrpZVXALYjtMp6rQVqMRSZjH/Q="},
      {mojom::kFilecoinTestnet, "Imported Filecoin account 3",
       "7b2254797065223a22736563703235366b31222c2250726976"
       "6174654b6579223a22774e5"
       "3667774514d2f466b665334423334496a475750343553546b2"
       "f737434304c724379433955"
       "6a7761773d227d",
       "t1zvggbhs5sxyeifzcrmik5oljbley7lvo57ovusy",
       "wNSfwtQM/FkfS4B34IjGWP45STk/st40LrCyC9Ujwaw="},
      {mojom::kFilecoinTestnet, "Imported Filecoin account 4",
       "7b2254797065223a22626c73222c22507269766174654b6579"
       "223a2270536e7752332f385"
       "5616b53516f777858742b345a75393257586d424d526e74716"
       "d6448696136724853453d22"
       "7d",
       "t3wwtato54ee5aod7j5uv2n75jpyn4hpwx3f2kx5cijtoxgyti"
       "ul2dczrak3ghlbt5zjnj574"
       "y3snhcb5bthva",
       "pSnwR3/8UakSQowxXt+4Zu92WXmBMRntqmdHia6rHSE="}};

  const std::vector<ImportData> imported_mainnet_accounts = {
      {mojom::kFilecoinMainnet, "Imported Filecoin account 5",
       "7b2254797065223a22736563703235366b31222c22507269766174654b6579223a226"
       "359766b546f6d473050774357774d39675844757a737a"
       "684657725332427a33576264306f5574636d38593d227d",
       "f1iqwoqxlb4m57crfxl3kbzcehfuvkq7q4ak3mlla",
       "cYvkTomG0PwCWwM9gXDuzszhFWrS2Bz3Wbd0oUtcm8Y="},
      {mojom::kFilecoinMainnet, "Imported Filecoin account 6",
       "7b2254797065223a22736563703235366b31222c22507269766174"
       "654b6579223a224c6c5a75546d4d4a46674b4e6b774756575a564a7"
       "9704d514d782f52614d7063445775426b53326c746f413d227d",
       "f1spw7nkvh5bb7th2g7n2w4p7fmh5ukje2kazf4wa",
       "LlZuTmMJFgKNkwGVWZVJypMQMx/RaMpcDWuBkS2ltoA="}};
  NiceMock<TestKeyringServiceObserver> observer(service);

  ImportFilecoinAccounts(&service, &observer, imported_testnet_accounts,
                         mojom::KeyringId::kFilecoinTestnet);
  ImportFilecoinAccounts(&service, &observer, imported_mainnet_accounts,
                         mojom::KeyringId::kFilecoin);

  auto* filecoin_testnet_keyring =
      service.GetKeyring<FilecoinKeyring>(mojom::KeyringId::kFilecoinTestnet);
  ASSERT_TRUE(filecoin_testnet_keyring);
  EXPECT_EQ(filecoin_testnet_keyring->GetImportedAccountsForTesting().size(),
            imported_testnet_accounts.size());

  // Remove testnet account
  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
                    mojom::AccountKind::kImported,
                    imported_testnet_accounts[1].address),
      kPasswordBrave));
  observer.WaitAndVerify();

  // Remove mainnet account
  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                    mojom::AccountKind::kImported,
                    imported_mainnet_accounts[1].address),
      kPasswordBrave));
  observer.WaitAndVerify();

  EXPECT_EQ(filecoin_testnet_keyring->GetImportedAccountsForTesting().size(),
            imported_testnet_accounts.size() - 1);
  // remove invalid address
  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  EXPECT_FALSE(RemoveAccount(
      &service,
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin,
                    mojom::AccountKind::kImported, "0xxxxxxxxxx0"),
      kPasswordBrave));
  observer.WaitAndVerify();

  auto account_infos = GetAccountUtils(&service).AllFilTestAccounts();
  ASSERT_EQ(account_infos.size(), imported_testnet_accounts.size() - 1);
  EXPECT_EQ(account_infos[0]->address, imported_testnet_accounts[0].address);
  EXPECT_EQ(account_infos[0]->name, imported_testnet_accounts[0].name);
  EXPECT_EQ(account_infos[0]->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(account_infos[1]->address, imported_testnet_accounts[2].address);
  EXPECT_EQ(account_infos[1]->name, imported_testnet_accounts[2].name);
  EXPECT_EQ(account_infos[1]->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(account_infos[2]->address, imported_testnet_accounts[3].address);
  EXPECT_EQ(account_infos[2]->name, imported_testnet_accounts[3].name);
  EXPECT_EQ(account_infos[2]->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(filecoin_testnet_keyring->GetImportedAccountsForTesting().size(),
            imported_testnet_accounts.size() - 1);
  service.Lock();
  // cannot get private key when locked
  auto private_key = EncodePrivateKeyForExport(
      &service,
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
                    mojom::AccountKind::kImported,
                    imported_testnet_accounts[0].address));
  EXPECT_FALSE(private_key);

  EXPECT_TRUE(Unlock(&service, "brave"));

  account_infos = GetAccountUtils(&service).AllFilTestAccounts();
  // Imported accounts should be restored
  ASSERT_EQ(account_infos.size(), imported_testnet_accounts.size() - 1);
  EXPECT_EQ(account_infos[0]->address, imported_testnet_accounts[0].address);
  EXPECT_EQ(account_infos[0]->name, imported_testnet_accounts[0].name);
  EXPECT_EQ(account_infos[0]->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(account_infos[1]->address, imported_testnet_accounts[2].address);
  EXPECT_EQ(account_infos[1]->name, imported_testnet_accounts[2].name);
  EXPECT_EQ(account_infos[1]->account_id->kind, mojom::AccountKind::kImported);

  account_infos = GetAccountUtils(&service).AllFilAccounts();
  ASSERT_EQ(account_infos.size(), imported_mainnet_accounts.size() - 1);
  EXPECT_EQ(account_infos[0]->address, imported_mainnet_accounts[0].address);
  EXPECT_EQ(account_infos[0]->name, imported_mainnet_accounts[0].name);
  EXPECT_EQ(account_infos[0]->account_id->kind, mojom::AccountKind::kImported);

  EXPECT_EQ(
      service.GetKeyring<FilecoinKeyring>(mojom::KeyringId::kFilecoinTestnet)
          ->GetImportedAccountsForTesting()
          .size(),
      imported_testnet_accounts.size() - 1);
  auto payload = EncodePrivateKeyForExport(
      &service,
      MakeAccountId(mojom::CoinType::FIL, mojom::KeyringId::kFilecoinTestnet,
                    mojom::AccountKind::kImported,
                    imported_testnet_accounts[0].address));
  ASSERT_TRUE(payload);
  EXPECT_EQ(imported_testnet_accounts[0].import_payload, *payload);

  auto* default_keyring =
      service.GetKeyring<EthereumKeyring>(mojom::KeyringId::kDefault);
  ASSERT_TRUE(default_keyring);
  // Imported accounts should also be restored in filecoin keyring
  EXPECT_EQ(default_keyring->GetImportedAccountsForTesting().size(), 0u);
  EXPECT_EQ(
      service.GetKeyring<FilecoinKeyring>(mojom::KeyringId::kFilecoinTestnet)
          ->GetImportedAccountsForTesting()
          .size(),
      imported_testnet_accounts.size() - 1);
}

TEST_F(KeyringServiceUnitTest, ImportBitcoinAccount) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, "brave"));
  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, AccountsAdded(_)).Times(0);

  EXPECT_FALSE(service.ImportBitcoinAccountSync("", kBtcMainnetImportAccount0,
                                                mojom::kBitcoinMainnet));
  EXPECT_FALSE(service.ImportBitcoinAccountSync(
      "Btc import", kBtcMainnetImportAccount0, mojom::kMainnetChainId));
  EXPECT_FALSE(service.ImportBitcoinAccountSync(
      "Btc import", kBtcMainnetImportAccount0, mojom::kBitcoinTestnet));
  EXPECT_FALSE(service.ImportBitcoinAccountSync(
      "Btc import", kBtcTestnetImportAccount0, mojom::kBitcoinMainnet));
  observer.WaitAndVerify();

  EXPECT_EQ(0u, GetAccountUtils(&service).AllBtcAccounts().size());
  EXPECT_EQ(0u, GetAccountUtils(&service).AllBtcTestAccounts().size());

  EXPECT_CALL(observer, AccountsAdded(_)).Times(3);
  auto acc1 = service.ImportBitcoinAccountSync(
      "Btc import 1", kBtcMainnetImportAccount0, mojom::kBitcoinMainnet);
  auto acc2 = service.ImportBitcoinAccountSync(
      "Btc import 2", kBtcMainnetImportAccount1, mojom::kBitcoinMainnet);
  auto acc3 = service.ImportBitcoinAccountSync(
      "Btc import 3", kBtcTestnetImportAccount0, mojom::kBitcoinTestnet);
  ASSERT_TRUE(acc1);
  ASSERT_TRUE(acc2);
  ASSERT_TRUE(acc3);
  observer.WaitAndVerify();

  ASSERT_EQ(2u, GetAccountUtils(&service).AllBtcAccounts().size());
  ASSERT_EQ(1u, GetAccountUtils(&service).AllBtcTestAccounts().size());

  EXPECT_EQ(GetAccountUtils(&service).AllBtcAccounts()[0], acc1);
  EXPECT_EQ(GetAccountUtils(&service).AllBtcAccounts()[1], acc2);
  EXPECT_EQ(GetAccountUtils(&service).AllBtcTestAccounts()[0], acc3);

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(&service, acc1->account_id, kPasswordBrave));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(&service, acc2->account_id, kPasswordBrave));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(&service, acc3->account_id, kPasswordBrave));
  observer.WaitAndVerify();

  EXPECT_EQ(0u, GetAccountUtils(&service).AllBtcAccounts().size());
  EXPECT_EQ(0u, GetAccountUtils(&service).AllBtcTestAccounts().size());
}

TEST_F(KeyringServiceUnitTest, ImportPolkadotAccountTestnet_Error) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, kPasswordBrave));

  EXPECT_FALSE(service.ImportPolkadotAccountSync("", "{}", kPasswordBrave,
                                                 mojom::kPolkadotMainnet));
  EXPECT_FALSE(service.ImportPolkadotAccountSync("Import", "", kPasswordBrave,
                                                 mojom::kPolkadotMainnet));
  EXPECT_FALSE(service.ImportPolkadotAccountSync("Import", "{}", "",
                                                 mojom::kPolkadotMainnet));
  EXPECT_FALSE(service.ImportPolkadotAccountSync("Import", "{}", kPasswordBrave,
                                                 mojom::kMainnetChainId));
}

TEST_F(KeyringServiceUnitTest, ImportPolkadotAccount_NonRelayNetwork) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, kPasswordBrave));

  auto hd_account =
      AddAccount(&service, mojom::CoinType::DOT,
                 mojom::KeyringId::kPolkadotMainnet, "Polkadot HD Account");
  ASSERT_TRUE(hd_account);

  TestFuture<const std::optional<std::string>&> export_future;
  service.EncodePolkadotKeyForExport(hd_account->account_id.Clone(),
                                     kPasswordBrave, "export_pwd",
                                     export_future.GetCallback());
  auto json_export = export_future.Get();
  ASSERT_TRUE(json_export.has_value()) << "Need JSON export to test import";

  // Import requires a Polkadot relay network.
  auto imported = service.ImportPolkadotAccountSync(
      "Imported Polkadot", *json_export, "export_pwd", "custom_dot_chain");
  EXPECT_FALSE(imported);

  auto dot_accounts = std::ranges::count_if(
      service.GetAllAccountsSync()->accounts, [](const auto& acc) {
        return acc->account_id->coin == mojom::CoinType::DOT;
      });
  EXPECT_EQ(dot_accounts, 1) << "Only the original HD account should exist";
}

TEST_F(KeyringServiceUnitTest, ImportPolkadotAccountFails_WrongPassword) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, kPasswordBrave));

  auto hd_account =
      AddAccount(&service, mojom::CoinType::DOT,
                 mojom::KeyringId::kPolkadotMainnet, "Polkadot HD Account");
  ASSERT_TRUE(hd_account);

  TestFuture<const std::optional<std::string>&> export_future;
  service.EncodePolkadotKeyForExport(hd_account->account_id.Clone(),
                                     kPasswordBrave, "export_pwd",
                                     export_future.GetCallback());
  auto json_export = export_future.Get();
  ASSERT_TRUE(json_export.has_value()) << "Need JSON export to test import";

  // Import with wrong password must fail and add no account.
  EXPECT_FALSE(service.ImportPolkadotAccountSync("Imported Polkadot",
                                                 *json_export, "wrong_password",
                                                 mojom::kPolkadotMainnet));

  auto dot_accounts = std::ranges::count_if(
      service.GetAllAccountsSync()->accounts, [](const auto& acc) {
        return acc->account_id->coin == mojom::CoinType::DOT;
      });
  EXPECT_EQ(dot_accounts, 1) << "Only the HD account; import must not add.";
}

TEST_F(KeyringServiceUnitTest, ImportPolkadotAccount) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, kPasswordBrave));
  NiceMock<TestKeyringServiceObserver> observer(service);

  auto hd_account =
      AddAccount(&service, mojom::CoinType::DOT,
                 mojom::KeyringId::kPolkadotMainnet, "Polkadot HD Account");
  ASSERT_TRUE(hd_account);

  TestFuture<const std::optional<std::string>&> export_future;
  service.EncodePolkadotKeyForExport(hd_account->account_id.Clone(),
                                     kPasswordBrave, "export_pwd",
                                     export_future.GetCallback());
  auto json_export = export_future.Get();
  ASSERT_TRUE(json_export.has_value()) << "Need JSON export to test import";

  // AccountsAdded is triggered for the HD account (AddAccount) and for the
  // imported account (ImportPolkadotAccountSync).
  EXPECT_CALL(observer, AccountsAdded(_)).Times(2);
  auto imported = service.ImportPolkadotAccountSync(
      "Imported Polkadot", *json_export, "export_pwd", mojom::kPolkadotMainnet);
  ASSERT_TRUE(imported);
  observer.WaitAndVerify();

  EXPECT_EQ(imported->account_id->keyring_id,
            mojom::KeyringId::kPolkadotImport);
  EXPECT_EQ(imported->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(imported->name, "Imported Polkadot");
  EXPECT_EQ(imported->account_id->account_index, 0u);
  EXPECT_TRUE(imported->address.empty());

  auto all = service.GetAllAccountsSync();
  auto dot_accounts = std::ranges::count_if(all->accounts, [](const auto& acc) {
    return acc->account_id->coin == mojom::CoinType::DOT;
  });
  EXPECT_GE(dot_accounts, 2);

  auto pubkey = service.GetPolkadotPubKey(imported->account_id.Clone());
  ASSERT_TRUE(pubkey.has_value());
  EXPECT_EQ(pubkey->size(), 32u);
}

TEST_F(KeyringServiceUnitTest, ImportPolkadotAccountTestnet) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, kPasswordBrave));
  NiceMock<TestKeyringServiceObserver> observer(service);

  auto hd_account = AddAccount(&service, mojom::CoinType::DOT,
                               mojom::KeyringId::kPolkadotTestnet,
                               "Polkadot Testnet HD Account");
  ASSERT_TRUE(hd_account);

  TestFuture<const std::optional<std::string>&> export_future;
  service.EncodePolkadotKeyForExport(hd_account->account_id.Clone(),
                                     kPasswordBrave, "export_pwd",
                                     export_future.GetCallback());
  auto json_export = export_future.Get();
  ASSERT_TRUE(json_export.has_value()) << "Need JSON export to test import";

  EXPECT_CALL(observer, AccountsAdded(_)).Times(2);
  auto imported = service.ImportPolkadotAccountSync("Imported Polkadot Testnet",
                                                    *json_export, "export_pwd",
                                                    mojom::kPolkadotTestnet);
  ASSERT_TRUE(imported);
  observer.WaitAndVerify();

  EXPECT_EQ(imported->account_id->keyring_id,
            mojom::KeyringId::kPolkadotImportTestnet);
  EXPECT_EQ(imported->account_id->kind, mojom::AccountKind::kImported);
  EXPECT_EQ(imported->name, "Imported Polkadot Testnet");
  EXPECT_EQ(imported->account_id->account_index, 0u);
  EXPECT_TRUE(imported->address.empty());

  auto dot_accounts = std::ranges::count_if(
      service.GetAllAccountsSync()->accounts, [](const auto& acc) {
        return acc->account_id->coin == mojom::CoinType::DOT;
      });
  EXPECT_GE(dot_accounts, 2);

  auto pubkey = service.GetPolkadotPubKey(imported->account_id.Clone());
  ASSERT_TRUE(pubkey.has_value());
  EXPECT_EQ(pubkey->size(), 32u);
}

TEST_F(KeyringServiceUnitTest, ImportPolkadotAccountRestore) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletPolkadotFeature};
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, kPasswordBrave));

  auto hd_account =
      AddAccount(&service, mojom::CoinType::DOT,
                 mojom::KeyringId::kPolkadotMainnet, "Polkadot HD");
  ASSERT_TRUE(hd_account);

  TestFuture<const std::optional<std::string>&> export_future;
  service.EncodePolkadotKeyForExport(hd_account->account_id.Clone(),
                                     kPasswordBrave, "export_pwd",
                                     export_future.GetCallback());
  auto json_export = export_future.Get();
  ASSERT_TRUE(json_export.has_value());

  auto imported = service.ImportPolkadotAccountSync(
      "Imported Dot", *json_export, "export_pwd", mojom::kPolkadotMainnet);
  ASSERT_TRUE(imported);
  auto imported_account_id = imported->account_id.Clone();

  auto pubkey_before = service.GetPolkadotPubKey(imported_account_id.Clone());
  ASSERT_TRUE(pubkey_before.has_value());

  service.Lock();
  ASSERT_TRUE(service.IsLockedSync());

  Unlock(&service, kPasswordBrave);

  auto all = service.GetAllAccountsSync();
  auto found = std::ranges::find_if(all->accounts, [&](const auto& acc) {
    return acc->account_id->keyring_id == mojom::KeyringId::kPolkadotImport &&
           acc->account_id->account_index == imported_account_id->account_index;
  });
  ASSERT_TRUE(found != all->accounts.end())
      << "Imported Polkadot account should be restored after unlock";

  auto pubkey_after = service.GetPolkadotPubKey(imported_account_id.Clone());
  ASSERT_TRUE(pubkey_after.has_value());
  EXPECT_EQ(*pubkey_before, *pubkey_after);
}

TEST_F(KeyringServiceUnitTest, HardwareBitcoinAccount) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(CreateWallet(&service, "brave"));
  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, AccountsAdded(_)).Times(0);

  auto wrong_keyring_hw_info = mojom::HardwareWalletAccount::New(
      kBtcMainnetHardwareAccount0, "derivation_path", "Btc hw account 1",
      mojom::HardwareVendor::kLedger, "device_id",
      mojom::KeyringId::kBitcoinHardwareTestnet);
  EXPECT_FALSE(
      service.AddBitcoinHardwareAccountSync(wrong_keyring_hw_info.Clone()));

  EXPECT_EQ(0u, GetAccountUtils(&service).AllBtcAccounts().size());
  EXPECT_EQ(0u, GetAccountUtils(&service).AllBtcTestAccounts().size());

  auto hw_info_1 = mojom::HardwareWalletAccount::New(
      kBtcMainnetHardwareAccount0, "derivation_path", "Btc hw account 1",
      mojom::HardwareVendor::kLedger, "device_id",
      mojom::KeyringId::kBitcoinHardware);
  auto hw_info_2 = mojom::HardwareWalletAccount::New(
      kBtcMainnetHardwareAccount1, "derivation_path", "Btc hw account 2",
      mojom::HardwareVendor::kLedger, "device_id",
      mojom::KeyringId::kBitcoinHardware);
  auto hw_info_3 = mojom::HardwareWalletAccount::New(
      kBtcTestnetHardwareAccount0, "derivation_path", "Btc hw account 3",
      mojom::HardwareVendor::kLedger, "device_id",
      mojom::KeyringId::kBitcoinHardwareTestnet);

  EXPECT_CALL(observer, AccountsAdded(_)).Times(3);
  auto acc1 = service.AddBitcoinHardwareAccountSync(hw_info_1.Clone());
  auto acc2 = service.AddBitcoinHardwareAccountSync(hw_info_2.Clone());
  auto acc3 = service.AddBitcoinHardwareAccountSync(hw_info_3.Clone());
  ASSERT_TRUE(acc1);
  ASSERT_TRUE(acc2);
  ASSERT_TRUE(acc3);
  observer.WaitAndVerify();

  ASSERT_EQ(2u, GetAccountUtils(&service).AllBtcAccounts().size());
  ASSERT_EQ(1u, GetAccountUtils(&service).AllBtcTestAccounts().size());

  EXPECT_EQ(GetAccountUtils(&service).AllBtcAccounts()[0], acc1);
  EXPECT_EQ(GetAccountUtils(&service).AllBtcAccounts()[1], acc2);
  EXPECT_EQ(GetAccountUtils(&service).AllBtcTestAccounts()[0], acc3);

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(&service, acc1->account_id, kPasswordBrave));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(&service, acc2->account_id, kPasswordBrave));
  observer.WaitAndVerify();

  EXPECT_CALL(observer, AccountsChanged());
  SetAccountName(&service, acc3->account_id.Clone(), "name 3 changed");
  observer.WaitAndVerify();
  EXPECT_EQ(GetAccountUtils(&service).AllBtcTestAccounts()[0]->name,
            "name 3 changed");

  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(RemoveAccount(&service, acc3->account_id, kPasswordBrave));
  observer.WaitAndVerify();

  EXPECT_EQ(0u, GetAccountUtils(&service).AllBtcAccounts().size());
  EXPECT_EQ(0u, GetAccountUtils(&service).AllBtcTestAccounts().size());
}

TEST_F(KeyringServiceUnitTest, SolanaKeyring) {
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    NiceMock<TestKeyringServiceObserver> observer(service);

    ASSERT_TRUE(CreateWallet(&service, "brave"));
    ASSERT_TRUE(AddAccount(&service, mojom::CoinType::SOL,
                           mojom::KeyringId::kSolana, "Account 2"));

    service.Lock();
    ASSERT_TRUE(Unlock(&service, "brave"));

    auto account_infos = GetAccountUtils(&service).AllSolAccounts();
    ASSERT_EQ(account_infos.size(), 2u);
    EXPECT_EQ(account_infos[0]->name, "Solana Account 1");
    EXPECT_EQ(account_infos[0]->account_id->kind, mojom::AccountKind::kDerived);
    EXPECT_EQ(account_infos[1]->name, "Account 2");
    EXPECT_EQ(account_infos[1]->account_id->kind, mojom::AccountKind::kDerived);

    service.Reset();
  }
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    NiceMock<TestKeyringServiceObserver> observer(service);

    EXPECT_CALL(observer, WalletRestored());
    ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));
    observer.WaitAndVerify();

    auto account_infos = GetAccountUtils(&service).AllSolAccounts();
    ASSERT_EQ(account_infos.size(), 1u);
    EXPECT_EQ(account_infos[0]->name, "Solana Account 1");
    EXPECT_EQ(account_infos[0]->address,
              "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8");
    EXPECT_EQ(account_infos[0]->account_id->kind, mojom::AccountKind::kDerived);

    service.Reset();
  }

  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    ASSERT_TRUE(CreateWallet(&service, "brave"));

    auto imported_account = ImportSolanaAccount(
        &service, "Imported Account 1",
        "sCzwsBKmKtk5Hgb4YUJAduQ5nmJq4GTyzCXhrKonAGaexa83MgSZuTSMS6TSZTndnC"
        "YbQtaJQKLXET9jVjepWXe");
    ASSERT_TRUE(imported_account);
    EXPECT_EQ(imported_account->address,
              "C5ukMV73nk32h52MjxtnZXTrrr7rupD9CTDDRnYYDRYQ");
    auto private_key = EncodePrivateKeyForExport(
        &service,
        MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                      mojom::AccountKind::kImported,
                      "C5ukMV73nk32h52MjxtnZXTrrr7rupD9CTDDRnYYDRYQ"));
    ASSERT_TRUE(private_key);
    EXPECT_EQ(*private_key,
              "sCzwsBKmKtk5Hgb4YUJAduQ5nmJq4GTyzCXhrKonAGaexa83MgSZuTSMS6TSZTnd"
              "nCYbQtaJQKLXET9jVjepWXe");

    // wrong encoded private key (same bytes but not encoded in keypair)
    EXPECT_FALSE(
        ImportSolanaAccount(&service, "Imported Failed",
                            "3v1fSGD1JW5XnAd2FWrjV6HWJHM9DofVjuNt4T5b7CDL"));
    imported_account = ImportSolanaAccount(
        &service, "Imported Account 2",
        "4pNHX6ATNXad3KZTb2PXTosW5ceaxqx45M9NH9pjcZCH9qoQKx6RMzUjuzm6J9Y2uwjCxJ"
        "c5JsjL1TrGr1X3nPFP");
    ASSERT_TRUE(imported_account);
    ASSERT_TRUE(
        RemoveAccount(&service, imported_account->account_id, kPasswordBrave));

    // import using uint8array
    imported_account = ImportSolanaAccount(
        &service, "Imported Account 3",
        " [4,109,17,28,245,96,126,232,185,242,61,170,96,51,225,202,152,85,104,"
        "63,4,171,245,175,118,67,238,247,208,163,247,211,201,215,12,121,255,"
        "182,188,11,4,82,78,239,173,146,246,74,66,126,34,173,46,211,145,49,211,"
        "176,28,89,250,190,34,254]\t\n");
    ASSERT_TRUE(imported_account);
    ASSERT_TRUE(
        RemoveAccount(&service, imported_account->account_id, kPasswordBrave));

    auto account_infos = GetAccountUtils(&service).AllSolAccounts();
    ASSERT_EQ(account_infos.size(), 2u);
    EXPECT_EQ(account_infos[1]->name, "Imported Account 1");
    EXPECT_EQ(account_infos[1]->address,
              "C5ukMV73nk32h52MjxtnZXTrrr7rupD9CTDDRnYYDRYQ");
    EXPECT_EQ(account_infos[1]->account_id->kind,
              mojom::AccountKind::kImported);

    service.Lock();
    EXPECT_TRUE(Unlock(&service, "brave"));
    // imported accounts persist after lock & unlock
    account_infos = GetAccountUtils(&service).AllSolAccounts();
    ASSERT_EQ(account_infos.size(), 2u);
    EXPECT_EQ(account_infos[1]->name, "Imported Account 1");
    EXPECT_EQ(account_infos[1]->address,
              "C5ukMV73nk32h52MjxtnZXTrrr7rupD9CTDDRnYYDRYQ");
    EXPECT_EQ(account_infos[1]->account_id->kind,
              mojom::AccountKind::kImported);

    service.Reset();
  }
}

TEST_F(KeyringServiceUnitTest, SignMessage) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicDivideCruise, "brave", false));

  auto first_sol_account = FirstSolAccount(&service);
  ASSERT_TRUE(first_sol_account);
  EXPECT_EQ(first_sol_account->address,
            "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8");

  const std::vector<uint8_t> message = {0xde, 0xad, 0xbe, 0xef};

  // invalid address for Solana keyring
  EXPECT_TRUE(
      service
          .SignMessageBySolanaKeyring(
              MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                            mojom::AccountKind::kDerived,
                            "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db"),
              message)
          .empty());

  EXPECT_FALSE(
      service.SignMessageBySolanaKeyring(first_sol_account->account_id, message)
          .empty());
}

class KeyringServiceAccountDiscoveryUnitTest : public KeyringServiceUnitTest {
 public:
  using InterceptorCallback =
      base::RepeatingCallback<std::string(const std::string&)>;

  void SetUp() override {
    KeyringServiceUnitTest::SetUp();
    url_loader_factory().SetInterceptor(base::BindRepeating(
        &KeyringServiceAccountDiscoveryUnitTest::Interceptor,
        base::Unretained(this)));
  }

  void PrepareAccounts(mojom::CoinType coin_type, mojom::KeyringId keyring_id) {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    auto mnemonic = CreateWallet(&service, "brave");
    ASSERT_TRUE(mnemonic);
    ASSERT_FALSE(mnemonic->empty());
    saved_mnemonic_ = *mnemonic;

    saved_addresses_.clear();
    for (size_t i = 0; i < 100u; ++i) {
      auto address = service.GetDiscoveryAddress(keyring_id, i);
      ASSERT_TRUE(address);
      saved_addresses_.push_back(*address);
    }
  }

  void set_eth_transaction_count_callback(InterceptorCallback cb) {
    eth_transaction_count_callback_ = std::move(cb);
  }

  void set_sol_balance_callback(InterceptorCallback cb) {
    sol_balance_callback_ = std::move(cb);
  }

  void set_fil_balance_callback(InterceptorCallback cb) {
    fil_balance_callback_ = std::move(cb);
  }

  const std::string& saved_mnemonic() { return saved_mnemonic_; }
  const std::vector<std::string>& saved_addresses() { return saved_addresses_; }

  void Interceptor(const network::ResourceRequest& request) {
    url_loader_factory().ClearResponses();
    const auto dict = ParseJsonDict(GetRpcRequestBody(request));
    const auto* method = dict.FindString("method");
    if (!method) {
      RejectUnexpectedRpcRequest(url_loader_factory(), request);
      return;
    }
    if (*method == "getTokenAccountsByOwner") {
      // Asset discovery also runs on wallet restore. Leave its request pending.
      return;
    }

    const auto* params = dict.FindList("params");
    if (!params || params->empty() || !params->front().is_string()) {
      RejectUnexpectedRpcRequest(url_loader_factory(), request);
      return;
    }
    const auto& address = params->front().GetString();
    if (*method == "eth_getTransactionCount") {
      if (eth_transaction_count_callback_) {
        url_loader_factory().AddResponse(
            request.url.spec(), eth_transaction_count_callback_.Run(address));
      }
    } else if (*method == "Filecoin.WalletBalance") {
      if (fil_balance_callback_) {
        url_loader_factory().AddResponse(request.url.spec(),
                                         fil_balance_callback_.Run(address));
      }
    } else if (*method == "getBalance") {
      if (sol_balance_callback_) {
        url_loader_factory().AddResponse(request.url.spec(),
                                         sol_balance_callback_.Run(address));
      }
    } else {
      RejectUnexpectedRpcRequest(url_loader_factory(), request);
    }
  }

 protected:
  InterceptorCallback eth_transaction_count_callback_;
  InterceptorCallback fil_balance_callback_;
  InterceptorCallback sol_balance_callback_;

  std::string saved_mnemonic_;
  std::vector<std::string> saved_addresses_;
};

TEST_F(KeyringServiceAccountDiscoveryUnitTest, AccountDiscovery) {
  ASSERT_NO_FATAL_FAILURE(
      PrepareAccounts(mojom::CoinType::ETH, mojom::KeyringId::kDefault));
  BraveWalletService brave_wallet_service(
      shared_url_loader_factory(), TestBraveWalletServiceDelegate::Create(),
      GetPrefs(), GetLocalState());
  ASSERT_TRUE(brave_wallet_service.GetBitcoinWalletService());
  BitcoinTestRpcServer bitcoin_test_rpc_server(
      *brave_wallet_service.GetBitcoinWalletService());

  KeyringService& service = *brave_wallet_service.keyring_service();

  NiceMock<TestKeyringServiceObserver> observer(service);

  std::vector<std::string> requested_addresses;
  set_eth_transaction_count_callback(base::BindLambdaForTesting(
      [this, &requested_addresses](const std::string& address) -> std::string {
        requested_addresses.push_back(address);

        // 3rd and 10th have transactions.
        if (address == saved_addresses()[3] ||
            address == saved_addresses()[10]) {
          return R"({"jsonrpc":"2.0","id":"1","result":"0x1"})";
        } else {
          return R"({"jsonrpc":"2.0","id":"1","result":"0x0"})";
        }
      }));

  EXPECT_CALL(observer, AccountsChanged()).Times(2);  // Accounts 3 and 10.
  EXPECT_TRUE(RestoreWallet(&service, saved_mnemonic(), "brave1", false));
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* manager = brave_wallet_service.account_discovery_manager();
    return manager &&
           manager->IsDiscoveryCompleteForTesting(mojom::KeyringId::kDefault);
  }));
  observer.WaitAndVerify();
  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
  ASSERT_EQ(account_infos.size(), 11u);
  for (size_t i = 0; i < account_infos.size(); ++i) {
    EXPECT_EQ(account_infos[i]->address, saved_addresses()[i]);
    EXPECT_EQ(account_infos[i]->name, "Account " + base::NumberToString(i + 1));
  }
  // 20 attempts more after Account 10 is added.
  EXPECT_THAT(requested_addresses, ElementsAreArray(&saved_addresses()[1], 30));
}

TEST_F(KeyringServiceAccountDiscoveryUnitTest, SolAccountDiscovery) {
  ASSERT_NO_FATAL_FAILURE(
      PrepareAccounts(mojom::CoinType::SOL, mojom::KeyringId::kSolana));

  BraveWalletService brave_wallet_service(
      shared_url_loader_factory(), TestBraveWalletServiceDelegate::Create(),
      GetPrefs(), GetLocalState());
  KeyringService& service = *brave_wallet_service.keyring_service();
  ASSERT_TRUE(brave_wallet_service.GetBitcoinWalletService());
  BitcoinTestRpcServer bitcoin_test_rpc_server(
      *brave_wallet_service.GetBitcoinWalletService());

  NiceMock<TestKeyringServiceObserver> observer(service);

  std::vector<std::string> requested_addresses;
  set_sol_balance_callback(base::BindLambdaForTesting(
      [this, &requested_addresses](const std::string& address) -> std::string {
        requested_addresses.push_back(address);

        // 3rd and 10th have transactions.
        if (address == saved_addresses()[3] ||
            address == saved_addresses()[10]) {
          return R"({"jsonrpc":"2.0","id":"1","result": { "value": 1 }})";
        } else {
          return R"({"jsonrpc":"2.0","id":"1","result": { "value": 0 }})";
        }
      }));

  EXPECT_CALL(observer, AccountsChanged()).Times(2);  // Accounts 3 and 10.
  EXPECT_TRUE(RestoreWallet(&service, saved_mnemonic(), "brave1", false));
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* manager = brave_wallet_service.account_discovery_manager();
    return manager &&
           manager->IsDiscoveryCompleteForTesting(mojom::KeyringId::kSolana);
  }));
  observer.WaitAndVerify();
  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kSolana);
  ASSERT_EQ(account_infos.size(), 11u);
  for (size_t i = 0; i < account_infos.size(); ++i) {
    EXPECT_EQ(account_infos[i]->address, saved_addresses()[i]);
    EXPECT_EQ(account_infos[i]->name,
              "Solana Account " + base::NumberToString(i + 1));
  }
  // 20 attempts more after Account 10 is added.
  EXPECT_THAT(requested_addresses, ElementsAreArray(&saved_addresses()[1], 30));
}

TEST_F(KeyringServiceAccountDiscoveryUnitTest, FilAccountDiscovery) {
  ASSERT_NO_FATAL_FAILURE(
      PrepareAccounts(mojom::CoinType::FIL, mojom::KeyringId::kFilecoin));

  BraveWalletService brave_wallet_service(
      shared_url_loader_factory(), TestBraveWalletServiceDelegate::Create(),
      GetPrefs(), GetLocalState());
  KeyringService& service = *brave_wallet_service.keyring_service();
  ASSERT_TRUE(brave_wallet_service.GetBitcoinWalletService());
  BitcoinTestRpcServer bitcoin_test_rpc_server(
      *brave_wallet_service.GetBitcoinWalletService());

  NiceMock<TestKeyringServiceObserver> observer(service);

  std::vector<std::string> requested_addresses;
  set_fil_balance_callback(base::BindLambdaForTesting(
      [this, &requested_addresses](const std::string& address) -> std::string {
        requested_addresses.push_back(address);

        // 2nd and 9 have transactions.
        if (address == saved_addresses()[2] ||
            address == saved_addresses()[9]) {
          return R"({"jsonrpc":"2.0","id":"1","result":"1"})";
        } else {
          return R"({"jsonrpc":"2.0","id":"1","result":"0"})";
        }
      }));

  EXPECT_CALL(observer, AccountsChanged()).Times(2);  // Accounts 3 and 10.
  EXPECT_TRUE(RestoreWallet(&service, saved_mnemonic(), "brave1", false));
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* manager = brave_wallet_service.account_discovery_manager();
    return manager &&
           manager->IsDiscoveryCompleteForTesting(mojom::KeyringId::kFilecoin);
  }));
  observer.WaitAndVerify();
  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kFilecoin);
  ASSERT_EQ(account_infos.size(), 10u);
  for (size_t i = 0; i < account_infos.size(); ++i) {
    EXPECT_EQ(account_infos[i]->address, saved_addresses()[i]);
    EXPECT_EQ(account_infos[i]->name,
              "Filecoin Account " + base::NumberToString(i + 1));
  }
  // 20 attempts more after Account 10 is added.
  EXPECT_THAT(requested_addresses, ElementsAreArray(&saved_addresses()[0], 30));
}

TEST_F(KeyringServiceUnitTest, BitcoinDiscovery) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletBitcoinFeature,
      {{features::kBitcoinTestnetDiscovery.name, "true"}});

  BraveWalletService brave_wallet_service(
      shared_url_loader_factory(), TestBraveWalletServiceDelegate::Create(),
      GetPrefs(), GetLocalState());
  KeyringService& service = *brave_wallet_service.keyring_service();
  ASSERT_TRUE(brave_wallet_service.GetBitcoinWalletService());
  BitcoinTestRpcServer bitcoin_test_rpc_server(
      *brave_wallet_service.GetBitcoinWalletService());

  bitcoin_test_rpc_server.SetUpBitcoinRpc(std::nullopt, std::nullopt);
  auto seed = bip39::MnemonicToSeed(kMnemonicAbandonAbandon);
  ASSERT_TRUE(seed);
  BitcoinHDKeyring keyring_84(
      *seed, mojom::KeyringId::kBitcoin84,
      base::BindLambdaForTesting([](const std::string&) { return true; }));
  BitcoinHDKeyring keyring_84_test(
      *seed, mojom::KeyringId::kBitcoin84Testnet,
      base::BindLambdaForTesting([](const std::string&) { return true; }));

  // Account 0
  bitcoin_test_rpc_server.AddTransactedAddress(
      keyring_84.GetAddress(0, {0, 5}));

  // Account 1
  bitcoin_test_rpc_server.AddTransactedAddress(
      keyring_84.GetAddress(1, {0, 10}));
  bitcoin_test_rpc_server.AddTransactedAddress(
      keyring_84.GetAddress(1, {1, 7}));

  // Account 3 - not created as there is no Account 2 discovered.
  bitcoin_test_rpc_server.AddTransactedAddress(
      keyring_84.GetAddress(3, {0, 10}));

  // Testnet Account 0
  bitcoin_test_rpc_server.AddTransactedAddress(
      keyring_84_test.GetAddress(0, {0, 15}));

  NiceMock<TestKeyringServiceObserver> observer(service);

  EXPECT_CALL(observer, AccountsAdded(_)).Times(5);
  EXPECT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon,
                            kTestWalletPassword, false));
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* manager = brave_wallet_service.account_discovery_manager();
    return manager &&
           manager->IsDiscoveryCompleteForTesting(
               mojom::KeyringId::kBitcoin84) &&
           manager->IsDiscoveryCompleteForTesting(
               mojom::KeyringId::kBitcoin84Testnet);
  }));
  observer.WaitAndVerify();
  auto& account_infos = service.GetAllAccountInfos();
  ASSERT_EQ(account_infos.size(), 5u);
  EXPECT_EQ(account_infos[0]->account_id->coin, mojom::CoinType::ETH);
  EXPECT_EQ(account_infos[1]->account_id->coin, mojom::CoinType::SOL);

  EXPECT_EQ(account_infos[2]->account_id->coin, mojom::CoinType::BTC);
  EXPECT_EQ(account_infos[2]->account_id->keyring_id,
            mojom::KeyringId::kBitcoin84);
  EXPECT_EQ(account_infos[2]->name, "Bitcoin Account 1");
  EXPECT_EQ(service.GetBitcoinAccountInfo(account_infos[2]->account_id)
                ->next_receive_address->key_id->index,
            6u);
  EXPECT_EQ(service.GetBitcoinAccountInfo(account_infos[2]->account_id)
                ->next_change_address->key_id->index,
            0u);

  EXPECT_EQ(account_infos[3]->account_id->coin, mojom::CoinType::BTC);
  EXPECT_EQ(account_infos[3]->account_id->keyring_id,
            mojom::KeyringId::kBitcoin84);
  EXPECT_EQ(account_infos[3]->name, "Bitcoin Account 2");
  EXPECT_EQ(service.GetBitcoinAccountInfo(account_infos[3]->account_id)
                ->next_receive_address->key_id->index,
            11u);
  EXPECT_EQ(service.GetBitcoinAccountInfo(account_infos[3]->account_id)
                ->next_change_address->key_id->index,
            8u);

  EXPECT_EQ(account_infos[4]->account_id->coin, mojom::CoinType::BTC);
  EXPECT_EQ(account_infos[4]->account_id->keyring_id,
            mojom::KeyringId::kBitcoin84Testnet);
  EXPECT_EQ(account_infos[4]->name, "Bitcoin Testnet Account 1");
  EXPECT_EQ(service.GetBitcoinAccountInfo(account_infos[4]->account_id)
                ->next_receive_address->key_id->index,
            16u);
  EXPECT_EQ(service.GetBitcoinAccountInfo(account_infos[4]->account_id)
                ->next_change_address->key_id->index,
            0u);
}

TEST_F(KeyringServiceAccountDiscoveryUnitTest, StopsOnError) {
  ASSERT_NO_FATAL_FAILURE(
      PrepareAccounts(mojom::CoinType::ETH, mojom::KeyringId::kDefault));

  BraveWalletService brave_wallet_service(
      shared_url_loader_factory(), TestBraveWalletServiceDelegate::Create(),
      GetPrefs(), GetLocalState());
  KeyringService& service = *brave_wallet_service.keyring_service();
  ASSERT_TRUE(brave_wallet_service.GetBitcoinWalletService());
  BitcoinTestRpcServer bitcoin_test_rpc_server(
      *brave_wallet_service.GetBitcoinWalletService());

  NiceMock<TestKeyringServiceObserver> observer(service);

  std::vector<std::string> requested_addresses;
  set_eth_transaction_count_callback(base::BindLambdaForTesting(
      [this, &requested_addresses](const std::string& address) -> std::string {
        requested_addresses.push_back(address);

        // 3rd account has transactions. Checking 8th account ends with network
        // error.
        if (address == saved_addresses()[3]) {
          return R"({"jsonrpc":"2.0","id":"1","result":"0x1"})";
        } else if (address == saved_addresses()[8]) {
          return "error";
        } else {
          return R"({"jsonrpc":"2.0","id":"1","result":"0x0"})";
        }
      }));

  EXPECT_CALL(observer, AccountsChanged()).Times(1);  // Account 3.
  EXPECT_TRUE(RestoreWallet(&service, saved_mnemonic(), "brave1", false));
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* manager = brave_wallet_service.account_discovery_manager();
    return manager &&
           manager->IsDiscoveryCompleteForTesting(mojom::KeyringId::kDefault);
  }));
  observer.WaitAndVerify();
  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
  ASSERT_EQ(account_infos.size(), 4u);
  for (size_t i = 0; i < account_infos.size(); ++i) {
    EXPECT_EQ(account_infos[i]->address, saved_addresses()[i]);
    EXPECT_EQ(account_infos[i]->name, "Account " + base::NumberToString(i + 1));
  }
  // Stopped after 8th attempt.
  EXPECT_THAT(requested_addresses, ElementsAreArray(&saved_addresses()[1], 8));
}

TEST_F(KeyringServiceAccountDiscoveryUnitTest, ManuallyAddAccount) {
  ASSERT_NO_FATAL_FAILURE(
      PrepareAccounts(mojom::CoinType::ETH, mojom::KeyringId::kDefault));

  BraveWalletService brave_wallet_service(
      shared_url_loader_factory(), TestBraveWalletServiceDelegate::Create(),
      GetPrefs(), GetLocalState());
  KeyringService& service = *brave_wallet_service.keyring_service();
  ASSERT_TRUE(brave_wallet_service.GetBitcoinWalletService());
  BitcoinTestRpcServer bitcoin_test_rpc_server(
      *brave_wallet_service.GetBitcoinWalletService());

  NiceMock<TestKeyringServiceObserver> observer(service);

  std::vector<std::string> requested_addresses;
  set_eth_transaction_count_callback(base::BindLambdaForTesting(
      [this, &service,
       &requested_addresses](const std::string& address) -> std::string {
        requested_addresses.push_back(address);

        // Manually add account while checking 4th account. Will be added
        // instead of Account 2.
        if (address == saved_addresses()[4]) {
          EXPECT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                                 mojom::KeyringId::kDefault,
                                 "Added Account 2"));
        }

        // Manually add account while checking 6th account. Will be added
        // instead of Account 6.
        if (address == saved_addresses()[6]) {
          EXPECT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                                 mojom::KeyringId::kDefault,
                                 "Added Account 7"));
        }

        // 5th and 6th accounts have transactions.
        if (address == saved_addresses()[5] ||
            address == saved_addresses()[6]) {
          return R"({"jsonrpc":"2.0","id":"1","result":"0x1"})";
        } else {
          return R"({"jsonrpc":"2.0","id":"1","result":"0x0"})";
        }
      }));

  EXPECT_CALL(observer, AccountsChanged())
      .Times(3);  // Two accounts added manually, one by discovery.
  EXPECT_TRUE(RestoreWallet(&service, saved_mnemonic(), "brave1", false));
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* manager = brave_wallet_service.account_discovery_manager();
    return manager &&
           manager->IsDiscoveryCompleteForTesting(mojom::KeyringId::kDefault);
  }));
  observer.WaitAndVerify();
  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
  ASSERT_EQ(account_infos.size(), 7u);
  for (size_t i = 0; i < account_infos.size(); ++i) {
    EXPECT_EQ(account_infos[i]->address, saved_addresses()[i]);
    if (i == 1u) {
      EXPECT_EQ(account_infos[i]->name, "Added Account 2");
    } else if (i == 6u) {
      EXPECT_EQ(account_infos[i]->name, "Added Account 7");
    } else {
      EXPECT_EQ(account_infos[i]->name,
                "Account " + base::NumberToString(i + 1));
    }
  }

  // 20 attempts more after Account 6 is added.
  EXPECT_THAT(requested_addresses, ElementsAreArray(&saved_addresses()[1], 26));
}

TEST_F(KeyringServiceAccountDiscoveryUnitTest, RestoreWalletTwice) {
  ASSERT_NO_FATAL_FAILURE(
      PrepareAccounts(mojom::CoinType::ETH, mojom::KeyringId::kDefault));

  BraveWalletService brave_wallet_service(
      shared_url_loader_factory(), TestBraveWalletServiceDelegate::Create(),
      GetPrefs(), GetLocalState());
  KeyringService& service = *brave_wallet_service.keyring_service();
  ASSERT_TRUE(brave_wallet_service.GetBitcoinWalletService());
  BitcoinTestRpcServer bitcoin_test_rpc_server(
      *brave_wallet_service.GetBitcoinWalletService());

  std::vector<std::string> requested_addresses;
  bool first_restore = true;
  base::RunLoop run_loop;
  set_eth_transaction_count_callback(base::BindLambdaForTesting(
      [&, this](const std::string& address) -> std::string {
        requested_addresses.push_back(address);

        // Run RestoreWallet again after processing 5th address.
        if (first_restore && address == saved_addresses()[5]) {
          run_loop.Quit();
        }

        // 3rd and 10th have transactions.
        if (address == saved_addresses()[3] ||
            address == saved_addresses()[10]) {
          return R"({"jsonrpc":"2.0","id":"1","result":"0x1"})";
        } else {
          return R"({"jsonrpc":"2.0","id":"1","result":"0x0"})";
        }
      }));

  EXPECT_TRUE(RestoreWallet(&service, saved_mnemonic(), "brave1", false));
  run_loop.Run();
  // First restore: 5 attempts.
  EXPECT_THAT(requested_addresses, ElementsAreArray(&saved_addresses()[1], 5));
  requested_addresses.clear();

  first_restore = false;
  ASSERT_TRUE(brave_wallet_service.account_discovery_manager());
  auto account_discovery_manager_ptr =
      brave_wallet_service.account_discovery_manager()->GetWeakPtrForTesting();
  EXPECT_TRUE(account_discovery_manager_ptr);
  service.Reset();

  // Reset immediately resets account discovery.
  EXPECT_FALSE(brave_wallet_service.account_discovery_manager());
  EXPECT_FALSE(account_discovery_manager_ptr);

  NiceMock<TestKeyringServiceObserver> observer(service);

  EXPECT_CALL(observer, AccountsChanged()).Times(2);  // Accounts 3 and 10.
  EXPECT_CALL(observer, WalletRestored()).Times(1);
  base::test::TestFuture<bool> restore_future;
  service.RestoreWallet(saved_mnemonic(), "brave1", false,
                        restore_future.GetCallback());
  EXPECT_TRUE(restore_future.Get());
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* manager = brave_wallet_service.account_discovery_manager();
    return manager &&
           manager->IsDiscoveryCompleteForTesting(mojom::KeyringId::kDefault);
  }));
  observer.WaitAndVerify();
  // New account discovery starts.
  EXPECT_TRUE(brave_wallet_service.account_discovery_manager());

  std::vector<mojom::AccountInfoPtr> account_infos =
      service.GetAccountInfosForKeyring(mojom::KeyringId::kDefault);
  ASSERT_EQ(account_infos.size(), 11u);
  for (size_t i = 0; i < account_infos.size(); ++i) {
    EXPECT_EQ(account_infos[i]->address, saved_addresses()[i]);
    EXPECT_EQ(account_infos[i]->name, "Account " + base::NumberToString(i + 1));
  }
  // Second restore: 20 attempts more after Account 10 is added.
  EXPECT_THAT(requested_addresses, ElementsAreArray(&saved_addresses()[1], 30));
}

TEST_F(KeyringServiceUnitTest, AccountsAdded) {
  // Verifies AccountsAdded event is emitted as expected in AddAccount
  // CreateWallet, RestoreWallet, AddHardwareAccounts, and
  // ImportAccountForKeyring
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  NiceMock<TestKeyringServiceObserver> observer(service);

  std::vector<mojom::AccountInfoPtr> default_eth_account;
  default_eth_account.push_back(mojom::AccountInfo::New(
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived,
                    "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db"),
      "0xf81229FE54D8a20fBc1e1e2a3451D1c7489437Db", "Account 1", nullptr));
  std::vector<mojom::AccountInfoPtr> default_sol_account;
  default_sol_account.push_back(mojom::AccountInfo::New(
      MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                    mojom::AccountKind::kDerived,
                    "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"),
      "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8", "Solana Account 1",
      nullptr));

  // RestoreWallet
  EXPECT_CALL(observer,
              AccountsAdded(testing::Eq(std::ref(default_eth_account))));
  EXPECT_CALL(observer,
              AccountsAdded(testing::Eq(std::ref(default_sol_account))));

  RestoreWallet(&service, kMnemonicDivideCruise, kPasswordBrave, false);
  observer.WaitAndVerify();
  task_environment_.FastForwardBy(
      base::Minutes(kAssetDiscoveryMinutesPerRequest));

  // AddAccount ETH
  std::vector<mojom::AccountInfoPtr> added_eth_account;
  added_eth_account.push_back(mojom::AccountInfo::New(
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived,
                    "0x00c0f72E601C31DEb7890612cB92Ac0Fb7090EB0"),
      "0x00c0f72E601C31DEb7890612cB92Ac0Fb7090EB0", "Account", nullptr));
  EXPECT_CALL(observer,
              AccountsAdded(testing::Eq(std::ref(added_eth_account))));
  ASSERT_TRUE(AddAccount(&service, mojom::CoinType::ETH,
                         mojom::KeyringId::kDefault, "Account"));
  observer.WaitAndVerify();

  task_environment_.FastForwardBy(
      base::Minutes(kAssetDiscoveryMinutesPerRequest));

  // AddAccount SOL
  std::vector<mojom::AccountInfoPtr> added_sol_account;
  added_sol_account.push_back(mojom::AccountInfo::New(
      MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                    mojom::AccountKind::kDerived,
                    "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV"),
      "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV", "Account", nullptr));
  EXPECT_CALL(observer,
              AccountsAdded(testing::Eq(std::ref(added_sol_account))));
  ASSERT_TRUE(AddAccount(&service, mojom::CoinType::SOL,
                         mojom::KeyringId::kSolana, "Account"));
  observer.WaitAndVerify();
  task_environment_.FastForwardBy(
      base::Minutes(kAssetDiscoveryMinutesPerRequest));

  // AddHardwareAccounts

  std::vector<mojom::HardwareWalletAccountPtr> hardware_accounts;
  hardware_accounts.push_back(mojom::HardwareWalletAccount::New(
      "0x595a0583621FDe81A935021707e81343f75F9324", "m/44'/60'/1'/0/0",
      "name 1", mojom::HardwareVendor::kLedger, "device1",
      mojom::KeyringId::kDefault));
  std::vector<mojom::AccountInfoPtr> added_hw_account;
  added_hw_account.push_back(mojom::AccountInfo::New(
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kHardware,
                    "0x595a0583621FDe81A935021707e81343f75F9324"),
      "0x595a0583621FDe81A935021707e81343f75F9324", "name 1",
      mojom::HardwareInfo::New("m/44'/60'/1'/0/0",
                               mojom::HardwareVendor::kLedger, "device1")));
  EXPECT_CALL(observer, AccountsAdded(testing::Eq(std::ref(added_hw_account))));
  service.AddHardwareAccountsSync(std::move(hardware_accounts));
  observer.WaitAndVerify();
  task_environment_.FastForwardBy(
      base::Minutes(kAssetDiscoveryMinutesPerRequest));

  // ImportAccountForKeyring
  const std::string private_key_str =
      "0xac0974bec39a17e36ba4a6b4d238ff944bacb478cbed5efcae784d7bf4f2ff80";
  std::vector<uint8_t> private_key_bytes;
  ASSERT_TRUE(PrefixedHexStringToBytes(private_key_str, &private_key_bytes));
  std::vector<mojom::AccountInfoPtr> added_imported_account;
  added_imported_account.push_back(mojom::AccountInfo::New(
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kImported,
                    "0xf39Fd6e51aad88F6F4ce6aB8827279cffFb92266"),
      "0xf39Fd6e51aad88F6F4ce6aB8827279cffFb92266", "Imported Account",
      nullptr));
  EXPECT_CALL(observer,
              AccountsAdded(testing::Eq(std::ref(added_imported_account))));
  ASSERT_TRUE(service.ImportAccountForKeyring(
      mojom::KeyringId::kDefault, "Imported Account", private_key_bytes));
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, DevWalletPassword) {
  base::CommandLine* cmdline = base::CommandLine::ForCurrentProcess();
  constexpr char kSwitchName[] = "dev-wallet-password";

  // Setup wallet.
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    service.SetAutolockEnabled(true);
    CreateWallet(&service, "some_password");
  }

  // Locked on start by default.
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    service.SetAutolockEnabled(true);
    WaitForPostedTask();
    EXPECT_TRUE(service.IsLockedSync());
  }

  // Unlocked on start with right password. Autolock by inactivity still works.
  {
    cmdline->AppendSwitchASCII(kSwitchName, "some_password");
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    service.SetAutolockEnabled(true);
    WaitForPostedTask();

#if !BUILDFLAG(ENABLE_BRAVE_WALLET_DEV_CMD_LINE_UNLOCK)
    // `--dev-wallet-password` is noop without buildflag, so wallet stays
    // locked.
    EXPECT_TRUE(service.IsLockedSync());
    // Able to unlock.
    EXPECT_TRUE(Unlock(&service, "some_password"));
#endif

    // Wallet gets unlocked.
    EXPECT_FALSE(service.IsLockedSync());

    // Still unlocked after 1 minute, but eventually locks by inactivity
    // timeout.
    task_environment_.FastForwardBy(base::Minutes(1));
    EXPECT_FALSE(service.IsLockedSync());
    ASSERT_TRUE(base::test::RunUntil([&]() { return service.IsLockedSync(); }));

    cmdline->RemoveSwitch(kSwitchName);
  }

  // Locked on start with wrong password.
  {
    cmdline->AppendSwitchASCII(kSwitchName, "wrong_password");
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    service.SetAutolockEnabled(true);
    WaitForPostedTask();
    EXPECT_TRUE(service.IsLockedSync());
    cmdline->RemoveSwitch(kSwitchName);
  }
}

TEST_F(KeyringServiceUnitTest, GetBitcoinAddresses) {
  // TODO(apaymyshev): update existing tests above to also cover Bitcoin
  // keyring.

  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletBitcoinFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  // https://github.com/bitcoin/bips/blob/master/bip-0084.mediawiki#test-vectors
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));

  EXPECT_THAT(GetAccountUtils(&service).AllBtcAccounts(), testing::IsEmpty());

  auto added_account = AddAccount(&service, mojom::CoinType::BTC,
                                  mojom::KeyringId::kBitcoin84, "Btc Acc");

  ASSERT_THAT(GetAccountUtils(&service).AllBtcAccounts(), testing::SizeIs(1u));
  auto btc_acc = GetAccountUtils(&service).AllBtcAccounts()[0]->Clone();
  EXPECT_EQ(btc_acc, added_account);
  EXPECT_EQ(btc_acc->address, "");
  EXPECT_EQ(btc_acc->name, "Btc Acc");
  EXPECT_EQ(btc_acc->account_id->kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(btc_acc->account_id->coin, mojom::CoinType::BTC);
  EXPECT_EQ(btc_acc->account_id->keyring_id, mojom::KeyringId::kBitcoin84);

  auto addresses = service.GetBitcoinAddresses(btc_acc->account_id);
  ASSERT_TRUE(addresses);
  ASSERT_EQ(addresses->size(), 2u);  // 1 receive + 1 change for fresh account.
  EXPECT_EQ(addresses->at(0), mojom::BitcoinAddress::New(
                                  "bc1qcr8te4kr609gcawutmrza0j4xv80jy8z306fyu",
                                  mojom::BitcoinKeyId::New(0, 0)));
  EXPECT_EQ(addresses->at(1), mojom::BitcoinAddress::New(
                                  "bc1q8c6fshw2dlwun7ekn9qwf37cu2rn755upcp6el",
                                  mojom::BitcoinKeyId::New(1, 0)));

  service.UpdateNextUnusedAddressForBitcoinAccount(btc_acc->account_id, 1,
                                                   std::nullopt);
  addresses = service.GetBitcoinAddresses(btc_acc->account_id);
  ASSERT_TRUE(addresses);
  ASSERT_EQ(addresses->size(), 3u);  // +1 receive .
  EXPECT_EQ(addresses->at(0), mojom::BitcoinAddress::New(
                                  "bc1qcr8te4kr609gcawutmrza0j4xv80jy8z306fyu",
                                  mojom::BitcoinKeyId::New(0, 0)));
  EXPECT_EQ(addresses->at(1), mojom::BitcoinAddress::New(
                                  "bc1qnjg0jd8228aq7egyzacy8cys3knf9xvrerkf9g",
                                  mojom::BitcoinKeyId::New(0, 1)));
  EXPECT_EQ(addresses->at(2), mojom::BitcoinAddress::New(
                                  "bc1q8c6fshw2dlwun7ekn9qwf37cu2rn755upcp6el",
                                  mojom::BitcoinKeyId::New(1, 0)));

  service.UpdateNextUnusedAddressForBitcoinAccount(btc_acc->account_id,
                                                   std::nullopt, 1);
  addresses = service.GetBitcoinAddresses(btc_acc->account_id);
  ASSERT_TRUE(addresses);
  ASSERT_EQ(addresses->size(), 4u);  // + 1 change.
  EXPECT_EQ(addresses->at(0), mojom::BitcoinAddress::New(
                                  "bc1qcr8te4kr609gcawutmrza0j4xv80jy8z306fyu",
                                  mojom::BitcoinKeyId::New(0, 0)));
  EXPECT_EQ(addresses->at(1), mojom::BitcoinAddress::New(
                                  "bc1qnjg0jd8228aq7egyzacy8cys3knf9xvrerkf9g",
                                  mojom::BitcoinKeyId::New(0, 1)));
  EXPECT_EQ(addresses->at(2), mojom::BitcoinAddress::New(
                                  "bc1q8c6fshw2dlwun7ekn9qwf37cu2rn755upcp6el",
                                  mojom::BitcoinKeyId::New(1, 0)));
  EXPECT_EQ(addresses->at(3), mojom::BitcoinAddress::New(
                                  "bc1qggnasd834t54yulsep6fta8lpjekv4zj6gv5rf",
                                  mojom::BitcoinKeyId::New(1, 1)));
  service.UpdateNextUnusedAddressForBitcoinAccount(btc_acc->account_id, 5, 5);
  addresses = service.GetBitcoinAddresses(btc_acc->account_id);
  ASSERT_TRUE(addresses);
  ASSERT_EQ(addresses->size(), 12u);  // 6 receive + 6 change.
  EXPECT_EQ(addresses->at(6), mojom::BitcoinAddress::New(
                                  "bc1q8c6fshw2dlwun7ekn9qwf37cu2rn755upcp6el",
                                  mojom::BitcoinKeyId::New(1, 0)));
}

TEST_F(KeyringServiceUnitTest, UpdateNextUnusedAddressForBitcoinAccount) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletBitcoinFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto btc_acc = GetAccountUtils(&service).EnsureBtcAccount(0);
  ASSERT_TRUE(btc_acc);
  EXPECT_EQ(mojom::BitcoinKeyId::New(0, 0),
            service.GetBitcoinAccountInfo(btc_acc->account_id)
                ->next_receive_address->key_id);
  EXPECT_EQ(mojom::BitcoinKeyId::New(1, 0),
            service.GetBitcoinAccountInfo(btc_acc->account_id)
                ->next_change_address->key_id);

  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, AccountsChanged());
  service.UpdateNextUnusedAddressForBitcoinAccount(btc_acc->account_id, 7,
                                                   std::nullopt);
  observer.WaitAndVerify();
  EXPECT_EQ(mojom::BitcoinKeyId::New(0, 7),
            service.GetBitcoinAccountInfo(btc_acc->account_id)
                ->next_receive_address->key_id);
  EXPECT_EQ(mojom::BitcoinKeyId::New(1, 0),
            service.GetBitcoinAccountInfo(btc_acc->account_id)
                ->next_change_address->key_id);
  EXPECT_CALL(observer, AccountsChanged());
  service.UpdateNextUnusedAddressForBitcoinAccount(btc_acc->account_id,
                                                   std::nullopt, 9);
  observer.WaitAndVerify();
  EXPECT_EQ(mojom::BitcoinKeyId::New(0, 7),
            service.GetBitcoinAccountInfo(btc_acc->account_id)
                ->next_receive_address->key_id);
  EXPECT_EQ(mojom::BitcoinKeyId::New(1, 9),
            service.GetBitcoinAccountInfo(btc_acc->account_id)
                ->next_change_address->key_id);
}

TEST_F(KeyringServiceUnitTest, GetBitcoinAccountInfo) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletBitcoinFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto btc_acc = GetAccountUtils(&service).EnsureBtcAccount(0);
  ASSERT_TRUE(btc_acc);

  service.UpdateNextUnusedAddressForBitcoinAccount(btc_acc->account_id, 7, 9);
  EXPECT_EQ(
      mojom::BitcoinAddress::New("bc1qhxgzmkmwvrlwvlfn4qe57lx2qdfg8phycnsarn",
                                 mojom::BitcoinKeyId::New(0, 7)),
      service.GetBitcoinAccountInfo(btc_acc->account_id)->next_receive_address);
  EXPECT_EQ(
      mojom::BitcoinAddress::New("bc1qwmrhe0ry500ptrhfwcvntglk8y0affaauvcp46",
                                 mojom::BitcoinKeyId::New(1, 9)),
      service.GetBitcoinAccountInfo(btc_acc->account_id)->next_change_address);
}

TEST_F(KeyringServiceUnitTest, GetBitcoinAddress) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletBitcoinFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto btc_acc = GetAccountUtils(&service).EnsureBtcAccount(0);
  ASSERT_TRUE(btc_acc);

  EXPECT_EQ(
      mojom::BitcoinAddress::New("bc1qhxgzmkmwvrlwvlfn4qe57lx2qdfg8phycnsarn",
                                 mojom::BitcoinKeyId::New(0, 7)),
      service.GetBitcoinAddress(btc_acc->account_id,
                                mojom::BitcoinKeyId::New(0, 7)));
  EXPECT_EQ(
      mojom::BitcoinAddress::New("bc1qwmrhe0ry500ptrhfwcvntglk8y0affaauvcp46",
                                 mojom::BitcoinKeyId::New(1, 9)),
      service.GetBitcoinAddress(btc_acc->account_id,
                                mojom::BitcoinKeyId::New(1, 9)));
}

TEST_F(KeyringServiceUnitTest, GetBitcoinAccountDiscoveryAddress) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletBitcoinFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  AccountUtils(&service).CreateWallet(kMnemonicAbandonAbandon,
                                      kTestWalletPassword);

  EXPECT_EQ(
      mojom::BitcoinAddress::New("bc1qhxgzmkmwvrlwvlfn4qe57lx2qdfg8phycnsarn",
                                 mojom::BitcoinKeyId::New(0, 7)),
      service.GetBitcoinAccountDiscoveryAddress(
          mojom::KeyringId::kBitcoin84, 0, mojom::BitcoinKeyId::New(0, 7)));
  EXPECT_EQ(
      mojom::BitcoinAddress::New("bc1qwmrhe0ry500ptrhfwcvntglk8y0affaauvcp46",
                                 mojom::BitcoinKeyId::New(1, 9)),
      service.GetBitcoinAccountDiscoveryAddress(
          mojom::KeyringId::kBitcoin84, 0, mojom::BitcoinKeyId::New(1, 9)));

  EXPECT_EQ(
      mojom::BitcoinAddress::New("bc1q7upazc2k8dwu5l84arl06zm7sjl0xlqgk6dey6",
                                 mojom::BitcoinKeyId::New(0, 7)),
      service.GetBitcoinAccountDiscoveryAddress(
          mojom::KeyringId::kBitcoin84, 10, mojom::BitcoinKeyId::New(0, 7)));
  EXPECT_EQ(
      mojom::BitcoinAddress::New("tb1qe90pd25ax8yjae79je9gfeuwtvje80yx0rt6ct",
                                 mojom::BitcoinKeyId::New(1, 9)),
      service.GetBitcoinAccountDiscoveryAddress(
          mojom::KeyringId::kBitcoin84Testnet, 100,
          mojom::BitcoinKeyId::New(1, 9)));
}

TEST_F(KeyringServiceUnitTest, GetBitcoinPubkey) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletBitcoinFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto btc_acc = GetAccountUtils(&service).EnsureBtcAccount(0);
  ASSERT_TRUE(btc_acc);

  auto pubkey1 = service.GetBitcoinPubkey(btc_acc->account_id,
                                          mojom::BitcoinKeyId::New(0, 7));
  ASSERT_TRUE(pubkey1);
  EXPECT_EQ(
      "0275CEEC11410AC8D730ACD0F99E50A530E1C28B1CF89133EC5F798FB675BDDC8E",
      base::HexEncode(*pubkey1));
  auto pubkey2 = service.GetBitcoinPubkey(btc_acc->account_id,
                                          mojom::BitcoinKeyId::New(1, 9));
  ASSERT_TRUE(pubkey2);
  EXPECT_EQ(
      "033712907E0A8F4793203935787397FDC81407B116D42626ABF142099783B964B1",
      base::HexEncode(*pubkey2));
}

TEST_F(KeyringServiceUnitTest, SignMessageByBitcoinKeyring) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletBitcoinFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto btc_acc = GetAccountUtils(&service).EnsureBtcAccount(0);
  ASSERT_TRUE(btc_acc);
  std::array<uint8_t, 32> message;
  message.fill('1');

  auto signature1 = service.SignMessageByBitcoinKeyring(
      btc_acc->account_id, mojom::BitcoinKeyId::New(0, 3), message);
  ASSERT_TRUE(signature1);
  EXPECT_EQ(
      "304402207901E3C494F6251CAB3EAEC330B1FCF8DA8B791B3BE8DAFB3B4432636BC0AFD6"
      "02206A3506A8AF666D9E6FE00FF2DBC80176A405390D84B501B8E740CB20BC191A85",
      base::HexEncode(*signature1));
  auto signature2 = service.SignMessageByBitcoinKeyring(
      btc_acc->account_id, mojom::BitcoinKeyId::New(1, 7), message);
  ASSERT_TRUE(signature2);
  EXPECT_EQ(
      "304402203794D7DAA283D56FFD09644649063D3BD1A6CED6F19BD6AC69D035B9F94629EF"
      "02202E78E2CBA60B164FF25F5FE71A2649B5788CABE6364417AC1AE7733EB7FFA566",
      base::HexEncode(*signature2));
}

TEST_F(KeyringServiceUnitTest, SignMessageByCardanoKeyring) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletCardanoFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto cardano_acc = GetAccountUtils(&service).EnsureAdaAccount(0);
  ASSERT_TRUE(cardano_acc);
  std::array<uint8_t, 32> message;
  message.fill('1');

  auto signature_pair = service.SignMessageByCardanoKeyring(
      cardano_acc->account_id,
      mojom::CardanoKeyId::New(mojom::CardanoKeyRole::kExternal, 3), message);
  ASSERT_TRUE(signature_pair);

  EXPECT_EQ(base::HexEncode(signature_pair->pubkey),
            "F339E3A7125516323A77477FBC3E36E2132CDC0743AFBC77D940C1BC065DBECF");
  EXPECT_EQ(base::HexEncode(signature_pair->signature),
            "BFA0F3DC0B052FF09FBFA1A4B5E7B23019F98735E3D21764A12C1105CB90CB22"
            "8DE8418C23139F92F6268E314A80B8FECF40C1B430AB218601CAB37B1EFF190B");

  signature_pair = service.SignMessageByCardanoKeyring(
      cardano_acc->account_id,
      mojom::CardanoKeyId::New(mojom::CardanoKeyRole::kInternal, 7), message);
  ASSERT_TRUE(signature_pair);

  EXPECT_EQ(base::HexEncode(signature_pair->pubkey),
            "BAA3656376527BCDD3292428A84E50CB9A18C638F234CA0E16BA265CC3C95282");
  EXPECT_EQ(base::HexEncode(signature_pair->signature),
            "08A1D98E9AC85EE0B3B6CF0388E81AE3C6177780232C36C20105C5DC15DE4CDB"
            "BA8E2B3310ADF7B648424305B437FF97AABD385508D9B2CAC9778A32641D2C0B");
}

TEST_F(KeyringServiceUnitTest, SignCip30MessageByCardanoKeyring) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletCardanoFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto cardano_acc = GetAccountUtils(&service).EnsureAdaAccount(0);
  ASSERT_TRUE(cardano_acc);
  auto message = base::byte_span_from_cstring("brave");

  const base::DictValue expected_dict = ParseJsonDict(
      R"({"key": ")"
      "a50101025839010fdc780023d8be7c9ff3a6bdc0d8d3b263bd0cc12448c40948efbf42e5"
      "57890352095f1cf6fd2b7d1a28e3c3cb029f48cf34ff890a28d176032720062158207ea0"
      "9a34aebb13c9841c71397b1cabfec5ddf950405293dee496cac2f437480a"
      R"(", "signature": ")"
      "845882a30127045839010fdc780023d8be7c9ff3a6bdc0d8d3b263bd0cc12448c40948ef"
      "bf42e557890352095f1cf6fd2b7d1a28e3c3cb029f48cf34ff890a28d176676164647265"
      "73735839010fdc780023d8be7c9ff3a6bdc0d8d3b263bd0cc12448c40948efbf42e55789"
      "0352095f1cf6fd2b7d1a28e3c3cb029f48cf34ff890a28d176a166686173686564f44562"
      "7261766558404da2b7552a3be11b2f4369a7f8063622081ccbe664bf74b148d6469ade55"
      "239fea08557bc17af95f29eef9067e1a0cc00de06b55b70727a1df3ab3556605550e"
      R"("})");

  auto signed_message = service.SignCip30MessageByCardanoKeyring(
      cardano_acc->account_id,
      mojom::CardanoKeyId::New(mojom::CardanoKeyRole::kExternal, 0), message);
  ASSERT_TRUE(signed_message);
  EXPECT_EQ(expected_dict, *signed_message);
}

TEST_F(KeyringServiceUnitTest, SignCip30MessageByCardanoKeyring_TestVectors) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletCardanoFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  AccountUtils(&service).CreateWallet(kMnemonicAbandonAbandon,
                                      kTestWalletPassword);
  auto cardano_acc = GetAccountUtils(&service).EnsureAdaAccount(0);
  ASSERT_TRUE(cardano_acc);

  std::string file_contents;

  ASSERT_TRUE(base::ReadFileToString(BraveWalletComponentsTestDataFolder()
                                         .AppendASCII("cardano")
                                         .AppendASCII("cardano_sdk_cip30")
                                         .AppendASCII("test_vectors.json"),
                                     &file_contents));

  auto test_items = base::test::ParseJsonList(file_contents);
  ASSERT_EQ(test_items.size(), 1000u);

  for (auto& test : test_items) {
    auto& test_dict = test.GetDict();
    auto* name = test_dict.FindString("test");
    ASSERT_TRUE(name);
    SCOPED_TRACE(testing::Message() << *name);

    auto* payload_hex = test_dict.FindString("payload");
    ASSERT_TRUE(payload_hex);
    std::vector<uint8_t> payload;
    if (!payload_hex->empty()) {
      ASSERT_TRUE(base::HexStringToBytes(*payload_hex, &payload));
    }
    auto key_index = test_dict.FindInt("keyIndex");
    ASSERT_TRUE(key_index);
    auto* expected_cip8_signature = test_dict.FindDict("cip8Signature");
    ASSERT_TRUE(expected_cip8_signature);

    auto signed_message = service.SignCip30MessageByCardanoKeyring(
        cardano_acc->account_id,
        mojom::CardanoKeyId::New(mojom::CardanoKeyRole::kExternal, *key_index),
        payload);
    ASSERT_TRUE(signed_message);
    ASSERT_EQ(*expected_cip8_signature, *signed_message);
  }
}

TEST_F(KeyringServiceUnitTest, UpdateNextUnusedAddressForZCashAccount) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto zec_acc = GetAccountUtils(&service).EnsureZecAccount(0);
  ASSERT_TRUE(zec_acc);
  EXPECT_EQ(mojom::ZCashKeyId::New(0, 0, 0),
            service.GetZCashAccountInfo(zec_acc->account_id)
                ->next_transparent_receive_address->key_id);
  EXPECT_EQ(mojom::ZCashKeyId::New(0, 1, 0),
            service.GetZCashAccountInfo(zec_acc->account_id)
                ->next_transparent_change_address->key_id);

  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, AccountsChanged());
  service.UpdateNextUnusedAddressForZCashAccount(zec_acc->account_id, 7,
                                                 std::nullopt);
  observer.WaitAndVerify();
  EXPECT_EQ(mojom::ZCashKeyId::New(0, 0, 7),
            service.GetZCashAccountInfo(zec_acc->account_id)
                ->next_transparent_receive_address->key_id);
  EXPECT_EQ(mojom::ZCashKeyId::New(0, 1, 0),
            service.GetZCashAccountInfo(zec_acc->account_id)
                ->next_transparent_change_address->key_id);
  EXPECT_CALL(observer, AccountsChanged());
  service.UpdateNextUnusedAddressForZCashAccount(zec_acc->account_id,
                                                 std::nullopt, 9);
  observer.WaitAndVerify();
  EXPECT_EQ(mojom::ZCashKeyId::New(0, 0, 7),
            service.GetZCashAccountInfo(zec_acc->account_id)
                ->next_transparent_receive_address->key_id);
  EXPECT_EQ(mojom::ZCashKeyId::New(0, 1, 9),
            service.GetZCashAccountInfo(zec_acc->account_id)
                ->next_transparent_change_address->key_id);
  EXPECT_CALL(observer, AccountsChanged()).Times(0);
  service.UpdateNextUnusedAddressForZCashAccount(zec_acc->account_id, 7, 9);
  observer.WaitAndVerify();
  EXPECT_EQ(mojom::ZCashKeyId::New(0, 0, 7),
            service.GetZCashAccountInfo(zec_acc->account_id)
                ->next_transparent_receive_address->key_id);
  EXPECT_EQ(mojom::ZCashKeyId::New(0, 1, 9),
            service.GetZCashAccountInfo(zec_acc->account_id)
                ->next_transparent_change_address->key_id);
}

TEST_F(KeyringServiceUnitTest, ZCashIronwoodSyncStateResetPref) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto zec_acc = GetAccountUtils(&service).EnsureZecAccount(0);
  ASSERT_TRUE(zec_acc);

  EXPECT_FALSE(service.GetZCashIronwoodSyncStateReset(zec_acc->account_id));

  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, AccountsChanged());
  EXPECT_TRUE(
      service.SetZCashIronwoodSyncStateReset(zec_acc->account_id, true));
  observer.WaitAndVerify();

  EXPECT_TRUE(service.GetZCashIronwoodSyncStateReset(zec_acc->account_id));

  const auto* account_metas = GetPrefForKeyringList(
      GetPrefs(), kAccountMetas, mojom::KeyringId::kZCashMainnet);
  ASSERT_TRUE(account_metas);
  ASSERT_EQ(1u, account_metas->size());
  const auto* account_dict = (*account_metas)[0].GetIfDict();
  ASSERT_TRUE(account_dict);
  EXPECT_TRUE(account_dict->FindBoolByDottedPath(kZcashIronwoodSyncStateReset));
}

// Generated using https://github.com/zcash/zcash-test-vectors
TEST_F(KeyringServiceUnitTest, GetOrchardRawBytes) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {
          {features::kBraveWalletZCashFeature,
           {{"zcash_shielded_transactions_enabled", "true"}}},
      },
      {}  // disabled features
  );

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));

  {
    auto actual =
        service
            .GetOrchardRawBytes(
                MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                        mojom::KeyringId::kZCashMainnet,
                                        mojom::AccountKind::kDerived, 2),
                mojom::ZCashKeyId::New(2, 0 /* external */, 0))
            .value();
    auto expected = OrchardAddrRawPart(
        {0x9d, 0x61, 0x35, 0xcc, 0x32, 0xd6, 0x79, 0x4d, 0x46, 0x70, 0x7f,
         0xe4, 0x10, 0x65, 0x9a, 0x46, 0xe5, 0x39, 0x6a, 0xae, 0x2b, 0x8a,
         0xc6, 0xc6, 0x7c, 0xb0, 0x13, 0x7e, 0x37, 0xb5, 0xb7, 0x98, 0x5b,
         0xc2, 0x86, 0xe1, 0xc7, 0xb1, 0xda, 0x40, 0x4a, 0x86, 0x35});
    EXPECT_EQ(expected, actual);
  }

  {
    auto actual =
        service
            .GetOrchardRawBytes(
                MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                        mojom::KeyringId::kZCashMainnet,
                                        mojom::AccountKind::kDerived, 1),
                mojom::ZCashKeyId::New(1, 0 /* external */, 3))
            .value();
    auto expected = OrchardAddrRawPart(
        {0x0f, 0xd0, 0x19, 0x37, 0x53, 0x52, 0xc9, 0x1c, 0xd1, 0x3e, 0xfb,
         0x0a, 0x5c, 0x1e, 0x0f, 0x75, 0xd1, 0x6d, 0x31, 0x2a, 0x76, 0x74,
         0x4f, 0xcf, 0x66, 0x74, 0x23, 0x5a, 0x26, 0x33, 0x76, 0x70, 0xc4,
         0xcc, 0x15, 0x0d, 0xb2, 0x22, 0x2d, 0xaf, 0x3b, 0xc1, 0x02});
    EXPECT_EQ(expected, actual);
  }

  {
    auto actual =
        service
            .GetOrchardRawBytes(
                MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                        mojom::KeyringId::kZCashMainnet,
                                        mojom::AccountKind::kDerived, 4),
                mojom::ZCashKeyId::New(4, 0 /* external */, 0))
            .value();
    auto expected = OrchardAddrRawPart(
        {0xfa, 0x12, 0x63, 0xd3, 0x8f, 0x3f, 0x10, 0x19, 0x60, 0x5e, 0xb7,
         0xe2, 0x7c, 0xf7, 0x4c, 0x03, 0x03, 0x41, 0x14, 0xf2, 0x71, 0x9f,
         0x71, 0xdc, 0x61, 0xb6, 0x52, 0xe3, 0x04, 0x12, 0x3f, 0x34, 0x78,
         0x75, 0x02, 0x25, 0x78, 0x2a, 0x4a, 0x2b, 0x80, 0x00, 0xab});
    EXPECT_EQ(expected, actual);
  }

  // Test testnet accounts using correct test vectors
  {
    auto actual =
        service
            .GetOrchardRawBytes(
                MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                        mojom::KeyringId::kZCashTestnet,
                                        mojom::AccountKind::kDerived, 4),
                mojom::ZCashKeyId::New(4, 0 /* external */, 0))
            .value();
    auto expected = OrchardAddrRawPart(
        {0xf1, 0x15, 0x36, 0x87, 0x51, 0x8a, 0x51, 0x98, 0xb6, 0xa8, 0xe4,
         0xe3, 0xee, 0x9b, 0x39, 0x06, 0x8e, 0x8e, 0xd8, 0xd7, 0xf6, 0x6c,
         0x6a, 0x4c, 0xf5, 0xc4, 0xee, 0xf7, 0x18, 0x60, 0x01, 0x3a, 0xab,
         0xd6, 0xf2, 0xb2, 0xd2, 0x87, 0xeb, 0x59, 0xc2, 0x54, 0x98});
    EXPECT_EQ(expected, actual);
  }

  {
    auto actual =
        service
            .GetOrchardRawBytes(
                MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                        mojom::KeyringId::kZCashTestnet,
                                        mojom::AccountKind::kDerived, 1),
                mojom::ZCashKeyId::New(1, 0 /* external */, 0))
            .value();
    auto expected = OrchardAddrRawPart(
        {0x2f, 0xea, 0xc2, 0x2c, 0x73, 0x52, 0xbc, 0x15, 0xf6, 0x13, 0x82,
         0xab, 0x11, 0xf1, 0x7f, 0x79, 0x67, 0x09, 0xe9, 0x0e, 0x10, 0xee,
         0x90, 0xe9, 0xf5, 0x8c, 0xb3, 0x02, 0x3d, 0x76, 0x84, 0x26, 0x6f,
         0x6b, 0x38, 0x06, 0x0c, 0x0b, 0x35, 0xe7, 0xb5, 0x6d, 0x83});
    EXPECT_EQ(expected, actual);
  }

  // Test that mainnet and testnet produce different raw bytes for the same
  // account/key indices This is expected behavior since testnet uses different
  // network parameters
  {
    auto mainnet_result =
        service
            .GetOrchardRawBytes(
                MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                        mojom::KeyringId::kZCashMainnet,
                                        mojom::AccountKind::kDerived, 0),
                mojom::ZCashKeyId::New(0, 0 /* external */, 0))
            .value();

    auto testnet_result =
        service
            .GetOrchardRawBytes(
                MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                        mojom::KeyringId::kZCashTestnet,
                                        mojom::AccountKind::kDerived, 0),
                mojom::ZCashKeyId::New(0, 0 /* external */, 0))
            .value();

    EXPECT_NE(mainnet_result, testnet_result);
  }
}

TEST_F(KeyringServiceUnitTest, GetOrchardRawBytes_ZCashDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndDisableFeature(features::kBraveWalletZCashFeature);

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));

  EXPECT_FALSE(service.GetOrchardRawBytes(
      MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                              mojom::KeyringId::kZCashMainnet,
                              mojom::AccountKind::kDerived, 1),
      mojom::ZCashKeyId::New(1, 0 /* external */, 3)));
}

TEST_F(KeyringServiceUnitTest, GetCardanoAccountInfo) {
  using mojom::CardanoAddress;
  using mojom::CardanoKeyId;
  using mojom::CardanoKeyRole::kExternal;
  using mojom::CardanoKeyRole::kInternal;

  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletCardanoFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto ada_acc = GetAccountUtils(&service).EnsureAdaAccount(0);
  ASSERT_TRUE(ada_acc);

  service.UpdateNextUnusedAddressForCardanoAccount(ada_acc->account_id, 7, 9);
  EXPECT_EQ(
      CardanoAddress::New(
          "addr1qy2klrtn9yawwdudw4avq0dhk70ujmj7jdluwhy7358npu8927ysx5sftuw0dlf"
          "t05dz3c7revpf7jx0xnlcjz3g69mqwrk490",
          CardanoKeyId::New(kExternal, 7)),
      service.GetCardanoAccountInfo(ada_acc->account_id)
          ->next_external_address);
  EXPECT_EQ(CardanoAddress::New(
                "addr1qyrrx9fp9krpk3qa8n777gw4d0fah3u3kwsell8qjx3h968927ysx5sft"
                "uw0dlft05dz3c7revpf7jx0xnlcjz3g69mqyhva2g",
                CardanoKeyId::New(kInternal, 9)),
            service.GetCardanoAccountInfo(ada_acc->account_id)
                ->next_internal_address);
}

TEST_F(KeyringServiceUnitTest, GetCardanoAddresses) {
  using mojom::CardanoAddress;
  using mojom::CardanoKeyId;
  using mojom::CardanoKeyRole::kExternal;
  using mojom::CardanoKeyRole::kInternal;

  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletCardanoFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));

  EXPECT_THAT(GetAccountUtils(&service).AllAdaAccounts(), testing::IsEmpty());

  auto added_account =
      AddAccount(&service, mojom::CoinType::ADA,
                 mojom::KeyringId::kCardanoMainnet, "Cadano Acc");

  ASSERT_THAT(GetAccountUtils(&service).AllAdaAccounts(), testing::SizeIs(1u));
  auto cardano_acc = GetAccountUtils(&service).AllAdaAccounts()[0]->Clone();
  EXPECT_EQ(cardano_acc, added_account);
  EXPECT_EQ(cardano_acc->address, "");
  EXPECT_EQ(cardano_acc->name, "Cadano Acc");
  EXPECT_EQ(cardano_acc->account_id->kind, mojom::AccountKind::kDerived);
  EXPECT_EQ(cardano_acc->account_id->coin, mojom::CoinType::ADA);
  EXPECT_EQ(cardano_acc->account_id->keyring_id,
            mojom::KeyringId::kCardanoMainnet);

  auto addresses = service.GetCardanoAddresses(cardano_acc->account_id);
  ASSERT_TRUE(addresses);
  ASSERT_EQ(addresses->size(), 2u);  // 1 receive + 1 change for fresh account.
  EXPECT_EQ(
      addresses->at(0),
      CardanoAddress::New("addr1qy8ac7qqy0vtulyl7wntmsxc6wex80gvcyjy33qffrhm7sh"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mq4afdhv",
                          CardanoKeyId::New(kExternal, 0)));
  EXPECT_EQ(
      addresses->at(1),
      CardanoAddress::New("addr1qykhadtnvjpkxh76xgr0mu4huc9tg800x2sxsqemn9uz8jh"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mq28kufu",
                          CardanoKeyId::New(kInternal, 0)));

  service.UpdateNextUnusedAddressForCardanoAccount(cardano_acc->account_id, 1,
                                                   std::nullopt);
  addresses = service.GetCardanoAddresses(cardano_acc->account_id);
  ASSERT_TRUE(addresses);
  ASSERT_EQ(addresses->size(), 3u);  // +1 receive .
  EXPECT_EQ(
      addresses->at(0),
      CardanoAddress::New("addr1qy8ac7qqy0vtulyl7wntmsxc6wex80gvcyjy33qffrhm7sh"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mq4afdhv",
                          CardanoKeyId::New(kExternal, 0)));
  EXPECT_EQ(
      addresses->at(1),
      CardanoAddress::New("addr1qyz85693g4fr8c55mfyxhae8j2u04pydxrgqr73vmwpx3a8"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mqu2c0f9",
                          CardanoKeyId::New(kExternal, 1)));
  EXPECT_EQ(
      addresses->at(2),
      CardanoAddress::New("addr1qykhadtnvjpkxh76xgr0mu4huc9tg800x2sxsqemn9uz8jh"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mq28kufu",
                          CardanoKeyId::New(kInternal, 0)));

  service.UpdateNextUnusedAddressForCardanoAccount(cardano_acc->account_id,
                                                   std::nullopt, 1);
  addresses = service.GetCardanoAddresses(cardano_acc->account_id);
  ASSERT_TRUE(addresses);
  ASSERT_EQ(addresses->size(), 4u);  // + 1 change.
  EXPECT_EQ(
      addresses->at(0),
      CardanoAddress::New("addr1qy8ac7qqy0vtulyl7wntmsxc6wex80gvcyjy33qffrhm7sh"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mq4afdhv",
                          CardanoKeyId::New(kExternal, 0)));
  EXPECT_EQ(
      addresses->at(1),
      CardanoAddress::New("addr1qyz85693g4fr8c55mfyxhae8j2u04pydxrgqr73vmwpx3a8"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mqu2c0f9",
                          CardanoKeyId::New(kExternal, 1)));
  EXPECT_EQ(
      addresses->at(2),
      CardanoAddress::New("addr1qykhadtnvjpkxh76xgr0mu4huc9tg800x2sxsqemn9uz8jh"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mq28kufu",
                          CardanoKeyId::New(kInternal, 0)));
  EXPECT_EQ(
      addresses->at(3),
      CardanoAddress::New("addr1q82yuszh972054meuuqdhm9ll4q995863nhunk2flpaua48"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mqzc4y8x",
                          CardanoKeyId::New(kInternal, 1)));
  service.UpdateNextUnusedAddressForCardanoAccount(cardano_acc->account_id, 5,
                                                   5);
  addresses = service.GetCardanoAddresses(cardano_acc->account_id);
  ASSERT_TRUE(addresses);
  ASSERT_EQ(addresses->size(), 12u);  // 6 receive + 6 change.
  EXPECT_EQ(
      addresses->at(6),
      CardanoAddress::New("addr1qykhadtnvjpkxh76xgr0mu4huc9tg800x2sxsqemn9uz8jh"
                          "927ysx5sftuw0dlft05dz3c7revpf7jx0xnlcjz3g69mq28kufu",
                          CardanoKeyId::New(kInternal, 0)));
}

TEST_F(KeyringServiceUnitTest, GetCardanoAddress) {
  using mojom::CardanoAddress;
  using mojom::CardanoKeyId;
  using mojom::CardanoKeyRole::kExternal;
  using mojom::CardanoKeyRole::kInternal;

  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletCardanoFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto ada_acc = GetAccountUtils(&service).EnsureAdaAccount(0);
  ASSERT_TRUE(ada_acc);

  EXPECT_EQ(
      CardanoAddress::New(
          "addr1qy2klrtn9yawwdudw4avq0dhk70ujmj7jdluwhy7358npu8927ysx5sftuw0dlf"
          "t05dz3c7revpf7jx0xnlcjz3g69mqwrk490",
          CardanoKeyId::New(kExternal, 7)),
      service.GetCardanoAddress(ada_acc->account_id,
                                CardanoKeyId::New(kExternal, 7)));
  EXPECT_EQ(
      CardanoAddress::New(
          "addr1qyrrx9fp9krpk3qa8n777gw4d0fah3u3kwsell8qjx3h968927ysx5sftuw0dlf"
          "t05dz3c7revpf7jx0xnlcjz3g69mqyhva2g",
          CardanoKeyId::New(kInternal, 9)),
      service.GetCardanoAddress(ada_acc->account_id,
                                CardanoKeyId::New(kInternal, 9)));
}

TEST_F(KeyringServiceUnitTest, UnlockWaitsForZCashKeyrings) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  auto zec_acc = GetAccountUtils(&service).EnsureZecAccount(0);
  ASSERT_TRUE(zec_acc);

  service.Lock();
  ASSERT_TRUE(service.IsLockedSync());

  TestFuture<bool> unlock_future;
  service.Unlock("brave", unlock_future.GetCallback());
  EXPECT_FALSE(unlock_future.IsReady());
  // Still locked until keyrings are created.
  EXPECT_TRUE(service.IsLockedSync());
  EXPECT_FALSE(service.GetZCashAddress(zec_acc->account_id,
                                       *mojom::ZCashKeyId::New(0, 0, 0)));

  EXPECT_TRUE(unlock_future.Get());
  EXPECT_FALSE(service.IsLockedSync());
  auto address = service.GetZCashAddress(zec_acc->account_id,
                                         *mojom::ZCashKeyId::New(0, 0, 0));
  ASSERT_TRUE(address);
  EXPECT_FALSE(address->address_string.empty());
}

TEST_F(KeyringServiceUnitTest, LockCancelsInFlightZCashKeyringCreation) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));

  service.Lock();
  ASSERT_TRUE(service.IsLockedSync());

  TestFuture<bool> unlock_future;
  service.Unlock("brave", unlock_future.GetCallback());
  EXPECT_FALSE(unlock_future.IsReady());

  service.Lock();
  EXPECT_TRUE(service.IsLockedSync());
  EXPECT_FALSE(unlock_future.Get());
}

TEST_F(KeyringServiceUnitTest, UnlockRejectedWhileUnlockInProgress) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  service.Lock();

  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, Unlocked()).Times(1);

  TestFuture<bool> first;
  TestFuture<bool> second;
  service.Unlock("brave", first.GetCallback());
  service.Unlock("brave", second.GetCallback());
  EXPECT_FALSE(second.Get());
  EXPECT_FALSE(first.IsReady());

  EXPECT_TRUE(first.Get());
  EXPECT_FALSE(service.IsLockedSync());
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, LockCancelsInFlightRestore) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  TestFuture<bool> restore_future;
  service.RestoreWalletAsync(kMnemonicAbandonAbandon, "brave", false,
                             restore_future.GetCallback());
  EXPECT_FALSE(restore_future.IsReady());

  service.Lock();
  EXPECT_FALSE(restore_future.Get());
  EXPECT_FALSE(service.IsWalletCreatedSync());

  // A new restore is accepted once the cancelled one is gone.
  EXPECT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  EXPECT_TRUE(service.IsWalletCreatedSync());
}

TEST_F(KeyringServiceUnitTest, ResetCancelsInFlightRestore) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());

  TestFuture<bool> restore_future;
  service.RestoreWalletAsync(kMnemonicAbandonAbandon, "brave", false,
                             restore_future.GetCallback());
  EXPECT_FALSE(restore_future.IsReady());

  service.Reset();
  EXPECT_FALSE(restore_future.Get());
  EXPECT_FALSE(service.IsWalletCreatedSync());
}

TEST_F(KeyringServiceUnitTest, LockDuringUnlockDoesNotNotifyLocked) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  service.Lock();

  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, Unlocked()).Times(0);
  EXPECT_CALL(observer, Locked()).Times(0);

  TestFuture<bool> unlock_future;
  service.Unlock("brave", unlock_future.GetCallback());
  service.Lock();
  EXPECT_FALSE(unlock_future.Get());
  EXPECT_TRUE(service.IsLockedSync());
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, RecoverWalletDuringUnlockKeepsPrefs) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  service.Lock();
  const std::string salt = GetPrefs()->GetString(kBraveWalletEncryptorSalt);

  TestFuture<bool> unlock_future;
  service.Unlock("brave", unlock_future.GetCallback());

  TestFuture<mojom::RecoverWalletResult> recover_future;
  service.RecoverWallet(kMnemonicAbandonAbandon, "new_password", false, true,
                        recover_future.GetCallback());
  EXPECT_EQ(recover_future.Get(), mojom::RecoverWalletResult::kInternalError);
  EXPECT_EQ(salt, GetPrefs()->GetString(kBraveWalletEncryptorSalt));

  EXPECT_TRUE(unlock_future.Get());
  EXPECT_TRUE(ValidatePassword(&service, "brave"));
}

TEST_F(KeyringServiceUnitTest, UnlockWhileUnlockedKeepsKeyrings) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  ASSERT_FALSE(service.IsLockedSync());

  TestFuture<bool> wrong_password;
  service.Unlock("wrong", wrong_password.GetCallback());
  EXPECT_FALSE(wrong_password.Get());
  EXPECT_FALSE(service.IsLockedSync());

  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, Unlocked()).Times(1);
  TestFuture<bool> unlock_future;
  service.Unlock("brave", unlock_future.GetCallback());
  // Completes without rebuilding keyrings, so the wallet never looks locked.
  EXPECT_TRUE(unlock_future.IsReady());
  EXPECT_TRUE(unlock_future.Get());
  EXPECT_FALSE(service.IsLockedSync());
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, LockWithoutWalletDoesNotNotify) {
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_FALSE(service.IsWalletCreatedSync());

  NiceMock<TestKeyringServiceObserver> observer(service);
  EXPECT_CALL(observer, Locked()).Times(0);
  service.Lock();
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, RecoverWalletNotifiesAfterUnlock) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  ASSERT_TRUE(
      RestoreWallet(&service, kMnemonicDivideCruise, "old password", false));
  ASSERT_FALSE(service.IsWalletBackedUpSync());
  service.Lock();

  NiceMock<TestKeyringServiceObserver> observer(service);
  {
    testing::InSequence sequence;
    EXPECT_CALL(observer, Unlocked());
    EXPECT_CALL(observer, BackedUp()).WillOnce([&] {
      EXPECT_FALSE(service.IsLockedSync());
    });
  }
  EXPECT_EQ(RecoverWallet(&service, kMnemonicDivideCruise, "new password",
                          false, false),
            mojom::RecoverWalletResult::kSuccess);
  observer.WaitAndVerify();
}

TEST_F(KeyringServiceUnitTest, DestroyDuringRestoreClearsPrefs) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  TestFuture<bool> restore_future;
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    service.RestoreWalletAsync(kMnemonicAbandonAbandon, "brave", false,
                               restore_future.GetCallback());
    ASSERT_FALSE(restore_future.IsReady());
    ASSERT_TRUE(GetPrefs()->HasPrefPath(kBraveWalletMnemonic));
  }

  // The callback is dropped rather than run during destruction.
  EXPECT_FALSE(restore_future.IsReady());
  EXPECT_FALSE(GetPrefs()->HasPrefPath(kBraveWalletMnemonic));
  EXPECT_FALSE(GetPrefs()->HasPrefPath(kBraveWalletEncryptorSalt));
}

TEST_F(KeyringServiceUnitTest, DestroyDuringUnlockKeepsPrefs) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    ASSERT_TRUE(
        RestoreWallet(&service, kMnemonicAbandonAbandon, "brave", false));
  }

  TestFuture<bool> unlock_future;
  {
    KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
    service.Unlock("brave", unlock_future.GetCallback());
    ASSERT_FALSE(unlock_future.IsReady());
  }

  EXPECT_FALSE(unlock_future.IsReady());
  EXPECT_TRUE(GetPrefs()->HasPrefPath(kBraveWalletMnemonic));
  KeyringService service(json_rpc_service(), GetPrefs(), GetLocalState());
  EXPECT_TRUE(service.IsWalletCreatedSync());
}

}  // namespace brave_wallet
