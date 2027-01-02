/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/polkadot/polkadot_dapp_utils.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/strings/string_util.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_dapp_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/test_utils.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"  // IWYU pragma: keep
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

namespace brave_wallet {

class PolkadotDappUtilsUnitTest : public testing::Test {
 public:
  PolkadotDappUtilsUnitTest() {
    feature_list_.InitWithFeaturesAndParameters(
        {{features::kBraveWalletPolkadotFeature,
          {{"polkadot_dapp_support", "true"}}}},
        {});
  }

  void SetUp() override {
    RegisterLocalStatePrefs(local_state_.registry());
    RegisterProfilePrefs(prefs_.registry());
    RegisterProfilePrefsForMigration(prefs_.registry());

    brave_wallet_service_ = std::make_unique<BraveWalletService>(
        url_loader_factory_.GetSafeWeakWrapper(),
        TestBraveWalletServiceDelegate::Create(), &prefs_, &local_state_);
  }

  void CreateWallet() {
    AccountUtils(keyring_service())
        .CreateWallet(kMnemonicDivideCruise, kTestWalletPassword);
  }

  mojom::AccountInfoPtr AddAccount(
      mojom::KeyringId keyring_id = mojom::KeyringId::kPolkadotMainnet,
      uint32_t index = 0) {
    return AccountUtils(keyring_service()).EnsureAccount(keyring_id, index);
  }

  void SelectAccount(const mojom::AccountInfoPtr& account) {
    ASSERT_TRUE(
        keyring_service()->SetSelectedAccountSync(account->account_id.Clone()));
  }

  // Builds a single-element AccountId vector (AccountIdPtr is move-only, so
  // braced-init-list syntax doesn't work).
  static std::vector<mojom::AccountIdPtr> AccountIdVector(
      const mojom::AccountIdPtr& id) {
    std::vector<mojom::AccountIdPtr> result;
    result.push_back(id.Clone());
    return result;
  }

  static std::vector<mojom::AccountIdPtr> AccountIdVector(
      const mojom::AccountIdPtr& first,
      const mojom::AccountIdPtr& second) {
    std::vector<mojom::AccountIdPtr> result;
    result.push_back(first.Clone());
    result.push_back(second.Clone());
    return result;
  }

  // The selected dapp account is persisted as this string identifier, so tests
  // checking the pref value need it.
  std::string PermissionIdentifier(const mojom::AccountInfoPtr& account) {
    return GetAccountPermissionIdentifier(account->account_id);
  }

  KeyringService* keyring_service() {
    return brave_wallet_service_->keyring_service();
  }

  sync_preferences::TestingPrefServiceSyncable* prefs() { return &prefs_; }

 private:
  base::test::TaskEnvironment task_environment_;
  base::test::ScopedFeatureList feature_list_;

  sync_preferences::TestingPrefServiceSyncable prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;
  network::TestURLLoaderFactory url_loader_factory_;
  std::unique_ptr<BraveWalletService> brave_wallet_service_;
};

TEST_F(PolkadotDappUtilsUnitTest, DappAccountIds_NoWallet) {
  EXPECT_THAT(GetPolkadotDappAccountIds(keyring_service()), testing::IsEmpty());
}

TEST_F(PolkadotDappUtilsUnitTest, DappAccountIds_NoPolkadotAccounts) {
  // DOT accounts aren't created by default.

  CreateWallet();

  EXPECT_THAT(GetPolkadotDappAccountIds(keyring_service()), testing::IsEmpty());
}

TEST_F(PolkadotDappUtilsUnitTest, DappAccountIds_MainnetAndImported) {
  CreateWallet();
  auto derived = AddAccount(mojom::KeyringId::kPolkadotMainnet);
  auto imported = AddAccount(mojom::KeyringId::kPolkadotImport);
  ASSERT_TRUE(derived);
  ASSERT_TRUE(imported);

  // Testnet and mainnet accounts share keypairs, so exposing a testnet account
  // to a dapp would give a false sense of separation. See
  // `PolkadotProviderImpl`.
  ASSERT_TRUE(AddAccount(mojom::KeyringId::kPolkadotTestnet));
  ASSERT_TRUE(AddAccount(mojom::KeyringId::kPolkadotImportTestnet));

  EXPECT_THAT(GetPolkadotDappAccountIds(keyring_service()),
              testing::UnorderedElementsAre(EqualsMojo(derived->account_id),
                                            EqualsMojo(imported->account_id)));
}

TEST_F(PolkadotDappUtilsUnitTest, PreferredAccount_NoAllowedAccounts) {
  CreateWallet();
  ASSERT_TRUE(AddAccount());

  EXPECT_FALSE(GetPolkadotPreferredDappAccount(
      keyring_service(),
      /*allowed_accounts=*/std::vector<mojom::AccountIdPtr>{}));
}

TEST_F(PolkadotDappUtilsUnitTest, PreferredAccount_SelectedAccountWins) {
  CreateWallet();
  auto first = AddAccount(mojom::KeyringId::kPolkadotMainnet, 0);
  auto second = AddAccount(mojom::KeyringId::kPolkadotMainnet, 1);
  ASSERT_TRUE(first);
  ASSERT_TRUE(second);
  SelectAccount(second);

  ASSERT_EQ(prefs()
                ->FindPreference(kBraveWalletSelectedDotDappAccount)
                ->GetValue()
                ->GetString(),
            PermissionIdentifier(second));

  EXPECT_THAT(GetPolkadotPreferredDappAccount(
                  keyring_service(),
                  AccountIdVector(first->account_id, second->account_id)),
              EqualsMojo(second->account_id));

  auto imported = AddAccount(mojom::KeyringId::kPolkadotImport);
  ASSERT_TRUE(imported);
  SelectAccount(imported);

  ASSERT_EQ(prefs()
                ->FindPreference(kBraveWalletSelectedDotDappAccount)
                ->GetValue()
                ->GetString(),
            PermissionIdentifier(imported));

  EXPECT_THAT(GetPolkadotPreferredDappAccount(
                  keyring_service(), AccountIdVector(imported->account_id)),
              EqualsMojo(imported->account_id));
}

TEST_F(PolkadotDappUtilsUnitTest,
       PreferredAccount_SelectedNotAllowedFallsBack) {
  CreateWallet();
  auto first = AddAccount(mojom::KeyringId::kPolkadotMainnet, 0);
  auto second = AddAccount(mojom::KeyringId::kPolkadotMainnet, 1);
  ASSERT_TRUE(first);
  ASSERT_TRUE(second);
  SelectAccount(second);

  EXPECT_THAT(GetPolkadotPreferredDappAccount(
                  keyring_service(), AccountIdVector(first->account_id)),
              EqualsMojo(first->account_id));
}

TEST_F(PolkadotDappUtilsUnitTest, PreferredAccount_NoSelectionFallsBack) {
  // Adding the testnet account selects it for DOT, and
  // `GetSelectedPolkadotDappAccount` only looks at the mainnet and import
  // keyrings, so there is no selected dapp account to prefer.

  CreateWallet();
  auto mainnet = AddAccount(mojom::KeyringId::kPolkadotMainnet);
  ASSERT_TRUE(mainnet);

  ASSERT_TRUE(AddAccount(mojom::KeyringId::kPolkadotTestnet));
  ASSERT_FALSE(keyring_service()->GetSelectedPolkadotDappAccount());

  EXPECT_THAT(GetPolkadotPreferredDappAccount(
                  keyring_service(), AccountIdVector(mainnet->account_id)),
              EqualsMojo(mainnet->account_id));
}

TEST_F(PolkadotDappUtilsUnitTest, PreferredAccount_UnknownAllowedAccount) {
  CreateWallet();
  ASSERT_TRUE(AddAccount());

  EXPECT_FALSE(GetPolkadotPreferredDappAccount(
      keyring_service(),
      AccountIdVector(MakeIndexBasedAccountId(
          mojom::CoinType::DOT, mojom::KeyringId::kPolkadotMainnet,
          mojom::AccountKind::kDerived, 999))));
}

TEST_F(PolkadotDappUtilsUnitTest, PreferredAccount_TestnetAllowedAccount) {
  // Assume we somehow have slipped a testnet account in accidentally.

  CreateWallet();
  auto testnet = AddAccount(mojom::KeyringId::kPolkadotTestnet);
  auto imported_testnet = AddAccount(mojom::KeyringId::kPolkadotImportTestnet);
  ASSERT_TRUE(testnet);
  ASSERT_TRUE(imported_testnet);

  EXPECT_FALSE(GetPolkadotPreferredDappAccount(
      keyring_service(),
      AccountIdVector(testnet->account_id, imported_testnet->account_id)));
}

TEST_F(PolkadotDappUtilsUnitTest, MakeInjectedAccount) {
  CreateWallet();
  auto account = AddAccount();
  ASSERT_TRUE(account);

  auto injected = MakePolkadotInjectedAccount(*account);
  ASSERT_TRUE(injected);
  EXPECT_EQ(injected->address, account->address);
  EXPECT_EQ(injected->name, kPolkadotObfuscatedAccountName);
  EXPECT_EQ(injected->type, kPolkadotSr25519KeypairType);
  EXPECT_FALSE(injected->genesis_hash);
}

TEST_F(PolkadotDappUtilsUnitTest, HumanCallIsRestricted_Ss58Recipient) {
  // Prove that ss58 encoding of the same public key does not affect our
  // restricted address detection.

  constexpr char kAliceOnPolkadot[] =
      "15oF4uVJwmo4TdGW7VfQxNLavjCXviqxT9S1MgbjMNHr6Sp5";
  constexpr char kAliceOnSubstrate[] =
      "5GrwvaEF5zXb26Fz9rcQpDWS57CtERHpNehXCPcNoHGKutQY";

  const std::string transfer_to_alice = absl::StrFormat(
      R"({
        "args": {
          "dest": { "Id": "%s" },
          "value": "1,000,000,000"
        },
        "method": "transferKeepAlive",
        "section": "balances"
      })",
      kAliceOnPolkadot);

  auto ss58_alice_polkadot = Ss58Address::Decode(kAliceOnPolkadot);
  ASSERT_TRUE(ss58_alice_polkadot);

  auto ss58_alice_substrate = Ss58Address::Decode(kAliceOnSubstrate);
  ASSERT_TRUE(ss58_alice_substrate);

  EXPECT_EQ(ss58_alice_polkadot->public_key, ss58_alice_substrate->public_key);

  {
    BlockchainRegistry::ScopedRestrictedAddressesForTesting restricted(
        {kAliceOnPolkadot});
    EXPECT_TRUE(PolkadotHumanCallIsRestricted(transfer_to_alice));
  }

  {
    BlockchainRegistry::ScopedRestrictedAddressesForTesting restricted(
        {kAliceOnSubstrate});
    EXPECT_TRUE(PolkadotHumanCallIsRestricted(transfer_to_alice));
  }

  {
    // Random valid address.
    BlockchainRegistry::ScopedRestrictedAddressesForTesting restricted(
        {"16cM3vo8Ay8g9PxEaHFG2HZmZ8TYHf4gYAjBm3zAjezTCUMt"});
    EXPECT_FALSE(PolkadotHumanCallIsRestricted(transfer_to_alice));
  }

  {
    BlockchainRegistry::ScopedRestrictedAddressesForTesting restricted({});
    EXPECT_FALSE(PolkadotHumanCallIsRestricted(transfer_to_alice));
  }
}

TEST_F(PolkadotDappUtilsUnitTest, HumanCallIsRestricted_XcmJunctions) {
  // A `polkadotXcm.execute` as `toHuman()` writes it, trimmed from a real
  // Asset Hub to Ethereum transfer here:
  // https://assethub-polkadot.subscan.io/extrinsic/21550016-2.
  // The beneficiary on the Substrate side is an `AccountId32` junction holding
  // Alice's raw public key, the one on the Ethereum side an `AccountKey20`
  // junction, and `SetTopic` carries 32 bytes that are a hash rather than an
  // account.

  constexpr char kAlicePublicKey[] =
      "0xd43593c715fdd31c61141abd04a99fd6822c8558854ccde39a5684e7a56da27d";
  constexpr char kEvmBeneficiary[] =
      "0x83cf32ace9e4c47165934f9a695fc23f96dee73d";
  constexpr char kTopic[] =
      "0xcb4f8d0d25b94af68380348f8eea289c3183f0f0bcb2a1fa2ee9ee89434eba01";

  const std::string xcm_human_call = base::ReplaceStringPlaceholders(
      R"({
  "args": {
    "message": {
      "V5": [
        {"WithdrawAsset": [{
          "id": {"parents": "1", "interior": "Here"},
          "fun": {"Fungible": "64,013,546,761"}
        }]},
        {"DepositAsset": {
          "assets": {"Wild": {"AllCounted": "2"}},
          "beneficiary": {"parents": "0", "interior": {"X1": [
            {"AccountId32": {"network": null, "id": "$1"}}
          ]}}
        }},
        {"InitiateTransfer": {
          "destination": {"parents": "2", "interior": "Here"},
          "remoteXcm": [{"DepositAsset": {
            "assets": {"Wild": {"AllCounted": "3"}},
            "beneficiary": {"parents": "0", "interior": {"X1": [
              {"AccountKey20": {"network": null, "key": "$2"}}
            ]}}
          }}]
        }},
        {"SetTopic": "$3"}
      ]
    }
  },
  "method": "execute",
  "section": "polkadotXcm"
})",
      {kAlicePublicKey, kEvmBeneficiary, kTopic}, nullptr);

  {
    // Alice's key on Polkadot.
    BlockchainRegistry::ScopedRestrictedAddressesForTesting restricted(
        {"15oF4uVJwmo4TdGW7VfQxNLavjCXviqxT9S1MgbjMNHr6Sp5"});
    EXPECT_TRUE(PolkadotHumanCallIsRestricted(xcm_human_call));
  }

  {
    // Our ETH benficiary is the restricted entity.
    BlockchainRegistry::ScopedRestrictedAddressesForTesting restricted(
        {"0x83CF32ACE9E4C47165934F9A695FC23F96DEE73D"});
    EXPECT_TRUE(PolkadotHumanCallIsRestricted(xcm_human_call));
  }

  {
    // Neither Alice nor the EVM benificiary are included in the restricted
    // list.
    BlockchainRegistry::ScopedRestrictedAddressesForTesting restricted(
        {"16cM3vo8Ay8g9PxEaHFG2HZmZ8TYHf4gYAjBm3zAjezTCUMt",
         "0xb9ef770b6a5e12e45983c5d80545258aa38f3b78"});
    EXPECT_FALSE(PolkadotHumanCallIsRestricted(xcm_human_call));
  }
}

TEST_F(PolkadotDappUtilsUnitTest, HumanCallIsRestricted_Unreadable) {
  BlockchainRegistry::ScopedRestrictedAddressesForTesting restricted(
      {"15oF4uVJwmo4TdGW7VfQxNLavjCXviqxT9S1MgbjMNHr6Sp5"});

  EXPECT_TRUE(PolkadotHumanCallIsRestricted(""));
  EXPECT_TRUE(PolkadotHumanCallIsRestricted("not json"));

  EXPECT_FALSE(PolkadotHumanCallIsRestricted("{}"));
}

TEST_F(PolkadotDappUtilsUnitTest, SignaturePayloadMatchesCall) {
  // A `balances.transferKeepAlive` call, followed by the bytes the signed
  // extensions contribute.
  constexpr char kPayloadJson[] = R"({"method":"0x0503001234"})";
  const std::vector<uint8_t> call = {0x05, 0x03, 0x00, 0x12, 0x34};

  auto payload = call;
  payload.insert(payload.end(), {0xaa, 0xbb});
  EXPECT_TRUE(PolkadotSignaturePayloadMatchesCall(payload, kPayloadJson));

  // The call the dapp declared has to be the payload's prefix, not merely
  // present somewhere in it.
  std::vector<uint8_t> shifted = {0xaa};
  shifted.insert(shifted.end(), call.begin(), call.end());
  EXPECT_FALSE(PolkadotSignaturePayloadMatchesCall(shifted, kPayloadJson));

  // A different call entirely.
  EXPECT_FALSE(PolkadotSignaturePayloadMatchesCall(
      payload, R"({"method":"0x0503009999"})"));

  // Signed extensions always follow the call, so a payload that is only the
  // call is not a payload.
  EXPECT_FALSE(PolkadotSignaturePayloadMatchesCall(call, kPayloadJson));
  EXPECT_FALSE(PolkadotSignaturePayloadMatchesCall({}, kPayloadJson));

  // Nothing to pin the payload to.
  EXPECT_FALSE(PolkadotSignaturePayloadMatchesCall(payload, "not json"));
  EXPECT_FALSE(PolkadotSignaturePayloadMatchesCall(payload, "{}"));
  EXPECT_FALSE(
      PolkadotSignaturePayloadMatchesCall(payload, R"({"method":"0x"})"));
  EXPECT_FALSE(
      PolkadotSignaturePayloadMatchesCall(payload, R"({"method":"zzzz"})"));
}

TEST_F(PolkadotDappUtilsUnitTest, MakeSignerSignatureHex) {
  std::array<uint8_t, kSr25519SignatureSize> signature = {};
  signature.fill(uint8_t{0xab});

  std::string expected = "0x01";
  for (size_t i = 0; i < kSr25519SignatureSize; ++i) {
    expected += "ab";
  }

  // The leading `01` is `MultiSignature::Sr25519`'s variant index, without
  // which polkadot-js reads the signature as the wrong variant.
  EXPECT_EQ(MakePolkadotSignerSignatureHex(signature), expected);
}

}  // namespace brave_wallet
