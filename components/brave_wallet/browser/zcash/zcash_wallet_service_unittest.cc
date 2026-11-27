/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/zcash/zcash_wallet_service.h"

#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/bind.h"
#include "base/test/mock_callback.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/scoped_run_loop_timeout.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/threading/sequence_bound.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/internal/orchard_bundle_manager.h"
#include "brave/components/brave_wallet/browser/internal/orchard_sync_state.h"
#include "brave/components/brave_wallet/browser/internal/orchard_test_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/zcash/rust/orchard_test_utils.h"
#include "brave/components/brave_wallet/browser/zcash/v5_zcash_serializer.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_auto_sync_manager.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_complete_transaction_task_v5.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_rpc.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_test_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "brave/components/services/brave_wallet/public/mojom/zcash_decoder.mojom.h"
#include "build/build_config.h"
#include "components/grit/brave_components_strings.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"

using testing::_;
using testing::Eq;
using testing::SaveArg;
using testing::Truly;

namespace brave_wallet {

namespace {

constexpr char kGateJuniorMnemonic[] =
    "gate junior chunk maple cage select orange circle price air tortoise "
    "jelly art frequent fence middle ice moral wage toddler attitude sign "
    "lesson grain";

constexpr uint32_t kDefaultCommitmentSeed = 1;

#if !BUILDFLAG(IS_ANDROID)
constexpr char kLuxuryReformMnemonic[] =
    "luxury reform inner vanish palace addict alter control casino bean "
    "metal two banner fatigue type sponsor sun plunge hotel shadow host "
    "health cabbage tomato";

constexpr size_t kShieldFundsIronwoodRandomSeed = 989841u;
constexpr size_t kShieldFundsNetworkErrorRandomSeed = 70972u;
constexpr size_t kSendShieldedFundsIronwoodRandomSeed = 4437897u;
constexpr size_t kOrchardToIronwoodRandomSeed = 7657542u;
constexpr size_t kShieldAllFundsIronwoodRandomSeed = 4437897u;
constexpr size_t kIronwoodToTransparentRandomSeed = 23423u;
constexpr size_t kUnshieldFundsRandomSeed = 55595u;
#endif

std::array<uint8_t, 32> GetTxId(const std::string& hex_string) {
  std::vector<uint8_t> vec;
  std::array<uint8_t, 32> sized_vec;

  base::HexStringToBytes(hex_string, &vec);
  std::reverse(vec.begin(), vec.end());
  std::copy_n(vec.begin(), 32, sized_vec.begin());
  return sized_vec;
}

#if !BUILDFLAG(IS_ANDROID)
void AppendMerklePath(OrchardNoteWitness& witness, const std::string& hex) {
  OrchardMerkleHash hash;
  base::span(hash).copy_from(*PrefixedHexStringToBytes(hex));
  witness.merkle_path.push_back(hash);
}
#endif

class MockZCashRPC : public ZCashRpc {
 public:
  MockZCashRPC() : ZCashRpc(nullptr, nullptr) {}
  ~MockZCashRPC() override {}
  MOCK_METHOD3(GetUtxoList,
               void(const std::string& chain_id,
                    const std::string& address,
                    GetUtxoListCallback callback));

  MOCK_METHOD2(GetLatestBlock,
               void(const std::string& chain_id,
                    GetLatestBlockCallback callback));

  MOCK_METHOD3(GetTransaction,
               void(const std::string& chain_id,
                    const std::string& tx_hash,
                    GetTransactionCallback callback));

  MOCK_METHOD3(SendTransaction,
               void(const std::string& chain_id,
                    base::span<const uint8_t> data,
                    SendTransactionCallback callback));

  MOCK_METHOD5(IsKnownAddress,
               void(const std::string& chain_id,
                    const std::string& addr,
                    uint64_t block_start,
                    uint64_t block_end,
                    IsKnownAddressCallback callback));

  MOCK_METHOD2(GetLatestTreeState,
               void(const std::string& chain_id,
                    GetTreeStateCallback callback));

  MOCK_METHOD3(GetTreeState,
               void(const std::string& chain_id,
                    zcash::mojom::BlockIDPtr block_id,
                    GetTreeStateCallback callback));

  MOCK_METHOD2(GetLightdInfo,
               void(const std::string& chain_id,
                    GetLightdInfoCallback callback));
};

class MockOrchardSyncState : public OrchardSyncState {
 public:
  using OrchardSyncState::OrchardSyncState;
  ~MockOrchardSyncState() override {}

  MOCK_METHOD3(
      GetSpendableNotes,
      base::expected<std::optional<OrchardSyncState::SpendableNotesBundle>,
                     OrchardStorage::Error>(
          OrchardPool pool,
          const mojom::AccountIdPtr& account_id,
          const OrchardAddrRawPart& internal_addr));

  MOCK_METHOD4(CalculateWitnessForCheckpoint,
               base::expected<std::vector<OrchardInput>, OrchardStorage::Error>(
                   OrchardPool pool,
                   const mojom::AccountIdPtr& account_id,
                   const std::vector<OrchardInput>& notes,
                   uint32_t checkpoint_position));

  MOCK_METHOD3(GetMaxCheckpointedHeight,
               base::expected<std::optional<uint32_t>, OrchardStorage::Error>(
                   const mojom::AccountIdPtr& account_id,
                   uint32_t chain_tip_height,
                   uint32_t min_confirmations));
};

}  // namespace

class ZCashWalletServiceUnitTest : public testing::Test {
 public:
  ZCashWalletServiceUnitTest() = default;
  ~ZCashWalletServiceUnitTest() override = default;

  void SetUp() override {
#if BUILDFLAG(IS_IOS)
    feature_list_.InitWithFeaturesAndParameters(
        {
            {features::kBraveWalletZCashFeature,
             { {"zcash_shielded_transactions_enabled", "true"} }},
        },
        {}  // disabled features
    );
#else
    feature_list_.InitAndEnableFeature(
        brave_wallet::features::kBraveWalletZCashFeature);
#endif

    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    brave_wallet::RegisterProfilePrefs(prefs_.registry());
    brave_wallet::RegisterLocalStatePrefs(local_state_.registry());
    keyring_service_ =
        std::make_unique<KeyringService>(nullptr, &prefs_, &local_state_);

    zcash_wallet_service_ = std::make_unique<TestingZCashWalletService>(
        *keyring_service_, std::make_unique<testing::NiceMock<MockZCashRPC>>());
    zcash_wallet_service_->SetupSyncState(
        OrchardSyncState::CreateSyncStateSequence(),
        std::make_unique<MockOrchardSyncState>(temp_dir_.GetPath()));

    GetAccountUtils().CreateWallet(kMnemonicDivideCruise, kTestWalletPassword);
    zcash_account_ =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    ASSERT_TRUE(zcash_account_);

    ON_CALL(zcash_rpc(), GetLightdInfo(_, _))
        .WillByDefault([&](const std::string& chain_id,
                           ZCashRpc::GetLightdInfoCallback callback) {
          EXPECT_EQ(chain_id, mojom::kZCashMainnet);
          auto response = zcash::mojom::LightdInfo::New("c2d6d0b4");
          std::move(callback).Run(std::move(response));
        });

    ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
        .WillByDefault([](OrchardPool pool, const mojom::AccountIdPtr&,
                          const OrchardAddrRawPart&) {
          return OrchardSyncState::SpendableNotesBundle();
        });
  }

  AccountUtils GetAccountUtils() {
    return AccountUtils(keyring_service_.get());
  }

  mojom::AccountIdPtr account_id() const {
    return zcash_account_->account_id.Clone();
  }

  testing::NiceMock<MockZCashRPC>& zcash_rpc() {
    return static_cast<testing::NiceMock<MockZCashRPC>&>(
        zcash_wallet_service_->zcash_rpc());
  }

  std::map<mojom::AccountIdPtr, std::unique_ptr<ZCashAutoSyncManager>>&
  auto_sync_managers() {
    return zcash_wallet_service_->auto_sync_managers_;
  }

  void MaybeInitAutoSyncManagers() {
    zcash_wallet_service_->MaybeInitAutoSyncManagers();
  }

  void NotifyWalletLocked() { zcash_wallet_service_->Locked(); }

  void MockGetLatestBlockForAutoSync() {
    ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
        .WillByDefault([](const std::string& chain_id,
                          ZCashRpc::GetLatestBlockCallback callback) {
          EXPECT_EQ(chain_id, mojom::kZCashMainnet);
          std::move(callback).Run(
              zcash::mojom::BlockID::New(1000u, std::vector<uint8_t>({})));
        });
  }

  void WaitForChainTipStatus(const mojom::AccountIdPtr& account_id) {
    base::test::TestFuture<mojom::ZCashChainTipStatusPtr,
                           const std::optional<std::string>&>
        chain_tip_future;
    zcash_wallet_service_->GetChainTipStatus(
        account_id.Clone(),
        chain_tip_future.GetCallback<mojom::ZCashChainTipStatusPtr,
                                     const std::optional<std::string>&>());
    ASSERT_TRUE(chain_tip_future.Get<0>());
  }

  MockOrchardSyncState& mock_orchard_sync_state() {
    return static_cast<MockOrchardSyncState&>(
        *zcash_wallet_service_->sync_state_ptr);
  }

  KeyringService* keyring_service() { return keyring_service_.get(); }

 protected:
  base::test::ScopedFeatureList feature_list_;
  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir temp_dir_;

  mojom::AccountInfoPtr zcash_account_;

  sync_preferences::TestingPrefServiceSyncable prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;

  std::unique_ptr<KeyringService> keyring_service_;
  std::unique_ptr<TestingZCashWalletService> zcash_wallet_service_;
};

TEST_F(ZCashWalletServiceUnitTest, GetBalance) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"},
       {"zcash_ironwood_enabled", "false"}});
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 1);
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account->account_id,
                                                            1, 0);

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault(  //
          [&](const std::string& chain_id,
              ZCashRpc::GetLatestBlockCallback callback) {
            EXPECT_EQ(chain_id, mojom::kZCashMainnet);
            auto response = zcash::mojom::BlockID::New(
                2625446u,
                *PrefixedHexStringToBytes("0x0000000001a01b5fd794e4b071443974c8"
                                          "35b3e0ff8f96bf3600e07afdbf89c5"));
            std::move(callback).Run(std::move(response));
          });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        EXPECT_EQ(chain_id, mojom::kZCashMainnet);
        // Receiver addresses
        if (addr == "t1ShtibD2UJkYTeGPxeLrMf3jvE11S4Lpwj") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1aW1cW7wf6KMuKrjDinyv9tK6F6hrBkRAY") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1aW1cW7wf6KMuKrjDinyv9tK6F6hrBkRAY") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1MF6q7rTYJMMKLgzQ58mCuo76EVhLfSAkW") {
          std::move(callback).Run(true);
          return;
        }
        std::move(callback).Run(false);
      });

  ON_CALL(zcash_rpc(), GetUtxoList(_, _, _))
      .WillByDefault(  //
          [&](const std::string& chain_id, const std::string& address,
              ZCashRpc::GetUtxoListCallback callback) {
            std::vector<zcash::mojom::ZCashUtxoPtr> utxos;
            if (address == "t1ShtibD2UJkYTeGPxeLrMf3jvE11S4Lpwj") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1aFpD4qebqwbSAZLF4E8ZGmrTk36b1cocZ" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x1b7a7109cec77ae38e57f4f0ec53a4046b08361abb92c62d9567ac"
                      "e684f633ab") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914b3b55981e7bf53e10fe51aa4f4"
                                            "5fdef06dec783d88ac") /*script*/,
                  10u /* amount */, 2468320u /* block */);
              utxos.push_back(std::move(utxo));
            } else if (address == "t1aW1cW7wf6KMuKrjDinyv9tK6F6hrBkRAY") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1aFpD4qebqwbSAZLF4E8ZGmrTk36b1cocZ" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x1b7a7109cec77ae38e57f4f0ec53a4046b08361abb92c62d9567ac"
                      "e684f633ab") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914b3b55981e7bf53e10fe51aa4f4"
                                            "5fdef06dec783d88ac") /*script*/,
                  20u /* amount */, 2468320u /* block */);
              utxos.push_back(std::move(utxo));
            } else if (address == "t1MF6q7rTYJMMKLgzQ58mCuo76EVhLfSAkW") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1aFpD4qebqwbSAZLF4E8ZGmrTk36b1cocZ" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x1b7a7109cec77ae38e57f4f0ec53a4046b08361abb92c62d9567ac"
                      "e684f633ab") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914b3b55981e7bf53e10fe51aa4f4"
                                            "5fdef06dec783d88ac") /*script*/,
                  20u /* amount */, 2468320u /* block */);
              utxos.push_back(std::move(utxo));
            }
            auto response =
                zcash::mojom::GetAddressUtxosResponse::New(std::move(utxos));
            std::move(callback).Run(std::move(response));
          });

  base::test::TestFuture<mojom::ZCashBalancePtr, std::optional<std::string>>
      balance_future;
  zcash_wallet_service_->GetBalance(
      account->account_id.Clone(),
      balance_future.GetCallback<mojom::ZCashBalancePtr,
                                 const std::optional<std::string>&>());

  const auto& balance = balance_future.Get<0>();
  ASSERT_TRUE(balance);
  EXPECT_EQ(balance->total_balance, 50u);
  EXPECT_EQ(balance->transparent_balance, 50u);
  EXPECT_EQ(balance->orchard_balance, 0u);
}

TEST_F(ZCashWalletServiceUnitTest, GetBalanceWithShielded) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"}});
  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kMnemonicDivideCruise, kTestWalletPassword,
                                   false, base::DoNothing());

  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 1);
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account->account_id,
                                                            1, 0);

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault(  //
          [&](const std::string& chain_id,
              ZCashRpc::GetLatestBlockCallback callback) {
            auto response = zcash::mojom::BlockID::New(
                2625446u,
                *PrefixedHexStringToBytes("0x0000000001a01b5fd794e4b071443974c8"
                                          "35b3e0ff8f96bf3600e07afdbf89c5"));
            std::move(callback).Run(std::move(response));
          });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        // Receiver addresses
        if (addr == "t1ShtibD2UJkYTeGPxeLrMf3jvE11S4Lpwj") {
          std::move(callback).Run(true);
          return;
        }
        std::move(callback).Run(false);
      });

  ON_CALL(zcash_rpc(), GetUtxoList(_, _, _))
      .WillByDefault(  //
          [&](const std::string& chain_id, const std::string& address,
              ZCashRpc::GetUtxoListCallback callback) {
            std::vector<zcash::mojom::ZCashUtxoPtr> utxos;
            if (address == "t1ShtibD2UJkYTeGPxeLrMf3jvE11S4Lpwj") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1aFpD4qebqwbSAZLF4E8ZGmrTk36b1cocZ" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x1b7a7109cec77ae38e57f4f0ec53a4046b08361abb92c62d9567ac"
                      "e684f633ab") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914b3b55981e7bf53e10fe51aa4f4"
                                            "5fdef06dec783d88ac") /*script*/,
                  10u /* amount */, 2468320u /* block */);
              utxos.push_back(std::move(utxo));
            }
            auto response =
                zcash::mojom::GetAddressUtxosResponse::New(std::move(utxos));
            std::move(callback).Run(std::move(response));
          });

  ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
      .WillByDefault([](OrchardPool pool, const mojom::AccountIdPtr& account_id,
                        const OrchardAddrRawPart& internal_addr) {
        if (pool != OrchardPool::kOrchard) {
          return OrchardSyncState::SpendableNotesBundle();
        }
        OrchardSyncState::SpendableNotesBundle spendable_notes_bundle;
        {
          OrchardNote note;
          note.amount = 10u;
          note.note_version = 2;
          spendable_notes_bundle.all_notes.push_back(note);
          spendable_notes_bundle.spendable_notes.push_back(note);
        }
        {
          OrchardNote note;
          note.amount = 20u;
          note.note_version = 2;
          spendable_notes_bundle.all_notes.push_back(note);
        }
        return spendable_notes_bundle;
      });

  base::test::TestFuture<mojom::ZCashBalancePtr, std::optional<std::string>>
      balance_future;
  zcash_wallet_service_->GetBalance(
      account->account_id.Clone(),
      balance_future.GetCallback<mojom::ZCashBalancePtr,
                                 const std::optional<std::string>&>());

  const auto& balance = balance_future.Get<0>();
  ASSERT_TRUE(balance);
  EXPECT_EQ(balance->total_balance, 20u);
  EXPECT_EQ(balance->transparent_balance, 10u);
  EXPECT_EQ(balance->orchard_balance, 10u);
  EXPECT_EQ(balance->orchard_pending_balance, 20u);
}

TEST_F(ZCashWalletServiceUnitTest, GetBalanceWithShielded_FeatureDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"},
       {"zcash_ironwood_enabled", "false"}});
  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kMnemonicDivideCruise, kTestWalletPassword,
                                   false, base::DoNothing());
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 1);
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account->account_id,
                                                            1, 0);

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault(  //
          [&](const std::string& chain_id,
              ZCashRpc::GetLatestBlockCallback callback) {
            auto response = zcash::mojom::BlockID::New(
                2625446u,
                *PrefixedHexStringToBytes("0x0000000001a01b5fd794e4b071443974c8"
                                          "35b3e0ff8f96bf3600e07afdbf89c5"));
            std::move(callback).Run(std::move(response));
          });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        // Receiver addresses
        if (addr == "t1ShtibD2UJkYTeGPxeLrMf3jvE11S4Lpwj") {
          std::move(callback).Run(true);
          return;
        }
        std::move(callback).Run(false);
      });

  ON_CALL(zcash_rpc(), GetUtxoList(_, _, _))
      .WillByDefault(  //
          [&](const std::string& chain_id, const std::string& address,
              ZCashRpc::GetUtxoListCallback callback) {
            std::vector<zcash::mojom::ZCashUtxoPtr> utxos;
            if (address == "t1ShtibD2UJkYTeGPxeLrMf3jvE11S4Lpwj") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1aFpD4qebqwbSAZLF4E8ZGmrTk36b1cocZ" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x1b7a7109cec77ae38e57f4f0ec53a4046b08361abb92c62d9567ac"
                      "e684f633ab") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914b3b55981e7bf53e10fe51aa4f4"
                                            "5fdef06dec783d88ac") /*script*/,
                  10u /* amount */, 2468320u /* block */);
              utxos.push_back(std::move(utxo));
            }
            auto response =
                zcash::mojom::GetAddressUtxosResponse::New(std::move(utxos));
            std::move(callback).Run(std::move(response));
          });

  OrchardNote note;
  note.amount = 10u;
  note.note_version = 2;

  OrchardBlockScanner::Result result = CreateResultForTesting(
      OrchardTreeState(), std::vector<OrchardCommitment>(), 50000, "hash50000");
  result.orchard.discovered_notes = std::vector<OrchardNote>({note});
  result.orchard.found_spends = std::vector<OrchardNoteSpend>();

  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account->account_id.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  auto register_account_result = register_account_future.Take();
  ASSERT_TRUE(register_account_result.has_value());
  EXPECT_EQ(OrchardStorage::Result::kSuccess, register_account_result.value());

  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      apply_scan_results_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::ApplyScanResults)
      .WithArgs(account->account_id.Clone(), std::move(result))
      .Then(apply_scan_results_future.GetCallback());
  ASSERT_TRUE(apply_scan_results_future.Take().has_value());

  base::test::TestFuture<mojom::ZCashBalancePtr, std::optional<std::string>>
      balance_future;
  zcash_wallet_service_->GetBalance(
      account->account_id.Clone(),
      balance_future.GetCallback<mojom::ZCashBalancePtr,
                                 const std::optional<std::string>&>());

  const auto& balance = balance_future.Get<0>();
  ASSERT_TRUE(balance);
  EXPECT_EQ(balance->total_balance, 10u);
  EXPECT_EQ(balance->transparent_balance, 10u);
  EXPECT_EQ(balance->orchard_balance, 0u);
}

TEST_F(ZCashWalletServiceUnitTest, GetBalanceWithShielded_IronwoodEnabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});
  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kMnemonicDivideCruise, kTestWalletPassword,
                                   false, base::DoNothing());

  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 1);
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account->account_id,
                                                            1, 0);

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault(  //
          [&](const std::string& chain_id,
              ZCashRpc::GetLatestBlockCallback callback) {
            auto response = zcash::mojom::BlockID::New(
                2625446u,
                *PrefixedHexStringToBytes("0x0000000001a01b5fd794e4b071443974c8"
                                          "35b3e0ff8f96bf3600e07afdbf89c5"));
            std::move(callback).Run(std::move(response));
          });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        // Receiver addresses
        if (addr == "t1ShtibD2UJkYTeGPxeLrMf3jvE11S4Lpwj") {
          std::move(callback).Run(true);
          return;
        }
        std::move(callback).Run(false);
      });

  ON_CALL(zcash_rpc(), GetUtxoList(_, _, _))
      .WillByDefault(  //
          [&](const std::string& chain_id, const std::string& address,
              ZCashRpc::GetUtxoListCallback callback) {
            std::vector<zcash::mojom::ZCashUtxoPtr> utxos;
            if (address == "t1ShtibD2UJkYTeGPxeLrMf3jvE11S4Lpwj") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1aFpD4qebqwbSAZLF4E8ZGmrTk36b1cocZ" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x1b7a7109cec77ae38e57f4f0ec53a4046b08361abb92c62d9567ac"
                      "e684f633ab") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914b3b55981e7bf53e10fe51aa4f4"
                                            "5fdef06dec783d88ac") /*script*/,
                  10u /* amount */, 2468320u /* block */);
              utxos.push_back(std::move(utxo));
            }
            auto response =
                zcash::mojom::GetAddressUtxosResponse::New(std::move(utxos));
            std::move(callback).Run(std::move(response));
          });

  ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
      .WillByDefault([](OrchardPool pool, const mojom::AccountIdPtr& account_id,
                        const OrchardAddrRawPart& internal_addr) {
        OrchardSyncState::SpendableNotesBundle spendable_notes_bundle;
        if (pool == OrchardPool::kIronwood) {
          {
            OrchardNote note;
            note.amount = 7u;
            note.note_version = 3;
            spendable_notes_bundle.all_notes.push_back(note);
            spendable_notes_bundle.spendable_notes.push_back(note);
          }
          {
            OrchardNote note;
            note.amount = 13u;
            note.note_version = 3;
            spendable_notes_bundle.all_notes.push_back(note);
          }
          return spendable_notes_bundle;
        }
        {
          OrchardNote note;
          note.amount = 10u;
          note.note_version = 2;
          spendable_notes_bundle.all_notes.push_back(note);
          spendable_notes_bundle.spendable_notes.push_back(note);
        }
        {
          OrchardNote note;
          note.amount = 20u;
          note.note_version = 2;
          spendable_notes_bundle.all_notes.push_back(note);
        }
        return spendable_notes_bundle;
      });

  base::test::TestFuture<mojom::ZCashBalancePtr, std::optional<std::string>>
      balance_future;
  zcash_wallet_service_->GetBalance(
      account->account_id.Clone(),
      balance_future.GetCallback<mojom::ZCashBalancePtr,
                                 const std::optional<std::string>&>());

  const auto& balance = balance_future.Get<0>();
  ASSERT_TRUE(balance);
  EXPECT_EQ(balance->transparent_balance, 10u);
  EXPECT_EQ(balance->orchard_balance, 10u);
  EXPECT_EQ(balance->orchard_pending_balance, 20u);
  EXPECT_EQ(balance->ironwood_balance, 7u);
  EXPECT_EQ(balance->ironwood_pending_balance, 13u);
  EXPECT_EQ(balance->total_balance, 27u);
}

TEST_F(ZCashWalletServiceUnitTest, GetBalance_OrchardNotesOverflow) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "false"}});
  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kMnemonicDivideCruise, kTestWalletPassword,
                                   false, base::DoNothing());

  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 1);
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account->account_id,
                                                            1, 0);

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault(  //
          [&](const std::string& chain_id,
              ZCashRpc::GetLatestBlockCallback callback) {
            auto response = zcash::mojom::BlockID::New(
                2625446u,
                *PrefixedHexStringToBytes("0x0000000001a01b5fd794e4b071443974c8"
                                          "35b3e0ff8f96bf3600e07afdbf89c5"));
            std::move(callback).Run(std::move(response));
          });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        std::move(callback).Run(false);
      });

  ON_CALL(zcash_rpc(), GetUtxoList(_, _, _))
      .WillByDefault(  //
          [&](const std::string& chain_id, const std::string& address,
              ZCashRpc::GetUtxoListCallback callback) {
            auto response = zcash::mojom::GetAddressUtxosResponse::New(
                std::vector<zcash::mojom::ZCashUtxoPtr>());
            std::move(callback).Run(std::move(response));
          });

  ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
      .WillByDefault([](OrchardPool pool, const mojom::AccountIdPtr& account_id,
                        const OrchardAddrRawPart& internal_addr) {
        OrchardSyncState::SpendableNotesBundle spendable_notes_bundle;
        if (pool != OrchardPool::kOrchard) {
          return spendable_notes_bundle;
        }
        {
          OrchardNote note;
          note.amount = std::numeric_limits<uint64_t>::max();
          note.note_version = 2;
          spendable_notes_bundle.all_notes.push_back(note);
        }
        {
          OrchardNote note;
          note.amount = 1u;
          note.note_version = 2;
          spendable_notes_bundle.all_notes.push_back(note);
        }
        return spendable_notes_bundle;
      });

  base::test::TestFuture<mojom::ZCashBalancePtr, std::optional<std::string>>
      balance_future;
  zcash_wallet_service_->GetBalance(
      account->account_id.Clone(),
      balance_future.GetCallback<mojom::ZCashBalancePtr,
                                 const std::optional<std::string>&>());

  EXPECT_FALSE(balance_future.Get<0>());
  EXPECT_EQ(balance_future.Get<1>(), "Pending balance error");
}

// https://zcashblockexplorer.com/transactions/3bc513afc84befb9774f667eb4e63266a7229ab1fdb43476dd7c3a33d16b3101/raw
// The Rust builder refuses to pay less than the ZIP 317 fee.
TEST_F(ZCashWalletServiceUnitTest, SignAndPostTransaction_RustRejectsLowFee) {
  base::test::ScopedFeatureList feature_list(
      features::kBraveWalletZCashRustTxBuilderFeature);
  {
    auto account =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    keyring_service_->UpdateNextUnusedAddressForZCashAccount(
        account->account_id, 2, 2);
  }

  ZCashTransaction zcash_transaction;
  zcash_transaction.init_v5_part();
  ZCashTransaction::TxInput input;
  input.utxo_outpoint.txid = GetTxId(
      "70f1aa91889eee3e5ba60231a2e625e60480dc2e43ddc9439dc4fe8f09a1a278");
  input.utxo_address = "t1c61yifRMgyhMsBYsFDBa5aEQkgU65CGau";
  input.utxo_value = 537000;
  input.script_pub_key =
      ZCashAddressToScriptPubkey(input.utxo_address, false).value();
  zcash_transaction.transparent_part().inputs.push_back(std::move(input));
  ZCashTransaction::TxOutput output;
  output.address = "t1KrG29yWzoi7Bs2pvsgXozZYPvGG4D3sGi";
  output.amount = 535000;
  output.script_pubkey =
      ZCashAddressToScriptPubkey(output.address, false).value();
  zcash_transaction.transparent_part().outputs.push_back(std::move(output));
  zcash_transaction.set_fee(2000u);

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLatestBlockCallback callback) {
        zcash::mojom::BlockIDPtr response = zcash::mojom::BlockID::New();
        response->height = 2286687;
        std::move(callback).Run(std::move(response));
      });
  EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _)).Times(0);

  base::test::TestFuture<std::string, ZCashTransaction, std::string>
      sign_future;
  zcash_wallet_service_->SignAndPostTransaction(
      account_id(), std::move(zcash_transaction), sign_future.GetCallback());
  EXPECT_EQ(sign_future.Get<0>(), "");
  EXPECT_EQ(sign_future.Get<2>(), WalletInternalErrorMessage());
}

// Runs a test against both the C++ serializer and the librustzcash-based
// (zcash_wallet_core) transaction builder.
class ZCashWalletServiceTxBuilderTest
    : public ZCashWalletServiceUnitTest,
      public testing::WithParamInterface<bool> {
 public:
  void SetUp() override {
    ZCashWalletServiceUnitTest::SetUp();
    // Initialized after (and so destroyed before) the base fixture's list.
    rust_feature_list_.InitWithFeatureState(
        features::kBraveWalletZCashRustTxBuilderFeature, GetParam());
    ZCashCompleteTransactionTask::OverrideRandomSeedForTesting(
        kRustTxBuilderRandomSeed);
  }

  void TearDown() override {
    ZCashCompleteTransactionTask::OverrideRandomSeedForTesting(std::nullopt);
    ZCashWalletServiceUnitTest::TearDown();
  }

  bool UseRustTxBuilder() const { return GetParam(); }

 private:
  static constexpr uint64_t kRustTxBuilderRandomSeed = 4242u;
  base::test::ScopedFeatureList rust_feature_list_;
};

INSTANTIATE_TEST_SUITE_P(,
                         ZCashWalletServiceTxBuilderTest,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) {
                           return info.param ? "Rust" : "Cpp";
                         });

// Expected results of the Rust builder with kRustTxBuilderRandomSeed.
constexpr char kIronwoodUnshieldFundsRustRawTx[] =
    "0x0600008098b684d85b16a53765cd340079cd3400000110270000000000001976a914"
    "8d4290fce2327f5ea7b430c5dc5c23a7ba9b2df288ac00000003b431deb272943a72ce"
    "8e869c88964edb968f7550e410cddcf3c84a83e388bd294ba1a9f99635e10ce12edea6"
    "9ae002c72119a0fef6db745ba1ac4770f94bfc3d897dd13b191ebe8438acdbf8447bf1"
    "ccafef456ca3d0dd96523082b2e6994c8c5d4d83eb97b3f6390b638b66f3fad69d1b8a"
    "f886fe3bda8c47dd0bfb0c99d032d0b2f088519c985b7f2033c4a6aba2f1192080ad50"
    "03bc996c049489b1ebe800ddcda91efe07e05cac799276fe2a70dfdebe7ebd746c65c0"
    "500b14a47558f73889f13c8e7107790abca6a8570b877f2ff8479e092e6021fd32035c"
    "9071b55cd90510fb98b7149fd8099d346f927d90e55b9d03560b266cc799215c336b28"
    "a647660c03e57c9b33482a4a909a61dff9eb21acf3fb85fdeef4dd0ffa3b3bdbe55266"
    "ad325b3faced072e4ea8c8fb704894c18e6eb08b67af3c00896476d533627eaba0e59b"
    "f391f2d47dc8cbec6c676617412e6b356ba980ab6c240b88df9b337ae55aca2021f4de"
    "b34721b6ea3d7ca64a3b438348ee1a0e8705499713adec0b91e7b4fba670fb11c07d09"
    "5b60ab5747edb2a37ed0447446ca4bea6cccc50fe0c5e74d707112c17dc9be58972ba0"
    "bc8725464219d35f01d27aa8dc308376b737a749b95cb6737432fc8f2a5d5cac496d50"
    "6d95419d97660b4984c44fee16c9a765ad88b0e1b192a8de41a18ea9e3b36a2fcafa70"
    "113770236a0a3c7d9e6c5a0f37c3ab4a3ad0ab9304f7f2132deef089f2683544390f50"
    "6afbae1efc575f348eab5aa592ac31def7bc0bc7b16b6d19a0d4e0dd9b5d7c7ae4cb76"
    "d0b3658332597523b4bf09727ba9b2680bc22f8ad8a5a240e9732344eefbfa7a8f1259"
    "2aee3eabe4f0b232266c25f3a2ab50475db4f3e8fa80c7198a62cd3dbdacdfeb9381f3"
    "909f92ae0f00c67bec1702fe9b7a0a1959210eb9127fb9568b7aca4f4363707ea3f58e"
    "f2d8ff7b82ef2b7c8a745b49e6025b6fce64d4167aa297c1e86829964950ba15d61785"
    "533bb67316832bc55205979ad3c3a71a5086586221238ede4622cbb7f04d3a8c405dc9"
    "64e5494e0e5fc733c374a8984b3651d3e85aa0d4f58370430667da747eb00f41702249"
    "903f13635cc20411e59518346a8b081d2b6a25c0f592cf923cbbb4693c40d1bd253838"
    "157c60cc91dd86d7d91f94c4001727792ef5ec5810d65ebc6a9a56ebbcc067bcaeaf34"
    "0aa9007c490677d8d38db902f773e01b913a40cb37d22447e5e0e18dbc4c6f30151105"
    "3b427b368f0bc215b600108096ab0ddca0f3fd89b8b4cc0d07a6d14ae5cf1b18d835d3"
    "759689dc32a133a0aea9e83e3b5432dfe8f7ffe5e23a9c5b51a3a81e3e31c7b386c8e8"
    "87214332073d006f9df9ff6f6357e842a5a3a3f38d5f4ba7153a38d1582a1d30384f09"
    "c0fe092399c1358b0f248a2ac0d06d1c6dd214fa39417a4682f9555d2decb246b2d0c7"
    "80bb10b52fa35e626853eabff5dd1e599a888f329a8c9c7e9cdc20413ab329a9a462ba"
    "1a93a48cb7c964b0795f6e33cc2460e05f030da42853f8c6950d3c1cf593095eb8360c"
    "30c055709a06592a198d3223fa71da63e11f1fa70978338b5eb8154cc2fdc017119495"
    "520b43afb2eea2e8f22c7eb800f173a711d7a6276f9e26ce6f635661cde1f417aaf04f"
    "b67fe2749d2aa1655cfe213547a650e976523d59d95337884e6a86367fb3024c9d7191"
    "7eb5b63e5c6900211d55195af2a7ce7a2f906511c6b529ccbdec644452cc4b6a012601"
    "65cc0d84e9488608b3c2262bb06c0e3c24bb5d99693a22682aac7d99a416b30eaa219e"
    "abf4a85567134d2a9ed0ad760e3ca4361ada66006802ed3c9529b38be2455e3594cc53"
    "79d0d34f36f8582b0de01fbb98bce4ea94585a8bff6a8f7453dbed46fc0659179cef5d"
    "84756f87c2bea643257e67fbfd7e2162038ccfca00207a8c1bcf8770292507fcd3bc06"
    "fa6e649a375f196dbea40db0aae7c7de8889e8bcf24a593444d337f43c8d7b30dacf48"
    "18779d00d68e8343eec25cbaf51def00719a6fea0f1361b633bb24740ab688cbf5990c"
    "15dd551f9de317fbc4ed916c0cc962c7a5dba485180016be966f7a144ba76f81eebf40"
    "4fa03714d28e8e7f924d24e70aaebec19b01c700818d3ac3d4608ce3deb36863a9a18c"
    "d1e70c9cd9239b6bbd66394d8791373588274938f828d9db73e22fd502a3eaaf28db1f"
    "3f59be57db6ea4acaa254ad9332b2f61e9f23444e0c2670ff74353fee24e6b0c580a64"
    "7a84ea7638f0f141cee9224940209c036c26395f311e885f921b6831a0ec642f350f3c"
    "d21ea1b91809772b67cb5003ba4387c0a057bc6e6999c4522d41d4b53726232fe9f866"
    "aab1a3c7936708e66ddeb38864d82ae0c389fd3c324c58dba1c668bfd299af81d8eb8c"
    "82489437089b3239b3a7cde0fbc0025be7dc1e26afc02569f1609560caf0da27f43595"
    "d13ff0253405484904d83d2d70fa819378cbd461f252a52126da9a3ac2c4de308638ca"
    "3871c85890bad98c150a73800953ac5b1b5797c5a1fbdd11fb03fe8a567011bff13f81"
    "d5acdebe568cbe84854a4e5fe03f5aa6b6a682ce56691abb6d51e8cdc5b00409a1d7a3"
    "bf8ee6a9c74d960a07a85cfcf6885d6b55fa23a3c18dff3af3f5ff5c76c4fd495a4dfe"
    "dbb8105715e03084480d7a4fece3495570fd2f15b9d01e7a635ce9bd0c63e0edd263aa"
    "27fb4b5dfa9a75779836f36dcd259f787a589d1eaae743952ba6d23807138b6dcbfae8"
    "f852479b38cc4cd7b241ae69a82ecc7f23695e1e99d3d322edecb9a3cd1648973597bc"
    "4aa2337c98e11a5ddf4c9e327a6972f9bbb2f74c2cafa93683b15a5e8a3ad140ae3af9"
    "fa9b77b29fa9e3876eaed2a7a399061fb1b6dd7ab4255e7a92567f42d96812bc2b43d8"
    "9cc1ab8262c0d55c7e498806c56563a73e369766d2b68c216e6697275e8a23d1b6c4e8"
    "6c09bfa1acae4352f07c118619f4ca37eb88577f1a1db89c0559e11c1cf5662a8c6eb1"
    "062789575a91f1ede2ff3d369f4ffaa82751a0571d87da460ab15e07a25e4f09ea2e14"
    "8aaeed5858018e02bc0325c04050f0fb5da601b2f1ab258a3fd5b7986d2fcaa4dbd3de"
    "f20d170d83ee4aad97aefe8795e2ce12ec64d7ef92911b3ed45bcb77c64a2559e7f3a7"
    "9ea88cfd3a023b08a79fac01e18f18f88c02e656bb8f5de391d4d32f6f9ecd90913ec4"
    "f81a35e3363074fb56579108ad1c66aecc89ed58be7add467bbd24938032fe3067092c"
    "0fbf5f84bb69be0d4f07805b0d0bdd4c9e30c8865f0947c5b146bd9ea02c6f323bc2e0"
    "7e251214b4fc5e63619e5edaf808984311ffbd226eecf66527fb6eaaa84016ef93f6a4"
    "fbe3c8e2e30774b847a98f2c617af59681a81a29f4738e6b4784902805a52fd1736903"
    "1b239f6d5312c34ae6aef125e8b330cebcee6b5c252be815585325499ba1f70ff2ab4c"
    "6ebc8b583bdba1b5235c250749d37b239e4c1dc59f0ab77a7bee2aaa2189eebed4ced5"
    "d30730750000000000000367741c06d83b773b21007398d04c9bae572de5a770b32988"
    "5765360aebe02afd4025438a31a9985fbf978a410f9d7b69b018150ea14c4353faa7e6"
    "f0e68b601ecea98517fcfbaea570dfde0ab5a8cb795d2080b52af95b981005a849c1e2"
    "6bf8cb106c708f19e5e7bbd9fff0900e536bf8063883dced2c2f8d0d1fd5495fbe6587"
    "87657d8c9e53b4a1acbf8b67e7a0d3c43dec32670a252c5b941b873307d022da3f34d2"
    "744bd4e09eb688ca2cf863dbeacaa77ee4f3c0d61aed9bcec00d03ecb01d36fd62d638"
    "881675ddea65deca84699acc9970b1161f14aab7551cfa810e3bbdd505f718f6e0e0fb"
    "e6200547905e5b7a8d0d552c532ca86cffacc10f814ed48c93efdee81d1cba7b3efd03"
    "898cdaedb777286ffa56bc5ce5013af79fd8f2083759d8c954311bdbba18484d3c1afd"
    "a18aab4b3c821b0c3d9709889ed4ed50ca114fc91ab9010945908f97a0687c53ddcb20"
    "536aab518586584f101a115ae1de0b37156f4a29b04794e40e56654c376e2aa49156bb"
    "7fa15affbc56cd7232be6834fdcbaf39dfc1f740658ef3a0979539010a3efbbaa393d0"
    "4489621075267a3e03787e417d39adbdcb0582cbc410eb604e5e84769f3ea5c4b92417"
    "81e82feea63a9ebce51f85871dd17b612e6a631f8cf96e4c9faf0cd0756215b5b654a9"
    "843d91e8029d75581516697541a66d8a50943b88073aea670b11ad34df4a5765ab640c"
    "ab0dd5bb8f16f7ef0782d318204941fe3a5f5fd5edb3caf6361908012ddebab9c34050"
    "15039c3afb3dff4c8afcc70564caa0ab9920e7bcc9d74a0235449ac38806a60941c785"
    "87f5362374e5973e55e8e83e04269f943ba6c1d2962932743d21b206357a287df01bb3"
    "63eecb6ed8f6ffd8d8c8e15fe443c721bae0cbca62cf8d076e4c389e98f7a4622345e6"
    "f2b2cb899cb4e03538284b1323b5de10fe494d066442cfe3fca6c5f1aa1f1fe4033e95"
    "b2d60e5593cfb3653ac6f6df5b432c9f851357782a9e4c94d9637fd45c7f5e1a77aa8f"
    "c654af14dbaf90502d3e94a97484d33cc73473132400fe2aa7b4ac05d5d04178d82263"
    "c4598e2231e82af4f214ab98457921c81c7423c25688546e0fa6c4b5bb114455094fa1"
    "fa24a9f72ea646b9e91f826824de1e76eb1bf69471c2fa929053b0577ee8bb87637acc"
    "4bb76cd237d710c23815910cfb4259aab47db9bc0bccc0c52faa9293042da2a1c2e57b"
    "58bf4348543d849cc5daf71c884c23f7d30d47ecdd55f4911f36a592db26af80a03960"
    "79cda943f9a4dd2ba56b216b57c2acceef12982595e2c00bdf8b73e2721d3ef9d983ef"
    "6d6520966dfdf27da0210bccae1fefbf09ea2337a11c92b65b99a4b20e202c148ca664"
    "fbdf7fa194dc9603ac0d95bc87448017bd6c15b3240005561462a53348a4b5c47e026b"
    "6c310534c6b3df45f01fb457c4b5f0e5d6b2d4689cb2109e3cb2b2c5c52eeac587583d"
    "1508f0c5503b00965decbb5c1356fd166888886908ffb69c0cc337b77611ddc033f7af"
    "8eeeb4d187986dca8517e5a903f96e3bbdd07c1e323e6e6dae1e143ace0a71459f6a13"
    "44c978ae11b902de17f2d84600146b2b7e1010f28b9c8c95c9ee3aa70fa51844e40005"
    "2b66ae283a845fa15c8daafb7156ffbe8530a06f3e9da505b8dab781d1c22d8e9dfdd7"
    "6f91d654f9d930a240442bedf75d2f47a55f16d6fc42989847c5cafca538cf632d0218"
    "891c33a457d441e72f96fe1c1fa879160c507eebb45e60107f1947b5b3fd877d6603b5"
    "acf6d3c4f95a917b994e3187c526a94642f39dbc5fdef8b2ea6c1f690ce020233edaf3"
    "483b06994916647dc79c599477096d77731d02bfcd992b2e79ecc3b7ec85ea00a0141f"
    "7da748e70a2105b585aa86719b549a2444d23ac28f59cb216bb2a91fcd23f46cdd140d"
    "13f81e85bb13d90c8045fa5497b8e34caeefbd7313a37c9c648cc24dcb6c4fb2d1f7c1"
    "498ab19ce6eba2cab0fe2177876ff2a671b4814ba4b06e9eff4313d548a0b8e0478f31"
    "fa715b949d3dd8940b1bd38e69bf4edaab01d5f9949ffdbcf9855fe9d0a94993656fad"
    "d8c209ccc33ca0a5d3b3d0144b5e3aa185a9f7e677bcc51ae2ebb40c4096d9706b00bd"
    "7e60ed6034615ee5bb54e224f2faa1be6e7f9ad0d923e4e2874aae6906b1343abb7e2b"
    "c4b5d1177b4d026eac6b134d3b5da0740a9b8adfe285e468e8d3106c5d97b96a974a3b"
    "74ffe26229b30c9e89f13fcb3a903129b0c2ce710b30f883c401f4993fa8f64d89cc82"
    "936913eef861e0c78f1b332671e5b129368d265636a21fcdb5ea13fba8b0086fde9b36"
    "720806052c85cdb38df300ea3b7822529ba9d953bc484aa34da6c3359774121934f1b3"
    "90187cdad01b757167702afe0bde5875e94de7fbf9a4151615f0541a05299905a0652b"
    "5adbfb5aacf04af2663462c809e3ead8274aa3ef1ee4a68bc1032efca14a793a1a2c9a"
    "a2e490d0eefc1f1216af430a74a007c225f03dd7599182561e6a1a9a73d7f4d816b0d1"
    "92a90fb782bb8be5e0fdc75de63cef072cce3a969d95a92b1a310b7dd6815c23c03b2b"
    "e97c14c90533c917ea22ef01990ff2239a471396e497f117162fe931de5418440c0f6d"
    "3961ab1d27362553ba0b930460abfa4c32dfdbcceb396870ffa5257803e2117172568a"
    "b7c1efdf0e8bb5f346f7269859f9375832d40eeb9e4516a3e0788beacce1d782dd0986"
    "cd0f396dc0f6d204d54dd74b6cc7d8def42e35981a5d52d7df22221556865eac32a94c"
    "69e06ede2fb9f943b93e69f6f109dcf6aad7b3dd057cfcb7451b7b8ac829193cca5ddb"
    "eeaee8ee7072e5adef4b949052253011e4589fba12983bca7c7108aaa767edf0380c73"
    "1f680099c332f18845b823918f5e79542a495213b98b7e7f21f78bda112e083b6cdb7d"
    "61baaacf9a5929963e722131f2ce3603a47afc0b40e4634f457770a18ce42b8d9bb8d4"
    "80b29e6d5204b432e3a496f2002cd08aacff626e6ce7d81c3c1d5a47fb02a3a2effb91"
    "048dd95b66241ff458ad3459ec0e9f79e747d711650c385adc9a8bfa9b34a8c91c7d14"
    "d864565ea7593a5f53828f0afebeedd4199233eea35653cc63953867d59444ea895ac9"
    "f92b57569322ca845d1f21b64bad8da787e4892a2c386ae5f7a2501f7d01dae9546961"
    "2d83f049d08ec291cbb05b2b18d45dfb7ede7ebd1abe01259d636fd8a1ca4c306f1a79"
    "f2172c94ad190e933a975e60a66da5073cef94b8f060bd043cd90ae8725192d8a82128"
    "971283492543163c33beea120548552a2a06495bc39775c75c2246dab1325152bfd45f"
    "0292c71bb462c13af87128e79bb9804d243a6884b109590f1af3d8795301e7b5b3ff2e"
    "22e02af25302278edc203c9b40bac89eadbf5a11fa5d74fb84a809ec0afa994c0e9a6e"
    "eafe91268702e32262c0519a99d43e6dfbe4298843a64f137ba67ca893393916b3b92e"
    "ea57b769cc98f5c9319ae6a63c0700dd7c592dba2d6afc44a0590a573acfda9e8cc59a"
    "30dc9db094cbbca6340a406df4d1b564fa184d0083438e38e26e426b73325270773205"
    "1526a1fa2a306e504c0fa509b58b43f5e52117f700b140f86b60e16f1573cdaa6d2557"
    "7f2fe241d0ef6c3098999b2897b022c86709beccbba7f13d40d5065a4848c90e11bbaf"
    "61c0aa46f788e932ff61bc3990d4376366478dfb84d5079fb0f06c47603cc7c50e57b1"
    "4f2c8029693e8b16e7d5ba12a2468ec8264237b981916734434f08d50dfcd896645f94"
    "3803da2cdb60bbc52859a41ff858f80b344c71821264b209ce572b14c5a8e35cb74ebb"
    "c95a86b7ae3f0dc44b61a60436be07a51aeac612710c73eeba848f75d4d13bede3bb3a"
    "66d52a501ace7f68126f17dfd5b7202b4aa9ac12a20320f020a3fdb57e735cb2f1630f"
    "bccf8d15ff5a9d0187cb66b69d8128feeb558585c896c38fcfe0d859c3e0a12eff3fe8"
    "0086ec41b7e45577734ad9dd930102ca12713d6d026f95f0e8db3c493ad2a014966653"
    "be018c52b147997382f8ca8dec08eb6c4e0803c66954cd812f28adcf327b985698ff47"
    "95badde401cf010d15ed2d1a16ce5ad0862791d9114a2f8c3a28b99752efc82801e56c"
    "45e333f82b378a7545eb06885515fcba28e6c9206004ebb9486dc0518a1897ad3b7695"
    "a979268a425131c2d1ae7b8d7202f9640e27d6040fade33e85954c8507571156ca9714"
    "489acda72e2152375a14040d37301c3883a6f246cf92183ee5645306bc62121b849f55"
    "77476e145f2ea83bd5171c550b94b962ec2ed226116763a8515b0c67b9787b43a0612c"
    "2a1f3bfead41062dd140e097100b12b5fce13b118eab1fbc02d3e3568bdbda83fd802e"
    "a2f486d529399742828c4505cb1961f721a8c0ae82333de64bf2bb7cb2042ce3c3ab67"
    "c322410832a6f573aaf9623b92abe5f6f574373217c4c3c18ab52c3bc47732813d17d7"
    "7b7c0ad2de0529f919f2de2a0d64d3af63332607ed26c0debf21b278a0872ab20656c2"
    "9e2d5f4e7d635d979d1bfe9c02816fd6cba8c2d9e9f0eebd3dd1c337ce0d75f91fbd16"
    "385bb8f154504d0ee630ef053f39132e920655b11eb0367a159de6d6b11b1522e31c97"
    "9034a9c77b3f00677efc0e3a1ab1a0953d8b2d81e001e52db4ae1d59d2bf664e46c414"
    "d0ff67234910cf9a791aafc7c3027e13e2710bcd86e819acf35f81fd8f8c3f55ccb5ea"
    "7e3e67d683b04e32508bcca905e69d3c3ed9a1ea7254b9365eb10555e49d4746378543"
    "3bff9b692bf4d806bb34bf6e1dd36349154ddfdad145d7d7b80072bea225f649081620"
    "85978b8d906a99b59c1d715b9b9f52e5ea7f548c4f4529b16b3d8af9ce15eb369ad54d"
    "48b1994bdbe0110e6d9d6ef20158f055cdf33bda7c5648957b7e91d3373b5660815699"
    "abcdc60e7016e733444ca473f13b17c2f34a51d84166213a3c5a5fe211d504dbee7cfd"
    "066b26bf4e3d574b325f0b83fa85e8a65415cddb9ef004a3f7f2d83c341554f13f3148"
    "0556e3aa0bd3f398014649b330a68fd1af66320bed3e27eadfb404bf3d39fcdac492e8"
    "6c8a82c0ff48c976d3faf2fb2482cf1028e187e902a6c6e5076d38b2a73609c5a29e20"
    "539c2186028fb55b6ea3c36578b1b43b1d24e9ac0990912ef8775378ff301c1d4523b2"
    "9dbc81a5d45312440fd8d70112b0faba493591d418ece1616ceceac392557674bb3425"
    "314ad90dd2240599eb6f5222ccd8cbd01816270fa86df268a4e23fb03ee4a2c917c689"
    "c0c161f29074fa4afb53a338475a3583b207b33c8cf223b87ea43255e91fc6e7a7beb9"
    "8cd4f827e2468b54b13a22066de8f432a58f5dd8dce4fea05b4c2c954b45c70c1d92dc"
    "2b7fb94c68b0ede303b608f0306ef600bfd2854e5baf1072f59f6e532a743c1679153f"
    "d87f30851e26d91f0b957562de6b8f50305596471098ca3a53488fbc7cf3f270b3bfe1"
    "b1c504ce9b6ee0142db61d4bec63d2482618c8706dd901e3276b989c3a13a7e6dcab2f"
    "5a9b9d20cf99c48064d8a019ac78478485747d707bb71967cb558643d5d9ec012013ab"
    "8789a359e424dd2be3946e42fb2635b7cfbe9676120747e6fba74bf00d62a24bd186a0"
    "ec4805e57f4b3f51b3a82b146b5393d7d6855e3f16be12ef3b3e78cb1c6f50e3b05b41"
    "98e4f656d5c468c5c226717735317cbcef8b5f7345e705eb28bb559c2f190fc4d08664"
    "20fab538e3a9d889ee2559e84820aba48ca0863795a8f4f66a3767fa079106d15c625a"
    "42efe245ff36a2e35c730d5c0d272e432aefc147962524e9fc1c92e72f61f4fe808ae6"
    "c870679788fae2d59d0ed5cf691bf09654d15bca1a5688947595134b99e72078118592"
    "8ff3b7e00c87e20ed1d01e0ab0ac3350e5d74e04a49ec52eb321bb342f4960cf38dfef"
    "f1686f243bbd5223fe0f3d9a0f08cff707a5852be064fa54266a914ef86dd9f26721b8"
    "261e1a9e39c771d62b59dbabdfddf4a33cdcd37a652256ae1438716f75caafbc2af870"
    "f30464b42d85d19b7de0d5c040e381458b432047aaa1dc22344ee738048ba275d514fd"
    "05210e5f95c809e4fa9d5ff098f4ff95e305a067c4e948ac0ecc3b9b08e903e1a4b395"
    "9b63636b11867ea598cb2e71af445070319d661bfeb22096ae488712536a90e3ca130a"
    "f3964b68ab98661eb1cb8f91b4de379a30219ff985487aa0265a6a6d671c3a14da8a90"
    "d9dcebe7438e15277133fa1190186a1efdad5ef2ee2d06f5ae69acda2ba2c005cd9d20"
    "4f3a9db43a4547e5629fe78c66bccc6792bb225bdbbc576b622369346be295fc3fb152"
    "23b69042c84492bbae0e541c518b1919e220bfaf7d1b8746b922b074fca6579a9d9083"
    "97b90a9b59aa58be9bc29358190767cca27dceea30045889cd169bd4d9323ea45f38fd"
    "ccf19927105699bf2c26c128e82508d9fdd728d8ed1d874ed92a4b60a6b3aee3e629d9"
    "df9df20b18612736b6b54d042103a735a2b6f11f16b275482dbac221914bd33461d353"
    "8958812abd5091ad3cc2589380f89b53f7a213ac2076d9929d9dcf04af2370b64efb5b"
    "00d50b40a51f3597354c4da370ebf5c0e9c21c89c13b62601c09252141ae980736c53f"
    "f91dac2d654d74cdfdab407600a9f1710767143192d6e935cbc800fae928047ad62f15"
    "947be396cf2accd1d94f0bd221e2d036481b59b21b06a4bbbf973548b556da2e1c1d10"
    "a315024663bf20b99880ddf613349fed719bd3986c9493074682adedc33225352c0a21"
    "fd83c4b43adb4a7d86cd833d4612b721373c222111fa86fd47097be99d5e1fba54c669"
    "d4b392a35410821e35a843309cf653a24904e8d946ed33ab46d45f0af262f645d7b6e5"
    "529da46ef22ec407af211c77c0483925706160ad324bdccd90caf9fdf42600df4ae1d0"
    "f3e9bae6de1793738776e506b849c6d783ad90e4f969cbccab0d13da92ae56c9e9035b"
    "e87bbfe882f671490abe95cf3de7103063b2b1036de1e01676d5659f45dcb7f219d7df"
    "1aa6e50ee0074d0e0da78384dece2ad1777ae40a7b2a2d7eb05e2ccce4dee6f767d171"
    "276e03c86d98d1d120389af7f358cff5f3ada3d0cf0cb2e5bc5db924902adfed605c19"
    "ba0a48f6df664a778edb42ba58cafac3e23653a08d2dbbaa83dffcfbbfc96c0cbed8b3"
    "5ca3dc9cd671c088d54b2598c43c53c03a9b5ecd20881e862f5f1d9a0cbda9ea8408b8"
    "ab2b031dc07a6211ee8d749dcb44e82fce65c3ea2bd26167702d9a70edff987f026902"
    "b2a34c15260a3a62f9602f2283d376115faf391025dd0c8c38bf4ce91135b26e0b2bfd"
    "b5c6492e6a66a594ce3383bbfb76bda80743da244e851b11549e3bea1164109da643ba"
    "e88184a5c4af905af555276a113cfad20f8ebd604d790a8068591127a032e4a5d8dec8"
    "3b408ea7c2ec814debcb2c7eb1353d972a224d58c9c28e3c2e0478a835c00283b2950f"
    "9839b6a3d197bbc2af1b04f40f27ec9fdcab4c57b946d6165e5f266e3d837da4aa51cd"
    "d9267073aeea851a473b293876a8b71d9d59d211a97a35dcde62cd72b9e54e64b1a0fd"
    "fdb17a7925734bd41f58400f9fc8e1e6483ff51b7cc79c9042b384102eb294a3d1ea48"
    "d1225ff62abfba8b14f734307143f7c1ae9d0d2fb5de466110873cbb6640ecbd3207b2"
    "9d5cc9e0e29b3bf516d5302b9e724556e58ec7e38d23833b63753345c7ba3c7dd5629d"
    "2c12d5c5ba27c7da6415e6491ef6b4560151489d82c4012d41b0383586456712b2f328"
    "f7acc9cdaf55a36762e8b51853f4ed73e01794c9bc8e812111d54bce6961d7920799fe"
    "40ac3db5f42c77516c8ed2dad463989b751951e3f639d4a0292e5b5fb77a76bbfbd67e"
    "fb26af0e70773a6bfb8d4a4b80bde3ffffb23dfeaa43096769bc68a4c89864ef5c6ce9"
    "a44753c0ab62095b6b974aaba936783a22ef6343fd344382c89091dda7de24fe257373"
    "678d33a24291942f34f41ed2351a1bf7fd94b2548667653008475c862d6276d89e3199"
    "2cad349d4cfd07b6a11db52a29555c8cd5e319fd889d2995d2236eee34dfe4144b5cbc"
    "99cfff0eb11b03eea48f109da21f4d6a85bdd0a01f17775279e4ecba5210d600125db4"
    "fb4e291c9c3abd755ba19868cfe9827e8fec2351d1a5dad5c3bddd94c873ac8decce99"
    "377559ea02cd20626246c2f9dadc435ca661f35cdffd36e0610bfdae52c9f2570cf34d"
    "fe74212907f8f7493373a5092a37ebbf450162451bb4af14b41181bf200aad928174ab"
    "8bd4573b71d03aceb5cf52dd240f516a375f6955f5a198cce3e13c3b3577dfad9fb913"
    "f935071d6563b1e13bab126bd8924351a223348c3c4ca03ee67cf04d2285d803446643"
    "f59bf0259294d3ae2b8e2e546049257e6af98c573c3b4f03f9409bd3bd3751242ec669"
    "a71f12fce4abc94e97cba9d675ffa23b4c036d08ffba15398a3b3ba6f11988e20e2c9c"
    "ec9a7b16fdb9cea0385c5a2ffb4b37d85050683630d9563d62a834de287e84f713cce9"
    "5094af873ed312ee0ad23d3e47cfa1fcc3f03360e281faccb81617e1d53b73a79cfc62"
    "2320dbc90d639907290f7c80b84c444120bcd6736d8258f8d06ba02e7748e3ce0d3294"
    "2076d8b214177897a4ba1e3003bae37564e065cd686fd0d74a2af6114f45a3c54a2703"
    "0aee35a2f499579e4e650d6c34bc3ad32ef38294551947ca43b4d363b69b5cdffcb404"
    "693647f76b907fe6b43307b6559d8d87f3ee136d7854bc61cb26fb629068732bdceafd"
    "dd81b348ab3dab67d1e79803f0282a3f146df252664aecfaf9172db628e72db1eabb99"
    "b29046e2c88879286b8d080cf93083cb4f0af460bc5b1c27c5021cfc33b509f9a76b3b"
    "def399d475b770c34a320562d5454a8fdb6772bfec7708e37e464a1331f3abcf7e350a"
    "81963b231b88ce44f52c29b8c388e2c8d7181c244248dd0db61dafd5cabf2aa16e9b71"
    "4d9b73eeaf915b2d24a47695a9e4ccce0eb767a61f74d823b667c8e4d5d62386d94162"
    "a2b870ba07769e35c77cc3dd0c0dd8348ed87b2a17899ca4f4873a1536c339a9b01712"
    "477f8f9bc69f568a1af310c0577c25f699acdc64fe0814aa1e311876a7133521612a94"
    "8602481f043340305d0b409d8e5478e6cc4fc226efc8fc034ebfd67e719ff4a654edd1"
    "7ed0786b12044d6e6ad9ce1acedb6d396ffebb75e4b8d6c7a71c96d4cc247d58f32607"
    "fe34bc5af63aa3a00e7f17f26244bc36878deac5f11b573b5625ea8f2c078041172ab9"
    "54e52539a25264d4b5271d516b13374d37f8e3c6d97f4e5578e71db64da416abbe322a"
    "1fdea6530e927a6528db68e84d9aa7f94fc1e0425d07d4e2ff7b79029124a76a6850fd"
    "8cddab0677132721128ea780f0d3570fad3a20e92796e8bc3b7a379f88a42528462781"
    "ffd43d65e8d8944ce5cb1d8e6d368f245d36f0fe51281f023d0db5a42403330141af28"
    "976831fc131fac1bb137eef869f757d8ecf211cff90b49c2b2bbe4d93c64af8b97ab28"
    "db7fe8fa822c818f99e95669e49b8406b8eeaf91b6f20c3bbcdb72c90ac788a3b59311"
    "b0a95d22a5c178ecbfdcc4272e6437034897446092005e0ea7117f68b04f5b782d6998"
    "163230da3a917295813e959f82dd22302f5099fa7d2d968b9ac11a0f91445d2c6511b4"
    "813185711eff1cd33e3e9f30ffbecabf5eeb869326a45abde99711f80c00d4d1056dac"
    "2d49f01fe54c2e6b3aede272de91bb81ce76bf6b72518ba739bb03e976dcdb19c69b5e"
    "17c88cb227ba48f4f89fb7a2be2fc9cec91831acc296a6f0ac4eac66c5b26f8f0eedf2"
    "003e20c907b5b4b81043d4a9febb319230868e7984cf54b219b5d6e81b13006fa01d53"
    "a77c3138f5d392fd0ea643e69c64f0a4f9a71605c95d95bada4c0fd2ec6bfd7a5e4ac1"
    "5edd60ac2a13333815f1995b023b472a1a1e52799be90218924ed2c0c69c45b59d577d"
    "9b16945be44b058587ab2662271994cacd042f151dd0f485c2ce5e4d0f40ef2ccb6cd3"
    "a75c541ae8a40767b245ad663a7dddd156023983458d519aa75b56b19a2816ccd48ce5"
    "1d1359f61f102bcc6986ee164cc6233a75b56bf9baf5f1fa70bd95855fa4e756fb955e"
    "9f1ef824b398ce0bf64e003317e2c5c6bc9ced4434e792b11dc6fbdc9c1573b90fbf73"
    "230e34705475e0cc345ea234e69379f7188a6e39176ab7828f4c7714cd41c8c73c0f89"
    "6f1b3439ba2dd7077e5144d464afbe8c0fb4f7cd2fcbe857d6adb191cebca9ec0572b6"
    "6be0226754f932505d17d091f51ac974a9d140c53e2f876d646d4752a1e8769c05bd2c"
    "9392bd4ef7883d6b1290f7cd601ec243c7cc5dcb5726283498d7d75188d77f269c0ce2"
    "e4bf722ba99885291a5a393bf0d35aca2dc310886a67c6a78b65a33831b2dc5bd0acad"
    "5846aa05c952c323dffa8717cc33b353143e14457c02b3c4e70d2331fe349b01b1ee9b"
    "931c069a5f42f770a45c43307495054a36cdd8e83f701c0c98671f9d04619c087cd3c2"
    "2bfd4c5db76ede3225733605c1203a367467cf1a3625013a55c78693a2bf892cd8d0a7"
    "1a5368c16e7782c8fc7cbb5858cf570b05e9bd1cbb041cb7748309a578572631f46be9"
    "7d7387649537c78b037ed90d201a53802a8664dde2cbca17cc454bfbbd3609dc11e102"
    "0ba998e1b09136e38b4627dc3ce6a7674cf8a0f3203c94edaeb20c61b7f155630be7de"
    "fedd570714af5c089ddda0c44bc35355ad0dafc0924a60b206142db76505f802840e1b"
    "8628f2df0937c3e5674149a2acf4f7ec6b89146d49b57dd633d256afbdcfb2fe046362"
    "6f33fe7b0dbb6eca5c6fd575a2830bd4610cd8dc687efc34b8fc5008b89d08b8bb3193"
    "d97dfc6e2a0fb8876e90d0144677cefa09f9ac47322fd25d1eafa3540f2d2169c98c9f"
    "13a18260f8f079a2da963760539067a016444e102604cc63ecfa3421f1b81db397bffe"
    "13a05bd00210e36aaecbe5478fdbe644ffb8c2df8623bb131169468920e2d32d4edab8"
    "011ff1b051cee621d78b0a6dd9968103058c5eddcd01a7a0fe26ddfe30a5a43b15f608"
    "acc2f9cc0a0e404ffa0177930f5459da4b8d198739b04ac69317ed281efed919b768eb"
    "ae2da2cf306f4ff99bcfcb14c78af90b696e48b240c563f169d022ad8ba4c91c5bc2f5"
    "8309000c81b65033f8bc792c18ecb65396ea95ce6e5cb0672056fd64b2d8bf98aa0855"
    "934043543900d6d7621fd66b033bd060d731dc64af18d707c6224ff91f05cbf62cb177"
    "6c77a6e877f31ed83c9ea66f2002f7db68017873166fb23ca5b3e91911441c2a99a111"
    "c7dadc2c4b3174d27933e4a9f2e50ffd4db0d790fb05f5184557cea432b5b263a94cf2"
    "12996e3dfbe07758ef104428b0d4ea37126fe5b183edb3457d9c375314a20ea709fa7f"
    "b1a4ef5eba8c7a28a11a004d343ee62f24b9626633ad1cce384dc0dca83b3ad173bb22"
    "2fed85bb092856a6429d96984fac2e3af5085c2b2e2109c29263012d3886dff8f55e63"
    "c488f75dbf642d1b84ed87eeac6c3f6889471207160eaa059586ebfdbdf13b09ae58ed"
    "9cd863004debb41124c72202e9a9fd6058bec95535853629f1c702e93b194e18e28526"
    "8fa08835ec097130398d1a458cc37100863b0c63436300abc4a99cad21dc3724a6e7c6"
    "2ac084406273572eff6a8ed21e481f48c88a062981518814083f878da33fb3b5990a92"
    "1b9917b72ef8b2f38e0b950f8c44b5bccb2b2dff7ac02d067a5c8e4bbd00d6805549b6"
    "344b8b8b9cf42bc6365d6177956b390d29a14bdca3115fdd9f9f52873c30841c6503a3"
    "9086d5fdef36047c30784d7caf58b8ff2066434778c99151df5255ae9d6d41ab9e4e7f"
    "04ca1482d84e5e61599a716e669413023c7e4da523086ef23cf7240dec8cac51af6b1a"
    "79de026ee77ccaa95806c9fc920552e0e527de4d60c63cc73988ff308168e60711d763"
    "476d374aad531409450045cdf9e2ed2b14637e2c5af14b5df624b7581ac4351be4a73d"
    "33fc53f54714ca1b7c8551b141469ee2d352a4fa3d7162d8a41528d1ae00b3707a8014"
    "ab6dff3e9c68844289821ded63e0b4e72289b279350f12b26a965e8a7c387acb6194af"
    "21194a01f5160b4231047758c900bb51a61d142d25aa9efc5bf682517ba1a6f1e850d6"
    "82b7ccce2bf0da663b054d1b6c4329860cc3e6283d72fba40757ee49a265199ef11309"
    "1817371071d05b42e79da0aded1bde8fad5b156d9fd9a21244d2e16edb0df5af72e736"
    "1514b7f0d3142a25d8a91687a0b6071c98621f6a279b692719e3ee736702f7040342b8"
    "b5d74e0b8e97843735a81871e7b94491481891d62aead43f89db71a75441f3d6bc178a"
    "3dcd9f99319d8e2ce78231a86e8611aa888cbd7580af654393dcf29402b15198a68a13"
    "9b0fe4dad03c3c5cafa71951fc32e81f14f0854c710ff1baff63c27e7e683ee6d12654"
    "2b85f85be175dfabd07ed497a0eb793469b6141536b9cbbca7e666997db5118c7c4ab4"
    "a3f50c5823d63cfa4e67f53112cf114abff0c279688ca7055f99850bfb1d9a3d8e8813"
    "0842dc5f8548b93fa419f97c7194d9cd28c6fa6eda5c9cfa0237d1c5af7dd2ddd698bb"
    "2925841016b8c270394253d907cbff7862124769a3210931e23052da89ec4b9b799fd3"
    "a015ceb06248ec37f49c98f48a0b3f1e445d3cae50c5668b14d503de7431783d096521"
    "c0b31ebc03139aa1f340651548cafa843dceae6647123438780a2c46548b7165cf696c"
    "7af65a07b4ae0bbf010974450371ae89ebbab63c6b404b4b44646096c47b487f0dc6bf"
    "cad086c8c9658ca0443a5379794d2242f7c4c82ac27f4c3b1f6f639c53d9b7a408d593"
    "a29682b3334e06b561d3bde6835951e55c8298f839d5d376f9bc65d461d1b7e65e3323"
    "3799973dd830cbba63b6c38771b542d3de9ec76d3e2ea9dd50d6b1fdbcb76daafd7088"
    "10c752d0c98c2d4c3a8876cbfb83a4b324a8d470375e9501d8baf4260355da93a3c55e"
    "03999e4f4be259cba4f9c99b1c316d01689dd083c1ab1d2a460c06db06905a8c790e30"
    "794cc41fe8d755efd4152860767b93a37869703dcd9a0119654282bbaa56312600bf9c"
    "3888a826a29d4c069cbc97fdbc7d181bfc3c98c79814ce0e5d05c0cd6dd781e7ed4ad3"
    "c707cddaf723b31db8b9b926f018f82fb110fab10ee2419cc87f6192a0ca49ef38b008"
    "74e2e805342515c9439bcaae24854fd0dd8055849fe3686939caa80fb7a7ee000a3eb4"
    "d3ecd4a39e4bcd8ba09d049acb3ab77ee7170c58f65b3ffae099a376ce4bbb98693f61"
    "53be10fdc332fc486e233e3b82857bc601e47c823e0738ab2c7eef50d8834ed310cf1e"
    "ce270dfd698cc00188bae82839b9e5d41e5ab029a8008abe83fc6d2d88b54dbbfa62e0"
    "c6ebd07475a5082777c567863f365cfeec0f3209d3f0bd8fc5c33c0062f17b1aab3144"
    "3cde223528154d97dc23f9e170415074967530f919cf45718ee61806239454d4782f9f"
    "cd459ec61483d1a528ba3e916ac5e0a50fe72a1d919d681d53078419b88f9718d928c0"
    "a7979b66dfe730842efd4c8699942ad936974e4c341aa62202c5a85c28b7706e044d38"
    "40f7dd36ba52af7037bfa95a8fafebe9093aa81b28cbcf791f0b74876bf1259e161c21"
    "45fc7bc742949194a3aaf53107f93080cda84cc0aa71a106cf37a6f90d03a084f96dfe"
    "78c6c33b63ceaaf179a0bab6ef2fecc273427f2fc92194242ddd3cd5caeda8d74463e2"
    "9159fc005141a0d13670e9d21e2f5cb81972c79bf0326fa753a060d2f5c2b582dd1b49"
    "09e6bae3ef0d89351654d0e45a144f63ddcd09129598066966d6467e41ac40016fd24a"
    "34c58e4e404e312f959fbb3d2866fd78f1515bc8a92c7d784f429e55dd5b9d0cbba637"
    "31cbb8ab4d013e1c10b7354e6e8b20aa04a2ca65fdda6e14021977ddca7eb06d5003f7"
    "bc9c2598b9c36e23208ebaf19ff713aaaea0c8bb3fda46126bc61e462a292937d9feb9"
    "3d1d";
constexpr char kOrchardToIronwoodRustRawTx[] =
    "0x0600008098b684d85b16a53796cd3400aacd34000000000002a518988b7244413ec3"
    "d4bacbd3ee5841c65d5d11a0385a75f1099a79ea4c1f39ecfdf10af714feab31084926"
    "e5ed0e04a2bf901e0335d37b27c67f016ee74237910fceb3441a96cfbfce6c075ce58d"
    "64147a8f9d76d3882f67792e1aaf083f20bd85a328b774113c35c1c787b90f1ea685bb"
    "ee80e48e65b188735066aee7f92a9221a5600f96e72cada197d56a59195213699bae25"
    "241084ca82f5a7d7d28f8d60e4f1af7e41745f4ac4d4a01d2779d67e99d044270bbe9c"
    "09a2610756caaf841ccacf5be3f200ffb76c5ee8267b6c3a73b91293ae0296b9dc6157"
    "b617cb567bcbb1c3da66b068359e4ecccfbf36f2a95a7c88bb93380a44b563a1030b75"
    "fa0c520640244be34d17172b46c6d9ca8acaccc2cb41028deb8b81cdcfe707191c96b1"
    "7933b318b5e40882e8e41e129942e7b886d373395d007ad0421379ea5a0bacaf48be92"
    "d5c95de2ba77b4e631429328e068ea8639900f5fb0c380f6acb6f9030dff430a64c8b9"
    "9bdcb7364762852f707402052a74a71c3c235f765fe7962ed56675087c72435c225c69"
    "388b81b0393ee18966076041fe8f3c36fced7d5abc8d129b25821cd662e62f4d8388df"
    "bf402651ad5ae23cbd0c8db46fac2afb4868d1e56ed6d28ade7cdb02da9181307633a2"
    "f2e274728a57de6db2d44f2cc06682980ac222f0a956a87fe827c674fe0e5c9d2cc299"
    "387d2faab60e71a6987f474b053aea5d84a3927689fb01bcff43910886379f46b4c8e1"
    "e80f1b6d7957eb204c5c97079838c8a24bc544a1df422a9ed8ce321dba7a90eff6096e"
    "0535b2e7a1b40739a83c938912d6d36abd517f7884b8e7e9363a3071bc763f95f7b773"
    "6daf940fe54cf79751749f3b7e4fca3f8a7c32302c4d89a64c7e4ed7e042e6133c35ce"
    "8ecbdf3d9348a583e3b0a26972a3ffdbb4627194e7e2a8650706b3441ea7d3d04f064d"
    "ba34218f23d3ffc673eefae47c355be24fafd28a67df3fe8924b1a31af2f94281f099e"
    "613c4af57791c59bc93f1b86b7fc9a01549348adbbd25db9e72350eaf23d189356f56f"
    "ef09b326690553919e0289a48ca5860e0a7f022fd07e58a82eeabf96d2b6dc9c388e2b"
    "36871d38dc15668c669a70ebc35fe4a1e30842d6f3633cc57c74c55b40b7f1de712182"
    "2d847db0dbf6db55d7f11c8f858e49e666c25b8155a6ed562f1e4c33290cb94931cb43"
    "aac88a8b57a7333dff465be377e93b5741494dfa406951ab1398d74c20f8a45444a91a"
    "b6638fb71d03981df77651fd945c8096ad829b05d39b47077939337698d3362045abb1"
    "337259bdbb4899df8d20b6028279cee5b94ab4206ff9ac59e54e15e13993fa0724d99e"
    "672cc16bec83b47112cb471a24ebb5501cec8c7688a08d5ef8960f52e0502dcd95a514"
    "db70ff374ab6fad4bf9811e65084dd4055736ff9377b9458ea2b2231ad9b88dd9eed6b"
    "d9fede2bedbc5535d506d07cc9e65e3d2afb6b99d5c8aa712d5a329bcb8fb900ad7eb5"
    "26bd45212323581e4fcf31ad86c0beeb28a185193e8170a7285f11c321a5b953d4c3fe"
    "2d415611cea7496180d4ab8301387ec923c884f1bab2d9da79b956a935a7656129b85f"
    "b4b8bf9aff9c0e9ffc2efe207a710f1dd69d428752c82a41ae69e44ab72b4cd063b6eb"
    "936551629b21d25bb307d73e8f611cf3507e73b525bc450e6d02bf0eec956055d2e0d5"
    "607559b1acba7b01adba7136cf8ee8fa1886e9851a20be95acdc56b8d8c52228765dfa"
    "f3d5b7c2605626401f422bc3182b51c8250fa4e01650bc9846817f70c519bbb5d5557e"
    "039f11275aaa69cd834b9194d35a7ad695df82b36c602f41b0750fb86d8cfee45ff960"
    "6b0d374c79dcf19fd801664fddc2086e153320e4a9446037508b3c6687c98ecad8e1dd"
    "110ef9059bb1bcbd50e96aeb0e0321748cd4d8db7e15fe6e66cc9234231dab2051e85a"
    "53072096cab76a2170b42fa3dfe3f8731b26a8689d05da65f1a718d82e33399544b5f1"
    "c546be483c87ecd24438ae983e214f5921fbe12ab26328780d0d15ad7cfbf87f80ed17"
    "4b985263c73a72497671a72ebf620f12855674c9f02c80e5db2c2b83445c318981b69c"
    "8d2215809b03b86837dc9dd46b1a39885e9bbc89fba82dfffcbe2b54114e360013fd5c"
    "4177d7bb92de0b9f122d46526ff5e4e9b6a1314ad10acef29c4eb9240721564170df03"
    "f4b9cd72b1c4c265052a928b5b6d95ee9a1ce8c26c3c58bc33efb2dea841765397e9ae"
    "7a86f7eb192b0c3b73b61a67de27eda768176d42bba977c68aeca1f37bc0d5ee6695ec"
    "2e3e06e071019872fae4d3400b10e796195e2e05d40330750000000000000ba249c6bf"
    "0c8b2a21725f7e2a5dfc35d61be610c8e34afea0502b511927f61dfd601c7f596ace3a"
    "853a3d7991f2b611eca9bc9230ae6c81969cd5542e3f982c66e78d0329fde9ee38ebff"
    "b651a8eff8d276479a6c3f6787b7c71c678bc3c4a715c6143e454c716531c2f6139182"
    "9eaa73e0e5d8bf573131ddf71b8284e17338d12693d925e79eea019fb5ac1e67dd8867"
    "28284d4fba5bbaf996fbed3f07943ec11fb3043cbf14eacd2aacb32752ddecf7e8c357"
    "1a461b48ed654e9a7856432ef57c315ed3e78a30327b1815b633032cd0acbd7675a3c7"
    "838b4ff1b4073bd51d0becaadd1111f5457fa850a8f4b4d81640d695f6136d319f81f4"
    "1c3b1c1afe92e1331e56150ca6bcf40c500c3cff265597c12d05fc06df10e73ca219fd"
    "192d6f3844154b25e18a40a43f484e50137ca75020bbfae265546c1e0634c944501571"
    "c6829d16ca277ebc46325cf6cd996d64d13179122ee349ab87635346c87caf836d892c"
    "7e8e53a9e4df8022e58506889e2aefd91eb204ada9a234f9b38846a855f17c18988097"
    "292fdd0cd0ba095762395bcbe2fc55f82c60ff4ca7ef41bc25a93a3f124b75e5568de2"
    "7d583ec2f59482f7edcdfcb8678e55ac958f272f65ffd463ba2a25d0b745603284617e"
    "cbccaf36d579a681afd3245246a64ca5c8abfe0d3ad83e127e20c0070e7360a1db0b7b"
    "2850acd0716c0b2e17b7dfabc49dc41b86ffd9a7a1b87160018faba985ecd1b2d1094d"
    "ee3f6731546ddfd28fc1ecefac00ccf8886fe365c70b66bf8726864202ced5a9ac28b1"
    "fd3214308795993af93c01b1b4be7bc770072098723cb27146e973f0a6052b0ac85aca"
    "a3f9921b2d251b8a9c56af9b3708b30ee74b8aa115a9549983d68ab79ff46b55b8cb78"
    "307a0597728d7b259e2b941506d96eef29ad10339cc1b66eee3d0523869fb292aa1dad"
    "8bc2337f29494079c927d3779e55dde87bd8d92d0e6760544933289b74e27a6a692aba"
    "a581fd5098745fdc562c7b9af2b6e311672f2fbccc68cfae9e390cd6ca0862c0e2a751"
    "33b2d69db82f7b704d71ed6cb899b249441b7bb47d2e7a18caad22fd50d5b6ee694be7"
    "e27a5465b80bb16aa48d5a4a3be7c24f23d273c5b43f9298f9eeec198e8f31346a39e2"
    "d76cd6b22645ed8ac8e83f2df8d3b68d9739a7f0aacc0ef80e2be1d06976d7f7486fba"
    "9e1bc0d93136a7aeb9dc470e3a2c33505a8c6022988a9d06470d9a7967160a988119ac"
    "ac393f3958679eb551e99548e9acf55162a21ce97f4f286924410c085daa119901fd34"
    "a02810b2cfa044eec714656e14fc5bbf007b2cda18dbdc03ee360a46568eca4151cad3"
    "ffb0229e8b91f01a9d21efbf2610c90d71cf37893ce65ed8605e1a682689bb1035a0c3"
    "75bea673b4306848bb3901134dc75110135178b5cebf9dea6afdc72f7dac8b01b7d68c"
    "29b25104358cb1943f499c85421be54a476912822d9cb394d738e2572cedee44bd6089"
    "a029182308fc05b87268119e65c6c84cc194b6f4cd755f327a06c2ebcba4b9296973d4"
    "30c5ec8666b85654105a770c30018900694807906bf3648c0a9096be05fe131e9a7630"
    "e562e801ab17264f37a3aaf5a3ba0ad1db66515d803ba244def7db56df3ec533e88d76"
    "c2e27d04e1693eed7f13e2b001445d6b004ffe185df18462bd451b1479e0d03fedbdac"
    "9c06c7aab83d40436fdab58c3697a837068b6708323b683414d5c7589c12db678b00f2"
    "5865eb00c54a084946a149a8b7044ce2491a713683c134f34a15f4ec82e516e622a83d"
    "52b62e4cfe51f9f188db566105b4edb4bf1d091117ead0ec33e044edaf9e76d556af07"
    "60714ccb92e7987b1bb3763e3c6db9fb3cc8b2e35e3ad8f103a9ca76d3f539b763d466"
    "1692d67d7a94eb80e12742370848204ef1c9da6cbb264154425998811129821e6172b5"
    "aaf6dedebab2ccc62d6949280ec688e62ba61cc7b0085a9caf2931e649dd09d3a83e0f"
    "b80254bcafaf6e491d022607604dd0757cc3a9d896212fcb72d9355b89e2457e0a9bf0"
    "7035acd2f18378b7889f70792dd5dae5c89b001bcd9def9ecb9b5f330665ee6f5518a5"
    "c8da40c6654a014fe389e8ecd83c1356d12c399e7c84829e93f6409125ca3c9c354b4d"
    "83133c319f558083574e10bf25a95e91a88ecdb7e33c006a8c29eff02e8a2b32f1998c"
    "b1d7218d73d1a39644603d9ab5a24cedbe6d8dc242c27313058589b65022a4d4dd5a20"
    "231a8264b16c57047c6260caf2f27a47dcd891c8a80d272d1e0b3070de494cdced2a97"
    "acf3f626e5bf15470b1cc30a82486f4f3eb57c97d9f6831e12d95c15545b4dc7d0e0fb"
    "a398bfcc20648eaddeb4331cd57d2e7aa39026105b3bea4393328e603db89e0340da17"
    "e365a2aa5b6b28e8ed0346146db043018a203c22b1a1112d9158edbfd31050a1b349c8"
    "afe913dc0a21fefbcc480eb6f2e41d32854ca5c414ac917071a5d9c98d1791c13a100e"
    "4a5bf3ceb15127118379c4ac2d9b50312b95b76b3eadae5a4acbc35f0aa990d95f96aa"
    "6ebc8e690d63f67d236e5405ce202be1ae281fbc821233d95473a15309df505a3b7f4d"
    "f40a4fd07944f5b8ea83c822bb34b1fa01fa095fb19ae7aba3a5f8843993b987bd3d62"
    "ea5ca84a703186a457dd52fa03b322c828e037fb8d2629ffa7c899b8ed823bf2e3ca33"
    "e5e80726b5722d32fcdd14c16014212be3b35ad3c027283605b53b29a3accaab09eaa7"
    "3088b69b92359ce842fc76580b3a7f65d66e64ff6f32632c12ae85c4c3554d9c71063c"
    "6d4ae2e00d51db38baf6bf8252ce3635444f8233ea24db660fdea5cac9c08ae1fa9d74"
    "24003a52434f284586f68f35405acdbdd0450d89322cefea9727c367c1f089af6746c4"
    "e76afbedcfa3f760e9caec1c38803d00f6bb10d330e41b00b73e126f15d7514ccefe0b"
    "184108dae4c90d08771b717d21590deadbe251a1f14d12105ba156b7b5411bb0edf67e"
    "90634ec86c920f728219a1c16880752af61ea9f900266c4bcac061464d68a5a9981ddb"
    "1cebd5d398f40a6738ac137d65d6086e829a03dd1844e3e36c65c52aa3a05692bfe655"
    "a0033d2aecce01cea4a88ca76daa32d712e585def71b450e990995cc050231c6f39a44"
    "38c742d33f6536983790dda0cf37575e04bb75d43f1b979bae02c6c67d4bf4642b3fe7"
    "d89e52664c44b54783be7de454fa540bf69044567709691e456fc9b7040ff5b7080338"
    "d1e27fb9d741e6774a2374e8cb897c4cca3bb455880b0468fa7c07a3e3b4a0e4f91485"
    "9ffc42d618bd28a2472e45dc5b3a9f962971c4442bdec12cc7b33984feff68e823505f"
    "2c175e537b9e853eb98ca94e3e8ffd693adfba8407844125e53aa1dd97399f97126d44"
    "6b0e15755c3dbc6b92cf20f76f4c34bd353227a501c5b0c4321e8258bf9c7993513d10"
    "2fa7a006d746c1b2415806fd35d9227f9653766f3cca6d9032c90c3a1fb5976b6f0bed"
    "f62a44513a49ef792b6e8b0806d9461516b003f43367084f3aae8d62ec756eb8dc664f"
    "76400327fd14f21a3e6ddebed7e271c2d6ea1f6353d57f3d7954bba5bfee0c0af745f6"
    "53e8247b33234e765d5447d48106a35c8b19432120c504a3d3d77a419fefcd6e6538d4"
    "890432d15eb934d63a6abf6e98b7fb3351112fa4159005bad3a8a6389d6426a0648201"
    "beb883c0724fe6b60b101dd57da71cc40ac242ca50c49a2fbd104d917b4e5209600847"
    "2146cd65606f79cc8e3de87a5905f78faea5c9667799a28abba1313f28db77216ff888"
    "3e0faa9641b0146785bc576cbd2b6abd87f40d221e78ffbd250a1c9d90fb576c657a3f"
    "818f8f9bb7eedf4872580a6d73e9082f66c64082cb722d534981b0ae1fb293774652a6"
    "d9a4ee910978eeb0437b98130e29482b0c049a3f5a51fbe716a5cf819ac4442def50ea"
    "bdbb3e0256e747a1ba70d96dd87926cf35d4bae1b86105fe829def462b54fb20da2429"
    "56c5654625e2b344105b3325c31f13ff67b3ec43b0b63a36fea4900f79802d2bd43b69"
    "e406b2622a52ff17ab3304d25755dd79119e52153ede72b5effaf0bca9f27584d3975e"
    "f22797817247983c25024b9e856dbcfaa3fb1b6df5d52b0352f9e5936087c91ade5a75"
    "1bc6bc422b12c9f8c0ff55949a7147514d1e2815482887505c5c37d6b57343c7340328"
    "c11cf7a54f3651f6165c1ac8ef4967fa5041e63697d8fc3c72939fb4c6e292739e2c58"
    "6667ef7f49faeb3ead9c520b4414e85c28c242ff8496af3ab6355e2b65b837f5136699"
    "74e2305e064645b693a59251d583208fbfd4a759f06e9e8b09db69204d089d139f1d50"
    "9e1bf56f868ad86d460a8c4beb262b075dcc987ef2723b083cd91d1d8657955e664fda"
    "348618e5646769cac5d5808c30999b52e41095fd7402b369569e7a327fc04416ab7afc"
    "61b2aba3ab17c23c0d965c71221b6cb57102190785f6d75e14b678b3258b13c29ce4d9"
    "62170952cf3c490540bf0a5fdb8104173c8225b4ce8612bbff3f564998e237dea7ecad"
    "3c886398d556a924689ad9ae2a44a130d16c5d663ea9a87a65c30863370f0c749b6437"
    "de107399a51b12c76c2ec7365625c41f8ea3389d1bb3d133b8943a4fb62f02f993b32f"
    "7186ffe1afcd261637f3e17fe0e980592d8c3ced2f5964eafbbf4ff056be013fbd3606"
    "6eea6b3ae52d95c5601d3840101d9aaccf246a14380f489e2065551c1eb140e3b7fd16"
    "18a149e10991b55f062d480f165fdf5ca09b7a7a50530ca9fbc171595e15af22340157"
    "519a668a0bcd522eda0e61a9e5b2583ec46949afff641fbeb92a8866953eef4581639a"
    "38466b89f86c23e1dbbcd8f51fbcb085b13c3ecaa00cc50b7413040c9d90c03d0cef74"
    "ebc3e49f29d3659cd2761d9fbb3249224bb16dc6be25b339bf930d5555a98460337d68"
    "3097ae74974a426d9e9889da59189688b1436e77296eb203b48c6e000d3627fcd4c5fc"
    "f09afd1ff1790f4a98b91261c339b71dc629daeff33dbfa51c9e45ddf2b8b408eb4771"
    "4df5e1cf1b7ca17c4dc313cffac8143577412602dc7c9a2251bc5302dab1cda5345d26"
    "220ff1a8b6266eadcce3482788aaf0305accf60fb257331208ded2e4b91de0969a0442"
    "f340a956edadfc912677de2f05354edde324560e743c4be7d7636c41b84c2f5d3a9b71"
    "114cc3767b1079f10a38a2ebc3fb38055bb37eeb984ab6db2c9171ccb51c662fccef82"
    "9e64132c448d73a4ccf39f74d56c7d92022f3f1830cb8449261e493fa94255bd03af0c"
    "fe9ed2079d3be2c7eb7292f4e8d0db4209caa2c450e9daaf49b779b52edc2206143897"
    "207a687243cf1cf9e95deb9af14466df39f8dda15c8d818284425944288f2bcda80f5e"
    "df448677948fdf9dc6ba4a1f97e704d2bccf2163a31498f8f3376d01187fe9a7df22e7"
    "c4bbc39956c4bada50f055343a5a059480ffb25fc0ab0ce87a9a0038dacd47f3b9eef5"
    "4ae6aadee304aed3c24a8ab7b070b0833b169e1db52eee4f2581f8d5c5b78c50726f6a"
    "7cda2620d00ddcf294c1aa7778e1e20d148bb14f309724e76988977241d0c60989fe37"
    "e9a208ed3a8ec45d656625aa2b0e3faba6e67bb63246d305255aa295c80a1ef7b8109c"
    "60e624b19a7c0d9ab116326faafcc17a27e8af99b1ea67871db1e1812727fd55fdc22f"
    "98ec38f203f4e73c3563745e6629a98238f7ccfe2db681e71ed699a125dafe9a7bf3f1"
    "38d51ccd06353e67c1ae3e4970114394bf9411adf98e8cc1877f45fb56b12c811195cc"
    "9913aa1e34834ae547566320bf8374e8765af0887531ec8ceb6c600c893a570e790b13"
    "229b43a91e9473a93d628f4f3fcb27488548363bf83fbf259674e2dc30871c2c8bcbc5"
    "1e95ddb1fbc3a4c97d59b30ed35bc9a4fdab860489917d56cba8e02b559794cb8dfdf1"
    "605740528694b6de2840dcc3ef1d998c10d6b29602993e0a0c3231c3195b6f7cd1f90d"
    "8b60021d71f653c68b74b310aaf90d58e742212419100924cb9c7dd81436790a028c2d"
    "cf143904499fed46d62de7e04e7b84ad4f7d1319cace2f56536f8165b2f6656a31b267"
    "cdb3351ee23047d6eae0d3557ad88726ae73dbce1f4b62a3c4492ed5351db5e7fc2581"
    "7e4cc6cd5bd4b3210572cd8500e58db65ff0e84066e752bdd5ba022a1a0ca3c53dd387"
    "25615c713d8b6ee69405fd5a7d34219990f272b2da7e0fa7caa5fc4a9512778729ab74"
    "bb11979c218411925b890f1e6249be35329ded88c5adaedc35ce19adcf02e97875495d"
    "97b59d3d7436576eafcddf923173f4fc2668ae7294f4f0eb68be01d7705ef85af64671"
    "299bea43a8787f31da898e7783b27ae0fce18b851a17f9d0ad956d0a92adf0142f05d6"
    "887a588f96b5ccce706a3406d7ead2522d080c860f3ee3a9d043eec33901eed78f9c0d"
    "0f570eca0f4a4835def40d452b4df9a7213463a4154fedd800db120d427da1c728cfb7"
    "181a56a742c92eb10ef7d6bc744aa099028c347286e9940f548fadffec7a4bb5d5fec3"
    "9021fe027507ccd9a23b7c92d2fc7382302f81af1418a89a2ec0172998ad9c8125bdfe"
    "14252ec270785182b5b3663053cb594f032534890252cfd3f519baa1fbc5dd6740f075"
    "fc162aeca771e676bb2eeab18a0c2e0d941ffe9052902e25fc76fc3ac1d26f41f6cb3c"
    "cfc9654e08b00ab7215e1112920c1546f8d22b26a5773a34a627ee626b8cb5abf8dba1"
    "16341eae842c452d3cfc87eeae006e84661e351c3f220f396ad64e98473d163e0ce229"
    "7ef23705623253deba432de8416726bb86d479d5cc30b6d362dad53d016150f498fbc1"
    "9565137a1674100077b8854cf5f729b1d23aef39cf7f153110ae24f21c46e6e356ad21"
    "e54432e793ab584dd85333cd774087321bc18996fe15dd8acc6db8be02b6e021e1d081"
    "7702aae8ff24bd604a1da0b8bdd622efe46d738be4d22174df9e65053b963844875117"
    "fb84419f8291e9f346864941607389557541b6c7c501d14cc82eff0026cf0b672cf5d2"
    "659f91bdfb55c8d4db09445b46c984b4177b6fa6e4e8242805bf0e77da3751b7af409d"
    "f1aaa76d2c62b645fe95d36a0cd187596398d12e4c6b37d6bd429998e8abfbe8861635"
    "59413f89010f69ef0908543927eb05d5374376a6566ea7f3e26455ea018ddf6d1ec607"
    "84b41f811fc49cf3d2d79c514b0e108b69c4f48f9b214f7a833ccb280d7001a790015f"
    "6637697b93fd46dd71c83ad50b180f3b9723d1ef904dd08b1fd56e4bc8c695dff32588"
    "5cfe10c0bc445f12d56931f4caded9991152e565f26817a5c2b2f9532f65ef2d5978bc"
    "d85a26952b210cfa8be37e19831ca75930f669dd0926083609ad68b0681b4ca7bb857c"
    "020e60171734cbad77e60cb1a0529fa7bd09105533ab77eca205584a051e44f5f22986"
    "efbef586026db4e56ec5f2bd94bd748d71c7866328a76c291c5468e4e74332b38cd50e"
    "b3126cd0e0c706b331061c6c8873d4ceec52d29f012e4b611fa91433cdcfae00a127a6"
    "aece53194d001b75ca30adc485af3929386f67d636a34c123e5d3863e24d2b590d6c21"
    "95a0cafcacd029a9f82f45cb77294c49ae9e7bad9231e48d3e06a3c8e5f274955b08e3"
    "1a5c32ab1807a33479021315e6c78e154b0f070aad70d1e91370c86f64e3beee30a1aa"
    "c4b592147cd9c0fc640f190b70281b2242ae92f5812c250aaced73b7e9e11af327dc37"
    "cfb043b9f9f8e66acf82f6c2198e6c82d34aa5ddeda1297c4ce0bf6491ed27f273c59f"
    "c94b450af389bdd3dd2af226cf1d9ddf2e712512e62c2444183bd4a52e0609bcbfe8da"
    "35a4afee66ae1c5a1d516ee5bb50269ba119a10ccd979b2725692dedbd69b1015d1ccc"
    "c82e340c41916ceae106439fb12eb41454991b7b427aceef47358bdb227fdc4d4fe913"
    "177bee5aa3dd1dbe6c04bccc7af3bfad99c24bf81d30dd9e5ecf98d224309d7513c960"
    "fa16f72464ee6e50104f81f76154865871226a6f8d59924ea3798d07bd18ae826d1266"
    "999ea3f091d4f484f6ffdfc6d6e9e47eb7b71c8d85ad19cf8a9f315d11185b76b69829"
    "57b6a15c1bf875c98bd6bdbd4b919000db2ca4e7c2a8ae00d10ba08a080fd81ffaf487"
    "24fc8304bf710f9dc96ab16b274de1cffd6cbc9d29c323889330fd94870506228acfef"
    "d5f4086f1a164123c651e9fdad6912f32329cdb1d461b6ee71aa9cd4fbbc162f2e7d12"
    "279b79a1465676fc11e58afacdf018c98451edf3ebac97105c59782529827ec9195552"
    "02c54c11bf76ed4d36d8f3377b5a0ee8224ef39f96b28179ee8a06844aa74853e8a002"
    "d9c5ce755ad1815c050bb72e141ccbac313c693820f18ca10fc0c2a7305b24483f8fb7"
    "077592359f023b0f1376da95df3bdd213e630c95ae32e7dd2ffa6dd2e2f458f0d0f591"
    "5b3b070d04aad682937318a32e15933b7594727a233d5a0ce1d9e8515291e3aa1af73e"
    "849f673a10958d4a2ca21fc3587eb58bc96d4de99ccd2b35e1f4fb8525f1a533ffc545"
    "a1be8724d19b52933be9515d987f36e707d926bb702a186491a83670301070b96d24ef"
    "1d9599c354dc7e1de4b0ed57ae03b7f4a3d1895c854c92d42f36cfd681ed5983937b86"
    "d8228695d94a1294c01c55a790b9fc01430cd60f76c82858febd4ed6e5bf95fb7413a8"
    "89b97cd40857fa3ba12dffe9bff483884a7de61b809d645d4d8a0df0c1f79f0b699aa2"
    "ca98bf9e7ce43929ce95fc01ab127fbe0473dffc73aa1b8f28af088340407e7fd42521"
    "10ca2a07eb42b54a44a3ac25fe1c646065daa83595c33dc04a0563a090228fca5e3fc6"
    "f10694df3811bfd16ac514e5760762e39396a1026a59c61cab14dc41329bd4167cc53a"
    "14073f4b5ea1f0009131eaa980a6729c81f5d53d9684f1f6a124286f0173ec6e84907a"
    "c6ab1bc9312a0f73d1aca10340c091b3dd8b1a750ffbb679f7c005fb0f48204c0a4745"
    "a70f8012e82eb2e5b7b33022f1b470bcf9b4b84d6dd096d5daeed6ab29085bdad607a2"
    "fdcad8578afd5df2084b504b5574958aad1f43e675e1903efc8af3250d3f256420d422"
    "0e2678c218c0d2791027602e8cec07714841215d0a77618435f7152d7705c481e31f73"
    "d1845adfa571f7314242f86c8f886a96509229c450de8bfc25025da7f1bfc4424f9d70"
    "81791ff06e020b296c0bf54b1ba1e7c18a0d2769411f68c2dc1bba6bdec313f017508e"
    "40197be165279c48480a795b43cab70242d0181b57d1cc6a4eaf02c6f69cc95e20fb4f"
    "60a3277042a7061756fddaf4af691294ab6cd53e700ddeb2997b14fcfa3781a6d27297"
    "2cff3a49fa5cd8cb81525d4f8973b7b8b62364080f669e4490c3ebb2f73d70ead5a84e"
    "b7c8bb1de9bca21a0e096c647cd1e277224949e49e49286a32b3673651015641c4e642"
    "e056ab70180420dc064ad42943a6c084086aed9f21e09c05782e3ac26381caaa39751f"
    "ddc6e22819f2547386423ad6139ed9d5bb22624b3a5c80e514eb8cb602ab119adf9df6"
    "b70cab8a64fc9cba01212945f0c9fe3edc03b8a1ea886b556d71e68fe0c2a379bc167f"
    "8fe60ff23b049ee7159ad8252bd864b855deb4d91bdebb5d12fa42ba2309a1371487dc"
    "a01ac1f10a7b8870f416d658a480f48f441a3f7d4d0404d50366be3a056e4c4a6c6915"
    "6b05b817fbbb6e3c91450095fbd5591ea78ba16d14ebbd29cf6abf300a0ee3e47bcbc7"
    "04f781e2cd35e0e973210ed8872a0c70a7d0d2091e7e6767d491933306decbe4f00ab6"
    "c26d1955b039b32f5149314966836813f310fad223edf36f017573ecfe32661c2b5baa"
    "2360d161c34072d21d25cf505dfc84c21bbbd33a1959cfccec47fce4039daab7d6d10f"
    "661cef49b79763336fb7d7121db25255c97b8dbbc07bcb066a297a2598ff4d14016bde"
    "0fae18ac315079b532952770da61f5b44d30aa5cfd4ceebf7810569eb0360749c0794e"
    "cc471350242d6028c5aa8d2e5740c05a623b87a5af558335c2d17f68b880fcde618a3e"
    "1359b941ca6042f9b5ee1ce1289cf0907eedffb23393657e3f7308e1311756f0fd6733"
    "16a5e7deae8c5b0b18134278678b0693475ebb29661726598bf0e91bc0dd583bac4688"
    "56d65825d9cff2e258db5ba8c55bd649fd60575d4564992f3276bac5984e19bc05d293"
    "c696d48fe30315fff20458ca071d25fd76606737cafe35102db6b7351357f8632afe64"
    "47fbab0e1a90c0b31f12297e2f8df127eaff121cde4899401fc8cdff82870124718d37"
    "feeab19e93888a6a640e811b9a585285d0b23f0ff199908a3a000970100005b3c37052"
    "f1987d8f5a2a8033557abeabfa9e0f9630b2cc6587b0612567a377c796baef9d41a467"
    "b16c3aec1c6d9544e9224896f70f1cb65b69eba5dcfa2cf5bb4adfec55ac53179400f4"
    "52e448785fd1816ed318169122aeb1b676151b22ab8686515b1980a3c0839ad8b75a23"
    "65ba79d74c4b222fb45ad7e1e1e73c7f403e187f7349998bb58a6792e3a8d6cf9d51e5"
    "fd4a4d9914ee74eee94992ed955974f003c88c0937579f25f867fe81edfcf41c6f31a1"
    "6407c769491ba2f71f911d896bb0b7545cc3e1dfad97e7833bebd9c1ed99c46cd43ac1"
    "beb108cca2e5e2fdeb39d714f16853927eb9f80bf1d6de5f8334b42b2d390e02c6b9ff"
    "03cabbb398163d83b499eba7a45dd8c97fcc104a1f8e9bfa211f9e6abbff20b16a2006"
    "1a567c326e2b14a8376262a158b84bdb209df304e7d8558a683e430046f5f875b11e1f"
    "b5f5ce0b517bf9e28d1264ba97d11ea460014c4c7ed31ebc1d26a21edb99e923d51b72"
    "7120cef4ba37a20d431813b027e092fea711863db9ac57c4ddf6478fe1633d22c0bef7"
    "9c127d5475a9019f6c9816c582db00f30ff9bec7b689578aaf09dfcf66d9d32d6b5ae6"
    "c203585ff2a4fccbbf3836de920e01f25a61546f585f06d63dbd8a57e49675f4e9ff75"
    "8461f49d4e45446ffb7b84f96ef8dc39300253cc6ca9762b74cec258886e42c9f8a24a"
    "5a5300547ec3622c62aac209fd74110279263916d07fe54fafaa8000c7219a467e909a"
    "b622ebfc1633074c1fe111d75ba95d84131bc86294b3b28b30f843819b091a8dd9e334"
    "3177df68d266c190cb1f9b6bf9653815aac20fb32bf7f2889c8788b0afc34bda052205"
    "5559e5d32a737d275b2cf8c5d9c72d937c587dc768ebd93b8729a395d23b4fd2a664fa"
    "833421b82380ba067c88ddb50c82402c01f5cda6fa91b2ad9ce636250800d75521fc52"
    "7c058f0c088b37961aba505a32c6ba6c812d6518c3def7eb755ea529223445f3044967"
    "ce5347347e561fe249c43868f50642859eb6fa2dd7e02b65ad2bb1f372578140fd805d"
    "c74392fe550949b8c7409bbe7c1e4e4df64910ff738a2f12e885658f73f1f989490d95"
    "50f678b4bd4d3c614976e9864dda24cdeca5dcfe311e22e8da677444eb845ef2badc39"
    "57004560ab16c30af46f86b77af4023e3fdb8a02ac18b643cf6aac5ad2d3170cb1d90e"
    "516da5921b9e5d75574489dddab5b0edf73d717926b00f77ed02e0f1a284c766e9174d"
    "4ce6dfcf7bdae7e6fad648a768256b9280348a6af993a6a7e9ceb637b21940664b9c14"
    "f27977b010491ce1d7c2fd38eb194193446649cd7eb81461b5e18d7f70bc281a968c81"
    "8132fd6adb6d0e60fb6060495bda32fccb3292345eadc12e0f009044d6f919e14ecf09"
    "5a944be1207565a0f885f9fe15cbdd43f93edec09c0752d915bb440100dd87f12ad216"
    "b7d4f3bc990f00abc5f7b225362413e958b7dee531ba5e74135aead26e5d5ff633cdf4"
    "55fd92a28973d9d1bfc9fb5333178cd5950a0155c7fb2136ad32cd2230aaaa65064db6"
    "c8213e902d8da56c8466b6ccdb699797fb1d1f5e519d945520152c9bebbc8c327b2877"
    "d06aa127a903952c90be41067df1e97d854ee37289ac0444ad925acd2fdf180d046ad1"
    "d7e8b3989146c36bc02706a50a87096c1663ca09db08d11290748548034300dafb691e"
    "ceb44eaef6f84572cc74e71dc6c3ba46a04a45eb671283189460118fe6ac1708d359a3"
    "643c17c1bce448c9d704f5844b43b5a0298b7a4290310e422edda7de109346856cb4bf"
    "f8ddef12604d13f07ca2df8c6573ab1c58ebe40643b61d002b3e5aeca6d0d1ce2a9704"
    "586e9a8f37060758b6d953ca59cdff7a7d3c97a2860eaa88701c89399126c9f6b94ee3"
    "9bca27e219563fa9770562d729a2dcebf17d4f0a028aa6347eaeeacbff0e5dada5195f"
    "051fbd806036dbac9877712c62d380dc4b0c64cb4b00f71e0d616dfe5dd107ec7f77a0"
    "8b32132ae8a6e0a91396e7df0984d672db268e5ddf56489443d1ffc013d09f372f75c4"
    "7f146aa4e644033868ee635ee52707386cec7028d71cc60d9098af0419e455f8a0a53d"
    "f59cae59a86c15f83fcd901bebbcc8ab575dd03c1e189a4a2df7ca9791beb556f9f159"
    "4b8032a31768c23bb793410f42ab494427b75a4b27d2ee2773b5df61de6ee67b37ff7c"
    "0f0449cfbe72e955ece6277ed7caa1d5a9b44db6f64a4203309f804fac570067e60214"
    "c1f32b1dbfc5920bf9c6e14483b8429c116beda1d1ea377e42271fb5f8603286614689"
    "8782bb1025ca61b1b8d386869dd73732fe05a276ff2014bb484edccb5df5a34412463e"
    "36d65a73a7755432814efa74d7444eb1f4abd7ff09b5d5ca876594d2ce200aceb18da6"
    "517a25d96616870b38379d219f37b4bc00b04e6392df90e0682ac7543d23ec40ef4db6"
    "28e674896a995c8c5c27f162ea1cc8c2053e284f80a901eb7ada68237bd99c28527966"
    "87f276f76e2da61306030ed136a06e3562dfe81fdbc71c497e6e78b1d6f86c8c975471"
    "5742e32cedbd581cd8a1bdb33fb7a1ab72a9e5d10088c2924250b73ed5bcab162077c6"
    "e3c3b6b8db9b534663c74d18b5adc576764af3a621062d4f3b25614e3ef69a89e4e06e"
    "4507e3ff1bf81dcce309a315727c28c4a3e06fecc6ce3c2ea7fb2d07f0d8ffffffffff"
    "ff7219faf117caee2f2478d00768dae6bcacafbdebc6d9778dac54bdfe9bf3d106fd60"
    "1c56ffaa1d64e8c8aa56826f35695609b5ef3e42744275d88928a905bb9fb0762a0328"
    "9948f48947407d6cffd49528988283922d4b88c9efe68ae32a00bab7508e922d10a2cc"
    "f87d85e08b9368abe1dd18d0a495fa3f6807eb88e353fe17fb4f34c13cbd08019024c1"
    "f2219ceeb6b00de62d157e47d994d1ca37ceb4271dcf0c2ed57116627d57a341c3b322"
    "6974b405fe78c55d23992c3496da89bbbc427505339d58cf04824a57ff9c7f13558296"
    "642fa4afe5ed2beaa9f3f983fb0d0a37ddb2d4c84be041bad96ebaee7435293a61b7d9"
    "0e58e51fe91ce4b98b5e207513d718ce3a487243ca0b8ba815c89895bcb15644987fa3"
    "f0a6d31f629d521a4437eba8a18551da118634cc16340a3b7989b598b3aae9810cc848"
    "ef8bf1e7c5d9cddf2a60d52fb97cb9475d624a129114b7f7e69083030c84cec70ac4d4"
    "ffc785de2c8ca92fd450609ae3830cb06b2d9ce6c561105a8de3cc49a176e1ddf00313"
    "837112d8776f8295af573f8eb3850ba4e4de4eb19c798cfea667bbf74a3818a83ae42e"
    "fcf7bce445ae92c34283525928b2f73879ff0a01c49c0c9a41e1a97cf0cfac0416e1c8"
    "df2118e654bc1467db5b0e3fca822b1728b75e1dc2c12a6eba5387d18271399d50c9c2"
    "9c008bfa0aa30897da608f0072b8abbabb8996f3f38256580c0fb2e62171024ef40750"
    "cd5a496aa412498224c3c13821c2f8bd7c2f34d61ff7316fbd24a3068f45d83970dda8"
    "e68adcabbaecce6823b53c71fa5ec336b74b1c8a2972769de16a2657bbde040f271eea"
    "094583ca2791cc106f3c40c2da07fba82657cc2add5ae3a8a08a7dc1fe99dae72d318e"
    "26bdb775d59f63f8024dc0e95a1d624c5c7cff8d51b64d2af4f30c056a5b5867196777"
    "a9ee9190b1360118d4b7bfabdb892a15ef05b77d55951b4bade3507e6105d6543a3209"
    "1a271123fe37da96b813154822d66a338c830c3fe44e37e154090e40d15cd962d963d0"
    "8b3d3451abc828930f8ec2a66a90a398f1ab8d0f821d0f8e7d98657bdbc3ee6f5f3efa"
    "3ea65d6b37f044c9c73b79ee68ce066354e8b34d55b950fdae414916f0e97ae9f181cd"
    "3cc32835d639928580da7ac7b88232d15bb10277d922b4801f57e8db657704991803e7"
    "59521865d122beadfe268867c19d79d4cca5c838393d3c27bcc32e2a99fc03b84af7d4"
    "b249cc20459d496dc7255f70a2d88b023f8d0a4fedd946cc108b7798b792cc76724654"
    "8204aa6524649fb401dc014b6041b83ba92a737447919dfb9568d2ed5e8dc854406833"
    "2b1fb0d32fe4ab438342072596f1b4940da60307c543f3780b6a0a14ed249a2f5c3eb0"
    "1d5118cb9be58c2ed3545add6b9570b8572efe052ba9c83d562f3d254a8643159404ac"
    "dd60f5ad1f93acf7a8ab4cee2c68beb0e5884e66cb606a9e4fd0b9ceebe7ea16c3c710"
    "0c669af90b0887c93ebb77237634bc5f41f6d0192dc83f40d67f788e925040f7cc4a57"
    "09af2152a4cd3fa9e0e95a21b76eddb47e59e0f4f94fdb0c5dfd355b88ab2ac683c6ee"
    "28b0f79ef68a1cab3985b57fa9e20659a441a6082c35dbbd86034c3d67860ab0124678"
    "0fc65ec411adf649837c6e54daf36516cc3dfe978ee8d895d2fd8425414608c60f7d24"
    "8a0f2b2c517a04016a860a984ea21a3d29de81da3d23a092be19db85eb053a1be8e608"
    "32732bc3f8e9258d889412c321e92cb3d8ee916f11887db3775f926b8e6a9f59535773"
    "4a607fa7a078793b1e7dd4ffc0e0d2e3679af2e5c4376b05b5d9d38c6129d6fbfe16b3"
    "e6a4bbe6ecc33b7dd821b72b36fdbf9a03a6402fb910a233cda24138f7ba1288a6aa8d"
    "9d875de2aedc3160fab8e5f2136417394c9e420dd9c0c76a3076743bfbb7b5e70fa745"
    "36e689dd5b01375cbe3821dba185be882116bafae803bad67004f001272632bdd5daa7"
    "151d06e02113433cb4bba43d87757896d0fdf28ad236957c1363879b057e96dc00d01f"
    "6dd0bc564f0620a39a093509fcad575e72a64503d4e06dc8a4df3e24cc56e5376fb493"
    "38ca32f2e583279d898f5ff2a79d3d0207b6b3f9140059aceb2908e01f7ad289f9f580"
    "3642a57ef97134eb2a9b7d9c69be6272bec3613c1ae11f6f127fd116a55381dfdbab95"
    "271ce48d7a8b3b9890898504e8831fe32e118f4f1ac782262962d5aa3d97d617481c49"
    "2fb7c261b3bfe03460fc1609d5178e30d7043c84b449eb9cf9568acc3507d0a39c593e"
    "d49e1999ad482e3475974858f962f6f2204c09e1c6de641007aec6da416f859056e359"
    "d993776452d79cae869cad39e87404808364357a37feb5111d7296116084475a83b66d"
    "21586a1a976113855867d6b422b33782dffd1e00cc7d02ebbe02c95569ba7f24c9bb85"
    "4286bd7c47fd35ff34f3d2486ecd85ef3472cb10659de345f71aa4625280b959716238"
    "ca4a8696a5e19aad4c6c95d16d1b6a9040d0e0609bdbd0c7ac5d2e99bd4fabbf2362d6"
    "2fd886fa3ee089ebee3504db26f0dc18a52c54256f5ad8d462291c7cf013b9780bd53e"
    "6cea1703b4dc7c33f327f22e534627d20830e6c0cf4926de7954da65cc2a55162629fe"
    "3f3d377e22cda6dd56d04d06a14703b69d26a1700a0d66536796d7c3a3688bc737e024"
    "3333490192aa0d5d1d0863dd5dfc12b3b3ac7a87e1b945d50da609ad8d10f3d08420f5"
    "f5e5b7f7643fd46b480063f87a7f4efd5e9308e52b315fbf36698211f1b02479e5dbed"
    "f458efe4c34ab1b8370e7020cc1a0c882c57c7883c32b1652e4cbc1999fc4601319a98"
    "f80b1b7f3667c59162d48e2418702157acf878c4297c8863219fbb05265bb85b7b7d37"
    "2cbd8b4d52e7370648a33a7dc13ace2cef0a4dac58064885ee0086a2d93abbc63ea8e5"
    "6d830ade727ebf8b791426cc3e85d84166e23b20cc84f4b39649aad89ca420d8fdac74"
    "d326521ca0afa5041ab5aaead5feb32e956df40dcf6b67eb97151d6a319f4088b5be89"
    "4c9b232377cf84cf23b407732b086c3e1e0bd9fe5d93433c6afbd29608a5ac516bf2dc"
    "18da5016217f556ed1155963cb444be9395d90ac2a11e0edfce736160eed5c8cd0557f"
    "efc78dee65a510863d5101a70c3ebd09da70443fda3e6a207e07148d1915b61ce8feda"
    "a453e228ec34de417d916be4a3a09a78c9d44fea11145bb55d358ee42fa1be201ffc25"
    "2d15c25f91d8b34d8c40f59e7bbd12bd600930cc49781b9635d054f680d75de02474c6"
    "b945134f76c79a8cf90e74edebc0d567ce3fc543da00f705a85b52f5fa03c1075211e7"
    "e8adcd735e4eeb16e4c30c3421a3bea9601430cc96694316774136fbce477f6c7b64e1"
    "99f5f986f3103baa7ed2e79c25be67777ba39c6264e8650e5dde19a410a04df4200ef3"
    "51765bdd9877e75ee48c94c0840f4c3d605e7a012b47f09b8c179ae10258d1fc0055c4"
    "2e343bd5f0870bd93930026df4c1569f2201ef0aa58e5dedc0f69451a1664ded2f9cfd"
    "85dc7c3fe24ed559064c1906f93a274451dd8ebb61cf9a21ec6404f731f56a82165d1c"
    "58db172ce14203e7ec721b07a3804f05a5e87066ae4e8585b65360af35b30c0d446dcb"
    "b144550638f4f66e06dec9857949060e60c0eb5b17f8d525c409f7df4d7e7886d0af81"
    "682c734cda351ee0c456738584fee195d938589038151883d2955c5944ed2299381ad1"
    "14cf25fbe7829b7da39dadc86a447fccab0129f3ae81f240d5f100175b76ecef6bc13b"
    "280e8fe05190c52e38ebb739c0bfce21ee0faeb42e65a4117ee4237890f56b15aa823e"
    "ec1e45480b0643929cfdcc7510a3c6a28abcdf6712a052a4d00675cb10495073754ae9"
    "f37c64ec6da4272f40c529e338d5b656c867a72ccbbe721c04280f201e6442a3a27571"
    "aa8be757bf2cbc51fc7c6c611d126a6ca4012a49e3c122b9054515a8fa9049cd1d8d74"
    "1715fa045a45e9a8b7741284384020b65388003a4de78439f4e474b511e31b5516aa90"
    "a0a6f03b2e00df9b8940961a6f57361707dbdc13fb4c392710fdc0eb6a80ba05cc30b2"
    "cac1d08c76754254645a75b4f806014132d3e3406f9c9f565678b493358e86c0f2ea49"
    "71600b1d792af4b38ec934d019a5ba9ab32c8ab0936065cf705f607db485c28198a1dd"
    "58387b97d2dfae2523dec3465f4b4b7aab2e3966d603ef568a3f0e820b32534d81be60"
    "f9cf6f172ee4fbc2d2befed178c5dc706090bb790321c8d672889dda5924eda85b12b6"
    "441effe36dcd413bd605a9701717d60a0ab10b3b25436da0d80feb173197fba5b72161"
    "91d1acd4711e18ad347dc068b2f99ce5c71a296daf965be2516d7f1b4577191e8237b0"
    "054c42faeb90a4b84317227cd5ccbaea46b4aa2f13ef786a74e14c29eca2271747ba39"
    "485fa3190ebd6f0035a3c6e6176a41975245988e062da033040de7744d622b92dd058b"
    "c77728b140c864f8818cc31023ad92c4286c1df4232150cdbca0d7ee1bb096546a0f6e"
    "4076ee237061c8835ead5f9af6fb87057dbb365fa7226a24594a7eb0bb851d7a8046e6"
    "231de89a73bfd48d4c742567f456e41785c8129e733e2bfb7dbb0d5da9f2d0f880917c"
    "eaad624fe3325d2d692b03eb1d8f60e6449d05906612efc47e83dd6e5a5f74bad40731"
    "625102c9901d15bcae34c39a3490ef1fc4dc7816c488c9d35a5a28b2aa472bf022b453"
    "43e8b32147593e5f9ae1d0c9dd4bf28cc4903ae20cff3af5f0f7ff37230b98ee8c3100"
    "24258d2d18415c1e75dacf3de2144db6995675e2f7c9834e7852c695e28177934b19c8"
    "05a6e2cb05b38ecba2ebb98f63c6d9b66913462c5f824d5f55fcef5709d06bb03510fd"
    "9d82f528c9b7f6888a3e2217f810c7e519aea2e3d8026a77cd24bdf67023bf8eba9090"
    "cdc2c32f17d9a41a2180e9d1578de4fb67bf4ff170c399dbed22353fe13c0bae49fa38"
    "27a74a269d05cce8b77ecdb8b5f291b90a55460167869003cd7ec52246ce52cc821d1e"
    "502ce2b33f25810c6e63b87b26717963128f1ac325555ededc5d738ca6d0416cfe5e65"
    "563e099e869eb65e3cd5ec3b9ee9aa13ea265372d78717e63934113c6d3b129b5de5c7"
    "c6ec839ab18b8f469cd125c776202c0f828234994e4cd4043efcad4c6595fe6674a745"
    "e8a237f72d8ed0e233694a3be5249b0aa35dc4d114cb9f19a8c49ef46394a38a7d1997"
    "aead0042f7e7a4e8361c390fb9952d45fad5161cf23e342ef67b9fabb1579f223b0035"
    "3850dbeb6a0d188c4e06791572b06e4682fb807821451a0de337641dc2b1fd0ef68b6f"
    "d1fa1e7525765164fe7acff422e16c470580b0289ae4916b5abab8c4ad1428ebe8512a"
    "77dfd7dd3c99faf5d2e0b5931fb6d4816a81d46aa79dfc0631142db28a6c271289e9e8"
    "b53123826b872954a67c79b99ac50d42d1d168f581343cebba797dfd3721be1d427f0e"
    "250a51a34c87bb5d59c852e8f3bf9aa088c097289fb0b75ea909d95b2d037de332cdf5"
    "719819aeb0d11d3c2c4e271c1603b9764534552b97661bb8b0608c2bea784e5e23a319"
    "6d23b6f7e5b7b40bae5cdcf77a8b2c9b78578025cc215d925d260b97e2642efdcdae49"
    "a503937cbd132eb4e6d0d669d26bafe229fc4c6be4223613e0abb9f686150812a1ec3c"
    "4149ff08b317d6c0486d24f8943a4a06ec32b3cce140aef75c9e17f78fdb514fe1d1af"
    "77207f5f86ac7d31835a12a1ad807944983292175d3561ef553e5f296a195ddc7b78fb"
    "59adbc61e4aed11699807b1c73b27081f51110343216363e11e1909006ce1a7b537ebc"
    "a021ec3b16a60ce0ea80af7f49ae6ad8ac3ce83dea56ec36c74a6757a72969ef88ab96"
    "6718b14ac6bb51b8fd480fe67f58dbb505e85944b0794d8a0d82129ed56ac31c3c2520"
    "8598310722c4d2ab17d174bae9da1be116dbbab44dc030c75254f13136243221ef24de"
    "03b205382fee937d8358d99fa40d1cde554affef179df9f9bde51410550038ca0deca8"
    "3e79cabfd118e5a67f180d66895e58f5c97a095d61cabc2d3322da8d214a0e9cb94ca5"
    "8be6ec41941d215f96bf8ab755429fb5fcad0321d31e9b4e1805656b69f844fd9a4627"
    "f020eac73665fca95a3654c7a38aba2565b50d2a04df706b20f85856f7e9fb72374426"
    "bf1c35c1cc1f202f095dee5dffeb3c3a752c7da0e011f412dd7d5c0405787880c1be5b"
    "50a0a08f51756a8e84fd68952d22a34e63cb9ba99383fd6cc3c590e98d8aa46a2332e0"
    "bdf24d931b0bd69b6f13aa44c595a39f00af50345837999a30b456f5cef4fa0c096cb9"
    "ad40a303863c366d36e510f0059775e5cd081186230a5e848368bceb0e29a2550b8c70"
    "1a07443768464d3298a6288d65d79d9c4fe97f35eb7ff388802314975bbcfcecb57c18"
    "2d290014dc85b7e8142d47cffffd90095801fc69c3258c330109cbbd4fb37ae2215cf7"
    "4a48b53182d1cc999c82a36eb2af2873f0b44ebc162a3a20161ef34f9b3f3cde2d9662"
    "30e23ee00495e6b5b753efd9d60bbe55889d9ab49d437af627dc24a08ac02c0201d02f"
    "435ca7f012839ce7faafd3fc4af8fc419adf10f840f7f20f82bcd8cc3b272b7363a4c6"
    "e46e64a15f00ab748e4f691759a0219868080d03277c3c00c82c0675e36f01d0733f4c"
    "0a945e3c76efd3b606f4dc41641087c6ce03848553bfed743e3a54c0c34e28fcf0d5e7"
    "5af7cbe2b4b5286226daef0663930afc18a495f6e5d1108d07c2df709bcdfd41c94702"
    "c495af16e0a8d7f7be4df604ca010b6433538925d8674222d012f41cb7eb5479e6cd71"
    "add3c28d69f7568a07d3411700b31cb157501c54c65bfcf4870dbaa6d8837f3ee11951"
    "302ec4c760230f8ad1af75200c4e4020fbfc9e051dfb38f82e62736fadea0212e8f902"
    "dfdc1938f5ef7a53102446b63aa43b356d7c1bc447351eac46936fe6aced02a6f20626"
    "bb9e64cbf367cb782cde1ccc009a482c778f57f53c394110d47e6d3165ac840aa31061"
    "dab0edb11d7f064def9f50b04ad357678d5740720764ba53ab36af47223b18e0d5a49c"
    "a0a1153e4d6a81bd1b8f6a59aae1b6a94b2eebecad6d7856573af8020e9c46ffd517e8"
    "c28b7f92c43c4f780b6b14cb744465ee2a43dc448b7d1e3e7da42f4efa9b9a86592456"
    "01fc3eef87702a7f5a0d7fc110276d910015ea1b98db9f990453f7c543d371a01271fb"
    "ba2e19fb9ee12d8e118871001de0841b25de85d3993db006f36536320a9da2ad0f6862"
    "6e6d0107937410d3e4893d464c26cb89081957208cafa4c945b8aabd8fa6837f0b48bd"
    "cbce4cc575d48c9af9f81004e04f2cda0b1970b735186d7af5f094ce01ff50fa4412c2"
    "97818f98f105fb301066d1d390352426837ba9f1c75ecfe1e12d5d5cf36db05c07f21d"
    "5e1ed0e923b7b18e04af4f8d03e005ec3622f5d727f38c37330720571474c3ad54d5b4"
    "8500c2988646538de3c7a194318024791d906b4820d741ab4987a83cabe58ef7c72bcd"
    "55466e163168d73877bfea34372e5c315cefb2ffeda00422f4e4a25357122a1b5810cc"
    "d3bbff2fb7a6abaf2df6d6f0d3f7a9032a973c93be2ec07605f5f23d1fa22a8c54fc5f"
    "fcbb8083f80daceb3716b27a785b198ce9642f57e4183d8d11e95935d2690d2ca50d89"
    "93f18d1710e66a428146a0a4ddbfac6c8485681a082c91a5fd5bfcdd465926b1477399"
    "be1bd56e825e12101688d165c55b52f7faaf24b2990be57395b647b9b8ab6de619756c"
    "bc969ed4bda8f23656164c6b036e8732c2825d2a32b23758405ece4d83cb92b1018e09"
    "5489e754878f6dec6eca46513482d391f4f7696b18b3caadfc0c3079b5d3709db301a9"
    "ae711edeb35fd5bf89197ca78357550bb0c7b37cec0691648d7aa92f4c63757da7351a"
    "084df1397a5921e254174e1a358bc01473ab162922604f91542b9e8f379e6e22175186"
    "0d3ecd106d831190c3009f115fd01ac45311ee382551ce1db684a3d5668d698bcc1c09"
    "1d7c9f521b279b4d28f0650616d5dc1e1c2b92cddc8c3c7f5b9ea496f737d55e06a951"
    "09c9c06930bd792cf7e15aa0d6932ffdb839117fce2a40055d2e75bdd73cfb468887a7"
    "231d34eb35977f910efb8eb010c4b224694ee30b554515b739e0018b59c172eb91889c"
    "af61b01d896064f808e7bbfd132144ae0d5832b55e0e03061a2ea157d02763b904df9a"
    "f439042e3772945f42e7ed984c65a77e2790f1a628a674462c3d551d8ba6e35add58cc"
    "420e4f8fb8bf7a16415b9b07b6ec81104527e33d0b10b186dd4b2a3b37b5a91126accf"
    "ed589633e55d051deffde4a547a03ebf0bc3ad7117f6ac4ba57137d23f2386f8577e81"
    "6dd0ff79ae7242adcf074c0604d983caaef74cd1041fdb808021077df52796f0846417"
    "5ddbf669e6a71e9c2f93ea52338e6054f6521471688dfa6cdac756ac0cb8a470aba152"
    "118bbeaccc033f65c9fdb4fe6b939577d70b85180efe6979d8a7c371017bf750e499e4"
    "d0f20ec59ed6178a2dcea0d3c75f7c2658f948c13ae5224a8d132bd9f407d1b3223829"
    "94b2a9bf19945b7e01656d7ba8a0267ac46bafc06993311cf2ef74f115124d07ac9429"
    "e811d71102487e6cadb02e62ba4ba9379ffd806a3fd60eef7934f54c0becbd80b262d7"
    "c2e755686c611564566db03c960dcbf36224c20f170f513a412fada28c511baa80f452"
    "fbb323fce415791dac87dec21431de5e6fd2c60abef41c63a1ae3280da65c3ee6035d6"
    "9b19e404d6bbfdf8003f1f951b31a9a5c8daa70e870473f251775dbee1c516cec9e720"
    "402ad3432f6cf642ec53ea286426713524315af08514c2d02fee8c353486aa1a666d7b"
    "8f5d33202c5b585d7c4321cceb10f773521e0f55fc1998aca2343753537f4997202e42"
    "5e5df3ec784f29ecdee63e6637aa78c89cfc9d78b5635a91453c1e1b651b2bc88472cd"
    "2f67919b32cfae0f0de12f0dc18f8ff5e68f8e778145a7dfeb73c7225f0351b20c601d"
    "cfe3154fa993e2beccb33b48a48500fdf3312fb5dfcb940d72c6ce9cb8186afaf53657"
    "56225fd1d9dc4a10c9e48f60c25e4c763df9fb9d2c145ef47b027c062d5e7b92862b39"
    "1ca49de59044afa9a35463c6459d340784e01499f47729d43096ce82ed0a2f50915b32"
    "5e8b3a550f7e94d52de3a42efebd10555dfc5a715bd3ee41c622fa18a6ff056cdbc716"
    "3a900bd4fc6474c2498dae1f02946d2e08d435c2b6dd150e3d203977b77b0d9516a613"
    "0484d920d87cdaf8aa7e9076b484d93535f86726699d8d3aa75d7b62fc736fd3ca753e"
    "cfadbe79b6b8065e422a82cd9a884173d00d2d217ab1de9502324969265a3f8d619a51"
    "b809f914fc73228e3f72ce6bfca8df1d72e201e96afc7da56111f69b5279904a9a53c9"
    "55e25ac5074382974c2128d62cdb6feecfdfa6a7719e4158fa6a926e9be76e1b2e8124"
    "5125c28da06a5559eb0bfc63e997049e184cae8fa99dde0537213d345d370f9f461a58"
    "19e9db662209307e104a4beebb559704f3540bdbdfea94f945f4d023febd2c25fb0f38"
    "d049f01831348dec79ff1e5aa60270be2146dba3a1ef6bd3bec0377448e8c61dbb1109"
    "02d67025b54483b9dc79e11a2c493770b36ece218be06ca5b1dc93de404961608fd4c7"
    "3bd938ab210a4e68423ac9fe71b0af2982d4eeac31ae4d37b24f4a4fe82bbd0aa0799c"
    "f1082fbd3217d1fb827f7a920f34cd195eeed9c13f8be7346a6495a317ecccd043b590"
    "f40f255ebb66ea65d760009b3b8f7692cc221ce820feb397693a32b3ff68f4509cbfd7"
    "adb8f7a2cfcc93584d80c8185c140219ccc4a641bf13df246884ecb54d480abe15ea01"
    "2f72d51d7992fab64399d7aadff57ea20ea158fe63679487c6a3b8445686c37c21da15"
    "8c871a6cd77bc889ae41e72bf8f013699f67cd8b18b83342b6116097fd4ccea169e1c5"
    "280027bdd308936769cde5842269f16974932c5a40b6c93dc2908dbb515c5f19524dfb"
    "4104ed55ddd8ad06b65bdd751d7bee892682c1189b9749de6f53acac9a122e6855ef46"
    "e056f8beec163403de5b57e31323de0e7e2853f608b75038c059225f4e2368491023b6"
    "193a3e1acd31bdc0e1173f7eda330236816dd963d9f8d337f515a5ca21550b3b06209e"
    "f73ed3ff35e0d16553ec13f3f38b48b0a68e3543e5498fce62cd4c173c04f1a0ddf786"
    "44ecf8347dd4611bcd240b196d7c1bd18e6d2d3b3d87f9cca22f6965185ebc1ee5aff1"
    "776065ff34c731ae31602274bf5a92dabe1ecda019fe0928060c828209945b2510e874"
    "c78b2f758c4e18d5f27b57a312d71ee4cbc1539dd3f81ec7ea05415df1f16514d5ef7d"
    "945f16729ecc5d4a68e405ba99e83b78f0a98105ab5bb6359f35dd46ece6a53a907823"
    "0ffa47cafd8396700b02880e76ef428b378e051c5ef7c60d68b7bb89c76575114f82d2"
    "5245f7f26341023c909ab48ddc057cb75ed20fdc784ba095cc3349817c2a8231fd9a0d"
    "521adcde604f5768af4ca22f8fe503883a37a5a8b3efa145c189c751fbd2326444a544"
    "5c199aa02cff451870d95d71ac4ccd4a0396214b74e12339283bf8cc55b455f1cbdc1d"
    "69de3d71910c1eb62f45458acb726f06a8596199f5b52e6ee70647a20eb40bfd7e97b2"
    "ef2b";
constexpr char kOrchardToIronwoodRustTxId[] =
    "60118369b835dc4072539b233dc0187f16e162f2ef2557373eb70d410a8a6d6e";
constexpr char kSendShieldedFundsRustRawTx[] =
    "0x0600008098b684d85b16a537cfc83400e3c834000000000000027ff5df4c5e0d4dd9"
    "b14b1e724e4ed593a2bbcdb2cc4ab9c203654febdfe6c5b3be914ad4e52c822c2252cc"
    "24cdbd344298276a6b7c083efd9dc58944a9717925fb7a6407950e3c11d6d2d3612d51"
    "9a46455ccd1718376f39162432117ae0c699cb3278dda968dd1aec38c38984e4b4ad0c"
    "22f10f812c026e2702660aab0c6e34680948d52b8ffe2bc5030e0a0c6fe86711cc9b75"
    "fb4c2f04838f21711ca6e8124310d1665b96b20964442feeb4d1ff8f105d267a6f1594"
    "14586dce32f3c78f104bfa5ecf7e31e608ddea41105cbafb14c64f718da607b5712364"
    "9e5dd56d78798c5f1780942374bb82752f6239e183e1109dac30b3e54f3beaa5183d89"
    "d74db25586520d394482245acffe513bd107f5e4bc5d0a9c9f8638382ce0e3c9abb2d6"
    "b0301ddf042a66c6035a16aafee5e101f6513e69968ef8fb6d315491c0746acbccbdfe"
    "20b6460b315a1210768fb45eff232d124161d203c525c73117149fc48b3ba37612c144"
    "acb32d4767499b37b52205376c19fa7ab00d5a521980b3cfd388d147c5569473f91446"
    "0f9a7af2d2682769962da70efaafff26150a151b8f9bac8d37cb3cf7bc04db5c6f3069"
    "78b3ea2e4b5d3f5a47c55af7253b9e12075507e2edf21ad985bb755182933d8b3c025d"
    "04de22434f728073b5c0e041b786bf6dd3a817fe847db36aa74a61a6e117f25de79784"
    "3edcd02845ee95d3eb2e28eb29d62ce85aa914b953eef9acd3a72bea12fc390211f144"
    "80f1ed4b015a5ccdd9ac68311c05042e9b228d35cebb7f09ca0919ea98ab03d0157d89"
    "4faa6ebc8cf89a866cbb6d51d85d90843efdc3319f8399d5a83939b2b0bc9c53ffe0ba"
    "fb7eb48d3f7008e112b25d21f321f656d7fad0d274706c6152a95c327fd2ecc75bbd38"
    "f3deb27c5a596a1ead933d10e0d7e5be7e372e8c233a7a1c25161992eb615de8f74468"
    "63f0a7cbdf68aecf901027dc101821b5f94c0f8772e2cb6368158e67923f7177119d77"
    "a981886379a882fb5a602d936b72fc22cddc2a7d8b67241c4dd8c4e044bb844d66e11b"
    "249eaf558c3de711dafebd3b3fed54906f2111cc9aa1b4ad12e79b6fba38269a2b9234"
    "12f2f258c9d65b345a5890a4849cf7f4c0cf61f9b5136b704852f265e7fbd74e146a3b"
    "f0728cfad4bfc173ce0d099be9d0c209636c942e318a715aa7fbe4a7afbd7e9b8020b5"
    "9f15f2938e74d8449ea7a61ba1951927cfa0f3e06ab0725318eccf7f70793758813d6f"
    "2f05a86e62f88489fa1fb149a27644a2d28745d68674089571abd0402e7ac8d90fb4b8"
    "e51d2a2bf745cd8e412a8c2c56499547f6e78cf89a252d4a344b0e5b21289fc33823eb"
    "73503ebfbb86452b944def45cde8e3374e112b85f938b868f150906daae12397eea165"
    "f69242d3f00dbffd4f8524aebb95b6bd84beb0a7dab6203c28f94763a90fffacb0f560"
    "03ec69834b34d75461acf98cb779c49d4c776e1b9b36316b3975476d8d8039e9c2c681"
    "b040e8a1602cbe59ea89efd98d9a776b0c24985838b7d30e7bad07343eeff2bf90235d"
    "f1c779e24d717d793e15ecc5c1ff3810cae55f9aa2f5e70a5d9e12b02b599030f2ddd5"
    "4e8e032f1d7ba86067b0f52ed43674b4ad9734eaa567af27e719b81c78b11ee5420815"
    "d3d8367a3182d9d5dd30e495cdff732ee26d030632948a82dcbb45148be7b0f5dc64b4"
    "65fdb507fdeda8a91d796e8563fecd75afc9ebaffcd5e7b3f2e366c0d46c6c2bf948ac"
    "95ab5bea2159cbcd40185a896afdb82f0e8a3c9a75cf598b699491f6237640d8c6de8e"
    "59fd0f2fe7550be9d596486a7113758845366550abdff7315b6432b637514029bb1a9d"
    "3bae2c59d369bba21d6a9702a1c0ed863d78a985db8c2620e45957be16e681c919cf5e"
    "a110e9dc0173c88af7bb8e21103a8209f8f2a0fa6610dd0ea6fdcd238bb53f683a1575"
    "d05c1a6b3bcccdbbac3337f2827dde26bc592b94081a1d878f3a5359a4299b9106857d"
    "b9bc17e0a5a28f56d06f61ea8545b72c0e688dd4819206d13f2fbbdec17cbe4412c71b"
    "0cd7bdbf49f937da70c4bc79bde153387bf3bfced862c69b1e4b2e55a89040dc1e737f"
    "9ce85dc43a1910a31a5db0bcedb2f6330abfbfd71e701f4fb8ed184334dc0b1f01deab"
    "4e5055d3dd39abe137a11ed57fcc3d5bcd13e45513103935db43f932b92daef9aee5e5"
    "41b46b2c609ada44d903dd5217efb65e5189fb1d817136e69ce3e187c08d113161a907"
    "bae8d6c8868c1e17820b02d9b84b1919d835947cb5947d2ad607ab93d3baef1802b67c"
    "ecf2256ccf74c6333687dab1f29a681a139a80dbed4f071027000000000000393752bc"
    "8e3cf11438c1f1b4aa62d11e20c8e934d368cb578958e2451bdf0d2cfd601c49529343"
    "b9519a1d2a26e7a0eeb074803dea9bfff01bd7177c50438feb2cc40a49058c80c7694c"
    "db1f9757539eab70246de4950363dc7601addc581441f84414a8736d3079cf5a5fed93"
    "ed742de00940904d9d9ad6935ca4cc9c3ade06e540371a6d732d720e320f320111e8ef"
    "fe762336c697e182c634e3070e7e43eab72c2863db0829a596cb84aeaf1e6546ca37c9"
    "50e5aaf25c32985281fd2f4d76a593885ff1a761a3bce788589b56348fe2028aa0ba23"
    "d1f1835be6d57adae67ef77fadb19f878873e891cd25755caebb7260a991b2aecd8665"
    "b0194291cb68839b2e9ebcc54f804dc997e7d2c84e73ebb8d7815cfbaf51e8167f82f9"
    "b9bc13c1df1094953cad84f3ff4e033e63daa3aebe46085ea7d21cdfd2710bdd69046f"
    "ac3045aee60fc44609488a152be0033641a2c2c1f645b25ea9e1e61752cb48bd8e2dbb"
    "81e3949ddbe63d4088e41debd1e17b16eef990bfb2d4721c27bc4224dcfe5f60bbf319"
    "76241db6c657cc4b1df2e54eaec00ee7e6a200781195cd2250b4b73d65126ab8c9414f"
    "f2547f9e226d9c4a5177571baa23d87a66a1deacba4dba6d60142e772874066e606c24"
    "9c76a60e4f054e899bec0b1911c8acad9f2962b32ee10f900d26d72fe2e90f985a5f8c"
    "7b813e88a7b066593038e1d78435d34a9948118b185b0f4ced75b47b199f2e4d56400c"
    "37fef620ffd867aa3745b8b5672ecac33a91df3591eeb46136b5c37ea782ac5caaa9b0"
    "f125c17cd37cee85d3c5577d0ed30744fa403b4507cf41c76bf702402d5f4ce63686af"
    "5e861406806e3b1daf5b71046b51638a442232e73d4200581a8ae2adbb2f78bcdc36a8"
    "cc404f69b5c5f774143050434bd6ccf777b9c18c1ed478848d14a1e097dcdc9623d74d"
    "203953931db4e9e270bf107d282031ab33a90ea887bbebf2183278d57370fbdf06f122"
    "4bb796dfdd5b83d2cf54af5c9b78afa36208bd5f2743c4cf9cebe970f91e692e33592f"
    "9a8cd6431ea2736e17d8d811b3140261712f72e089dabf5bff26cb8467381e3f51b305"
    "22e1318f98b71bc2202036e206bfaedb151ec6e36c25da4fa80ced84bfbaa75c81d008"
    "aa466234b86b5c9ae46127c86a37e78efd46228b76316be9f6353103fdcdbe8cd38c8a"
    "7d8a8162ab90c23316d4cf10afde3d77bed6de5da93fa24963f1f875a10e44ff1a06fd"
    "6e0465618733fd510f33330820d421594af0efb268c49240020610c4221102b31b4002"
    "3bd28d99bdd06f3f26e2902b3f93fda93dfd69275bb20bbee282c2591cb34d58a447b6"
    "a3b4ee8d8c83b24da83c912a6911cd14137ea9818d91f603609477c15c79beec5f371c"
    "a9ac63c930c2c8cb87d6aa49cee30bf78f0fe7c80ad84f819d181436f3b8b4fb1f85c0"
    "54e5b99fcdaa5094a83ed2cecf6938e6ed9f0a7059ba06634532e4bb2001cff1a4c339"
    "c13284da2c2c8094065906e8ee81e02a8719fd75e727f977bf8371fb8d3d73b3cb74c7"
    "5636e7953cd8e9beac7d2719281bc304d80e7b2b7d80136a596e66fd94ce3494f9179e"
    "200f4d22ee0f8a4e534799875624393cc4027fcaddcb378a6f2fe225fa2cbdb17189b1"
    "3822eaa8d3829199953442d892b4c3f62c9b1b805a38549ff55b0da2e20308d83c5bad"
    "298dc26ef6d7b3a4b894447e1113a684ad28a1e9dfa4fcfd87183a4f6ead6085eac004"
    "6ba7a4e8b04fd9406458f40e1cdd34ca57d9f60447230f31dc963b1063ef7dc7165c35"
    "dde5d0ea8a6f6116a6f104968285c3ff12423937b165035ad6c5ade3a426181048e8d9"
    "0af041ab944100170e82fc3a7ba35307e323c24231e612ef42620e2482c172b26485f4"
    "b5e145687a418223dbe175af27ddb173432a1c8f133e65b6e362c644bd8596c00b14f0"
    "a43d58424c0b5a2d76075d8218f8d5fd6e03de854c6ebc907c6848ddb7ad430cd5f172"
    "26f5cbc67951ae228cbf657b19cc1190ff16a93ca2e2175378b62ad8bdd541a05611c9"
    "64bdbe88b84800af0c0d59ef837452a6c51321d00c0ad7433aa136b694f4f32f98b2d3"
    "2897323d36494afba43eba8587ebc8a0ff33c8fad5f68e74a00dfd7c7b36612396a120"
    "9f7df08ec05de766cb2949d158f13837431c6f7900da69bf04e7644a13a52c90ad3d48"
    "130880e53e78c422b23bc5871f017d73f83ae63ef39994f3736521444c262421981cea"
    "4425c61145f1f118384330ead282686921f2af70a9d83011141cbbd33ac2380aa2d20b"
    "14ffbca1e44ba0f51dfec9cc14f8df134f4cca671705bbc2a0047bb616b178fec5fd86"
    "62843ee25adbd8f2db0aadd61595ae2b71049ca10cf37e72407b87b3018dd03cc89e22"
    "56131975467cd8559a9470b8041db050e185375f40c7032dca7419e95b49ab61eea8c3"
    "103fccf676f068ff61add08fe6b09d5d0c8ded816a9cc1db54ed3df04b5544c28a9c41"
    "9a83a2d96879c73e0aaa4b0acde7679f8ae1312328e1d5c6b6ffe3ea3c0e01745e8c64"
    "b59b709ee82bf968877d56e5c7d6bb82d4c1711d9de7b3950781077f0e3ee77aad4ea9"
    "65823afc5424a85d70be9262d33fadf7cf4fcb82a770a26072770102da9be821207922"
    "193d2db907d52cb22bc524638a96aee014274287c77ccb48cd7352cb392e4a3cfd59ae"
    "b173a12ea3ae2b3c0e0fb330f12108ec9d165254575ccf1fed7371450803ea37d30dd9"
    "997e5db9f3401b0e49df2ebecad504aff0e2bdf571bd3341da208396cc4510c75f8d72"
    "bb2f15f365cb7d9c9f3ff9fb200e62c1497b3d4584522d05d86e69c5cc4943b01c4cd4"
    "00bb268a5ef844e75f10abddb5f15aa082171a31f044579881d8657ea03d6e8a446afd"
    "a9b075671b4d83cba4d59dfcb45843d429da2a1d458a30b50e77464b9cc435067a3a7a"
    "25c9693ca43c066071588392180ad370b97b6794c19aee37d0a6f85f4e80a0ff50c208"
    "49c94b644e1bd7f1f98e10a6f967fa4b2baeaaa90b127eb6f4d185bb7bc11d48cb9495"
    "3dc839f9f70d8a04d51883d5e66a4b91ac81ee91d02c631b057025592b9067d46a9c38"
    "4df33cfe1a76284aa8392785d943993ce1d17db57ba32a9429faf9698aa9de5f8a2189"
    "cf05732a3ede7a9a7773f565c48aaa8713b5555e8c5033082e582d67b206a22b7710a4"
    "340c160bf025407a18d2c51c3c3ce686dd876c9470a0be86a7327d66a2652978fceeb4"
    "7f556d5319ea28d657db087db3dff054312d7d47d1ae1ae7b2908d327b2ebf4ea85c1a"
    "f726bad0bea30fec1a675f75f2f2bf9c0e90d654b0c2ba56287598e4d7dde126e95b84"
    "53be4c4834701278a3589c1b7f9d12103c90ff528c3598e769ef7d94d6e0129e0afa50"
    "d6234f2c59cd2dee75b4f66decbf0f5b31503b267d30bf3fe867b7a61649c956de6cbd"
    "17daf020a23233950c10def59453081c081b04fba49a98619ae5b19ab0ba11b877ab56"
    "6a86a8057db212f3e2751ae8330f10c5e1d8740f6fa7e8b6939dab4967b8946511242f"
    "ef98ab8c2cd4e846853202404fe5e11ff12b14028a968d97d0d345093993170859c819"
    "66146b353ecb02dfb4d6717963a6295bd157a68b5b637a76deadef051eb6f29a2c6bbe"
    "24b0c32fbffc2721c406c77b7edd7527e4b580405fc606b612901b2fa3768f508ffab5"
    "39493b87a51232efe459dc9a3ca88d050e909601ed1421be85f47c4f55cfa8c11f67d2"
    "993e4d8909efd06f15a767ea72ef8e31ebf5de6c5f8c003c85f7ab8be01df442a13090"
    "f4d7b6ed927710761d803be2496bea8718be0a82b7f2adf028162bbc85bcaf0422f646"
    "fb6d062ccb06f498a4fcfdd3fd5ea31720d6937bbdc1b82e1e6a902d93ae55efea647a"
    "e91abc798f5240d3263b4e978c36394b676fb01f17a935648af85b08b055209edd9fd7"
    "54660a9123dd740e4634a213b377f80b56313b56715a877123c4c87d82d9a3c54ddfc0"
    "cca51f93bd2af26cc3d5e3ac6e0534cf5fb07524348a353345cd626607e5f144979d29"
    "dbefceee97950f221b804022e3b501bb29bc1b6ad785e8146f4ff7e9a05d2f88e949bf"
    "32f4018388ca160d0ecc5df061b9d9832a9331b80cf8a622d3cce30c4d3998eeb807f4"
    "a69e3abc821cf3149b2a31bebedde4c9d0f1f89b3c6aec396ee6d399c86531fe48b11e"
    "85511d54fc66d8c7ee467c90c31d543038eefceb842851c54665d4fd74b86502c6a635"
    "a4b1a488c053989626e7926967e2d8f1ab7c98e49760a4e05f81f910cfa5a11ecd5b4c"
    "f2cfcd1428de596d640fc05c7df82182e0d3d721428067aae5aaa2ac328cf9ca97251a"
    "355d29672069f86b62dd0939bed3528d5a26c6dbe25bc48b0300901509225dba2fd357"
    "3512a3bb6b4b84a08dd6e2d021271e0bcc4cc762d63e249df3b951c3c2a9def04b5763"
    "d21980b25918d3feee66ab61042f548b609b042d397a75580e1748011fed27ba1a406b"
    "ddf44013ae83cb3dec5126d44e44a8582689378820d4c4d7579fafc61fb4f3730f7e83"
    "3b2f16194f989d0752fe28ab1d0a9a68c68f92770fdd9c833a60403b1799e4ca3599b8"
    "b0176161105a15e0e72a34fe8600201727f95edee6364595cf16a46ca02b7749ee858d"
    "496e3e628bf32629a0fac1f4eb41637287323b5208ef5a027def614934358d758f8923"
    "aa294c0727abe8ecb78ce64aa862868dd7cf0b8c7511879536e0210bbe68d289b415bc"
    "82140c040f2cbd54647378b686244740eac80730e9165f1eb2d707c52f6ed010f0131d"
    "86eab8e98b7af61dabd5df7f8fa5fbbf477e8dab136f6a8657a5ff1062401a73bb9fd3"
    "8d68830e217bd7a040caeb316ca3a32b551dee9fa64d9c2bd698ad319232b96082f86a"
    "e22fe4a724341fcfbaa5d9df328184b6b39501395f0743fc3a3b6a90d54b8364d7f3e2"
    "90e5690c1ef2d2e4629dff17e8d2b63ae69213a9e823d9613304e10892151dcc79a003"
    "d9421d208a456958db311bbcf10be81d5cad2dfe9949728cce01d7f530f12ce3d16855"
    "c58b9407cdfd4cadac62b778eb9aa828718fa5ad6000c0b71ddd23e036517223c16ee8"
    "e8aa6f49b1f0695f4dadb95b1b6a65624cb0afaf1ef3b8910dbf280856244b6b97736d"
    "212a330d86e290fd992af186fe83c5d9fef1fe64bf7584daabcd7afead6a9c7623536f"
    "a6e9eee98d93015407ddda4846592b3481e95dd67e4b561ec7757ef471334da4a606d0"
    "fef7d1263b37b6949e2466dca594fb27e32871679ddc36014d44db88064d9c343b1a8d"
    "372902fe0e8beeae23d9a12a74ca7ddd57ab02a540d5546e2441d2f5fb5aad4e201472"
    "9a5c5a71e3217073dc51c37e359f5549f3601224a1a7d932e82c06527b2a98547e65b8"
    "deb9a8ba18bb10a91a65c3cbb5e2dfd70c87dbd5fa9d24c1b83b27cfa01a75db6be4be"
    "48d3b904b120a56f8b57fc2612580ffc44b2c7927d0c97221a42f3f26b165906ffadf6"
    "060a2041e1a6dcd52883d99b4619e701edbf5d7c097657221df31c041467751e893571"
    "3e08272dc7147319e1093eb0705495aebb062c50c83ba742968cd87d64963c0b279792"
    "672f8c9c76c08cfa7472fbcd41032bfccc574d356e94f89612bff408baa54e82a15afd"
    "d8c32c19159267dbdec05b169c77265f111cb91bbe09fb14f9f1f96039059d5d73a301"
    "c4a3383bbb2e77e00c5a96dcfe864c5d7a45c5212cc91aa54f2badfbe90c7495f2d105"
    "a5df15dc793af781e6ead54a75d5f305307ecdcce339f7afae5ce69e5f12a195fb715d"
    "039f12512960a475c645369be976d15543ec0395fba65819f5f051c3b56f42dd7f4d3d"
    "ffe6ef61b90864098f0e48a3a3b8c2a6fcedf5276c4be855c92bfe78a3ebf7159a535c"
    "ddd1f99695edd9df99be81275a0ae5a29a04a9222497997d27f705c524474d2e7cd2f8"
    "2595806043fc3ce09049207781c725ce15251165e9b343084723e5d2b53e9a0115ca97"
    "309a827bc6b34ce7c71e6b13d41a7fc896fa79fcc25f34fc4d42034077fe4734663cb9"
    "630409010884057b29a1e756c8c0ecee6d3b32059bd7acb9d69c9422963a6e9b66890d"
    "ee2bae55bbd08dd41bc7141d9fad1f8438e171c833f22ce6261901076012ba86a42e37"
    "1ed399694e23d7a9aaa7eff4f017e248262d0ed6f72d6dc3615f0303cf72e02ec4373d"
    "cedefe47c9e5638bccea13051ae6cdf1926771e3b91b39d379a69ef8e92ff95f034a9b"
    "7ea6c1684c7f743b2498f17049f59cbd5adaf11e375998ec523964d51b1f31d5757479"
    "d8e5ae69099b8dd1bec6db432df9e447b8e26573d8b4a30bdd002d31aa2eef41418d04"
    "b918a0e76aaca056c451bc69ed1e9da1939da15b2406eb326ba0837c0ece27c36a1f86"
    "5b7b6527f98daf2f0230f59b8a371a31957794d2e452a4ea3509e3954905367a17d28f"
    "78d63528217b5a24cf7cce01c15a4e2d87cae11f06e24872a1113f30780e92574c304b"
    "16c6653eddd572d027e88c46998c5b31cd51bc6d52d9a333318589775d8edc5389c655"
    "f989a2659d3efae919d554b020b7ff2a84713468a438029aac2539439cec4803ad2c30"
    "7dc6d12f92d10ccc6f595030cf5c186ed4b21f54fab19192bc56f2266e66a208266d8c"
    "48e5963385cc623d54c49c1755e7653d87484ca715e4c079e85aececf630d3136fc4a3"
    "843a5f88f3baea74266ebcc93f5fc5198d001f6e6572e85ea0b2de874803d998bc1c8a"
    "1096371651faa5a05135510d525ad6182787c9f30cdd880f3edb430349afdf418cc4a4"
    "164db4a2f9bc2a44d3ad6905d42699bf49b3085102806c1b6fced8b52843ab58cbae22"
    "5f42750295ae9ca294d1d5322b32b1db622212eb17fcf3cfabe01ffc601afa38db9ef4"
    "2d8dba0e12e6d11f24fd3ae3090a9aabbd124644464bec37ced6b8eaa09398fd35bab0"
    "a1faf4e54d57159d82061fca6af7b37ece2efb5f30f9395ae7873a9b1608dd68ef7dff"
    "ce430143addf8fe3418c0086cbbf33ff50f38de3ab1b4a94a11301a455849b4130842a"
    "ee7f83a0fbd872336b12ac9141f1dfbc2c768972c0a30927c96231058c36569adbc3a4"
    "b2062a3d4d25eb75580da5d60df6c3bff6a7c9bb1233a5cbf82f17049955f9c430cc2d"
    "8da958d4cf0d7bccfe4ab2911515f190970a607e308183e1e8633bcf0d37773d156433"
    "ad3ccddfabc6e495f755874527c1290771fd62ac7363a68804631f3f6476c013500e88"
    "ba4bb4c1e0ec36c7318eb62f00459d43c5536a813653c812a9c5e1fd0136e177dd00ac"
    "42ea0ff13e105e551f1a109e474cce5e03056308676aaba52274be6876cc2246b3963a"
    "220a901fea356f992584f53da9f6efeb1204c46c410d65d59e53287da861209566d2a9"
    "19bc134d02e0865e7799e5a199b90d4c03411262dc7f90f0f0f856f4ae2fd5c8ec9612"
    "920a845416b8346241adc2c6ec5281aa9a09e0a752f5afa81f0f41cd50203a0cd3efa4"
    "d63e861983273938953f7b89dd61f773b458f8ff1c9e9d67e59ba5931f143dad626c13"
    "9f1bd25d4b962c5201055ca6550a1f4df71f0d5d8998bee0832b824047af673738bc94"
    "bbc30a07c7d32fefde0db3883980e5cb63b1d9c42f87232a5cb61ac599ea40b0541826"
    "f0a61c22cab136e05c9a4b2455693a59f46d1435644827831e60dc6c6d80ad23feedc3"
    "9119e45fd89113c4c1a3d91cd00c987627cac96ff17381d1cd21fcfb56976b159282be"
    "2ebe1258cf27bc1cf4488eb26721c661e1c19032a0b5860165a45efd361c42a2f47959"
    "381bfcaeb0a5d32e914b353faa1db05c3e33f8b084975f031b274b24d05e782e3b156c"
    "6d47bc4323bfbf35563909d1c69415b26b370d9cc4e2c81fa9f83fb566bae6e51255c7"
    "3ffad0242ec3e1bf27985fb92877242289765a62c1f3796faf6a5c2ed6cef514972e26"
    "583282f38c5441d051a357b17ed23dbb94cd9b02074f4c847af80976e423c6943a3d5c"
    "84502b49a518b7fe6d608e6bdc3b596e42e308ffb8fac77e285d9a70098637719a2573"
    "1de1544e331adf2e95844181125832b1c05c215cd0ec1d52a4a597116876a6d70b174d"
    "c77d7ee5350d94590a250036d9e771522eafed19408758631c493ab170199186fb2b7e"
    "46d275c9a51184a27a7fd64a4d1e5eadfb81c8242f076b16fdf6e0d50b822ba4370aff"
    "90e15c2e690f908f5f27995cb1b66f96aed32c880d88343344f58a0602e64b3b6d39f6"
    "0f806f110f11cff97285b95556bcd413e1a5bc7af92f73f63202e53b4a51b83d42f2f6"
    "ae578b68c8fecf4a346d9c4326375fe26f64cbfaeb950d51fac315af82b46c4b822c41"
    "66f0c1c97cc5d155e514f1667c20bfa42f4d7078f88886db290b9945eace31c805f963"
    "ae99cd1923e413538312eda7c16763ab6b3b95edaf36c9f567fa3aaa7a2518d642deb1"
    "e60f8f3250ee548ea8735e1d54449b835a1156cb7012e2f4ba2846bb8803a1a18c76cd"
    "01816da841a75cc45c29d364ab224f807e95730c612c818afbeaae647d6d0ad215e57f"
    "778a51c51c7707e75cc850de3cfe071b1c60347f5c61bdcb9a4c0661293987244b10d6"
    "0c67fce649e6883cb98b5e09e189a361a88908ccbd551b39d47e34afabe49c13ea842e"
    "db9e2dca629b34cfab0daaa725d403b95b4630c634e6b4295a045cba17126264bf001c"
    "07365cf67bbb4e0de7063ab53befcca5eebdcabc12244b96903093c311dec5979b900b"
    "34556c04cc25d4fffb4b6900bd3de5bbd7275234f6b6b376dac8809a5b2a4c265f1d99"
    "d67327b63236b6d454b70c600e411c9a638c7dc34f0f571976b2ff7fab166601684320"
    "a6c23af9616f2ce0b685062f7d326ac944a9c1dadd173f6bd9cc0879ed80e7ff97cc23"
    "6bf4d6d7dc2cfa0803dab3a82f8f6ad1dea695b8ef77cfbb8cf007f7b6630a862463e2"
    "b72add88de2f681ccbde91d8e21be5fc0c2b537c2641088a1e26ef439cabf1d3b8415b"
    "bd9e0e9b051a53550024cf48343f151663ede1ea48b0bc7d29553d001c6be55619e802"
    "43d3868337b8cf8973d8c75ba44f7b006293149d7e2601be8e63a3a83cd49713242d96"
    "d687824f9ee98d5997ef31bddcdef8b8ff5d223fee8a3a5ead64a5661f16c671802458"
    "8bb944ac12e88fb631e34eb957a725542f6c5621447a40a71b3ef8619c1b2287aabdf6"
    "ddc5b8fdf0fe7f694c8ceaddcb471f46b0509ee8205a22f1c7b1f7892daf4683ebeb78"
    "48fddef3bc2e4b3e10eda278972d2d93fa17e21377381c8e0e9b4ccd2d2d39686a9d1b"
    "a55119e2ae04844e8be2d3754729d2071279dd4c97f7bcc62cb3535c39ae1c598c630a"
    "f560a1ee8705e8df017477faf68b77fadb878b171637bab6c0b369bc4f921c0fb27d5c"
    "334ebe0ce0190206f4b4ba76de1c8033535d7481c47b90d9e18d05a68e9371801eed8b"
    "4789f0deaa9e37365730ebd798a067971805b7e10ae2dd3afb733906aa92d2f695c697"
    "c62b465d36895157a7a24483ef4caece8884f2f16331d695c5dddf03d704a2bccae40c"
    "b0a40142e7f746f86fc1513797e97e5fb18f6b14f5ccc666b317017b58c909f9b91d37"
    "28d6c805dd07d2ab2ac0a21f10bc9d4e8197e5317b9af8e5acac32641b118dd9fd849f"
    "c54d368f7b2350ccfe1b578b6e27e9d324f271539376791ec20c4d033e9f344fdbe0dd"
    "887fd6469ca1abac2ccb4a96938e32c57639aacc3ae8d9d013dd7f8a3225ff0829fd28"
    "8120e3ccce9e604ff51c96746738652c4ed6aae5410e2a997c8a32b193f4179aa5c6d4"
    "9ad52ecec8b209729791264640d1dbfb31a097229a8d909010c466d7c583c719708606"
    "3cfc4e2bc9b757c00530e3423627b7b092f5f49a10efcee35a1ba1247c6c887a48fe97"
    "d0b3b1c9144df6268fc663422383a8edef98255defe18d734f88e58d1f1f98682678d9"
    "1135d66b8da46310329f5b3a04ab407c6e4097a74a99d82409f7320143554c4306be7d"
    "00ab43653a94a8e2dd7d896768612bd076716389a3bcbdfabe3d949f46c85ea7aecc0c"
    "e239010880694e40fc92c1b7dfa90110e2b5dc821a962337f2a5a6e5b2a0a93a1da12e"
    "a289a3d4d8107ccab9faf2fff336a02ddb5287a7d2ce9b34cebb9384b3ece184274c87"
    "9762995a12f05c6c144b14ffec8edb20c058d1f830a0eb40e7dd466c6b0802179aade8"
    "b11f8a0c2e56a6352d5a183e98307540fa73e3c5355952ab1179ac53f05575df84d00c"
    "9bfbec8ddd0faf12982854d656f9d642e5acda9d1cf0e7003707f64537c0a4183a0941"
    "80c122dda7485b10d5e796afc9cf44e6968411bb11d3bb5fcac3d87b375bf3ae38e43a"
    "67abfa31e05c3e76a20153801065ba45853ecf1e4ca142660fb8e163f139155a8325e9"
    "8b758eae53245fb9f7b6de3c7ebb2023865083c99aab7eec3d3d9e45ae05111d2ce532"
    "7ac757580ace6b2c08b6a6b9e43ec4635bfb7737c083ad4635e2b7e5028e301685c3a6"
    "54208ab73197d8c51c284bd977949e7eb730b0c4666bbc85bcc340a14f76d9d4cca2d7"
    "40c43a0b5092c1ea11c91f4cc30913d6d766d6c4ae47e8b7b1e7b9623e9fa983f4e166"
    "9a0d2b245ce633de36dca5d9aeea2a299bf301821b82a1828b47a5bae94a4ba2653ea3"
    "ab259bcbb8be2fe1332569ad5094266a952d8ccc34a1532b48e03834ff8c3e16";
constexpr char kSendShieldedFundsRustTxId[] =
    "ba6d0589f2de5117453058c37e99e662cc4ffc2bd57791728598d05e65f8f2e3";
constexpr char kShieldAllFundsRustRawTx[] =
    "0x0600008098b684d85b16a537a4c83400b8c8340001d78797b93c196f10683481e129"
    "9f56d11c0cda7e3f4c249912241a8f3dce1213000000006a47304402200b2f4821987e"
    "3de6ed17c488a7698039807caab86c6b1f5aa66322b683a27da802204f5f091cfa3152"
    "e38ac86af156de2959044c3f8741713a4aeefab6b0281b6e5a0121022974d8433874e3"
    "18b47d6d3e159583803784686b2166229e74c92dd266e67e44ffffffff0000000002c8"
    "8d0111898f2457259e5aa689a365a688922c133e8da572143bde832e9caba05e053cb2"
    "3a0ce99b7628e6756bdba4f7f6b00b2993aa5f9830c0f777f1222c1e26b163e4e85c6d"
    "bd542f07cae934aba11e88ccb769f9f7b35e3fb14ecaab5da708e100429896d876e556"
    "edd83b6daa80f31147994a6518ab0185fcfa14a80136f92153e2fec1c4f0f10214e722"
    "9a784279403b7e77020b77f19a78b87ce768bff7d3f59af2cb86b4842830dd88533bcd"
    "47c68e636e5e93ab4ccd20016afd23fad2cd2eecd4376a76ead95af1c0df503b708129"
    "017aee040f7fa55e4a755734f8ec6e3750382df9b3f9316f6172fa394f1ab4b57353f2"
    "bf9163247837af8d61719f5128b0feacddd4171e1460abb4b3f2db36b430679b4a929d"
    "76c23d594d1241a7457f9df7318e11445920b9486bbce5f26c3fa736253a8c7eb2ea9d"
    "d6292097a39ad4f382765f211a7fa3d1c2f67982a66252fb6357fe27359953015c507e"
    "74a67f8b8b0fef3307efece2003c21353a13e4b117e1d0a3401c0d2250947ae50c95eb"
    "6de22ad0c15e175e73e53f37bda1f26ea16e415f2145dcd39357dd9ffc7579b53791f8"
    "c38db4845d27aa84d926a164f157e0f73452af7d690dabecd9022548bb67f5040eadc8"
    "50d6682fa9c70f09e545df9850b94ec67ddf865334c425b82ab44891173a77a8f89559"
    "471caaaeaf34c82accceaf440e084b7035eb4c3fb76c9814b4548bc9b9630ea7357948"
    "391147e539d9479012e3adf27cfd32728fff21a0b16f472b0d271c889cdd776ecc6122"
    "000966935c75f2da4bd6d0d30dc4879fdc4c52c9440f58c84b5f1865aa46863cd35b16"
    "e5040980d4ac1f2c8ab60978b5b0d81f73dc6f4921aeceea2e5b5797c558399a93c9f2"
    "0eb7845640934d3b13da2daa0725681dbe59d91a966f376f95ddc678e5170f471f5e53"
    "8987307c99ef02c3581b6d59d71405c84666b4d9bc83ab93b6504bee044a3aa26c2b43"
    "2d303a57238bd864fb882bfeeba12115616015ddd89e8d347ec34a83f9f40847ee9707"
    "b480d1f64e35389dede032d9bc2840e494e3381ad8c731790fd08addc4afbde03a9ccc"
    "31b8298550ed463cc7dbda01445802ba210240412a9823cd956ec412f8af89586dfc40"
    "e0623f99de08224f5ba1cd79909aa4a519c8086c4c70124fe61fb3e11b0fc6ccd2a673"
    "0eb1d05cee088463a99faa8e74d8449ea7a61ba1951927cfa0f3e06ab0725318eccf7f"
    "70793758813d6f2fced8b893898a46ef490fae133a3c0b4049270aa7b7296facc2e0f9"
    "908db58e1267a83a71f8813a1afc70dcbc89d682c07b0c383c381870e1cd9c3015ea34"
    "a72fdb74d9ee5fad2453dce2a5ffba3316461eeabda5912545cbce63a7f699440024d5"
    "702639b86bdb6a4c7af1c97e6a7334490affa9ae6bb0a0d0d0487963ae012e097432e2"
    "adad48ad5951750de6ad418e7935f280d2de4c32b1e612442b1d09ab3b7731e3202b21"
    "6bbc7d8a932d8ab13b1c6471da82bf412285ff5087bdbac4fd2e6c9911d48cee09b70b"
    "a8dd6dcccb90775b40c0b08fb892397029b4ec7658bd463dc447d18a32a70b1774f543"
    "92d3bfaf9879f9d13e4cecb41bbb070b3287c6e1c96bf16c795729068fd4d105118a1a"
    "bde28e4af8abce04b0613bad8f806a3e2fe71a93ccbbacc5ef08f925615adc7aafb901"
    "4b6d5a30612dfde2ff5bf6796b4251de1b81187b39dc7410292356724455ee5b17d192"
    "4f2477644bd9a46bb41b6e97a6267be7739802df4701e764e4789fc48b6ba52f461b7f"
    "f039be9adff30eff501a8f080c407a7671ca61e55d83d1912b4e6b8fdd014a5ab640c4"
    "05cd5657b226547de39fe22742041d7043d8cc680da932cdd7639e55231f85caee8fe9"
    "70734a69498f0d7ce0542c45977cf5966eb9b45be9ae8ddcff74fa226f6ae417af7b51"
    "0dab27760df19413ad04752034b92c03823ff9fa9880d8d9a0f1f4b532dc24574bd5f0"
    "44965c9b074ef4222a50aa1206469dd24dbe721cc3b7d52b5cc0616e1b10a31df89d38"
    "19528f42666bae649837eae7f21cb5477a53f5769d68525eeb87b410c7dfb119da6c5b"
    "3638ce816aa9cd5f5aaff2696b2eaa174dc9a222cf27bc60f274646ef5d6de2f9bfa8f"
    "917737fe20f914ed73459c585ee51af4aade1a8352fab192f708381eb4c8c52efa8100"
    "3e98a823f113280b5a729576ef1c7903f076a467c38dcac0e013693240c8dc4bec60a7"
    "1d9cad0a84e27e70e5816f0d84543793f911e7f522eea57e900798b1d4a12f39774fa9"
    "52c0c4b604985d3068a3bbebd38665b1e3fb19cb59b6eda20e6d9bd02507c063ffffff"
    "ffffff584892f895782f57de9151b70bb3552875bdeca10aca40912c6da07e2eb6b50e"
    "fd601cee6f8fa5c3bd56964d2422cad8ae4329ca97b07428c807f653cd36e6700d8692"
    "2478e4ab3361d2702c86ccd53d8af464fdd9b83312e55ce47fbf5cf982209695638973"
    "03cb269ca5cb1e48e6e24411c50d0982e80298e7afef47fe96068d240fd58061adc325"
    "b0f680e63a7a8347259a4d0cf5ae4c59b09608b2ea3a554d7a14fe622d74d7bb46761e"
    "838ce0bb13af7466171f318a11e8ddf8bb34bd9cdbec29a6372135e9b328947eb5d125"
    "974866d01fc5c30a8d38748c73ff8fef9107f490f177d52f2bc2e86ae57426092b09dc"
    "7a3c9822690fdb8e440c3ec2896c0d390fdf4abd249d158cb69e0cbd9d486044f51aae"
    "8b6b83ecb186b2fad132487d562218386bcd64435fb510b9494ca6555a67146a410670"
    "5ba65178b934ab17d2a301346524d894ffaaf861a1a6819f20fd466bf67de0a5582dc0"
    "1f64e0bb02f5babf8211b998b0c60f925a9a1422895aab5c3d164afc492a44b4b346b6"
    "72fbdad095680bcb11208f828038ba4878d1e6dccf4819eabc3d3b8798eb1eaa618127"
    "e8161cedb3e66cb5997f169db4f85ffb36af8941dced43a8b437f70d4385e636fc156c"
    "ed71c9b5b0a6660b1ec31bc90c81fe187a15806c38c47aa30f392965ec6725c890426a"
    "e7d790589d3b0113a048a96d126541a334cbfd0e3c4a445e1dd7ba10c62daf7518aa3b"
    "9616f7eda13ed35c47793101eacc5a56c8e95a0d90bea0c0baf7256ba01edf67bb2a87"
    "3cd25d6061837ae61addf5241e94f7b3e250d5c32faf57198a85d0831cf0ffad618123"
    "528dff9a8e7467c1a8f46df8be0876a650c99db1a71b1eaf67598a1d3d1392b22a72cc"
    "b22a12aa53000636119502d040095a2dbfceded6fe5b04862b7a6152f325b002821d64"
    "bb770cd3cd55255fe119d9938cd0ec2a39889b17e0ee4beb2328d1d7a14d106c245ae4"
    "1adf1be5694f779e89bd675fb1cb1f8b98d09c07a4f6430afb8cbf8645bad24bd0e095"
    "38db08bf9bce917a79605c7926101329828bd0ee05a178d561ba69f133f7105ae8d939"
    "ebbe0728888c949214cacc36b40d275d052d845b3bf0fd79045f8e321a90e4ca89c066"
    "1aed035967047bac0cfba450b78aa76320b93597bc900ba7c565e40c8ef7c408a81f8e"
    "f265b031bc65727f5382e21669c24277041226f36986a804138add4aa9ace053841797"
    "e9b42536e50dcef7d8d94ff00ebe39a667d678b55468a3f01cbf1a24303ed6b1203fb4"
    "1aa3cd1f8546e4ade2389da0026f2124c12664604e09469c0a654a63a95ed31bb30578"
    "7df3914dbe501281af508105f9641b4aaa8df5e1234cd96bc8f55b9353738e0fbd3c04"
    "184a7f9cc6303b538766dbab638b5bce1b04db244e4aef27cc998bb6e2466b8fa0503d"
    "b7cae2afd6bdfc3b7895fd72e975912700d0c208b2aae9963793bfbd633c815d836c7d"
    "faab9391e1db50d1dce366b6c2b17ceb477641e27c4e1814423a54b5b2d4a974fe7665"
    "cb580ca4453492bb8564c9ec9e0ec3be83b82bc1d4ca36e02bfcbbda5a6d78c95e9634"
    "dbfc028f151ecb9284b16e1d3237da3462e351243276a9a1e7f15c729db4b8cc181a8b"
    "187c042496766da0b5c1c9e17cc9d7231ea9d76f15d9a0f0370fab456e2e3e26b48d08"
    "ba26295c0d1c9c341092e165e67b6d938ce213ce9ff05df13ee43ff1de7032383d14e1"
    "9ad994e3f0c8fd6bc90a2d5d82116f8df0bc55fd9e15a459cc0ee49f050a4873918dfc"
    "9e39b8e392ec51718f57584e116dccb953947283e90a608e4a0b8b923516652b2a5975"
    "ff6ae48f1e67927eb5cb97f1776310f760e1270adc5d3c9bd0721a5f120932d14f3348"
    "d1b34561d093a8d95b287981e3f6b8017f46dd17004937d3ca4c650b3da0dbd5fae208"
    "ab4c420e972fba8b7b0b7cbb3878e8ef075604218839b8ff7b23c817e5ebb8a89f572c"
    "ab37f3a5b8a0a40e0a4f7186de1c0485e2e93c61cd3aa8702f3ad8a8cf6bfae3c51b3d"
    "fd46616e2f2212a3a748ae8f398567c2def075b550b2d48758ea9721c415a749f20e35"
    "46d6c8a13b809a8c8011a2c6246269a45c58cef987cf50d27f3559e16171ea9ebb1969"
    "637eae8b9edab071a89970d0ca205a1282960d19df7dce6c5863006d50510b2b948faa"
    "12092d00535668fb16501b3c245816de7f23d1ce2f89562e1da4cd8cd1c0e3bedb3e2f"
    "bebe43c1513d1ac1a731356280eaefc492afdf86d6cf1103c3eb114793898f2c5a518c"
    "00fc765174ec4012d1a28d0c959ca079154400662302818a88252231063f33d086d072"
    "f9243c457d5abfb1c74a0706c259f401284c4bfde9a3e0e92d7426a9d183fba25c59f9"
    "981d4cf53b182653c54e32bdea3f35a56f216355041dee19cdc56a1f03f12edfaa7492"
    "ce6600aaf2b953bf8dd34591abf0e8d28b8fb8bcfc9fb37fbba207229c7ea12cddfbee"
    "3e453e8921d3dd2e9f02b5ebabe1420181fcba15d8940f36200967f5aeebf38f6f25d0"
    "b6b1f2839c55e31090fc479c3a7bca21102cf8d211b776c3077bd7150f2625c18b68f6"
    "f1e8259ce97ee3b1171bd566e65bf5cb5ac1f56b59e4f7c4c68e10969369dbbfe7b468"
    "99f35f64d51634f828973117238f0569a3813f4d5f737d33538fe7c03b620694ecc159"
    "f97e491ab16b4f9b7517878dcdb87180a6d46d9f4a5b550f442b94e0c834f8cc8e0683"
    "2cb5303d45a18c1e2e61147ee514c4f523ae3c1890bed144a30c9e7c999e37c619b39d"
    "19cc68e53526a92928c07fd7e39482997a424f232db6c8ea1d1a9341de0a8b585e1461"
    "e8ab51195ef2445ee0be4cb254db9c9b932ae40278258581d39e0ec6e94e8838f36ca5"
    "9c0e0aa7d1fe4281bfc86f36c9105d423fdfd2f64d0f211c7a39b47d2e3507d8f15663"
    "7b1af7f9cb06818bb5accdc04bfb56068a147249264e725480fb40898a1b59b83a2a55"
    "90acb8326f20cd83cb1eb5c6ec85906f1b08f2467eb69187c13f3f376a932df9b596f2"
    "67d3797641ff289e3d2699c874ab12e399882352645a218d663860598794a44af97993"
    "1d8b23b298f8c1e4658eb12bdd1bef5fb8439af15e8f8bc8e9556180fbfff4c98edd36"
    "545029ec09cc14812fe8723fd3ba1f007a0aa334cc31370c50ce60eff934d54fcb8adb"
    "55d42a01df0344c9fe0971f76ae117f3443790f2a572ef4c66a51203fdb56f148bb29b"
    "c4fb1d9a29d62f48eb80cdb2b04d3e8eeb4144c074f0769f1bd74c79fa4c6e17b80d19"
    "8a340d14cfb978ffbcf98cb71725152ca7b9f3f8afac424544bdefac14b4fa1d400aa5"
    "a55e4520ab0d133f758b034bd8f14e2abd3ee60b56dd0b273bc75e3a386453b0b75e5b"
    "383e038472ca3a196774545a862ccaeaca8b642eb3195126e818672e7dc16d9b48c99a"
    "a4261d4853997f0799e1fb72c891d74458dfd8bfe9dd38e89cf4567f99848a50c668e8"
    "51d20d9e149ebb563be5e60be01368e13795d228acd61fa122377bbfd1d0fe8cecec48"
    "df9c83431996559a1b6c41e3292cb9410814d246cd1ec24fb77097b9cf10a17371f636"
    "30b019bd3b4f5ae0c455fd91af02efff48bad327ada9d5138b40b6d5229eea5d8a6df8"
    "f31abdc68ff75b048d3f00a9c093d902a28f0733ba368373a5d4db4743530b25a69bc1"
    "95847c9fc8d59e1eb1c6245534070844c30e3df07bdfa5826d5e70a0a11287a49bad5c"
    "2cdd917d204367442510399911b9975da74b4fbb43f05242c659cf7ae7663e2db7653b"
    "7c33550d70c038370c90b2ceed5494f593ffed96f49ef85216fc6c7f332b92f0481bb8"
    "9391c8b9aec3cee1e2cb009e9e571fe00364ec8a04373a4986712358c69a1b710effbf"
    "1e01d4791ec316a71100065c1395ddaf9bd7c7e6fbecb55554db883cd0c32ccd03c9fd"
    "9946b24a98c616e39933218bc502986d61ff9781558b47aa10741eb40aee85e6b817f2"
    "06f7e26cec47789d96ad7a2272359b078c62cb35d415624d014b75bc7a74b281fb9167"
    "546e63b60b49668fb1639bf1adc00d919a7d10d021379f67473b914b0966f6c6fef2ef"
    "4e1bce645c6ca5cd682f24cbf7a3b30a56606763f71c242ab3d7d44c27fc530ab9908a"
    "3964ae474343cd5229e2e6c203c0e946771e20592d07f1a7c6663eda9ff1b2cd6c11fb"
    "6c3bad7cfa2c4231133a419f90651ea7e4e9f1aa2b65ac09b71195b8dff5cfc3d7b5ec"
    "89dad8ea20fd03cced700e0da84989c81eeb011cb129a70a183e1e034c233c5b91aafd"
    "81215909e909815540c80bec0f5bf09de877196b41d02a51558e8ba8056d753c1a6bdd"
    "1e5645ac8dce329acc9334490f9cea93386768f242180fb3f90103d15089b94f25c9e6"
    "55655658fc7cf0d2f6a15e3426effbcdbf49a6e84113ba6aefc6fb0d793b8d8468646c"
    "1c919f655018dc1dd94b206d0ba221754939e4e85a72265bbc372a490a0371a5c38a3d"
    "1a8f92b427509e347caa85f710cb15ee9b0d9ab800fe710a246ef008d039e0bf71041e"
    "cc927622ac1b0f7c43bdfa578606d981b0b23536165361fb1d6126f01f724e045ce4db"
    "df8c20ebbd37a114e5b06b69cb1814b016119fb9eed83ffde55e0b0c3f3df7d0ffbabb"
    "89edc22e87050f8c8969397ac2232f744d039218dca9f6c349c94c0c90cecc30ceb209"
    "407c6db13871f3967a62db0cf87dbf2bbb29aa64ed72115c7f725734060e8d25fa4c5f"
    "b9bf9bf00407c7523b2378bfd7ce0c65638e53b4ae9ccc52921ee137bb1250e5926103"
    "ed04ed7f131fc0e0110a12276c845c41f63c129400b0a7aab3197a587a6cb0128b3326"
    "ca58164e89265399d027fdf37eb2d14eb26491980ffc1c4b4f59f642018d6ca490e73c"
    "c9fc3f872b0ed30ce8796a365e113aa981224d721c9b7dc6cc015a3d79f4df31f82c92"
    "b49acb65b643915c522a5df0d366d832de6afaead951d1b5a068b5360812be3b4d9cb0"
    "9b528923aba65415869d5fd0081a40b4a00b4565e8820aeec51d49e1c1fccf7b5582ba"
    "98f90dfae924c37c735c71627cf904ef2da02f462cf51b0a15f9761b93910fa51f10f1"
    "4707940d4f228f482a640edcb4773c8b6a315014b73471dd3d4ec6757362866851999f"
    "f45e90f83f70769124270a77ef14433c0cf0431d114a84278fd2e812f3fed686b0fe7e"
    "5430e1bd143114c4c63668449f154f233cd82f893821152464fa19c5e538f27ee5e076"
    "2a24833360fc6c84672e37f30f8d5ec53547cba89b1b122cb7cdd69a3f019ebc98364d"
    "d3f4c0f49d74003976aad48abf4abe8528cbd47a1818e52b8a6f7c3debce9d0dbeb42e"
    "b1cb99463eb6637c101ad3c8b14da967d434f98aed7adcc25f8542cec88573a5608e5a"
    "3c1b3c52cea339cb77e19e4ce4f88b2f1ccc7ba3f432cd2c9931c39bb07fc4a11c144e"
    "1e898a6288a077a5c48fcec94e2ea9e3e2bac8b125a54ee5c4249502befc1f43730bce"
    "dd6eb50e4c0515315822ec867b74725f8696f97e2dda8bc34c187a3ebb5c4016afcdfb"
    "fa365f167799efafdfe5eba80f985a32d4da68e21468fa6227913ffb26b03db3fb4146"
    "6a9b4f4dc652f862c40b7374cbbd2b4766bb9d8b99312799f2a3be6e9fe8c6261106db"
    "b245919036e00541b8375da0487ff8ac6c59326acd9d05845878353d8ae435380753c9"
    "e3aca01dbf520cf9c04a9a7cd57c2a0d3397072a1b072a66dd7530c2b2f95d0d6504eb"
    "822072a7cafe6e0d4eb584b527353937292f2805efe3d03b85cd442c1ead144ce56de8"
    "12d171dd261bfe8a6a319628414a8e3d9e5c5b53ce02dae88a70ba8b46d0381fd69869"
    "4125d45d0a780551c247afa13338e9473b0e853008a5b0e589c4963843e9146fba9283"
    "fd64cb23baf2ce2816e4b20e6a3a162c0496d7772ebbfe85e84a4c6d72623c60d797cb"
    "06bb1601be93781e0b2a88178089add1bc34af10ef9d87ede6ec14d77c574c08184d3f"
    "39ee37581cb7f7fff6448d86c56f1b7c17f9f1f2fc035383a5197f8e8826704492401e"
    "c6c5043cdc4c98d6061c0fedb225db58766cbd79fb040eb582c204d24cfd174569219e"
    "d813678baf18b27772df3cd240699151e5e123a7e6687f16224d3eb3912fa8daf6de4c"
    "f1be985e9194aaddfe82f0c5d8d434ff01abc3d036f805f5740fabd96bfd47056df0db"
    "171c450ae04bda2eb7431c61d22b2cfd163d291a839dd88e0b578b8c2fec7b48a49d24"
    "f43dbf6d4c58d218e66561c958e42a028c0f804df843a68b28bc882504dad04d0b5fde"
    "60b2d8630b57373f0ad9fd184a1884d40900b9aa5d107912b80468f2c5269025b0c807"
    "5117ebfa604c54ba20afaee59e55bf4ba1d9f0f6d3dbecf84d315fd426d54e5644b13b"
    "512459b1e310b5ca31ccd1041b422e8e7b9f99dc9b55df655430f8b6423c38c61f1ca7"
    "a9de3405c412b33551c02fea2969541615c7e8a6fe0405652155fc5084523568d70227"
    "b05c875272a6df2bc73e10f6eca00eba68c19b7bbe58de2db3910669c772ea1c40e4d5"
    "e37c719bc397b0466a34f149f664a1685a455f3cc263ed24bc71dca31bbd644ff9e321"
    "1e8662822d773de755eb02624954575e2b7a637afb1b4c7d3927f6279a808d74f04ceb"
    "70f5bf4d00442025805724491ecdbf16e193cd0778121566efd75d0af15baad19c712e"
    "59682eb930fd7d4243742e262bd67821bf7f6212bb20c17151c8e3cf90239a6b3dd02a"
    "4ee17d9ecdf4ba6be94e794ec052635c2d2313c87891668dbdd83d9eb81f33509b4b11"
    "88a9e27db58fff186e1458bdf00d9141a43c37629800a1dbb744ba680c6fdf88d69f1d"
    "a8f38b13e8228c1530b4148c76b6f1edfd0bbfe0f8dfdabe44b2313a8e94dae18ecffc"
    "52abe7865c033b30771ff6c6cf5c015576349828400e5f7c205988f2f8837ae8ac4b5b"
    "039c369b1bbde07841aae826c2cce892761924ee193a538f9fb477fa91320331d00a7c"
    "8114f09c6c096ab51aae8555abd21f696a340527033c4501451a269a50420201353462"
    "adb35f705cfa881caf29ba17885528c0cdfb42358f86d80b34cadcfc1515303ea456dd"
    "6462fea7808aacb5645e771f33f51062525f27f83603ec779357ba0c5af8c871e18ea7"
    "4ab5aeb989189446ac9e73d7c1748c4196032f2319ed23b20e14ab17122143094943aa"
    "ebb4dd3db3d12c3f5dd461e2d6f1e5b7b710d2afd10da82a61e6b81136bebb047e7e3e"
    "6c1b0c139f960f316af22d4efb1c810994c82fac1943b88d7d8842811ce9d53337edbc"
    "59cc04fb319570584dc14cd6f996e428de754daac51158e61c2c88b57546ea1ebdb056"
    "a44844717132844e5a0aa4950713c662fdc18fc53756dc9df1d9c8c2c993128e6833ed"
    "9c4373c9419de5bebd1be52de02ebda4de33ef638e21a231083f6fd3afe2c07e93b37f"
    "863b7189799c3cc9d7ba9db89f823778a708baf354e967757ca01a3bfb6934696cee64"
    "406758238f976de680492c1b808c32f7ec17d40d6ecc26eea7355cf8d491f0568da1a5"
    "309c92a553709a9660e0dca43092a9754d5f4cbde610376161927fd65f93732b34b3c3"
    "554ae791b1eecfe117c6886456c739345e6e7343363297ac27541a2ba5049e1285d333"
    "dccbe8da3164733eb848ac1276dee32e3ddca18400c5998a06b1033d842b0cfd9249fa"
    "a8aaa03f0d00b5af92c17649028387796c0b55065bd36518f38f10f1f20c172531576c"
    "5c594c91cbb790989c08ef20c71e8837f2c790d93c4ef45529e4fd7c6a5e1454ae637a"
    "4dbf0735f58e4c82cbddc534d76ace78e43c4030f9de93cb2d1b0354c8e4eeee7d3ea1"
    "ec38d6ec38d326ccbbade900e2522eaa203857c5b699f02f21ded02bb82fc6b4f14172"
    "dcf7d42fc296e63a2aa752092cd09cb525ca2c12127057d02914132df4473ca0f3df97"
    "f3a61092977d1163031a9d3be656c8137ae706a433d34f6ddafde8f177d1405252921b"
    "3da8a608a237f8a0f6b97acfdc15829020e175603dff76a39e6fd134120cdeaffd1ddc"
    "7ac9202e0ee54d3d8e4c05f94036a0ea32369f1ba0698488aafa0a010e88e4c5ac670c"
    "c410106da5828ee0a0427078ca065bf238dfcf5df5914cf6465714077caaca03ca1884"
    "badf894843d933250b18ece3d626b9a3ec5b81ed13bc51f398b9eaad08bcf56fc2bfd2"
    "2a29fff6f34c92e6ec0c10f8129667d23db33d5a79d3dce6fe2153f8e834ebb0bf23b3"
    "5240846c9d57c851942ba3bd4e9e5948e0faf496fcaf10cdbedd7c10ae49ffe5a193de"
    "bd6c799d7338fea905a3d8a7e1cb9e640c9bd312f8472eb258406902e1e42245f732a1"
    "6fb24ff905b35e82a49f0c05a7bbfd132c6e9febd98f5c01cda91ca7b5b32f916825a6"
    "dda0bc510151b31979085ffa773baa48080ecbcc67345e949ba04767d8387d5875a954"
    "ad91dc42c3b5b4e1f490378967bff6ff2e20e68e7b4bb5b43434d7d0fc6bfe7e07071c"
    "944fcf0aa2df322031e39de9aa9243f7c2d37151fca91835b3c6fbb348d77ff80cbdaa"
    "22aa3daf1773fcacf93a07f02c6e84cc3681243eda35fb4a2fab714ec33f0f7bef0ba3"
    "b92ba7f6817d11c8fe1fa1eb3e35c24a1a578db3d546aa2707bc7ed5188df96a6b1a5e"
    "81f0b9d530a116683051112d9ba0d9152104b5d4ddd0d2c012ffe28937320314c482f6"
    "9e141d57f9a17cc2613fe03c3770a4a5b1ab61ede5808e978e853a15d4ea8483f93dae"
    "b78b78643172992afab4e6b1fcfc7477e3b9bd3289d1b6862ed77147eb77301bdc7b3e"
    "e0ec75515a6a003d94926a1ef0906c180ed9d475010b78963af8b65626a50215b71c1b"
    "ec28aeeb11ed749176b316b70a6c3283f2a72596d834fe15a6c693ba1c8ac0204508e9"
    "0b9db72b52f35bd056575b5cdedba32f98c9158b3a2f8aa83d26edfc265db5e99cfb93"
    "1c6b2cccc40894666c9f518724357033732232927bb69abdf6276947ecb6a165d4898d"
    "549ca2247386f9423d2ec31ee5e629d9cec96d6d3fee3c8b11a61df3fedc0ea2948a46"
    "90b136b7f9ea1c0a12c8f95ee10cdfe42d97dd6d882b2852d0f9310fa4da1820e27e5c"
    "8114a63390074828edaf8500d0985389dcb0cbbe3f00bf10f9c7408a05056b6429dc37"
    "3d934af436c8a0d4005f6a5cbf0e98979c4a112f8ddf5d5681f5f790a4cc4d9d086bdf"
    "4d93dec0b0581d6b628ba246a0e566907ffbb2fdb31dff18d61e5191880bcd4a1ae3ad"
    "0980817d03fc38506441939dfffc1fa3eaab1f6a84b5746daa0c33c721c46cb3b56ad3"
    "921e6e35df79b20b65c1aed29600c9f5e745e3340cd50b124c9ab5178d9a60e92ecda0"
    "e8f83346613afa270a381143e4fd504acce7d52a937125bae016e6b7ebb3a7f07bc843"
    "c6ad7e4f2747307d6754feb0f1bb2602a08e9fc6dbe7c460fc2231c2d66901ae547dda"
    "de8dcf0ed39883b4163565462f930ea148bcb66334ac6cc728d0da24a93e7a3674c71b"
    "56ab655056ddc057e5ac1098b397e71efc2e295febc50faa78bd637b24f844391c3dce"
    "2b85fd87caf8975ca0d1545f3788beda6adb005783964be79e10dbbeff667a37469421"
    "c3a8aeca6a3e88e3a89fff2f9f5e67a83612e46327868aaae22b4dd99f2a6d4b112ccb"
    "900f307314800bb22d7c1167237913c6f15a2791dc78531a90e0f9e0bbedd7e10453a8"
    "27778906cce24011b3e9f5b8da3ba7e9bdae6b13b7946a5ffd9ec06aa44aba2789bcbd"
    "ec60d7e9334700a6c050087795c2493b98029809530986fb19128cdca40cbc39a703da"
    "6a99e70e45852d28b4a34d7981ca70a23b5065571bc336296114a96fe1c28f5fb7ff87"
    "1609b3f1949eb7080d4ba5655c05a0f8f4d848ca888690ab82966c434865ed9c61dcff"
    "ec9efbc8c970140d60bde9949614fe188c1b6710bd48af66aa929bc5691a94cd3b1006"
    "363894dcdc52b590539478bd4d0e54e3b347ec29697a404e3d71861f50dadb190a17b8"
    "73173e3694895c8db77ffe3ab211c96469c14e076817125ae0a165d1dafde0a31ddd51"
    "b31c5778c346d53974aa1aa65188d2f5b25da9e47db307c26cae720503e28b262138ff"
    "e3f2f5d6e1c2a22ba48f1c459ad69067b21e6d1243ba422ebf7976746b3f9bc6ac4b10"
    "bc9ae608b8e1cd97746ef9d385e782a5b0aea90b728793d570f615485149ce57f1e029"
    "999e603a9a3f74596919028aa8d5266d31bf112640f7e80c85372f209b51c6523b8cae"
    "b4c16e325c3f81342dd145b2a9a58cda1da5b35b0a59478002d6064e3db79fef0b1907"
    "0f343c22abf231a802e7784e13cb6382132b5cdb91650bfc1c78a60633a0988aeebc4e"
    "5d0736420d060200291b27e4afb625a54b99ba1586b7d93c263073a12f266ed6bfbb26"
    "fd6b03a6bcf113771f53611810843d150bac5fe0c031eb783ee8a73d1b74d28631fd46"
    "4a432cfcfec062b9d145aef965201efc54babf2d8cf7ca076e1a815853886cfa0d4c8e"
    "4546bc4a5d6a76f4b1fad77de91c960bd43d5aeafe6f657fd62387c4e8c553f64d321b"
    "4cb4304bcae3b3c5903dc690099658db4701e8a4046da9eb2217b0f6e22595c0eb7512"
    "7db8956c9ed5dc1d703aad62ef7c1dc060cf07933a5e2bfca633827c06ea7e41c16895"
    "0f8829fff69a3e05e329c5413d9cbff334aa217df5618d26f5f653f05cf26fa5c22250"
    "85ebc235";
constexpr char kShieldFundsRustRawTx[] =
    "0x0600008098b684d85b16a53799c73400adc73400048168e775c95d7ddc05deddc37f"
    "f728d2cb0809029ba4d442e1426b29e6495399000000006a47304402206a56096afc95"
    "7f1a37dffa29db7a5c0c2b7bc8286fdc71c68fc7dacf437b56ca022010f4b8e2005af2"
    "a200fbdc94c05301ea18278b18833838f9c7b030ad87adeece01210373846e01a35081"
    "9b65451715a0f0c669b108e43164583ae8a011ade4d3cfbdfdffffffff3ed75ebecf3f"
    "b2f0d71d1e6d0ae0ef712d55d1858236c78b763a2fa790055646000000006a47304402"
    "205b0a519a1a5226367a9641199b0b98d3db76a5d29ab511517f45cec7bfa8b9870220"
    "47ab554b9a3721e0ebfb56266768f9381a7f609ea7d1ae325995b47af1bd5026012103"
    "86f887d387339770e3b28d869b9c5d73fe7bedb1ea5ddd9ff00b142c29ce9df3ffffff"
    "fff61a9b0c003399d1a6051007944485818642ff4d13cd02438f9d383400aec2560000"
    "00006a47304402206b7ce4258e844cdab865f4d3b82e5d681fe19806feafe941843c71"
    "a6f877bb46022038f3fa668a4988974f0c7e6116208d22c0348b1d26616441fc0cd9ff"
    "21a73eea0121025391244702bab9ce576d093cb25886ca9dabb92a7e83e041b7f54d4b"
    "b656af24ffffffff3709db74afec0c999cc686e6f106dd9cb8c495665ab868c04c26c2"
    "008f049522000000006a4730440220793c80603eae737ebeb159ab9687ee3c1e30e31c"
    "b8515429a0e36d422ce2c51602200429b99d844fd7a24db35c48090cd0a53d0ff7fe92"
    "75ffec2e978bdf9780350b0121037e920579f464b9681b99f020aaba1dbd8b11d9fb27"
    "0a7c503874dc1088761556ffffffff0000000002c88d0111898f2457259e5aa689a365"
    "a688922c133e8da572143bde832e9caba05e053cb23a0ce99b7628e6756bdba4f7f6b0"
    "0b2993aa5f9830c0f777f1222c1e26b163e4e85c6dbd542f07cae934aba11e88ccb769"
    "f9f7b35e3fb14ecaab5da708e100429896d876e556edd83b6daa80f31147994a6518ab"
    "0185fcfa14a80136f92153e2fec1c4f0f10214e7229a784279403b7e77020b77f19a78"
    "b87ce768bff7d3f59af2cb86b4842830dd88533bcd47c68e636e5e93ab4ccd20016afd"
    "23fad2cd2eecd4376a76ead95af1c0df503b708129017aee040f7fa55e4a755734f8ec"
    "6e3750382df9b3f9316f6172fa394f1ab4b57353f2bf9163247837af8d61719f5128b0"
    "feacddd4171e1460abb4b3f2db36b430679b4a929d76c23d594d1241a7457f9df7318e"
    "11445920b9486bbce5f26c3fa736253a8c7eb2ea9dd6292097a39ad4f382765f211a7f"
    "a3d1c2f67982a66252fb6357fe27359953015c507e74a67f8b8b0fef3307efece2003c"
    "21353a13e4b117e1d0a3401c0d2250947ae50c95eb6de22ad0c15e175e73e53f37bda1"
    "f26ea16e415f2145dcd39357dd9ffc7579b53791f8c38db4845d27aa84d926a164f157"
    "e0f73452af7d690dabecd9022548bb67f5040eadc850d6682fa9c70f09e545df9850b9"
    "4ec67ddf865334c425b82ab44891173a77a8f89559471caaaeaf34c82accceaf440e08"
    "4b7035eb4c3fb76c9814b4548bc9b9630ea7357948391147e539d9479012e3adf27cfd"
    "32728fff21a0b16f472b0d271c889cdd776ecc6122000966935c75f2da4bd6d0d30dc4"
    "879fdc4c52c9440f58c84b5f1865aa46863cd35b16e5040980d4ac1f2c8ab60978b5b0"
    "d81f73dc6f4921aeceea2e5b5797c558399a93c9f20eb7845640934d3b13da2daa0725"
    "681dbe59d91a966f376f95ddc678e5170f471f5e538987307c99ef02c3581b6d59d714"
    "05c84666b4d9bc83ab93b6504bee044a3aa26c2b432d303a57238bd864fb882bfeeba1"
    "2115616015ddd89e8d347ec34a83f9f40847ee9707b480d1f64e35389dede032d9bc28"
    "40e494e3381ad8c731790fd08addc4afbde03a9ccc31b8298550ed463cc7dbda014458"
    "02ba210240412a9823cd956ec412f8af89586dfc40e0623f99de08224f5ba1cd79909a"
    "6ca33d80113a4a7dd8bca54ac32ad50cd8a0cd6d72c533d7592155a0c350022e8e74d8"
    "449ea7a61ba1951927cfa0f3e06ab0725318eccf7f70793758813d6f2fced8b893898a"
    "46ef490fae133a3c0b4049270aa7b7296facc2e0f9908db58e12bc7415f8b6c2cf57f9"
    "a77e124a4da0ad48b3a00572806aefdfd9dac22465870bdb74d9ee5fad2453dce2a5ff"
    "ba3316461eeabda5912545cbce63a7f699440024d5702639b86bdb6a4c7af1c92ed173"
    "34490affa9ae6bb0a0d0d0487963ae012e097432e2adad48ad5951750de6ad418e7935"
    "f280d2de4c32b1e612442b1d09ab3b7731e3202b216bbc7d8a932d8ab13b1c6471da82"
    "bf412285ff5087bdbac4fd2e6c9911d48cee09b70ba8dd6dcccb90775b40c0b08fb892"
    "397029b4ec7658bd463dc447d18a32a70b1774f54392d3bfaf9879f9d13e4cecb41bbb"
    "070b3287c6e1c96bf16c795729068fd4d105118a1abde28e4af8abce04b0613bad8f80"
    "6a3e2fe71a93ccbbacc5ef08f925615adc7aafb9014b6d5a30612dfde2ff5bf6796b42"
    "51de1b81187b39dc7410292356724455ee5b17d1924f2477644bd9a46bb41b6e97a626"
    "7be7739802df4701e764e4789fc48b6ba52f461b7ff039be9adff30eff501a8f080c40"
    "7a7671ca61e55d83d1912b4e6b8fdd014a5ab640c405cd5657b226547de39fe2274204"
    "1d7043d8cc680da932cdd7639e55231f85caee8fe970734a69498f0d7ce0542c45977c"
    "f5966eb9b45be9ae8ddcff74fa226f6ae417af7b510dab27760df19413ad04752034b9"
    "2c03823ff9fa9880d8d9a0f1f4b532dc24574bd5f044965c9b074ef4222a50aa120646"
    "9dd24dbe721cc3b7d52b5cc0616e1b10a31df89d3819528f42666bae649837eae7f21c"
    "b5477a53f5769d68525eeb87b410c7dfb119da6c5b3638ce816aa9cd5f5aaff2696b2e"
    "aa174dc9a222cf27bc60f274646ef5d6de2f9bfa8f917737fe20f914ed73459c585ee5"
    "1af4aade1a8352fab192f708381eb4c8c52efa81003e98a8964c11a72409b1a9feddb4"
    "4b1aa02441c4e7445f7499c79fa6c1b432079d3d4b90eca999506c73c1ffbbd29cf03d"
    "c75f7a0471fa6d46cfff9665c92b94125ea36100a7db2f849e5a41d70a030461906a10"
    "2070539e67bf16b780fb97535ba27507f0d8ffffffffffff0c50a79e318e120996f1cd"
    "b0154d72ed1b34210b3afda68facd8472c8dc6bd33fd601cee6f8fa5c3bd56964d2422"
    "cad8ae4329ca97b07428c807f653cd36e6700d86922478e4ab3361d2702c86ccd53d8a"
    "f464fdd9b83312e55ce47fbf5cf98220969563897303cb269ca5cb1e48e6e24411c50d"
    "0982e80298e7afef47fe96068d240fd58061adc325b0f680e63a7a8347259a4d0cf5ae"
    "4c59b09608b2ea3a554d7a14fe622d74d7bb46761e838ce0bb13af7466171f318a11e8"
    "ddf8bb34bd9cdbec2979274dcab7aa42929ecf2ab4534a0ea1b2396b54e2e629bde1fc"
    "ae30b3b443baf177d52f2bc2e86ae57426092b09dc7a3c9822690fdb8e440c3ec2896c"
    "0d390fdf4abd249d158cb69e0cbd9d486044f51aae8b6b83ecb186b2fad132487d5622"
    "18386bcd64435fb510b9494ca6555a67146a4106705ba65178b934ab17d2a301346524"
    "d894ffaaf861a1a6819f20fd466bf67de0a5582dc01f64e0bb02f5babf99865d6874e4"
    "9c217eb4d4ecf44e8c7791eb393ae2a74570c4728a953320b909e451d7a5815c6f54d3"
    "c8c0fb60de7e66d68390c4bc75f58b174d819627438639773c5ecd3a64458132527972"
    "8a0816b5a39d2cfd082e8b060d75c95e262aeaa38f5a30c900941ab8668ddf2a5e1ff2"
    "e16cc9ba5b0d25dffcf28d96dec9ce228b9282d3489d41ffbb1e6778f72108b2a94cc7"
    "77c9862c064a0078a38880feed3a30ad1baba29aa633e52a8798a9e137c72ec7672018"
    "ea59806d40cbd7fb237981999e492b46790591bee54d40aed23e81119a0998c1ff58a5"
    "77769d1bacefe123ad958fb1f863b50e5dcf03ff9a41214d1f972eb92e08dbd790b391"
    "945c06f6822451edb2c7516e461b3693f1b409c21ce3144756ed8baf250283f0bd1d0b"
    "4422f0fb8ea42911567e84b3940685281067aa8beba7d7b3566d6cb1cd3a31173f85d0"
    "ec2a39889b17e0ee4beb2328d1d7a14d106c245ae41adf1be5694f779e89bd675fb1cb"
    "1f8b98d09c07a4f6430afb8cbf8645bad24bd0e09538db08bf9bce9150c304cbf99516"
    "eb57540a4619d7bff67f3a42dcc6f5443ac9feacd735eb72a9129f8d4c8965cfda9e51"
    "72fb06860ac83ca061fbfcd9a37b20cb90eb23ff2b106ce2ba1e7ad3d415b4d66a0c95"
    "36d2a21ee2f8ab09d2020abfe4909b63799b070d8bb7428bf989785fe8291ff89653a7"
    "3cdce0e58ec1d30d92e64a45ad0c0530b957413191edf751c323b56b48110b568f885e"
    "22cbd01f0f121fb93bab66619893ccc293b3d80c9d76196840018a00247f5dae7117f3"
    "d238b53bae8e166308ab2d1c006e28050ca477e0cf0ae33c485a5d568dc87963652560"
    "d68ca70a7c26329e1f3cf45f745618bf79a4339aac88047de73d29c90b40f2c563a3de"
    "c22c0a2fcd2ff2b1f231f4c2462b06568e245188c43802f2a9c0ac537d8add96d944aa"
    "166a56c1ca3fd13aa8e9e178af6136d4e765f534f030d0fd0a83aa1bdcb82a1c935d25"
    "a31512a21f69f3cfa629b5483c714641eea915e6e29b3640f0b9e84ed8b83d7f0421bd"
    "b17abd9076f6d71536bafa8a8b161bb34b3a214c3b5cf61dc4373acb9284b16e1d3237"
    "da3462e351243276a9a1e7f15c729db4b8cc181a8b187c04cd8fbfd384f96edacb3c34"
    "85886009463cc78ff75a5c35712566578be2115882131fde784b1846eea2aa7ba220b4"
    "bb6e635f02d6e93124d870d73eff2cf8efa83d14e19ad994e3f0c8fd6bc90a2d5d8211"
    "6f8df0bc55fd9e15a459cc0ee49f05fce4357957919792400929608a44f45a11a23979"
    "0dbe5ff861cf67546daced0538f9941f36e8c7a5c4cfcaf49c58236250ab35eb47f707"
    "2d392fba47bc84d38a6417278020f67f18cfdd186431f2e54748cb018b4fb9376196e9"
    "6dd0f89598bf95402a2a843f0a5c34996e6f07a9fdb040f54b5e485fb40274123e417b"
    "daa6217ea1542dedd3a4f8764ce258d104590f44e5ad029c753c5e7a50b61e31ce9eb1"
    "fafe1538d5aff52334a2d8bc8468cfdefd56b50372d41771ef37893d2e6c29228f3985"
    "67c2def075b550b2d48758ea9721c415a749f20e3546d6c8a13b809a8cade092bc2024"
    "c138094cb9866d0433bc5167bca1e01b1efcd109e12e3d8b588c0f6a8d3afaf6b74e21"
    "784c3f74891a8aad6a6c0e322160b1049e0227879693890fe1737ef7842a2e8d98926e"
    "9dc928a74b00cc834a5482e0c69eb6e2ddd4b21a74dd37362be46ae2a24c1745aacb66"
    "95893a0578c036034b0ac16ddc853c1d3399140023c9c086b8bfcab5328391db0c80f1"
    "56eed3b4d1133e496821053da9a2d9b6579eb5d38a22d934e13a75f47d5ae68218e4b2"
    "0c57534d6ad9e8660ee89c894f7a05eeff2b16f7c7315aae87709a862266b053309724"
    "2d8e51264ccb7f39a6806fffab5102af6125071b8d3e62ce844b6fc8da36627d781e8b"
    "acb4516198c4d2ba10790c664990f34316158b1faaf77b05366ca04b70b0219adc2e16"
    "1b127fd259b16cef56371f03fec7b30e72c04ac7b15cdfe24f3f650c7dec01003007e9"
    "315ab7d04ad4ef5d03978d99b8988fbd4fb863eff282d0259b8ad1ce6d1f0a68531611"
    "fce0bd918c81434b02d7b53a211f9dc4e3f5a2095b58d97f73ed373de926f1aaf18bc9"
    "d82200418c86e7a099b08468ee70f9ce3e481a3f3c151fde2d9c8921bbed34a5c9f8f8"
    "d6eb2c6c7929cf253b7fe456b495805ecaa77e402b3ceb515d3513522e86d2242473a5"
    "542a3ec0f5e62a8937f6b9849447b2107bb802956c770522d9992bf3e8bd137651a641"
    "b90758d7556ca19672ec50088b27a7060d3295350a321e8a092675c9925c13527e0c74"
    "d8d45e8cdedd74b5ce0f3b091c6925ab02883ab294468db0755b2d3166e4c2a75232f4"
    "dd68f97f004de0c57012071ea617d2a3c97697f0a5a87e9cae30f6309f019aedc1dc5f"
    "d6d599c96f581e8eec1c3ec97f6fc2e3d95381b49fcad17a29330577c8b3b9145e3936"
    "a905f835256db016c843c92f55a3c27350b395233e64d50605c773722deed463daa551"
    "0fafe18bff3c35390505257a74fb8a223aae6e266702c9ddeeb95f9308397976360330"
    "b5cecfcb20db9c1aa32b1964eaf98cb35931774b5c195d7b9cc0df0421333d1d4cc9ed"
    "dd3f4abfb8ae188891b79bd8f2d9a79425bc3e7ec8a0c205a05b11b8f508d272a48625"
    "5022455df2bf832779870d1c40de175637ee453dd57eea128a7df2386671824409d85e"
    "95fdde14ff9a9f8e47d5fc7bd7e4545d2f05717f04102f3102e673e1f6a15084af1f8e"
    "9fc54272ce12f1427cfbb5299fe398bc0e19929d61b17c7aa597c887a66bedfb3811f7"
    "4e013d3ffab503eedaa5ddab17cf286d5f48ddf0c49378b493b3dce4e3a63f67a1bea0"
    "b8ba5a76a03ebeea224d0b031d0a7c98b0cca61f6775ea7e293c9889c48bd579df6c1b"
    "be1301215e705df13248a8996cb2ed61563759cca0ec41f25fa224bd5532414d277d12"
    "d2e0b26064164282a14a0d61297c92ee5fde5922f70a4e2491d7ed3a061ba8b48f0b0a"
    "da8919aa010fc426af32e968fdbc5f4c2e22c976b6c5ddcb865540434e8c751381d233"
    "38d8ccfe77655035c374f6335cd1613164e930fe6426072dfbd05350e762343b1a6f49"
    "f58c56ac9988d0d22462d03a8e907a6beb15f20259e7f56debdf4ec8319edf2a39a0f2"
    "7a257cf867a0a3ff5c3d96e1797bb737881f57a02284b93abd3eb927f8c931681c1978"
    "ea9ab9340bf928320af59a3e27bb00418cf0d02056e21e0b28e7d7a5e8f364f19001d3"
    "3e0a081dab7dd1e9e85beb70f279e31091cfaa2d56e0b263ca1658d147c3a403d0dca0"
    "a75abd4f3fd5ed8b2710b4ff426f31160450ba7eeddbec3eac0e519d3f11c80b67b999"
    "47bf3de3426c30153ba423c9d82d3da562babacd2b48ed5fb69ff2b2c55452595df2dc"
    "0b0697e9248e524a32d83ece3848b561ff02b1e3eb25a9a3f220620f79893b040921c0"
    "bd2284b4d328642610021016b3a2c731ca2722187f96dfd2e5f6146a582808e629f51f"
    "9e37570b13b72dfb72b5b4e20c0347782700f7d099a3137c826e892f61456b6722fd09"
    "512bbe492d5cccf9629954833ac964f9cc62a993082f45a513f50d10340cb144b028a3"
    "b5982a4f50fcc15c47101cd891bdaa8ee5415e2d2ae7f0d5c0aad31b383528d996fabf"
    "afc69cb49b837ab4b01ac60e1ef228e7e3df6e7ddbcb6d148d633f2ca2ef55f755aa42"
    "9fd284f73a1fefc918dc7dab06297394dd7c148d4c81948801e9fede5e0b088f8f8f5f"
    "47ef999b43b67ab2ec7c461c569ee00c955cd76f1c001cd5d5033c310c2edcfeb64057"
    "8dc1a9e7b9f8171c9064d157095df7a922bb3a306fb9763f3f79e559ffe617c8fc4e14"
    "96711d3c5a3df5ddd771d62676af881180d6cec557877f60a11d968cea9104efa8f0b2"
    "f521238f19ca77b1b43917f52fca37aa684fdbd91fd9c90313e1310510648f5e7c4a9d"
    "f6cdf7b4d3a5bd0575262d2e6f72f5a51ede549cf528a6f2c8341b2a9d2ede3cfb4d2a"
    "912f03fd3363228950f829c51f0dcf726db734a281eaeb4a45fc80cbecbc63c291b511"
    "a6eb7238c9cf036f71dabecf8a741c47e42c750022b4bae7373b8c7400dde28e80e22c"
    "29325bbc23f47cde9561b9c50aec31c197f94374953fe25fa40076f248330dda1531f3"
    "931d45a50a0133c156d9d917b84c8ef233ab26fddbcd7779aa830df3f5349f2a65b4ec"
    "61dbde594694d884526a9ce9f62eed48ef86c82077654d109bdf2b530076deb663fb35"
    "5143a88ba55d1c031724e32411dc6d19fc4587f6c9d5d30d2d7e581decbeee5e96562b"
    "69574e38c1c174a582e6d81e2cf498c0ed9f40030d59a67679204bcafa5c8c1ced7b5a"
    "a3a8f3f2a727a42b03e7e4ceec9001ed300e11cb555b3b37d9c7ad45e6bbfb34e1c79b"
    "cf471051ff56e789f93e4b753266187eeab77f7f26f2ca2d895e9075648768e597f403"
    "5fdb8032fcb0bbc807e2fa251409e64e77d59e7a1ca8806e64fde1a8d9cd1ebf90409f"
    "ff26084ac21ba7ad3e6662eb8b2a5b890811d10f1d002991daacf5aae5fd816c728279"
    "6f4b788470193fec9a40842cfda09be24c9f030731825bf40b5ee5b8f971fd2edfdcf5"
    "3ed131ffab5993473821d675b1abb9734177fd83bc9e0ac370e6639ce193bdd15c1711"
    "d281fe017360cebb341a625be113d731c33165e4a0fb0449e0fca4588b94860183c630"
    "3061801d918a8015c425b101ae037a4820d8bed0323bbbfa037383ba2566ebde2cae90"
    "47b223c458c072c6d1bdb6e3b2a378c1e782b1cbc64dfd18fd324de0d9dc1d59145c4f"
    "92a5a2af52d4cc115d77f42cd52f37535bbd98030a881fe3e5965bedad0e487504db2b"
    "41b055f9ce5609a09f8a6bb894869727c8e3401f9fa1994e6afa873b6702db4f0059f1"
    "360f43b4975972112f766f5c70639cc406bd6e29b1039973a5cc9f70f5c74f01aa02e4"
    "b5afa9e023c1b22f0200d462ad0d7bd7ee2e750e1fbd844d6f11c71fe38490c98b4a85"
    "c11aa47f12836b0bbe820eb7c821c772127499106333495f679800a234c0e8d03be5ee"
    "9d5d67bd0fa0fc04643c2f8e3a7857400b7ba851d6ec99b56a223e33ff27e3cf314b9f"
    "c80db6aa38051de036f15f11cea511a1e8b159f819e223522e8ff69fa5296b09f56cb2"
    "8f23bd72574af0cad4a48e8bb387ce869d0a5babc1bb28228f3ad2e5f7c7f211a408ed"
    "ce50538e0273c8ac842e9e31c8cde4f9c7fcee22226c096e25c4a2792a302df7951f7a"
    "f1a695480aa7a6aa82af38fd059243b2c7d814dcfc9c9c50524e212f94e8e96044e80b"
    "61afda9ce2dc446d032019c5a15ca5aca09f256786615e392141fcbbc51991938281f8"
    "264684701f60991da1e6d2cd301ca959e68b02b80902b946e480589f4942c397515ece"
    "8c013569c700f9c110e55c96393a21088ad019dd9db1f655c2e35c6dac509ab53e7fe8"
    "437910ef8c97e9f542e83e663011a62af31ed0cb85b616e37cb891ffc4211d20afcc48"
    "3f2e8c4a67da8512021f2fec0430d733cb0e75bcedeeeeb92d9ae1b7b79904d2ad9a81"
    "3a2058cc3dbb94e28f031669fb9a3878be506d6f15f7fa7c33c03959ecab36c15323a5"
    "de2054396fd728e74505e88e5d9fd5e1136710aa1dd77f26f6c4cdd7b6a49fbcd9ccd5"
    "72b689398d2c701e301de513130dab67f308d495bd359f786ad67ef1647593e6238dfc"
    "29c523adc520ddd8940d448047b1eb31a58382cf88643558857b6527a6faa8810106b5"
    "bd3a6fb3766881c17332af6f73a4540d39690ff242967761b59f46d24b2ba395fec26a"
    "f2b6ae3893477c7fb39ba634fd5a78c73abf8e2bbd90e270b5d30046bc91d129abd5e4"
    "e8b70adaf4c9dfb3c1f3e4b8921211b94ff1aedafabb96299d40f852f25f374eb470a1"
    "738263da74e3ca170f376dd944932aed6b7a714e1562fcb8067392d1001a9dfd38ef88"
    "684d583d9a434eed959e1b94de499c47e90cba81fac81ba4577df3182ccdd27c836b46"
    "657d861b6268e893e13b5b6599c60fd3c785c49e00a9df7eef6cff64de8c7b1728f860"
    "03a0e3e093e7e8aecc42d92337ca2971405cc20cf270da55b080ba7e5224c6a077032a"
    "1728b2231a9bcecf0cdde0c38a1a8bf937134dbc9d4ebbd23e3ade3b7a26ea975248fe"
    "fcdcf9103003231e36801e6a8d9100bb0f11fb28429b55fd2738d89194d24c7223d7a6"
    "feba143635ca500732c0413b96f38d9e46ccc49d1a4b9d47d87ae5ebaccd1503d8e40d"
    "fc9dec0d8220550d21384c3b6746c815a58754ac69b49c8f3270c586fee7061ef725a3"
    "4d0ac0ac4a35f69a805b6312ffccd5fb6bcaf5afb50e50af0216efeb3fb0f299011cc5"
    "cb74104c7b14f638b033bd1147b38a25f1db327692b82e76cf044eabf9cd8577b43b4f"
    "6c2a3d0fc52626d10fc0abdc2db51203254b43f29df0229e4417e9aca8a106196238c1"
    "e500624b4aed8aa80bb733d6e431361899062935c2a0de1b9a241a74c70b170bfc2112"
    "4c1e3717ed9c030a48ec02301cced36a09519ba9142089f8e4561eccb48ff6f93f7b24"
    "d9e5bbcec3f21f0b80837e97b22d0b33e4215203e33fe4d403f397f2b357d6fed4b125"
    "3fe892cd7791619de64b2a192e27074f6f9ef0200c3c74a071c99f4ee1678f53fd98a5"
    "6589527f5da456300e894b6ff61ec7399345f8e42e8960fa1693e63f7b4fe1150e1969"
    "eb413f741cc29542aa6cf501c411f061d41df36e318a971deb8ddd19d0d8f48ae0c872"
    "5715a777f95ba4d547b762d9b9e173ad0311c138dcd26e3962465ec199ed0eaf8125d0"
    "8fec401b570dc20586f3067f3ab9ccc39bb4d897bf49ee0df30e6a183ba702c56e15b8"
    "da944b8b1e4b6607c6c2e3fb47e189f384e8ac1b83b0bfe1ff019206024cff28f35d04"
    "26295fa13641533366538ccbc3639826cde899ca5587f09f3e71faa9d0bc91b418ceb8"
    "127265afd142ce2b40730301683f8a95926f11e5a436102182ecadce2f66d076dbdab3"
    "769983ad0b94a7512b3c11651e069dd5b582117fed3755566ae6505457b275b5d655c3"
    "4e3cd3da96cfc9f9ddb053e061df6a0873dc32839b6da5e47741367e062a23fbcf6a60"
    "c05750c189d07313f58afe1e3947d520a7b0f517795abfd68bc58acc99faeba614fd05"
    "7706fa0897812dbf073d482c2e255b37797a972ace322efbe4747d72897a160dac1b10"
    "68fcfe57ed0c2164c167e97f690a51be97b88161af0692d2124a4709a80a2c43ca78d5"
    "de82413f7db634382143d87b95be89f8cce65a274cd7206e0ec9b3b2a930a7500741f6"
    "2021a47137f58b4ad957f346c1628ba7cf6d163cd9e01507240992cb49e18ce91f0621"
    "e7ef69b54460e78bc23a23b3a86eeb0b596f3ba20e0797b6c96e0a6c5d0a00c7668895"
    "6c8646a2998f868732bb2cdb0d6532c8521ab71fd826a7e1556d02ae99d6fb3244df6c"
    "c7990d9b36fff4be5ed569771acb797593df99423c67b923ad21e611c7af7f81d22355"
    "6ca8f5810044e67d6fdf1a42e3ce5c512b187a6703928fd2ef59c67a3008cb408af93f"
    "2db35dba24cb326c05d6cd2cf18d54af9027cd4f4ed383f668acd6db2acd4d5bac0be2"
    "928e05a34af15decd40355ab8804310d3fcf136456c2302794d48cd97be36540849741"
    "03e20a171d704bfc85c46904546c5e90779153b6cfaa36cf5d057a429b27154609c2b0"
    "d24f0a9777987cb6149acec4bd08ffc49b0bdaf00dac49caad75e985867cb1d2f6268a"
    "e85837de8a10e1b712872011a2c274073a1b5fcc69ae4f376d337e576b9b1404d556ff"
    "d180363add69d2e548979fb934dae10f47e2ea056b764774bb9b0e103388a13a1a5437"
    "1be966504bee45f01361dca25861c83d25d326a84973d986cd89ff77f64a3a242f7d3f"
    "09e897c1f41f56b9d36d1d8fcd91e5462bb1e199fbcf172bae8bb0f515f3e49ef14fd8"
    "aeba4b9c2f494cfc6a134be42363813d633590266b0f8040441b0a5dc374580de9b5da"
    "3f208bed0e5325f8c71cd6a27bfcd846a966e8b5087e0e9e5a510ab47ff65f2f378168"
    "5d5ff45203fcc6751fadc2413cebb2efd5a2a1247efbf06df823050ad93e02334de607"
    "1f9f3920ae9e68a132a7fab68f4085611ce9632c44bf5cd083f3276d27c0f1912b6f63"
    "f09ab34afe3fc6f6f9be148d7f368e235a114f54d235261c7aa3f7a0ebf47a24640452"
    "33344aa11de164a7001b2338a22c976bbaf9e80f559903b995e157406386a39e24afe5"
    "78058e36eb2d1a00544e49b3149bed29e1c3dbfb414f3a643767093e901f206a226354"
    "d19abd2308f76b26b78f87198bfeb0af88ab3579099417aa7f4f8260d7d42306b58037"
    "0d034490df78c7f3f69633addfbff5aba8debb6174b0b2dc012bff822b0107a8602760"
    "767467b2025327cb26836f1b1e49b803932658ea45e6b679ee60bb1555c815d2413d1c"
    "7fada94354e55ae2c442d02fbf8be4358113cd8d59c7a996fed7488d0047bcc7470d74"
    "06e290c0054d307393fdb5281f988a2efb8f97986a9cb4e728c8c6246480cfe949111a"
    "186afcc19deae4b7030a9b1d6330a05ba03840235f22aada500195da30e8c32c6194b4"
    "52ab6b922760128c469a99152231f5eddaf30fb595a98c8a4b69e36c02f83b04a442d3"
    "67af00917e04f2325e960a47b74fd9209dbca8356633461cbb798a3a1b960aa9fe68a6"
    "56b1a8d9761a7ede4817c1e22a94aa6aa8c83caf64931fa7eed3923bbc138d3ca9c60f"
    "2ed91736f068ddc0a4b1442672f035d119b649e59f750c95dd354c070b01ad8f0ccff5"
    "e20fe761f86a9e52d17207515a69b1bd9d260995182fc00c791b6f697bbdcbaa6b5424"
    "a65b9a08d34de6d5c5501535568c18b50b856b3909a51681b6b49ef68160c2aa527e84"
    "373fafff2575b4a522097deac1c07577956f9f3be727215a0ecdb0b0004bb6ceb44707"
    "3144a8465afe8ef7752d170e83bc34a07896c39729309fe5daf246ac2b855ff4d04597"
    "4fefc5162cd89da290abab0cb905773877a11d4041f4d768f9b2887056fca9f8302c0c"
    "2e701906f8952232cadeb9870b17891eace7eaeb4f4184a57f145932a7d69ffc0022d4"
    "cb1fae138f0684632fd7ad014b9dbcc13286b4de85ea7cb2fce7a06de83e5493a7bad4"
    "8db8a352c93fbce34833dce51621a4f31e3e31896df13b303cf3b14fa28e534b778ca5"
    "ec9a9b08ce5a4f82164ef0c5e0ba31dc6b264bf3ab03ae01ca8f496cb25c5ee751809f"
    "65035d7b8f6e4705e67fbb00d055471dbee9aa5c75866658ff12815742bfdee99f53b5"
    "b8074ac41ec5bbb80fd789a0430cdd68ca0ae7c418ddcc894fc60edb5491f14225bab5"
    "9ddcf619b0acdc8355ff7ab0fee3eac7a16b7e31858429a78b2a04dcbe55d78d7f23dc"
    "bfb4972e50b58b35ef1f91856f93999bd184223d2801f15336e2231de6b5fa437b6ea7"
    "3b50dd3a7f99dd1280bccd2cbe20b7382595366bc1f7a4a029cfcff5f2b57a83784270"
    "7a2856c09a6911f5e8219070133a53b3842ee7e54b582068a55e861e8bbd4723691125"
    "70e4fa5852e75d98c7f22af32de6a3270b68515fed2666b598bc72e7b3ed2c8e456bb1"
    "22aec3adcbbd8f48c805ecc5a32c27a86fd5e836cc228991497143ea4bf0e55d8f264a"
    "9a2c54835f630382dec3a273d11e2bfab48f1025fe5e6bf847487d7330563a86a8e5db"
    "edd5c3851ccb79b55586dfb4e7df50a339e234d3ff3c2148454727ba6d1af327018915"
    "6203cfa4cfe1210a9874a2046c1cd125f5af9cc05bfed3156774a1d5cdb1143b76c2ca"
    "15126816f306c23ba17c182da0a87af715f0cd6d73f30e7de86a2c8e0d73123e5dc845"
    "b5b7b0e7700788074ea315025b083055aa3d26b35a0618dc0ac31f04ee546881159651"
    "4c0ae05b0f7dfcaf96013aab009e536ccc050185e02602ff898f37465ce8cac76394da"
    "1118dbc8881e2073c58d8a0ba2580875846bc6f8355c1c90e82a599030717f14e69e39"
    "543f36b1dae6050cf3850ac91c4309ea3fcc5b0537ad42652383417c7f9822b108b2a8"
    "d2df8b0acb291594bd4b997b50f860d198c6fcbe006a0877ed020312bf98eebf84c6ba"
    "7c71acf7295b4e026ffe1cc301eb5c1827bf7bac46017bb118";
constexpr char kSignAndPostTransactionRustRawTx[] =
    "0x050000800a27a726b4d0d6c25fe4220073e422000178a2a1098ffec49d43c9dd432e"
    "dc8004e625e6a23102a65b3eee9e8891aaf170000000006a4730440220762a1920cb9b"
    "5f2b02fa2fd7ae1313bab839aebdff90d4ca804aa40e7375545d02204a2dc210456bdb"
    "fc260674c1f8213f8e87cb54eb5a68e884e4e51490787e4bcd0121028754aaa5d91981"
    "98ecf5fd1849cbf38a92ed707e2f181bd354c73a4a87854c67ffffffff0220a1070000"
    "0000001976a91415af26f9b71022a01eade958cd05145f7ba5afe688ac786900000000"
    "00001976a914c7cb443e547988b992adc1b47427ce6c40f3ca9e88ac000000";
constexpr char kSignAndPostTransactionRustTxId[] =
    "1b4f83042d4d3c2c10f387cb6b9ec13b8ad8402d3961292925eb3fb66d1fe943";
constexpr char kUnshieldFundsRustRawTx[] =
    "0x0600008098b684d85b16a5376f97340083973400000110270000000000001976a914"
    "d7d70569db3474c588f952a198562a7c24affeaf88ac000003f1c2cfd07cfc959124f8"
    "56b560adf15ca7d2be2a4e5337d64a57e9e7d1d8d50491a6a8efd7d2521c718e26f23c"
    "73a1ea601d704be18d49295bc4decb51e4093dbcdadef68f34a22fe95eccafecdc553f"
    "e8d33db601e90f792796a51e487edd2d9904a5c1ee0ae120b46449ca2baf3864720e3c"
    "b33aa27b5652dbe4948bf0920efa785400c04e6c2da16dfd4d1ff7e83475eda02f96d3"
    "835e9d46ebf3623b49950bbb687e925d86a24448c55538376d5ae9a82842e80ab96105"
    "54a6c12ef67abbe928da9723ff34b8b84a9e94496927d630e82d82f4df15ce0cd02cdb"
    "a4ec7147ba2d61c9eb93d3af349ca3d6d7f30597ef072b77b1691d10fd639883073edd"
    "3f633c5674854b0cba946e91b127f75cf0ceb60e70474e14deb6805fbbed70c1e839c4"
    "e2fbb53fa648cf0b2a3501487c1dfa99c0d16d304a11329dba157ec326ed0aaad526d8"
    "7466ee72d94466d96b76927081289d24ad9ff94ce0f7ea52f6cf955a441277a4ea7051"
    "c9b932a20bae86e9a318468df20d9ee5c277d44b40c17e60100a57db85c0fcf9929c20"
    "19a0f9d12b78882398809b7db7d6f3bb4da544f17e79434db92e2b67e891ac0c09d437"
    "5b3a548ffcc3f8ea40dba04474feb4e1d87152aa5f6b0a86784cb04a5c1efb806144e9"
    "bc84cb10fb5070ddd1a6789c2f0f822ddff6bd82314d39b14f62c3302ce7fd266ae8f7"
    "67ab85225144dd9bec45ce6698b3dd4b4f7c739b1ca206c30eb559b22a7a496465db23"
    "a24cc29b01b9daef0da8a8f632b03f2d7461abb4e271b0cd1b2a92c8a29945592a031f"
    "081c5c091f7d98f704f89171490680f111c7d4bb73bc50e7d3ee199f31e78dc4551aff"
    "0dbada059f76d153e86d599c2583601f3724c77d1574b0aa4993adedc2b952d242d30d"
    "b1d7d598eeae0cef3ef8c41f8949413da8ca47bfdf109522c8656ddaf1d3faf26602cd"
    "5321a22ac4d28d7ac48f57f544b59e04eda86509d5ce3126c522fdce9f9dc17204828b"
    "ffe32d6ace41c86cf3f87961a77c70d5ac4e2289c9cad8410b0641bcae58ca9fce3534"
    "91acf0c40efe76fe1ba115cd8b6617c1f6afd31afaffbbd1a6a4fa420ce8724948d094"
    "4c2cee8a630ec29b28a0dc6fdac68e43759d8cb2b46615ef4aeed2720c784e1c1c75c7"
    "d6bdc652cc9e715fd0d9614b570f9f720d5fff4896aeb26ddc2c1fe102dcfcb70c72a4"
    "332d2077e07a39f7c7d46bde478f7ace002be596b3ab2be9178dcc07636df0461d0ce4"
    "f05a3b8702e2a26b729cbc5df330ac1062cad53d52e02418e3d596a5ff549ac306418f"
    "9fa3888932653a966ab133a4e073898cb315f66afd667f5518540a2a6ff9f9b671b970"
    "cecb25114ad7c58621c474a4c5efdd0d768708cae1d92fc497de11000000000000df11"
    "000000000000e011000000000000e111000000000000e211000000000000e311000000"
    "000000e411000000000000e511000000000000e611000000000000e711000000000000"
    "e811000000000000e911000000000000ea11000000000000eb11000000000000ec1100"
    "0000000000ed11000000000000ee11000000000000ef11000000000000f01100000000"
    "0000f111000000000000f211000000000000f311000000000000f411000000000000f5"
    "11000000000000f611000000000000f711000000000000f811000000000000f9110000"
    "00000000fa11000000000000fb11000000000000fc11000000000000fd110000000000"
    "00fe11000000000000ff11000000000000001200000000000001120000000000000212"
    "0000000000000312000000000000041200000000000005120000000000000612000000"
    "0000000712000000000000081200000000000009120000000000000a12000000000000"
    "0b120000000000000c120000000000000d120000000000000e120000000000000f1200"
    "0000000000101200000000000011120000000000001212000000000000131200000000"
    "0000141200000000000015120000000000001612000000000000171200000000000018"
    "1200000000000019120000000000001a120000000000001b120000000000001c120000"
    "000000001d120000000000001e120000000000001f1200000000000020120000000000"
    "0021120000000000002212000000000000231200000000000024120000000000002512"
    "00000000000026120000bc0d2ed5c948d203b49dbc5a954313083b21cc6dc3371fc249"
    "f7cde3e6ec6eb89cbdaed36eb17f0e51e826d6b4e35566120e30af043d0d30486874b3"
    "810ed679d6a42feadd692f42b17495b32b2eada7c934140730279b07c8bf10641aa048"
    "4b0a6aff22e3c8bdfab8862595d04b8c9b8b57a7333dff465be377e93b5741494dfa40"
    "6951ab1398d74c20f8a45444a91a4139b73518fd0b7eb4cfb5947868b085dce596888d"
    "8103756aa3dcc0b896a2b88cafa38773b64322ca095b6ca53aba828ba256dca020db1f"
    "4e02b85ea0fa81004b969f91fe8039bb26f1b018d66685a8bbccda34eaa0a5fe900c1b"
    "6c375c0d10beeb4989c985cd8bb0fbd08c276625fd12e3d1602b63e71861bc079a92dd"
    "5c973abb8cdaa003847e88fb252b48347d3380743119659ea63c49979580385d922ee9"
    "560005e43d355cb9648825999db252c838eae48e911863974fd831a0f48f33b9df169d"
    "0def0aa9f68991a51d95c0d60ea87f681826f33473da3267af1d99775679b231653352"
    "bf5fde7f1f29c3209a77bcaae51b3f6a8b984598b6aa8e2de772d6961ce041306501e5"
    "7d4ce1324555f741dffb81d6204c107f2d8f29d30fd68c3572e0e4feb29deaa607e064"
    "35d887e669e619609f37c2c6a439ae2b43087d2de1712e08b66566f06bb122ba0a5f4c"
    "7c9eca83f4c97e119ec68c4967f3c7c682e7f3e861ad8da2554e3afb2805866829fa5f"
    "966dd7d328d1ba100927c9b6333aaf23e988d37434e88ec87ab735b8e2523f62b9e8c4"
    "1a7ce8d7598a6842893cdb28741cf1e1c0e30e086e49e19615eb35f469136e1e2b01dd"
    "ee1b17515580bbf27a0e20a7c357d37f46e70220487ff1eb9fc8f2533bcf4de1c883de"
    "5e1bbd499f546e067e665c7aa6b331afa0c7655d25d1cf07a94aefa7b35beb0f24c5eb"
    "eec4a5917687c97a799b050eeb4146d2aea4d795604cb770a58b38ea2e8fdbe36b64e0"
    "2ac7a8be813610234812ef37858345ac8c590f324beeec8000a9d69747adb390fea95f"
    "ac79006bb36b501db27955dd39c19f6856022a12b456b0ae8740d050a7196b7bdbd061"
    "1f6a1ead4bab4213c5e85b1aa39a457532c86a999dc9c302cdf3a97576a3373364adc3"
    "363aa6cdd66c07db726e9ce0fb9b42355524e8c1cf6162f9cada7afc4098df883d1d8a"
    "2eeba1be78005f4220ef4f2d21495b48e25f76d12de5b22ea077bd7770a20c505ea533"
    "4524cb2fde575842cfd0317a9c3c7cf5321b075c39877573b3b3413f0fdf5d6d406c51"
    "033075000000000000722a7a4378d3240dc294d2ec9a3347472820e070eaa62bcf21e3"
    "97a016c83b2dfd402579485296a5faef3cf3c0f11d708b944dee48cd4eec319e9f35d0"
    "36875c434424f98560d270378fd9767402f7cec8bb426a1fa4d60b83b26381384e5dd5"
    "44c6b7bacb76ae5142721edda2d38336540aafb37bdde29ba91f2eb0b6abe7348cc2bb"
    "7acba1380dfc3894886e6c66c618fcb66ed9d1020bb6f39d01196fb1a0363cb97ea4cc"
    "9e1d5d38f6becd4e756d6034563d5715a2d32a4c3af0ac5663025b68916a50aa1ff425"
    "3b283877f54731a7ba0c1eadd2d68be4f8a3a057ceb185a8851f975e5bcf857cf82e06"
    "65f7ed53b84db043db837b97117426492741c89f553e3bf91d1af018654e22da22e80d"
    "4ce9c58e132123f0d1948b4737d6bd07f358a09a46f44ba1b5e8dc2f4abbf5b3d804a9"
    "2485bf05e1c829e2230856014f6087749e128dc902fe2bc24c4bd3a29faf036251f3a4"
    "83374a89d6025c6b8a401fc5b828f4825e9f191beeb659dff3fd5343f1aa9bfd0fac47"
    "16ed2aab576af1d0453fb518290d4af7025abc5c8dcab41294eca9444ad742af0e27f7"
    "74f2bdf7d3e0f7a6e53235b0900534178876e2e5a822a9a0f26a2b50cf1739656a2ead"
    "c0dbfa5c85c40e4cef3caf4e3fa0fba39c875be0de403df3bb92a22c0ec2cbcdb835eb"
    "cdbfa8b2a7fca2fcf5e226498d5ca64cf5e660f334d20918a7f4de154dcf234d9fbbde"
    "7ffedee02b27b38fa34570c2c21114537ae9b805d2eae1691dc3a8066e438d2a5bf6e8"
    "2b510beb8c83fea441b91e540c734c228bd354570c816e0ef7d8992e1f35f95c423e09"
    "8eeed2edbc7f235f741b87ce0349305b8802ce7d22eb282e858a6d54a778f3c0b643ad"
    "fcc2588bfc3020b23d84e47e060d0a00619a4f82bfa3092ffd5f693283957a5ac4156b"
    "d933cee7beb145cbe7da5ddf6b46a10098d1258c291635591c77d03dac649a46d4e62e"
    "5b3ef5beff5b7c09294eb085111cd0a00e3d007adbd9ca25fc99b8616d857836b2f0e8"
    "02fac428659814beea9d603e9238c260c89501f5199d3b5607db3a5b2f2412a4c86de9"
    "bf656698365b6644262ee2ff6fdcd33c0a2566aa491c33a95edaee5b9a25fc72973efd"
    "e0c51a7f4704b420a86b41b0b1d6a50c6a4c28649e5c0d655c68863157af2e5582ab4a"
    "aab80f2672b1e97a25b8305360033ac14166703a03d6623fb0882b8e6dabc68e26d974"
    "30228c48c20f0dc4f7684ba7992db30ac2c441d600f717667d11be05fc8c7d5a9488ea"
    "c337fe563b04dbe1e575df4411f92f6f0d73af8f130209a70a4d40f0b193686f632c28"
    "3c84f400d58027b167d58694fa918804859c934674c5165d79bbb97584a98aa0714721"
    "df0c3363dd2ab2034012ca45e42728acc5143259b149710d7a1769c6fbe4a981dc6b56"
    "41f452ac3dcba8e29ff1ff51a5d881efe500d7ee33e557f72e1a7b274a3d0959c7d28f"
    "469c7a224431c021d5def5c324957e3a33b2879acbe04389f39ddd9deafe25251d9387"
    "e73f6f039acc5efbad220640e2ca0a0d66d67b0f32ae5d1e1944550c3e4e7455ed021a"
    "2748e8cb9983d247dfa6a3bba1e577e36d2ae4ea4b202a7c39159ea06eb2f57a38efdd"
    "5ef353c2f9358f53ab213579969937bc3401678a81b2389b806bb7ed3f2a5d9687dbbe"
    "2e0d4c046d060db70437d5951e34a1dbd87b8d079b54dcc3d4c3457ae42e1c7c8562bf"
    "dd0e1039ada5b835f5cd813728f72391042673f37a8dbeb5b38b6048f36aaa72a8c224"
    "d9caabd3a5fc65683ddc7790fbcd8962576278eea30328238fc423a1ea38642922a2e8"
    "29a6e0e2d9fbec0b81ad1586dca4796d36e23c9ec6e8a4c76904247da1aa9e242a10d3"
    "b17d68462a8371c105ed8122c644ba28be22c6e8d4f32122e887ccbd2315ccd27c34e0"
    "68bfaeac9b75dc464f86f8b0ff759e0a4c7ab71b2aac17562415f8ae0322eabdb1f8f8"
    "653097cf5ddb4c451604fc4bef79473578e84b313b0a2755fb039e246d9085950b1ae2"
    "1544853ba27973fe39b212c001b08fbbb47ca09af5652a8fc5d13ee08b485fd05ca7f1"
    "599ed83063d418a539fb066a3b0a7f64fbd48edc2b5163ed4af1b6b7d450b08bd1cebb"
    "375297fd8ebd39b58b683ee2a44abcf63f7305f5d0c8e0f7fcb40e9a5fb90dd138455a"
    "67f166cca1a8bcb36eb6a214934b8b418f41df351b78556ed8fe313fc31c26a0999386"
    "f6b4a329862a1d721f27a1c3def9154caf6b737f092f66a535ac38a5e89facd33a450f"
    "c7be62f5f2c7005b3b08f5bce4c735ef9222746f7b5d4b2c1d3fa7d94c8fc057878e5a"
    "226f640d089cbc39b3420d686f0e75408fb6c1e46c7008eabfbfeba4e2d52b421d40c9"
    "231af05680e20939f674e188f42828f064d74e97dad2f39d31df159ede26c42ee48573"
    "96914e1aa8356db6949ed9d5555b2196379c391cba86861e3b377375569cd9cfbd70ea"
    "13b1f4780f85ef2624e04fca568200c9fc80f51b9222052882a7bb2e9b3bc94e22b6ed"
    "41919bef0d9a1d050db71cac43040b0c171d384604153532c97799d2902edca419147e"
    "78812e8ba4a501843cee5ae2acfe08bef3be98e2a67b027a9cf522510c80588960d235"
    "418b265bb1a902e8a7def442bee0f839476e0ecd7dba626a959cbb8c7fc46395bf23c0"
    "8e928c5fdce74d9bf28c442a180346d1fed11470a4504a6626e9bf7cb8be59767d043e"
    "c9fc3617196a9c4bfad53f4b20fc3b02536f28078562434a58b52b1e252ce123d68cac"
    "8c34f79061d8d82cfc8591adbad9e6f417c8ae5ce09fc2879889ee46a155a846a1cbb6"
    "2fc289c8e93145c0f6f15b22f5d2291757da2d27930b1dbc09a04d13f185458632d850"
    "f259f4d80ccbcf8c9d3ffc1f89437fb03628b1d06f9d1bf804a0c22a56a1a3fc9f8932"
    "8b72acb9203083eeda47b8bbbb17267840bc0acae1da136c71fd14656869dd98726de2"
    "2128a13d55aa48f8a2760b1941c744baf733eb4dba222f13796b18c9523acef5b0cf72"
    "ee567eb73f917fd92a27246814341466ff654cf23ad4b937d8c8c95f96e02ee6fa9952"
    "3e7fd06c1e42dfa4878af882cfe41780df1d585490fdc07ffb107dcb96108a73a49384"
    "2a509c79c1040f84393857b4ae9697ae24432b7ea06ab2e5831a3db04606a524fd71fd"
    "e41e5996e05d33ee0044350eb27598cfbc9edca6ccd01f4c6e1fb23009c519263a10f3"
    "31219776562b8b8507d181b7707d9ee8533aa2b26de57ffbe0372fd4070535fa6238a5"
    "071a3a3a3a0c1dba5ea0229cec8486b7570922748a1eba7234147bbd794902c640dbde"
    "2131824c758589297eda0e1093116dbaa170f22afadf58cad5e95f4062f954950d9219"
    "9b3c77112d5be1a2b1e22dc7963196407768cc43b431f92c2bf1b0c42c136f0dffa19a"
    "25979d00f4a4689da5756567b134b33a485eec36e5fa8288d0f09f4da21d48d9a0fde1"
    "6f4a54797c22a95030dffde5fe82b7ad05a3c4fb1c150186ad2183fb10098ee77862f3"
    "fd7d098b7b97b4084c21ed3ff920b74d66f79d383a161300caa9abd16f2f4a0a6123e1"
    "7cecf3f0f34fa4e3bba0e13e6244529fe2dba5349f3c02d2e4a59fa923f374d607d299"
    "7326441d6f6d5157b3da32e0207875a51812a43e11cf30a503845ceec2d5ac94ad3133"
    "ab08d5df5f374e9060b960ae502294e0e1c5b58cd041c2b888a613ded6fadbc41d9d56"
    "fad9de8588e0af7807be297ca5b53bb0136762ae75c1f3fdd46c162443dde427825421"
    "e646532393221938ef8718b56041241d57840fb9dd7b5971199b4f5ddea3bf87cfc8ac"
    "266a64dd1477d5a8a54849c4b7c35fadb0177781dfa09c6a1878e0a736afe8679fb40b"
    "0524d56557859233a68858e261188d985332f521bb34c8e4fe4aa22d83e34dc6e505da"
    "a926e83ca0a7a291c4629646e57b3dca16cb883f61e088b93d47b75ce18319fb8b146f"
    "ef3053f9bb5ec7917f3080fb9095731501cce2689c91e9a3a10a5d190283063ddc2977"
    "bc50a0a63a899169dd4b704e92a623602c35a65353404e0c1cb29376a88d0a104866ad"
    "199dfab5972bb9cbe5a944e965472babc80c66813e20d95248f14398496a692ed8d2eb"
    "069fe1c105a5fd5e62999ce6bc83b2e1228919f983582b9ff031535d64defc95fe4c34"
    "4c2eb3e7e4dd8fd1b85ed1ea5486453f4a8872bd9720680ea519b602a4b3b6cc846099"
    "8a68b4b09eb3d9457367de5032575e338b014ab2eedfa2591bc5e0e20456c33dea2c5f"
    "ad5f589be0909b8703265839f50a2a49a91560f05d29d66ac8604666262784f1f99be5"
    "2a32fd733b64330fec0ae46468958a1a2e609660b7506a74091f3b561f9adf62851052"
    "700b38386ef38da0a86b05acc88ecc5a114a583ba5dda69f5ea49ace6bd1d39aba5976"
    "384a8b8e46c7b87cd3e705de1f1fe67cb4964245dc7b462d0f5ebfc26ed496382dfd51"
    "dfabd0eb47f62d90449fc9eac3d33ce7d2371f970873369ce1d27d3feb3b3e8e490329"
    "7ba34187ae83bed56c38b26af10e93b43025911ba2e3378b9109251760137644730d98"
    "67d19c250f8837428034c933fca7834ac9ec232176a8f53d6f608d758141d151e7fe3a"
    "4d450202b0f483cd35360d91c1aa273152ba3d3325af4710afe94b30e9ec04192f2e26"
    "629120ec186feaaec4eb004f38a5c8218a25f0bfd2a03c1d4e8ae35a94111aa5ebc148"
    "5b9eee03c1e13794258973749b9121a0fcab19f84413ca67d360412fe9c5bc5f82cbbb"
    "d0d99411965008bb0201a325d805d941b18198a2d27cb349e22418e5f89567a0214735"
    "9092ddafe9c03fbb2533d6bba577a87949c7a57e1f8706cc7e3973b2affef98d31451f"
    "4b01e75b1316984e9f84c32cdf862d855a1e0dd47cab8614f55631fbde31dec4f553ae"
    "1f740d0faa1cb0234eb554e6c1bf8f8da904c2df0859c4553efb325debcff401a70932"
    "cf48fac3781fe5d73d8b1818e919e915651b59454ef28bc54ae5a539053d763b3b6e5d"
    "e668c8e9635ae8002add80ecd01e70ee67bb5fe74e94cdb0b806509135d3b099b61583"
    "6c4ff3fca4db577a57e364c345d28a6f2e210710896877be1411888e989ceebe2fca86"
    "21592335cd5f1aa87b96ea87ee3096c8f393a5327f3626fd169ee75f0065be45141a83"
    "739efb99408b4d702c540b329a00cf4591de5d1a50c6f4e3a6df23fc500348a1eab31e"
    "f28cfd2c9fd4f6bf6d0cb731c1ca7c13240baa1cce8d3ea141a79794943bb3af947652"
    "b3dd99c63fa782d5e2d08dbea420827df2596dbb2f0dda9a9bb5e6d59c672ad6d2c19a"
    "33ad8e8d94ed8fdc1c73074cfa45e2c655b3a2e281f9305cf5319f2d734e6386be73d1"
    "c87f36bec1bda32e91a33e447eb9c1fe65ffe7dbcb0ec878bed99e25fee47f9861e674"
    "56511083187375acb379b43caeddbb5e8ce5476b62882bc847c2c24d36e3a9014c9adb"
    "be0fc0aa8a0a080700b59f0442f350126172bfcb701cf237a413946ef5ebe72b0f0cac"
    "3f5473ad32487ea554a8d6d2a396c095c740fe632ccfd1816e945ba482981c7f8dcde7"
    "a4c3a5ff65f914c82fb27cb78982f4664f32c8dc4a9272c93092f41cc954b75e018060"
    "4f061a73c4ee599a2066c0c6a40dbbc30a52fee21daba5360048ad2e4cc1670e27387d"
    "4436448e066817a54c1e179aeee684fd14dd2739b90fc2cdef8ae44a6ab283fff72b7a"
    "ca4a18f3ff0b595c2d90eaea56646b96642917170f3c0c069d5dd03c3b5225f09074a0"
    "67eb802f608ca329dfa2da2d1e03a31497a8778238d935e57d5c0cbb8d58b7bccfc925"
    "cbab9f19952011a35b22687d09dbe68cc7993c9bee8686f2816f4f1995a7896389fad5"
    "a4c5d044b6e0e995c113020914e29f19d4dce6eb140bd01bb93923bbc62e637119b82c"
    "99420fe51607079a4585b4fe10e85f4f9e313d2b2b711fceead5cee52d8ddaff489825"
    "a64ee304034533350b6e86fb4157efd9e40b7a9d65f6751b28817b4ed234cf4da1fba2"
    "1c00a7e598107f777a933050f7c5d30994f9b7b03effa035eeb530de497d6f2f28cb09"
    "18fb378a5226b7deeb654d6f634544563efcb844b118f5a840a9d53a790dcf4421ffbe"
    "ec8bd7f2c35bbeb19080b481454a36b87fb8fd359410e91d755422cc2092673c6a2fb6"
    "f6afbc28d7b8688c9b1187a84c30fad38e9b9451f28cfb074e9acf9d89c4fdce7d93b6"
    "2edea560af80af0cd4b0f670bae48be1b4cd62cc1d71e3aab522b45f1bc3935758a59a"
    "7bb17f990dec8f9d024dd4c3bc81a8171a188fafc9b059f0ecd0096bc2ca72485129fb"
    "086118dab30a02dd3513ba30ff9c1cf73d20c344313f5850197f5bc7f6f8af8321d66a"
    "11a8113df8fbc1034d099102b04bcfc97a5364dd457193eb27526216af33475df22d8a"
    "42f18ad86a89e1601f17da6070702b272aeb2ec31b1ccc123adb96b30162b8736aa3d4"
    "3f27a705313c3bf3e570d6ab54ba7bfd18b2d938a0c280c0b026f3c0b9f0cefa8a1244"
    "2a172eea488474ffaf790b7f4301c2b966b22969114428363a941001e7672826729826"
    "9ff99b598209330151db1375273f812c5421688e189da35988c67df39b7ff714127963"
    "4ab1f9cd87671e88849ab7298a58c47748962ec1b6992d9c4184e40d0af93775dfc640"
    "e71e2937934f6fec89ff255ec68958092e6fa8fea7d6dfb1f93c3d097c600753e98ac7"
    "5352670570526c6ce95fcac95658ee20247aed370823076c8e9c6ba5ee8a4ed9f1d872"
    "c1bd38ce333b6dc5466f3affd0a93cb23d3278188956df47d08b42e5a1599ac6ed86e2"
    "634044a692b9b5839c003d4dedab8d7f163f21ffcfd1f359bafa8fed8bda29582ed5a2"
    "06daf47a2438b994a1520d2487020364886ccbffb2ad0078a7c3c0fe9886a0f8f36424"
    "8f4f6f1699691f19efd608741469fb14159d7bbcceff74aee50403adc6dc6d80966fbe"
    "fc264d2c65ae0202bb7657d4c61cc5b157af700970d014d4b20b3abb77c49d1a968736"
    "82262b6633a044850631503df80686adf3cafd364580d0d98c74ebcab804b81e90b661"
    "352dc261c4f3cb18fef789f455cb7ba2d77b8f97f8fca91da02cd608daf3f2418e3d76"
    "7744b0f702003fc30d486bb5e6d53b6dc5fba4802e19e0aef86ce6a2fac21d0e2cd092"
    "545f39769c8f5b3ba9162e6b8bf6ed749ca8c34e6159b36e617fd823663ce2436050f1"
    "ae508157f0405e6100e90db897778930d4f5e155851152d52c0f8f2b136a6218b96adb"
    "415742fe87c66473b54ada4059e2ccb344928109a12ff90c50f9ac96d2dc06240bd796"
    "1733f047e27efd56b07020a1459d2491953e2e59b7cd6e042012a6601b958bd9002b67"
    "6756e0209df792559eb18eb1df5e5c15735bd4d40d747eb2d078cac107844db6ba8cf2"
    "23bebcbfb558f63b9c725fbc00cdcdf4a6af262f0a1a263c5646414f5c19eba6a872b4"
    "d52ab641fd56285d6d186341bd445169057fafcfc377ec50a8771193cf5ca1fff88d04"
    "d2b45b2de4270b120252dac7c54a70e06d8742db01315b1f7806e0d3c126a35bb8dc7c"
    "5346dd17ceda1652575a3f9591a89639f7470db0652762589096fe06c8f8757b4f4ca7"
    "316a346b453fcfc9a1070f84e280c6b50f59e0a15207189fdce140164060313a26e408"
    "81bdeb374dc9d03050799711eee3b743aed5244a4b03d17b9747fa7ad723cb8c8faf74"
    "0583cb5b198f58e609de849c95966e838fca937749917ecdbef809e16b0bf15ea84c61"
    "f306871574ab391dc8c52273086f8b990ecb2683c1fd883dac06f63dc023550e0e708f"
    "abf2823a2599437684ba3f8440ce133d4a023f6736b95904f1fd5b1834c51a36a137e6"
    "a8331564f416ce7c8e7f7bbbe0eec247fb13605a96cfc6ba0c7bce917c34d3e6cd9769"
    "0fbacd3dcf24979539bd1ea1007b05dcc692a25c491ca067935879550b9635378eee30"
    "6a48d470852e6bb4cef3921abd7f154dacaf664d43c10639df544ed1add62d1254f402"
    "25df0991246f621d1daaa3c434a52d75fdc26f46a92a2ffa5fdc6e20af65547bbc756d"
    "9447d7526110488ee81fc3a3dc300b2bd52cbf2878d9997d947398c3ea924f1b165b19"
    "f12437296ef3e2db16bc48a8f705450f7638d29cade51c1204a102a6240ec15abdc408"
    "a362b5d5ca9f0e6f352dae3700c278798e380f2dd3c2346bec4287a5eff94d1be78cf3"
    "eae7ba682bc8d903ba4fb6796beeeadc609d1539db58798687ee1a61243da3c2c6fa16"
    "19732c35dd4589103a33cd81ca3a349da8c356e00139fa6119146a677173641edf19fb"
    "179244557bd1b1a0930aa1d46d9dcaa775f26838a1c72fdf2af1a42f8ee9e88d022c5c"
    "49df5d3bcf3ff1c70d501ddc86952c1c3d2a8e26127e7ba43d885babff4d33f681b261"
    "0f360b17f14c2142385f68057180a01226c49e699270fdd6cfa380dee770cd627a4d13"
    "d8162cb658ad43262d9e6838a3345e1950bc65623e178242394f95d38399d58d09ebee"
    "077c0e9aec6d4a5b88cf3a4405221ad8499fdf961da01acba5b822c984416d5fcee35f"
    "c510220f8bab3b1ae3a530b42afc60dd95b7b9e604c4288270e41498939ed47a017bdf"
    "5f3b495409a9f508783e947bd136357f177452a5276479a016f8390f91acbb3e87270f"
    "4421ba6cf63d12db87f97265c738747f090089d6ad7dfb08d73263ce58d9fa6d1308d6"
    "2447e5269c848c37275d2b0e7eaeeb1a51a75a36e61eaa9827339cb4f41327dc6be9cf"
    "94803cd892ab9f01b06072e604d500063915c2397128c88b66fc9b20c6137f5ac9fab8"
    "5666bb36d14aadf5e5ebcc6afc98f9daea50c3f5fe8a775908462a0dbced556657ff40"
    "c715c67702a910ad6d623fffc36508ef6cf88d54c616d4110132369351eec6db986274"
    "25665390d04c1f5f794ae6e10e3ee7cb24180dd8cbebb09bd7af94e611158f41496d88"
    "7ec05dd3908c48254eab1d672b7a2a21debe82ac5566d95146e79c1e21179ac5c47d93"
    "f87ed641770c1f5304160f8c07235c9b5560e3c3fef235d1f97eb298e865c0ceda54b6"
    "df18449c21673d4f9a3e1d7b501ff0ece19d36e622b45a2f56c476c2401f72006efab8"
    "5714eb3e063326fd545d7c9b3e1326760a504cad230413377d0904aeb30e874fc29d9c"
    "007b021c71ce24ecb7af20e3de45b9090b1b69b3b11ce69926e6fc64ddf228aaac7ae8"
    "30ea06d1715dd418c0983f6d215aa64ffd681f09e498a81a5725aa97bc772370280f49"
    "2ad4b3acb40d2d0af45e4f2733eab32a10250c40ee2aad766fd4b07e9609c883dc2eba"
    "8cedc0ef0139498f868d5bc35d98e5663a3f68e2f515b05b4a461843f924eccd8270ff"
    "c98255b750a7add6ea0de722097e509a3b56eb3a5fecdf31a5482420654f8b2ca8c0cf"
    "8c77a27c12afc12f2be9c082d628e84010946221172c3853d5c492c16ac9a65dfe6087"
    "a7124cfc9a495f995e572b3effbecb851809cd070d1f6359f697ab1fc87045cfde6978"
    "2ddfb7a3fd3a0b6f05f8c22f02131b26810515ac9decdd89b7be76facf17932b432722"
    "669ac854c52fbb0b9b4edf34a12bc30cf7f4c9cf0056e8bd34e48478df1a656053acb3"
    "d02395c48a66fffc3547642fa23e5ac40f82120d83a648b04b1034fc95bfa43a084938"
    "2723a1ff88353e31e8a0afec540d33b10b30f04f1436581f7929c9c2b33c23acfa25be"
    "47b826b627b6731a3efb353a45ca0d0eb590bdcf46efcb5e2b90fb40110e5c801a2d06"
    "5e0f8a6b66d2718d345ec3f3ef1da395130d7ca8fcc3065309180befcccafa1a03551d"
    "d38ec06b3ccf7a2858bce23f0bdd2992168c162b107e34aa76eb01003057d2dfd4c489"
    "0f8f3e5384f64f9435beb22ac6622c1a4c9fd2f48cb060610d0853be07651d4da2efce"
    "12c35e39f244dd206ddb6e66d196a5dff516a15764e33d34885858f45680efce811ec2"
    "4c535d52772f24d8433846c0f76628496f42782c1281cccd27be4e694b88faa231a53e"
    "c86c0edc01065713e0e59b4ff6dbc163372fff31054a80da869d498033afdebe82b046"
    "68423bdd60bbb3234a40c254a7202a5647fb532ab305c6008c6dc75bbac6b47ff774b4"
    "d8cf5c46cc307da1487a1a17d6efb6675558eec0fbb65a6899c9187858c82510c78acf"
    "e947d5cd0533d41e0a714c0b9bfc8e95d744765e8384efdc88588b4297752be5470c52"
    "abee23b02eb78d9a9f4576605845e37877c73bba67d59a4f235473a8f27820220d2b26"
    "1822c7a1bfa8b29f17b89e11680619832e97ac59c0d7f8605cfbb3a6e6086b87b60458"
    "45c34cd2c2fbe6590ea3d0c14c8b80bac53abc8f0ca8ef3b85e83e0ccfa90bc30784b4"
    "f56506d38debcd2d96cb3c9b829f248613968b120bbb01ced587b43a9601e5414ad9b4"
    "a78568c5da6e834b3ab0b89716b2edd41020fa79434a8db70ca4292d71040f17f21e42"
    "77316811755583565d5129c667ce1a3756dde72f8b3416605d49590418f212a170bc79"
    "97f592e27132894198bdc2793758cfb6b63229327fd072fc730f64634f5cf818bf6d52"
    "192d90ff3769db8b04a9f8d1b5b8031c68fbfe2d2f4b0868915f1e9d2b610757846339"
    "d1e9438972291f5ed88a039f308b6d044474adde5fac404776b5452687fbd2b9608ebc"
    "8c0d5c820fd098afa723826f727c7b59245551cba6fda04dac648c1195a1af3fdb5403"
    "9cd65dabf5b834da458320b6c4e6083b2e5661964b477791abea8b97382c2c13720e03"
    "065a2318300072b58365bf18778cf282b35ca02ad4a2e5a7d7fec62bef79c6859e5b23"
    "210d6a3cd683ba8c56e8b688ef33f5489885ac41f5c3634c1652b82826655bbd3c05d7"
    "3b394e71038f27ff246d7db629fe57d814bc3fd3cfab8484c3d25d372001130caa276b"
    "8b37edf159dbcf5597c609757a79a2babbec7978349e4d534a3b185e43e8d64ab44277"
    "c3243d4f2d563d80bd582e72d011d07bf9ce48ca490d32016b62b477dfee70b75f1ee7"
    "594faffa451ff56e6dc6a8e5ef96c2bb7264fcc41a0a124985a28766ae2a7e8937ef33"
    "d9023de929d679d2bea4d080208fb6f98139e81973702178997d969bc6a1b0194d0df2"
    "409316c98719f265f475eecc202019f51c0687f531cb48f53f8d3d4e9241a837c53d11"
    "4f861c53b7d49e2d90c49a183b8e4e993e7ba910cb1cfc57e94bc794f4bc915f9ddf4c"
    "5f883113eaf1c47b0aec9094f59647f3390ee891e407030ff5691987d80e6444751ad4"
    "f6593c09592fdf85700761ec55d63142ba0e3fb98a7195b17328c26aae74f501e073ea"
    "f1a3257898678f5a4b71ea12fac584c26f411b50cbe1470988bfeeb2262ba8818af222"
    "7369710298e52f4cbf0c16bc77ea5cf3a1798ad3f4bded5a415f1458734d473d18a16a"
    "d7fec02c01f7132cbc8fb401c929a9c6d05d9a3382e4c42d9ade3e7708f0bf51f3ce64"
    "36dbfa4cada48c96bcd8116acabfdfbcb6659bfb63cc51ea2511c88a0c721ab96cf7c7"
    "002750052aea2e10c00a90c075d32b99886123d57ed336b7ac3e582823af3c4e250151"
    "b16dfbcf8466cf04767bbca53a99b493bd1de22ac5955916e4021c09a220b4f9215a20"
    "1257036c25cfc79e10ca6aa415475aa221527518241ddd9013f38664bceec991ce024e"
    "ce58ebbc5a798a506464f7d99109747c8c429ff0433ce59c7b7557f668f9ddbc733b83"
    "48da53d8a723d1fcee9829b22dfdd3d2e0eac17a00d23a494180bc30bca8fa902c7f50"
    "5c41b76a0a21221e50eb71907250cbd2c6e2f038baea29806a70230c5599136335f070"
    "00aee8111d4298bc4409bc27606b08e9bf88c63db3485254a1240976e571f042efec59"
    "051140d8e2852f36a9bcd4677f7901a1337bd3740bdc649fedad34bcf8ed6a734f1202"
    "292e6d416e1c2a44f65f0ed33f3aeb4e62bc818fb6dbcf059898673b6b130dfa639cdf"
    "6a29162720e5af635828517f64f4756681e222eda5221d7ea4f46c30fcec1880d7146d"
    "d41ecd225e7765976ec47b086ddf19fe2be17652d0762852294ef7b6266aa8b2573bb8"
    "ff42ff9001fae8b6dd2034727341730c92abb9ea260ded1d3905d63706b6b5c5862994"
    "9dfeeb018091559093d6d37c48f37ad17afb073c750045ed1a1abd8ce24d2456265dab"
    "43297192363efe015d5c00f8dd10990b90509c93070b78f62e105c74f5be083c9fd749"
    "7b795f3d81b523efeded4dba176bfe51ca643aa4e8c1a482b395c8e0510aa954003ccc"
    "2baf12575276429cef2eaa27e9d3c103e4863fc44a71501551cc3a0adb62e69397ce4b"
    "0b546285e81d33962745e9e2542a5f8b4ecab287e909ab907c5aa4064db1ddc45757de"
    "876b2d046d870f8f1039c0f6a76894c2e99f8e0ab28ac76e481b4f0508deab513f5c1b"
    "10f4686199d819578cd7cc965666ec4515a78c931f9658a407f602ff9279aa540ca2ac"
    "e409457ce008150eefc8166b832a7578fe56562cefc4ae107d41117b4d25bd9c370ceb"
    "dcf05fa3a5f685fd9cc1ebeab5c26773d08562f521c2c984ade916897fd72d3f729584"
    "2b354ff05a8074432e0e42e2513dce8c436f9eb0f5b1e797e5b9c78d4a43af90cdeef6"
    "cb3c9c9f38bf93805b7f9873d96f1a83ee73430c30a785557ec0fad6040fe7214853a9"
    "f804007b2e8c2118a779fe0254a7b5220e80d890d9bb8f0e787ad9aa8bd02a36e27806"
    "71fc41b9608513578296f3e4c48211d18cebbd09b0cec2b74ba7daed08d1f7792a1acd"
    "57fc9d10feb46be7fea6b216c7d1586223414f031141aff0e00addd32dc2e5d419fc43"
    "e50566e765ed2fc8a6f2fed8776d541822aa59141a20edcb57232c8abebbc159ec35d7"
    "8beae3724c0daca145ce53c013277c6879be6fa032cd6b162ea95bb0de2b879cd67dde"
    "828c07e97c2d77899148e0f2cc005b568e8ff22f59fd53488d974449aa4c572a0b6b23"
    "b61d973559b0cc088f4555ad99c21083580f629be11a16e9a24ebbaa3dd86928e57c25"
    "6e14982821dd2e19e01172151dece9fd3d347a439bed3653a712f913bc5779d57fce68"
    "e9a8036d7bdf4c0061f80adc01e83df5adfeeef8e5675048f83a028c27f2835ae1f230"
    "34f71c2201976acad17ea75641c1b4bcceb577ed18443c36a56ce90c2207d71b9ed4de"
    "78c507d8aec29de65e023156a88379ab62a05fa3638825e2d0d7107f50700c9c1c1f47"
    "b830cf429c72011faa4c38bbefa93217b58c192285cae368bcfbdbe4ff338bed5ee765"
    "1812b80589eb6713df8e3af3ea9ebc433b6144e6b9ab6086ee55d638bd1a232686b2e9"
    "98bd02dfc88a1a9a094520f97458d97f74ac9ed222ddb715076424183152a9c3e08470"
    "022eb2fbcec276016b0171f58a5173850820bd7848b160901a832a4adb975194b95eb4"
    "015fffa48e5161e4dee8696589cc49b849c5f4f982d65d0c007cca56d385cbe3ba9c9b"
    "f596bdf04f2bc261bece5ca35d0b7010baad38abd6fe662bd4b58172a83618b9a60280"
    "8a71c663bc40ecb783b456a96c47510c7867cdc87f3adc23f820e01d012d8db31d1cd5"
    "144798faf3cb84c96b89386aaeccd5bfb154e2ab38a18e42f76321328ebb69aa512c20"
    "dc63a55887d0b5e4a3999b901d29b543eb4cbccd3c1b764a2b712c53d4efe771dab923"
    "8802f54a3f40b8208b13a3e4966a0509c9fe171705b3c4c0b097d22411c71cb7bb5598"
    "4a4ad35e7ca456be941f6b03fae672b96fcc027c2695ebe1c0fa34b6595158e6ab3059"
    "15d250d8d3272326ec4dc0579171c7860956b1ec9f897e10b6fdf027dd404fec2783d8"
    "d4f699fef99bcaa53bc3e3ac033d8cca840931dfb2592346b22a1f5fb8a43c053ba7f0"
    "0e91055cd6bb4bdcd5a1edeb840c9271eeae7b3b94105e62490988017e3c4c6c142e65"
    "a01189b08b2226ccbda35e22db48a92bb8080575e30230fc0667500e4adc489e3bd9ba"
    "0e7fc3245970e10200af9fcf3ac28a240475f766447f3260e0c360f74975149242f4bc"
    "0200";

TEST_P(ZCashWalletServiceTxBuilderTest, SignAndPostTransaction) {
  {
    auto account =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    auto account_id = account->account_id.Clone();
    keyring_service_->UpdateNextUnusedAddressForZCashAccount(account_id, 2, 2);
  }

  ZCashTransaction zcash_transaction;
  zcash_transaction.init_v5_part();
  zcash_transaction.set_locktime(2286687);
  {
    ZCashTransaction::TxInput input;
    input.utxo_outpoint.txid = GetTxId(
        "70f1aa91889eee3e5ba60231a2e625e60480dc2e43ddc9439dc4fe8f09a1a278");
    input.utxo_outpoint.index = 0;

    input.utxo_address = "t1c61yifRMgyhMsBYsFDBa5aEQkgU65CGau";
    input.utxo_value = 537000;
    input.script_pub_key =
        ZCashAddressToScriptPubkey(input.utxo_address, false).value();

    zcash_transaction.transparent_part().inputs.push_back(std::move(input));
  }

  {
    ZCashTransaction::TxOutput output;
    output.address = "t1KrG29yWzoi7Bs2pvsgXozZYPvGG4D3sGi";
    output.amount = 500000;
    output.script_pubkey =
        ZCashAddressToScriptPubkey(output.address, false).value();

    zcash_transaction.transparent_part().outputs.push_back(std::move(output));
  }

  {
    ZCashTransaction::TxOutput output;
    output.address = "t1c61yifRMgyhMsBYsFDBa5aEQkgU65CGau";
    output.script_pubkey =
        ZCashAddressToScriptPubkey(output.address, false).value();
    output.amount = 35000;

    zcash_transaction.transparent_part().outputs.push_back(std::move(output));
  }

  if (UseRustTxBuilder()) {
    // The Rust builder enforces the ZIP 317 fee (10000 zat here).
    zcash_transaction.transparent_part().outputs[1].amount = 27000u;
    zcash_transaction.set_fee(10000u);
  } else {
    zcash_transaction.set_fee(2000u);
  }

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLatestBlockCallback callback) {
        EXPECT_EQ(chain_id, mojom::kZCashMainnet);
        zcash::mojom::BlockIDPtr response = zcash::mojom::BlockID::New();
        response->height = 2286687;
        std::move(callback).Run(std::move(response));
      });

  base::test::TestFuture<std::string, ZCashTransaction, std::string>
      sign_future;

  std::vector<uint8_t> captured_data;
  EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _))
      .WillOnce([&](const std::string& chain_id, base::span<const uint8_t> data,
                    ZCashRpc::SendTransactionCallback callback) {
        captured_data = std::vector<uint8_t>(data.begin(), data.end());
        zcash::mojom::SendResponsePtr response =
            zcash::mojom::SendResponse::New();
        response->error_code = 0;
        std::move(callback).Run(std::move(response));
      });

  zcash_wallet_service_->SignAndPostTransaction(
      account_id(), std::move(zcash_transaction), sign_future.GetCallback());
  if (UseRustTxBuilder()) {
    EXPECT_EQ(sign_future.Get<0>(), kSignAndPostTransactionRustTxId);
  } else {
    EXPECT_EQ(
        sign_future.Get<0>(),
        "3bc513afc84befb9774f667eb4e63266a7229ab1fdb43476dd7c3a33d16b3101");
  }
  EXPECT_EQ(sign_future.Get<2>(), "");
  ZCashTransaction signed_tx = sign_future.Get<1>();

  if (!UseRustTxBuilder()) {
    EXPECT_EQ(ToHex(signed_tx.transparent_part().inputs[0].script_sig),
              "0x47304402202fc68ead746e8e93bb661ac79e71e1d3d84fd0f2aac76a8cb"
              "4fa831a847787ff022028efe32152f282d7167c40d62b07aedad73a66c7"
              "a3548413f289e2aef3da96b30121028754aaa5d9198198ecf5fd1849cbf"
              "38a92ed707e2f181bd354c73a4a87854c67");
  }

  if (UseRustTxBuilder()) {
    EXPECT_EQ(ToHex(captured_data), kSignAndPostTransactionRustRawTx);
  } else {
    EXPECT_EQ(ToHex(captured_data),
              "0x050000800a27a726b4d0d6c25fe4220073e422000178a2a1098ffec49d43"
              "c9dd432edc8004e625e6a23102a65b3eee9e8891aaf170000000006a473044"
              "02202fc68ead746e8e93bb661ac79e71e1d3d84fd0f2aac76a8cb4fa831a84"
              "7787ff022028efe32152f282d7167c40d62b07aedad73a66c7a3548413f289"
              "e2aef3da96b30121028754aaa5d9198198ecf5fd1849cbf38a92ed707e2f18"
              "1bd354c73a4a87854c67ffffffff0220a10700000000001976a91415af26f9"
              "b71022a01eade958cd05145f7ba5afe688acb8880000000000001976a914c7"
              "cb443e547988b992adc1b47427ce6c40f3ca9e88ac000000");
  }

  orchard::TransparentPrevoutForTesting prevout;
  prevout.txid = GetTxId(
      "70f1aa91889eee3e5ba60231a2e625e60480dc2e43ddc9439dc4fe8f09a1a278");
  prevout.amount = 537000u;
  prevout.script_pubkey =
      ZCashAddressToScriptPubkey("t1c61yifRMgyhMsBYsFDBa5aEQkgU65CGau", false)
          .value();
  EXPECT_EQ(
      "", orchard::VerifyZCashTransactionForTesting(captured_data, {prevout}));
}

TEST_F(ZCashWalletServiceUnitTest, SignTransparentPartV5) {
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id = account->account_id.Clone();
  keyring_service_->UpdateNextUnusedAddressForZCashAccount(account_id, 2, 2);

  // This transaction is the transparent signing vector used by
  // SignAndPostTransaction above.
  ZCashTransaction tx;
  tx.init_v5_part();
  tx.set_consensus_brach_id(0xc2d6d0b4);
  tx.set_locktime(2286687);
  tx.set_expiry_height(2286707);

  ZCashTransaction::TxInput input;
  input.utxo_outpoint.txid = GetTxId(
      "70f1aa91889eee3e5ba60231a2e625e60480dc2e43ddc9439dc4fe8f09a1a278");
  input.utxo_outpoint.index = 0;
  input.utxo_address = "t1c61yifRMgyhMsBYsFDBa5aEQkgU65CGau";
  input.utxo_value = 537000;
  input.script_pub_key =
      ZCashAddressToScriptPubkey(input.utxo_address, false).value();
  tx.transparent_part().inputs.push_back(std::move(input));

  ZCashTransaction::TxOutput recipient;
  recipient.address = "t1KrG29yWzoi7Bs2pvsgXozZYPvGG4D3sGi";
  recipient.amount = 500000;
  recipient.script_pubkey =
      ZCashAddressToScriptPubkey(recipient.address, false).value();
  tx.transparent_part().outputs.push_back(std::move(recipient));

  ZCashTransaction::TxOutput change;
  change.address = "t1c61yifRMgyhMsBYsFDBa5aEQkgU65CGau";
  change.amount = 35000;
  change.script_pubkey =
      ZCashAddressToScriptPubkey(change.address, false).value();
  tx.transparent_part().outputs.push_back(std::move(change));

  ASSERT_TRUE(ZCashV5Serializer::SignTransparentPartV5(*keyring_service_,
                                                       account_id, tx));
  EXPECT_EQ(ToHex(tx.transparent_part().inputs[0].script_sig),
            "0x47304402202fc68ead746e8e93bb661ac79e71e1d3d84fd0f2aac76a8cb"
            "4fa831a847787ff022028efe32152f282d7167c40d62b07aedad73a66c7"
            "a3548413f289e2aef3da96b30121028754aaa5d9198198ecf5fd1849cbf"
            "38a92ed707e2f181bd354c73a4a87854c67");
}

TEST_F(ZCashWalletServiceUnitTest, AddressDiscovery) {
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLatestBlockCallback callback) {
        zcash::mojom::BlockIDPtr response = zcash::mojom::BlockID::New();
        response->height = 2286687;
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        EXPECT_EQ(2286687u, block_end);
        // Receiver addresses
        if (addr == "t1c61yifRMgyhMsBYsFDBa5aEQkgU65CGau") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1V7JBWXRYPA19nBLBFTm8669DhQgErMAnK") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1UCYMSUdkGXEyeKPqgwiDn8NwGv5JKmJoL") {
          std::move(callback).Run(false);
          return;
        }
        // Change addresses
        if (addr == "t1RDtGXzcfchmtrE8pGLorefgtspgcNZbrE") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1VUdyCuqWgeBPJvfhWvHLD5iDUfkdLrwWz") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1QJuws2nGqDNJEKsKniUPDNLbMw5R9ixGj") {
          std::move(callback).Run(false);
          return;
        }
      });

  {
    bool callback_called = false;
    auto discovery_callback = base::BindLambdaForTesting(
        [&](ZCashWalletService::RunDiscoveryResult result) {
          EXPECT_EQ((*result)[0]->address_string,
                    "t1UCYMSUdkGXEyeKPqgwiDn8NwGv5JKmJoL");
          EXPECT_EQ((*result)[1]->address_string,
                    "t1QJuws2nGqDNJEKsKniUPDNLbMw5R9ixGj");
          callback_called = true;
        });

    auto account =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    auto account_id = account->account_id.Clone();

    zcash_wallet_service_->RunDiscovery(std::move(account_id),
                                        std::move(discovery_callback));
    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  }

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        EXPECT_EQ(2286687u, block_end);
        // Receiver addresses
        if (addr == "t1UCYMSUdkGXEyeKPqgwiDn8NwGv5JKmJoL") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1JEfEPQDGruzd7Q42pdwHmR4sRHGLRF48m") {
          std::move(callback).Run(false);
          return;
        }
        // Change addresses
        if (addr == "t1QJuws2nGqDNJEKsKniUPDNLbMw5R9ixGj") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1gKxueg76TtvVmMQ6swDmvHxtmLTSQv6KP") {
          std::move(callback).Run(false);
          return;
        }
      });

  {
    bool callback_called = false;
    auto discovery_callback = base::BindLambdaForTesting(
        [&](ZCashWalletService::RunDiscoveryResult result) {
          EXPECT_EQ((*result)[0]->address_string,
                    "t1JEfEPQDGruzd7Q42pdwHmR4sRHGLRF48m");
          EXPECT_EQ((*result)[1]->address_string,
                    "t1gKxueg76TtvVmMQ6swDmvHxtmLTSQv6KP");
          callback_called = true;
        });

    auto account =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    auto account_id = account->account_id.Clone();

    zcash_wallet_service_->RunDiscovery(std::move(account_id),
                                        std::move(discovery_callback));
    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  }
}

TEST_F(ZCashWalletServiceUnitTest, AddressDiscovery_FromPrefs) {
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLatestBlockCallback callback) {
        zcash::mojom::BlockIDPtr response = zcash::mojom::BlockID::New();
        response->height = 2286687;
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        EXPECT_EQ(2286687u, block_end);
        // Receiver addresses
        if (addr == "t1UCYMSUdkGXEyeKPqgwiDn8NwGv5JKmJoL") {
          std::move(callback).Run(true);
          return;
        }
        if (addr == "t1JEfEPQDGruzd7Q42pdwHmR4sRHGLRF48m") {
          std::move(callback).Run(false);
          return;
        }
        // Change addresses
        if (addr == "t1RDtGXzcfchmtrE8pGLorefgtspgcNZbrE") {
          std::move(callback).Run(false);
          return;
        }
      });

  {
    auto account =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    auto account_id = account->account_id.Clone();
    keyring_service_->UpdateNextUnusedAddressForZCashAccount(account_id, 2,
                                                             std::nullopt);
  }

  {
    bool callback_called = false;
    auto discovery_callback = base::BindLambdaForTesting(
        [&](ZCashWalletService::RunDiscoveryResult result) {
          EXPECT_EQ((*result)[0]->address_string,
                    "t1JEfEPQDGruzd7Q42pdwHmR4sRHGLRF48m");
          EXPECT_EQ((*result)[1]->address_string,
                    "t1RDtGXzcfchmtrE8pGLorefgtspgcNZbrE");
          callback_called = true;
        });

    auto account =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    auto account_id = account->account_id.Clone();

    zcash_wallet_service_->RunDiscovery(std::move(account_id),
                                        std::move(discovery_callback));
    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  }
}

TEST_F(ZCashWalletServiceUnitTest, GetTransactionType_Mainnet) {
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();

  auto btc_account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kBitcoin84, 0);
  auto btc_account_id_1 = btc_account_1->account_id.Clone();

  // https://github.com/Electric-Coin-Company/zcash-android-wallet-sdk/blob/v2.0.6/sdk-incubator-lib/src/main/java/cash/z/ecc/android/sdk/fixture/WalletFixture.kt

  // Not a ZCash account.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kUnknown),
                              Eq(mojom::ZCashAddressError::kNotZCashAccount)));
    zcash_wallet_service_->GetTransactionType(
        btc_account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "t1JP7PHu72xHztsZiwH6cye4yvC9Prb3EvQ", callback.Get());
  }

  // Normal transparent address - mainnet.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kTransparentToTransparent),
                              Eq(mojom::ZCashAddressError::kNoError)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "t1JP7PHu72xHztsZiwH6cye4yvC9Prb3EvQ", callback.Get());
  }

  // Testnet address with mainnet account (network mismatch).
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(
        callback,
        Run(Eq(mojom::ZCashTxType::kUnknown),
            Eq(mojom::ZCashAddressError::kInvalidAddressNetworkMismatch)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "tmP3uLtGx5GPddkq8a6ddmXhqJJ3vy6tpTE", callback.Get());
  }

  // Wrong transparent address.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidTransparentAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent, "t1xxx",
        callback.Get());
  }

  // Malformed transparent address.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidTransparentAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "t1JP7PHu72xHztsZiwH6cye4yvC9Prb3Ev0", callback.Get());
  }

  // Eth address.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidTransparentAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "0xA4bE3C94e8c1B7D2F9e6Bf3E1D9A2cC45B6F9A12", callback.Get());
  }

  // Eth address, shielded pool.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidUnifiedAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        "0xA4bE3C94e8c1B7D2F9e6Bf3E1D9A2cC45B6F9A12", callback.Get());
  }

  // Unified address - mainnet.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kTransparentToTransparent),
                              Eq(mojom::ZCashAddressError::kNoError)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        // Address contains transparent part
        "u1lmy8anuylj33arxh3sx7ysq54tuw7zehsv6pdeeaqlrhkjhm3uvl9egqxqfd7hcsp3ms"
        "zp6jxxx0gsw0ldp5wyu95r4mfzlueh8h5xhrjqgz7xtxp3hvw45dn4gfrz5j54ryg6reyf"
        "0",
        callback.Get());
  }

  // Malformed unified address - mainnet.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::
                           kInvalidUnifiedAddressMissingTransparentPart)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "u1lmy8anuylj33arxh3sx7ysq54tuw7zehsv6pdeeaqlrhkjhm3uvl9egqxqfd7hcsp3ms"
        "zp6jxxx0gsw0ldp5wyu95r4mfzlueh8h5xhrjqgz7xtxp3hvw45dn4gfrz5j54ryg6reyf"
        "1",
        callback.Get());
  }

  // Malformed unified address - mainnet, shielded pool.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::
                           kInvalidUnifiedAddressMissingOrchardPart)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        "u1lmy8anuylj33arxh3sx7ysq54tuw7zehsv6pdeeaqlrhkjhm3uvl9egqxqfd7hcsp3ms"
        "zp6jxxx0gsw0ldp5wyu95r4mfzlueh8h5xhrjqgz7xtxp3hvw45dn4gfrz5j54ryg6reyf"
        "1",
        callback.Get());
  }

  // Sapling unified address - mainnet.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::
                           kInvalidUnifiedAddressMissingOrchardPart)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        "u187vrwl4ampyxd5m6aj38n4ndkmj8v6gs97hkt23aps3sn5k89a0gk2smluexgdprcrtm"
        "56ezc5c7tjwlrnnl79tjtrxmqd42c5mpyz7g",
        callback.Get());
  }

  // Sapling unified address - mainnet, shielded pool.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::
                           kInvalidUnifiedAddressMissingOrchardPart)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        "u187vrwl4ampyxd5m6aj38n4ndkmj8v6gs97hkt23aps3sn5k89a0gk2smluexgdprcrtm"
        "56ezc5c7tjwlrnnl79tjtrxmqd42c5mpyz7g",
        callback.Get());
  }

  // Testnet unified address with mainnet account (network mismatch).
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(
        callback,
        Run(Eq(mojom::ZCashTxType::kUnknown),
            Eq(mojom::ZCashAddressError::kInvalidAddressNetworkMismatch)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "utest1vergg5jkp4xy8sqfasw6s5zkdpnxvfxlxh35uuc3me7dp596y2r05t6dv9htwe3p"
        "f8ksrfr8ksca2lskzjanqtl8uqp5vln3zyy246ejtx86vqftp73j7jg9099jxafyjhfm6u"
        "956j3",
        callback.Get());
  }

  // Wrong unified address.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::
                           kInvalidUnifiedAddressMissingTransparentPart)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent, "u1xx",
        callback.Get());
  }

  // Shielded addresses disabled
  // Unified with transparent part.
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "false"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kTransparentToTransparent),
                              Eq(mojom::ZCashAddressError::kNoError)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "u19hwdcqxhkapje2p0744gq96parewuffyeg0kg3q3taq040zwqh2wxjwyxzs6l9dulzua"
        "p43ya7mq7q3mu2hjafzlwylvystjlc6n294emxww9xm8qn6tcldqkq4k9ccsqzmjeqk9yp"
        "kss572ut324nmxke666jm8lhkpt85gzq58d50rfnd7wufke8jjhc3lhswxrdr57ah42xck"
        "h2j",
        callback.Get());
  }

  // Empty address.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidTransparentAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent, "",
        callback.Get());
  }

  // Empty address, shielded pool.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidUnifiedAddress)));
    zcash_wallet_service_->GetTransactionType(account_id_1.Clone(),
                                              mojom::ZCashTokenType::kOrchard,
                                              "", callback.Get());
  }
}

TEST_F(ZCashWalletServiceUnitTest, GetTransactionType_Testnet) {
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashTestnet, 0);
  auto account_id_1 = account_1->account_id.Clone();

  // Normal transparent address - testnet.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kTransparentToTransparent),
                              Eq(mojom::ZCashAddressError::kNoError)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "tmP3uLtGx5GPddkq8a6ddmXhqJJ3vy6tpTE", callback.Get());
  }

  // Malformed transparent address - testnet.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidTransparentAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "tmP3uLtGx5GPddkq8a6ddmXhqJJ3vy6tpT0", callback.Get());
  }

  // Mainnet address with testnet account (network mismatch).
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(
        callback,
        Run(Eq(mojom::ZCashTxType::kUnknown),
            Eq(mojom::ZCashAddressError::kInvalidAddressNetworkMismatch)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "t1JP7PHu72xHztsZiwH6cye4yvC9Prb3EvQ", callback.Get());
  }

  // Wrong transparent address.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidTransparentAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent, "tmxxx",
        callback.Get());
  }

  // Eth address.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidTransparentAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "0xA4bE3C94e8c1B7D2F9e6Bf3E1D9A2cC45B6F9A12", callback.Get());
  }

  // Eth address, shielded pool.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidUnifiedAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        "0xA4bE3C94e8c1B7D2F9e6Bf3E1D9A2cC45B6F9A12", callback.Get());
  }

  // Unified address - testnet.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kTransparentToTransparent),
                              Eq(mojom::ZCashAddressError::kNoError)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "utest1vergg5jkp4xy8sqfasw6s5zkdpnxvfxlxh35uuc3me7dp596y2r05t6dv9htwe3p"
        "f8ksrfr8ksca2lskzjanqtl8uqp5vln3zyy246ejtx86vqftp73j7jg9099jxafyjhfm6u"
        "956j3",
        callback.Get());
  }

  // Malformed Unified address - testnet.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::
                           kInvalidUnifiedAddressMissingTransparentPart)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "utest1vergg5jkp4xy8sqfasw6s5zkdpnxvfxlxh35uuc3me7dp596y2r05t6dv9htwe3p"
        "f8ksrfr8ksca2lskzjanqtl8uqp5vln3zyy246ejtx86vqftp73j7jg9099jxafyjhfm6u"
        "956j0",
        callback.Get());
  }

  // Malformed Unified address - testnet, shielded pool.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::
                           kInvalidUnifiedAddressMissingOrchardPart)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        "utest1vergg5jkp4xy8sqfasw6s5zkdpnxvfxlxh35uuc3me7dp596y2r05t6dv9htwe3p"
        "f8ksrfr8ksca2lskzjanqtl8uqp5vln3zyy246ejtx86vqftp73j7jg9099jxafyjhfm6u"
        "956j0",
        callback.Get());
  }

  // Mainnet unified address with testnet account (network mismatch).
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(
        callback,
        Run(Eq(mojom::ZCashTxType::kUnknown),
            Eq(mojom::ZCashAddressError::kInvalidAddressNetworkMismatch)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "u1lmy8anuylj33arxh3sx7ysq54tuw7zehsv6pdeeaqlrhkjhm3uvl9egqxqfd7hcsp3ms"
        "zp6jxxx0gsw0ldp5wyu95r4mfzlueh8h5xhrjqgz7xtxp3hvw45dn4gfrz5j54ryg6reyf"
        "0",
        callback.Get());
  }

  // Wrong unified address.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::
                           kInvalidUnifiedAddressMissingTransparentPart)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent, "utest1xx",
        callback.Get());
  }

  // Empty address.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidTransparentAddress)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent, "",
        callback.Get());
  }

  // Empty address, shielded pool.
  {
    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidUnifiedAddress)));
    zcash_wallet_service_->GetTransactionType(account_id_1.Clone(),
                                              mojom::ZCashTokenType::kOrchard,
                                              "", callback.Get());
  }
}

TEST_F(ZCashWalletServiceUnitTest, AutoSync) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"}});

  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kGateJuniorMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLatestBlockCallback callback) {
        EXPECT_EQ(chain_id, mojom::kZCashMainnet);
        auto response =
            zcash::mojom::BlockID::New(100000u, std::vector<uint8_t>());
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault(  //
          [&](const std::string& chain_id, zcash::mojom::BlockIDPtr block_id,
              ZCashRpc::GetTreeStateCallback callback) {
            EXPECT_EQ(chain_id, mojom::kZCashMainnet);
            EXPECT_EQ(block_id->height, 100000u - kChainReorgBlockDelta);
            auto tree_state = zcash::mojom::TreeState::New(
                "main" /* network */,
                100000u - kChainReorgBlockDelta /* height */,
                "hexhexhex2" /* hash */, 123 /* time */, "" /* sapling tree */,
                "" /* orchard tree */, "" /* ironwood tree */);
            std::move(callback).Run(std::move(tree_state));
          });

  EXPECT_FALSE(auto_sync_managers().contains(account_id_1));
  {
    base::test::TestFuture<const std::optional<std::string>&>
        make_account_shielded_future;
    zcash_wallet_service_->MakeAccountShielded(
        account_id_1.Clone(), 0, make_account_shielded_future.GetCallback());
    EXPECT_EQ(std::nullopt, make_account_shielded_future.Take());
  }

  ASSERT_TRUE(auto_sync_managers().contains(account_id_1));

  // Observer notifications are delivered over mojo, so wait for the effect.
  keyring_service()->Lock();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !auto_sync_managers().contains(account_id_1); }));
  base::test::TestFuture<bool> unlock_future;
  keyring_service()->Unlock(kTestWalletPassword, unlock_future.GetCallback());
  ASSERT_TRUE(unlock_future.Get());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return auto_sync_managers().contains(account_id_1); }));
  EXPECT_TRUE(auto_sync_managers().find(account_id_1)->second->IsStarted());
}

TEST_F(ZCashWalletServiceUnitTest, ZCashAccountInfo) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"}});

  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kGateJuniorMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();
  {
    base::test::TestFuture<mojom::ZCashAccountInfoPtr> account_info_future;
    zcash_wallet_service_->GetZCashAccountInfo(
        account_id_1.Clone(), account_info_future.GetCallback());
    auto account_info = account_info_future.Take();
    ASSERT_TRUE(account_info);
    EXPECT_EQ(account_info->unified_address.value(),
              "u1gjrzpk0v0v2ae359cp296zapth9mw8xseyzhu44a4ftux3gn8gh9"
              "hmzazrz6f3yvjyglrchz68g0s2hwpjknw3eywxgp0tn3p5p3g94w4j"
              "dfked5as22p9y3ftkyt59eh7phch995yh");
    EXPECT_EQ(account_info->orchard_address.value(),
              "u1qtnwpp2gg5r745auv2r5cvc4v0q8sr8nd3xcg48ck92xul8t6tmv"
              "urkzksfln94mh2amfxjemwwtmvys4l40xlkxck5fpgqxzuqxs2jq");
    EXPECT_EQ(account_info->orchard_internal_address.value(),
              "u1dl9dtss80tsutx3xfje4vlndwhc2f2pernhhpxfsz9vw6nr0zz"
              "lkw9p2m22xjcn5588fp3tnta9uqhpk4nh06xumwvt8ff7w653g5pvk");
  }
}

TEST_F(ZCashWalletServiceUnitTest, ValidateShielding) {
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();

  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kShieldingIronwood),
                              Eq(mojom::ZCashAddressError::kNoError)));
    auto account_info = keyring_service_->GetZCashAccountInfo(account_id_1);
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        account_info->orchard_internal_address.value(), callback.Get());
  }

  {
    auto account_2 =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    auto account_id_2 = account_2->account_id.Clone();
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kShieldingIronwood),
                              Eq(mojom::ZCashAddressError::kNoError)));
    auto account_info = keyring_service_->GetZCashAccountInfo(account_id_2);
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        account_info->orchard_internal_address.value(), callback.Get());
  }
}

TEST_F(ZCashWalletServiceUnitTest, ValidateUnshielding) {
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();

  // Feature disabled.
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "false"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::kInvalidSenderType)));
    auto account_info = keyring_service_->GetZCashAccountInfo(account_id_1);
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        account_info->next_transparent_receive_address->address_string,
        callback.Get());
  }

  // Acc 1 -> acc 1.
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kUnshieldingOrchard),
                              Eq(mojom::ZCashAddressError::kNoError)));
    auto account_info = keyring_service_->GetZCashAccountInfo(account_id_1);
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        account_info->next_transparent_receive_address->address_string,
        callback.Get());
  }

  // Acc 2 -> acc 1.
  {
    auto account_2 =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    auto account_id_2 = account_2->account_id.Clone();
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kUnshieldingOrchard),
                              Eq(mojom::ZCashAddressError::kNoError)));
    auto account_info = keyring_service_->GetZCashAccountInfo(account_id_2);
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        account_info->next_transparent_receive_address->address_string,
        callback.Get());
  }

  // Acc 2 -> transparent addr.
  {
    auto account_2 =
        GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
    auto account_id_2 = account_2->account_id.Clone();
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kOrchardToTransparent),
                              Eq(mojom::ZCashAddressError::kNoError)));
    auto account_info = keyring_service_->GetZCashAccountInfo(account_id_2);
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        "t1WTZNzKCvU2GeM1ZWRyF7EvhMHhr7magiT", callback.Get());
  }
}

TEST_F(ZCashWalletServiceUnitTest, ValidateOrchardUnifiedAddress) {
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();

  // Shielded addresses disabled
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "false"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback,
                Run(Eq(mojom::ZCashTxType::kUnknown),
                    Eq(mojom::ZCashAddressError::
                           kInvalidUnifiedAddressMissingTransparentPart)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "u1ay3aawlldjrmxqnjf5medr5ma6p3acnet464ht8lmwplq5cd3"
        "ugytcmlf96rrmtgwldc75x94qn4n8pgen36y8tywlq6yjk7lkf3"
        "fa8wzjrav8z2xpxqnrnmjxh8tmz6jhfh425t7f3vy6p4pd3zmqa"
        "yq49efl2c4xydc0gszg660q9p",
        callback.Get());
  }

  // Shielded addresses enabled
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kTransparentToIronwood),
                              Eq(mojom::ZCashAddressError::kNoError)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kTransparent,
        "u1ay3aawlldjrmxqnjf5medr5ma6p3acnet464ht8lmwplq5cd3"
        "ugytcmlf96rrmtgwldc75x94qn4n8pgen36y8tywlq6yjk7lkf3"
        "fa8wzjrav8z2xpxqnrnmjxh8tmz6jhfh425t7f3vy6p4pd3zmqa"
        "yq49efl2c4xydc0gszg660q9p",
        callback.Get());
  }

  // Shielded addresses enabled
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}});

    base::MockCallback<ZCashWalletService::GetTransactionTypeCallback> callback;
    EXPECT_CALL(callback, Run(Eq(mojom::ZCashTxType::kOrchardToIronwood),
                              Eq(mojom::ZCashAddressError::kNoError)));
    zcash_wallet_service_->GetTransactionType(
        account_id_1.Clone(), mojom::ZCashTokenType::kOrchard,
        "u1ay3aawlldjrmxqnjf5medr5ma6p3acnet464ht8lmwplq5cd3"
        "ugytcmlf96rrmtgwldc75x94qn4n8pgen36y8tywlq6yjk7lkf3"
        "fa8wzjrav8z2xpxqnrnmjxh8tmz6jhfh425t7f3vy6p4pd3zmqa"
        "yq49efl2c4xydc0gszg660q9p",
        callback.Get());
  }
}

TEST_F(ZCashWalletServiceUnitTest, GetTransactionType_IronwoodEnabled) {
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();
  auto account_2 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 1);
  auto account_id_2 = account_2->account_id.Clone();

  static constexpr char kOrchardUnifiedAddress[] =
      "u1ay3aawlldjrmxqnjf5medr5ma6p3acnet464ht8lmwplq5cd3"
      "ugytcmlf96rrmtgwldc75x94qn4n8pgen36y8tywlq6yjk7lkf3"
      "fa8wzjrav8z2xpxqnrnmjxh8tmz6jhfh425t7f3vy6p4pd3zmqa"
      "yq49efl2c4xydc0gszg660q9p";
  static constexpr char kTransparentAddress[] =
      "t1WTZNzKCvU2GeM1ZWRyF7EvhMHhr7magiT";

  auto account_info = keyring_service_->GetZCashAccountInfo(account_id_1);
  auto account_2_info = keyring_service_->GetZCashAccountInfo(account_id_2);
  ASSERT_NE(account_info->orchard_internal_address,
            account_2_info->orchard_internal_address);

  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  auto get_tx_type = [&](mojom::ZCashTokenType from_token,
                         const std::string& addr) {
    base::test::TestFuture<mojom::ZCashTxType, mojom::ZCashAddressError> future;
    zcash_wallet_service_->GetTransactionType(account_id_1.Clone(), from_token,
                                              addr, future.GetCallback());
    return future.Take();
  };

  // t → orchard addr → kTransparentToIronwood
  auto [t, e] =
      get_tx_type(mojom::ZCashTokenType::kTransparent, kOrchardUnifiedAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kTransparentToIronwood);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // orchard → orchard addr → kOrchardToIronwood
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kOrchard, kOrchardUnifiedAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kOrchardToIronwood);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // ironwood → orchard addr → kIronwoodToIronwood
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kIronwood, kOrchardUnifiedAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kIronwoodToIronwood);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // t → orchard_internal → kShieldingIronwood
  std::tie(t, e) = get_tx_type(mojom::ZCashTokenType::kTransparent,
                               account_info->orchard_internal_address.value());
  EXPECT_EQ(t, mojom::ZCashTxType::kShieldingIronwood);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // orchard → orchard_internal → kMigratingIronwood
  std::tie(t, e) = get_tx_type(mojom::ZCashTokenType::kOrchard,
                               account_info->orchard_internal_address.value());
  EXPECT_EQ(t, mojom::ZCashTxType::kMigratingIronwood);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // ironwood → orchard_internal → kIronwoodToIronwood
  std::tie(t, e) = get_tx_type(mojom::ZCashTokenType::kIronwood,
                               account_info->orchard_internal_address.value());
  EXPECT_EQ(t, mojom::ZCashTxType::kIronwoodToIronwood);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // Another same-keyring account's internal address counts as a migration
  // target too, so orchard → that address is still kMigratingIronwood.
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kOrchard,
                  account_2_info->orchard_internal_address.value());
  EXPECT_EQ(t, mojom::ZCashTxType::kMigratingIronwood);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // t → another account's orchard_internal → kShieldingIronwood
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kTransparent,
                  account_2_info->orchard_internal_address.value());
  EXPECT_EQ(t, mojom::ZCashTxType::kShieldingIronwood);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // orchard → transparent → kOrchardToTransparent
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kOrchard, kTransparentAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kOrchardToTransparent);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // ironwood → transparent → kIronwoodToTransparent
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kIronwood, kTransparentAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kIronwoodToTransparent);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // t → transparent → kTransparentToTransparent
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kTransparent, kTransparentAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kTransparentToTransparent);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);
}

TEST_F(ZCashWalletServiceUnitTest, GetTransactionType_IronwoodDisabled) {
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();

  static constexpr char kOrchardUnifiedAddress[] =
      "u1ay3aawlldjrmxqnjf5medr5ma6p3acnet464ht8lmwplq5cd3"
      "ugytcmlf96rrmtgwldc75x94qn4n8pgen36y8tywlq6yjk7lkf3"
      "fa8wzjrav8z2xpxqnrnmjxh8tmz6jhfh425t7f3vy6p4pd3zmqa"
      "yq49efl2c4xydc0gszg660q9p";
  static constexpr char kTransparentAddress[] =
      "t1WTZNzKCvU2GeM1ZWRyF7EvhMHhr7magiT";

  auto account_info = keyring_service_->GetZCashAccountInfo(account_id_1);

  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "false"}});

  auto get_tx_type = [&](mojom::ZCashTokenType from_token,
                         const std::string& addr) {
    base::test::TestFuture<mojom::ZCashTxType, mojom::ZCashAddressError> future;
    zcash_wallet_service_->GetTransactionType(account_id_1.Clone(), from_token,
                                              addr, future.GetCallback());
    return future.Take();
  };

  auto expect_unknown = [&](mojom::ZCashTokenType from_token,
                            const std::string& address,
                            mojom::ZCashAddressError expected_error) {
    const auto [tx_type, error] = get_tx_type(from_token, address);
    EXPECT_EQ(tx_type, mojom::ZCashTxType::kUnknown);
    EXPECT_EQ(error, expected_error);
  };

  // t → orchard (t→o) is Ironwood shielding, so it is unavailable.
  expect_unknown(mojom::ZCashTokenType::kTransparent, kOrchardUnifiedAddress,
                 mojom::ZCashAddressError::kInvalidRecipientType);
  expect_unknown(mojom::ZCashTokenType::kTransparent,
                 account_info->orchard_internal_address.value(),
                 mojom::ZCashAddressError::kInvalidRecipientType);

  // orchard → orchard and Ironwood senders are unavailable.
  expect_unknown(mojom::ZCashTokenType::kOrchard, kOrchardUnifiedAddress,
                 mojom::ZCashAddressError::kInvalidRecipientType);
  expect_unknown(mojom::ZCashTokenType::kIronwood, kOrchardUnifiedAddress,
                 mojom::ZCashAddressError::kInvalidSenderType);
  expect_unknown(mojom::ZCashTokenType::kIronwood, kTransparentAddress,
                 mojom::ZCashAddressError::kInvalidSenderType);
  expect_unknown(mojom::ZCashTokenType::kIronwood,
                 account_info->next_transparent_receive_address->address_string,
                 mojom::ZCashAddressError::kInvalidSenderType);

  // orchard → transparent (o→t) still works without Ironwood.
  auto [t, e] =
      get_tx_type(mojom::ZCashTokenType::kOrchard, kTransparentAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kOrchardToTransparent);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  std::tie(t, e) = get_tx_type(
      mojom::ZCashTokenType::kOrchard,
      account_info->next_transparent_receive_address->address_string);
  EXPECT_EQ(t, mojom::ZCashTxType::kUnshieldingOrchard);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);

  // t → transparent → kTransparentToTransparent
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kTransparent, kTransparentAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kTransparentToTransparent);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);
}

TEST_F(ZCashWalletServiceUnitTest, GetTransactionType_ShieldedDisabled) {
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();

  static constexpr char kOrchardUnifiedAddress[] =
      "u1ay3aawlldjrmxqnjf5medr5ma6p3acnet464ht8lmwplq5cd3"
      "ugytcmlf96rrmtgwldc75x94qn4n8pgen36y8tywlq6yjk7lkf3"
      "fa8wzjrav8z2xpxqnrnmjxh8tmz6jhfh425t7f3vy6p4pd3zmqa"
      "yq49efl2c4xydc0gszg660q9p";
  static constexpr char kTransparentAddress[] =
      "t1WTZNzKCvU2GeM1ZWRyF7EvhMHhr7magiT";

  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"},
       {"zcash_ironwood_enabled", "true"}});

  auto get_tx_type = [&](mojom::ZCashTokenType from_token,
                         const std::string& addr) {
    base::test::TestFuture<mojom::ZCashTxType, mojom::ZCashAddressError> future;
    zcash_wallet_service_->GetTransactionType(account_id_1.Clone(), from_token,
                                              addr, future.GetCallback());
    return future.Take();
  };

  // orchard → orchard and orchard → transparent (o→t) are both rejected.
  auto [t, e] =
      get_tx_type(mojom::ZCashTokenType::kOrchard, kOrchardUnifiedAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kUnknown);
  EXPECT_EQ(e, mojom::ZCashAddressError::kInvalidSenderType);

  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kOrchard, kTransparentAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kUnknown);
  EXPECT_EQ(e, mojom::ZCashAddressError::kInvalidSenderType);

  // t → orchard (t→o) is treated as an invalid transparent recipient.
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kTransparent, kOrchardUnifiedAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kUnknown);
  EXPECT_EQ(
      e,
      mojom::ZCashAddressError::kInvalidUnifiedAddressMissingTransparentPart);

  // t → transparent → kTransparentToTransparent
  std::tie(t, e) =
      get_tx_type(mojom::ZCashTokenType::kTransparent, kTransparentAddress);
  EXPECT_EQ(t, mojom::ZCashTxType::kTransparentToTransparent);
  EXPECT_EQ(e, mojom::ZCashAddressError::kNoError);
}

TEST_F(ZCashWalletServiceUnitTest,
       IronwoodTransactions_DisabledWhenFeatureOff) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "false"}});

  auto account_info = keyring_service()->GetZCashAccountInfo(account_id());
  ASSERT_TRUE(account_info);
  ASSERT_TRUE(account_info->orchard_internal_address);

  static constexpr char kOrchardUnifiedAddress[] =
      "u1ay3aawlldjrmxqnjf5medr5ma6p3acnet464ht8lmwplq5cd3"
      "ugytcmlf96rrmtgwldc75x94qn4n8pgen36y8tywlq6yjk7lkf3"
      "fa8wzjrav8z2xpxqnrnmjxh8tmz6jhfh425t7f3vy6p4pd3zmqa"
      "yq49efl2c4xydc0gszg660q9p";
  static constexpr char kTransparentAddress[] =
      "t1WTZNzKCvU2GeM1ZWRyF7EvhMHhr7magiT";

  {
    base::test::TestFuture<base::expected<ZCashTransaction, std::string>>
        future;
    zcash_wallet_service_->CreateTransparentToIronwoodTransaction(
        account_id().Clone(), kOrchardUnifiedAddress, 10000, std::nullopt,
        future.GetCallback());
    EXPECT_FALSE(future.Take().has_value());
  }

  {
    base::test::TestFuture<base::expected<ZCashTransaction, std::string>>
        future;
    zcash_wallet_service_->CreateIronwoodToIronwoodTransaction(
        account_id().Clone(), kOrchardUnifiedAddress, 10000, std::nullopt,
        future.GetCallback());
    EXPECT_FALSE(future.Take().has_value());
  }

  {
    EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _)).Times(0);
    base::test::TestFuture<const std::optional<std::string>&,
                           const std::optional<std::string>&>
        future;
    zcash_wallet_service_->ShieldAllFunds(account_id().Clone(),
                                          future.GetCallback());
    const auto [tx_id, error] = future.Take();
    EXPECT_FALSE(tx_id.has_value());
    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(*error,
              l10n_util::GetStringUTF8(IDS_WALLET_METHOD_NOT_SUPPORTED_ERROR));
    testing::Mock::VerifyAndClearExpectations(&zcash_rpc());
  }

  {
    base::test::TestFuture<base::expected<ZCashTransaction, std::string>>
        future;
    zcash_wallet_service_->CreateOrchardToIronwoodTransaction(
        account_id().Clone(), kOrchardUnifiedAddress, 10000, std::nullopt,
        future.GetCallback());
    EXPECT_FALSE(future.Take().has_value());
  }

  {
    base::test::TestFuture<base::expected<ZCashTransaction, std::string>>
        future;
    zcash_wallet_service_->CreateIronwoodToTransparentTransaction(
        account_id().Clone(), kTransparentAddress, 10000, future.GetCallback());
    EXPECT_FALSE(future.Take().has_value());
  }
}

TEST_F(ZCashWalletServiceUnitTest, MakeAccountShielded) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"}});

  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kGateJuniorMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_2 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 1);

  auto account_id_1 = account_1->account_id.Clone();
  auto account_id_2 = account_2->account_id.Clone();

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLatestBlockCallback callback) {
        auto response =
            zcash::mojom::BlockID::New(100000u, std::vector<uint8_t>());
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault(  //
          [&](const std::string& chain_id, zcash::mojom::BlockIDPtr block_id,
              ZCashRpc::GetTreeStateCallback callback) {
            EXPECT_EQ(block_id->height, 100000u - kChainReorgBlockDelta);
            auto tree_state = zcash::mojom::TreeState::New(
                "main" /* network */,
                100000u - kChainReorgBlockDelta /* height */,
                "hexhexhex2" /* hash */, 123 /* time */, "" /* sapling tree */,
                "" /* orchard tree */, "" /* ironwood tree */);
            std::move(callback).Run(std::move(tree_state));
          });

  {
    base::test::TestFuture<const std::optional<std::string>&>
        make_account_shielded_future;
    zcash_wallet_service_->MakeAccountShielded(
        account_id_1.Clone(), 0, make_account_shielded_future.GetCallback());
    EXPECT_EQ(std::nullopt, make_account_shielded_future.Take());
  }

  {
    base::test::TestFuture<mojom::ZCashAccountInfoPtr> account_info_future;
    zcash_wallet_service_->GetZCashAccountInfo(
        account_id_1.Clone(), account_info_future.GetCallback());
    auto account_info = account_info_future.Take();
    ASSERT_TRUE(account_info);
    EXPECT_EQ(mojom::ZCashAccountShieldBirthday::New(
                  100000u - kChainReorgBlockDelta, "hexhexhex2"),
              account_info->account_shield_birthday);
    ASSERT_TRUE(auto_sync_managers().contains(account_id_1));
    EXPECT_TRUE(auto_sync_managers().find(account_id_1)->second->IsStarted());
  }

  {
    base::test::TestFuture<mojom::ZCashAccountInfoPtr> account_info_future;
    zcash_wallet_service_->GetZCashAccountInfo(
        account_id_2.Clone(), account_info_future.GetCallback());
    auto account_info = account_info_future.Take();
    ASSERT_TRUE(account_info);
    EXPECT_TRUE(account_info->account_shield_birthday.is_null());
    EXPECT_FALSE(auto_sync_managers().contains(account_id_2));
  }
}

TEST_F(ZCashWalletServiceUnitTest, ResetSyncStateWithAccountBirthday) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"}});

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "old_hash"));
  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  auto register_account_result = register_account_future.Take();
  ASSERT_TRUE(register_account_result.has_value());
  EXPECT_EQ(OrchardStorage::Result::kSuccess, register_account_result.value());
  // Prevent auto-sync manager startup in OnGetTreeStateForAccountBirthday.
  keyring_service()->Lock();

  EXPECT_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillOnce(  //
          [&](const std::string& chain_id, zcash::mojom::BlockIDPtr block_id,
              ZCashRpc::GetTreeStateCallback callback) {
            EXPECT_EQ(chain_id, mojom::kZCashMainnet);
            EXPECT_EQ(block_id->height, 100000u - kChainReorgBlockDelta);
            auto tree_state = zcash::mojom::TreeState::New(
                "main" /* network */,
                100000u - kChainReorgBlockDelta /* height */,
                "new_hash" /* hash */, 123 /* time */, "" /* sapling tree */,
                "" /* orchard tree */, "" /* ironwood tree */);
            std::move(callback).Run(std::move(tree_state));
          });

  base::test::TestFuture<const std::optional<std::string>&> reset_sync_future;
  zcash_wallet_service_->ResetSyncState(account_id_1.Clone(), 100000u,
                                        reset_sync_future.GetCallback());
  EXPECT_EQ(std::nullopt, reset_sync_future.Take());

  base::test::TestFuture<base::expected<
      std::optional<OrchardStorage::AccountMeta>, OrchardStorage::Error>>
      account_meta_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::GetAccountMeta)
      .WithArgs(account_id_1.Clone())
      .Then(account_meta_future.GetCallback());
  auto account_meta = account_meta_future.Take();
  ASSERT_TRUE(account_meta.has_value());
  ASSERT_TRUE(account_meta.value());
  EXPECT_EQ(100000u - kChainReorgBlockDelta,
            account_meta.value()->account_birthday);

  base::test::TestFuture<bool> unlock_future;
  keyring_service()->Unlock(kTestWalletPassword, unlock_future.GetCallback());
  ASSERT_TRUE(unlock_future.Get());
  base::ScopedClosureRunner lock_on_exit(
      base::BindLambdaForTesting([&]() { keyring_service()->Lock(); }));
  auto account_info = keyring_service()->GetZCashAccountInfo(account_id_1);
  ASSERT_TRUE(account_info);
  EXPECT_EQ(mojom::ZCashAccountShieldBirthday::New(
                100000u - kChainReorgBlockDelta, "new_hash"),
            account_info->account_shield_birthday);
}

TEST_F(ZCashWalletServiceUnitTest,
       ResetSyncStateToIronwoodActivation_NoOpBeforeActivation) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"}});

  auto account_id_1 = account_id();
  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  ASSERT_TRUE(register_account_future.Take().has_value());

  base::test::TestFuture<const std::optional<std::string>&> reset_sync_future;
  zcash_wallet_service_->ResetSyncStateToIronwoodActivation(
      account_id_1.Clone(), reset_sync_future.GetCallback());
  EXPECT_EQ(std::nullopt, reset_sync_future.Take());
  EXPECT_TRUE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));
}

TEST_F(ZCashWalletServiceUnitTest,
       ResetSyncStateToIronwoodActivation_RewindsWhenPastActivation) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  constexpr uint32_t kActivation = kIronwoodActivationHeightMainnet;
  constexpr uint32_t kRewindHeight = kActivation - 1;
  constexpr uint32_t kPastActivation = kActivation + 57u;
  constexpr char kRewindHash[] =
      "0xe99a69a926bd0d078d39445fdf237c08ddfd3f7a59f7dc266aef610000000000";
  constexpr char kRpcRewindHash[] =
      "000000000061ef6a26dcf7597a3ffddd087c23df5f44398d070dbd26a9699ae9";

  auto account_id_1 = account_id();
  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  ASSERT_TRUE(register_account_future.Take().has_value());

  {
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(0, kDefaultCommitmentSeed),
                         false, kRewindHeight));
    auto result = CreateResultForTesting(OrchardTreeState(),
                                         std::move(orchard_commitments),
                                         kRewindHeight, kRewindHash);
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  {
    OrchardTreeState tree_state;
    tree_state.block_height = kRewindHeight;
    tree_state.tree_size = 1;
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(1, kDefaultCommitmentSeed),
                         false, kPastActivation));
    auto result = CreateResultForTesting(std::move(tree_state),
                                         std::move(orchard_commitments),
                                         kPastActivation, "past_hash");
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  EXPECT_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillOnce([&](const std::string& chain_id,
                    zcash::mojom::BlockIDPtr block_id,
                    ZCashRpc::GetTreeStateCallback callback) {
        EXPECT_EQ(chain_id, mojom::kZCashMainnet);
        EXPECT_EQ(block_id->height, kRewindHeight);
        auto tree_state = zcash::mojom::TreeState::New(
            "main", kRewindHeight, kRpcRewindHash, 123, "", "", "");
        std::move(callback).Run(std::move(tree_state));
      });

  base::test::TestFuture<const std::optional<std::string>&> reset_sync_future;
  zcash_wallet_service_->ResetSyncStateToIronwoodActivation(
      account_id_1.Clone(), reset_sync_future.GetCallback());
  EXPECT_EQ(std::nullopt, reset_sync_future.Take());

  base::test::TestFuture<base::expected<
      std::optional<OrchardStorage::AccountMeta>, OrchardStorage::Error>>
      account_meta_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::GetAccountMeta)
      .WithArgs(account_id_1.Clone())
      .Then(account_meta_future.GetCallback());
  auto account_meta = account_meta_future.Take();
  ASSERT_TRUE(account_meta.has_value());
  ASSERT_TRUE(account_meta.value());
  EXPECT_EQ(kRewindHeight, account_meta.value()->latest_scanned_block_id);
  EXPECT_EQ(kRewindHash, account_meta.value()->latest_scanned_block_hash);
  EXPECT_EQ(100u, account_meta.value()->account_birthday);
  EXPECT_TRUE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));
}

TEST_F(ZCashWalletServiceUnitTest,
       StartShieldSync_IronwoodMigration_RewindsWhenNeeded) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  constexpr uint32_t kActivation = kIronwoodActivationHeightMainnet;
  constexpr uint32_t kRewindHeight = kActivation - 1;
  constexpr uint32_t kPastActivation = kActivation + 57u;
  constexpr char kRewindHash[] =
      "0xe99a69a926bd0d078d39445fdf237c08ddfd3f7a59f7dc266aef610000000000";
  constexpr char kRpcRewindHash[] =
      "000000000061ef6a26dcf7597a3ffddd087c23df5f44398d070dbd26a9699ae9";

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "hash"));
  EXPECT_FALSE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));

  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  ASSERT_TRUE(register_account_future.Take().has_value());

  {
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(0, kDefaultCommitmentSeed),
                         false, kRewindHeight));
    auto result = CreateResultForTesting(OrchardTreeState(),
                                         std::move(orchard_commitments),
                                         kRewindHeight, kRewindHash);
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  {
    OrchardTreeState tree_state;
    tree_state.block_height = kRewindHeight;
    tree_state.tree_size = 1;
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(1, kDefaultCommitmentSeed),
                         false, kPastActivation));
    auto result = CreateResultForTesting(std::move(tree_state),
                                         std::move(orchard_commitments),
                                         kPastActivation, "past_hash");
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  bool saw_rewind_tree_state = false;
  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        EXPECT_EQ(chain_id, mojom::kZCashMainnet);
        if (block_id->height == kRewindHeight) {
          saw_rewind_tree_state = true;
          auto tree_state = zcash::mojom::TreeState::New(
              "main", kRewindHeight, kRpcRewindHash, 123, "", "", "");
          std::move(callback).Run(std::move(tree_state));
          return;
        }
        auto tree_state = zcash::mojom::TreeState::New(
            "main", block_id->height, kRpcRewindHash, 123, "", "", "");
        std::move(callback).Run(std::move(tree_state));
      });
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault(
          [kPastActivation](const std::string& chain_id,
                            ZCashRpc::GetLatestBlockCallback callback) {
            std::move(callback).Run(zcash::mojom::BlockID::New(
                kPastActivation, std::vector<uint8_t>()));
          });

  base::test::TestFuture<const std::optional<std::string>&> sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         sync_future.GetCallback());
  EXPECT_EQ(std::nullopt, sync_future.Take());
  EXPECT_TRUE(saw_rewind_tree_state);

  base::test::TestFuture<base::expected<
      std::optional<OrchardStorage::AccountMeta>, OrchardStorage::Error>>
      account_meta_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::GetAccountMeta)
      .WithArgs(account_id_1.Clone())
      .Then(account_meta_future.GetCallback());
  auto account_meta = account_meta_future.Take();
  ASSERT_TRUE(account_meta.has_value());
  ASSERT_TRUE(account_meta.value());
  EXPECT_EQ(kRewindHeight, account_meta.value()->latest_scanned_block_id);
  EXPECT_TRUE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));
}

TEST_F(ZCashWalletServiceUnitTest,
       StartShieldSync_IronwoodMigration_SkipsWhenFlagSet) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  constexpr uint32_t kActivation = kIronwoodActivationHeightMainnet;
  constexpr uint32_t kPastActivation = kActivation + 57u;

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "hash"));
  ASSERT_TRUE(keyring_service()->SetZCashIronwoodSyncStateReset(
      account_id_1.Clone(), true));

  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  ASSERT_TRUE(register_account_future.Take().has_value());

  {
    OrchardTreeState tree_state;
    tree_state.block_height = kActivation;
    tree_state.tree_size = 1;
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(0, kDefaultCommitmentSeed),
                         false, kPastActivation));
    auto result = CreateResultForTesting(std::move(tree_state),
                                         std::move(orchard_commitments),
                                         kPastActivation, "past_hash");
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  bool saw_ironwood_rewind_tree_state = false;
  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        if (block_id->height == kIronwoodActivationHeightMainnet - 1) {
          saw_ironwood_rewind_tree_state = true;
        }
        auto tree_state = zcash::mojom::TreeState::New("main", block_id->height,
                                                       "00", 123, "", "", "");
        std::move(callback).Run(std::move(tree_state));
      });
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault(
          [kPastActivation](const std::string& chain_id,
                            ZCashRpc::GetLatestBlockCallback callback) {
            std::move(callback).Run(zcash::mojom::BlockID::New(
                kPastActivation, std::vector<uint8_t>()));
          });

  base::test::TestFuture<const std::optional<std::string>&> sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         sync_future.GetCallback());
  EXPECT_EQ(std::nullopt, sync_future.Take());
  EXPECT_FALSE(saw_ironwood_rewind_tree_state);

  base::test::TestFuture<base::expected<
      std::optional<OrchardStorage::AccountMeta>, OrchardStorage::Error>>
      account_meta_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::GetAccountMeta)
      .WithArgs(account_id_1.Clone())
      .Then(account_meta_future.GetCallback());
  auto account_meta = account_meta_future.Take();
  ASSERT_TRUE(account_meta.has_value());
  ASSERT_TRUE(account_meta.value());
  EXPECT_EQ(kPastActivation, account_meta.value()->latest_scanned_block_id);
}

TEST_F(ZCashWalletServiceUnitTest,
       StartShieldSync_IronwoodMigration_NoOpSetsFlag) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "hash"));
  EXPECT_FALSE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));

  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  ASSERT_TRUE(register_account_future.Take().has_value());

  bool saw_ironwood_rewind_tree_state = false;
  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        if (block_id->height == kIronwoodActivationHeightMainnet - 1) {
          saw_ironwood_rewind_tree_state = true;
        }
        auto tree_state = zcash::mojom::TreeState::New("main", block_id->height,
                                                       "00", 123, "", "", "");
        std::move(callback).Run(std::move(tree_state));
      });
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLatestBlockCallback callback) {
        std::move(callback).Run(
            zcash::mojom::BlockID::New(200u, std::vector<uint8_t>()));
      });

  base::test::TestFuture<const std::optional<std::string>&> sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         sync_future.GetCallback());
  EXPECT_EQ(std::nullopt, sync_future.Take());
  EXPECT_FALSE(saw_ironwood_rewind_tree_state);

  EXPECT_TRUE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));
}

TEST_F(ZCashWalletServiceUnitTest,
       StartShieldSync_IronwoodMigration_FailsImmediately) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  constexpr uint32_t kActivation = kIronwoodActivationHeightMainnet;
  constexpr uint32_t kRewindHeight = kActivation - 1;
  constexpr uint32_t kPastActivation = kActivation + 57u;
  constexpr char kRewindHash[] =
      "0xe99a69a926bd0d078d39445fdf237c08ddfd3f7a59f7dc266aef610000000000";

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "hash"));

  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  ASSERT_TRUE(register_account_future.Take().has_value());

  {
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(0, kDefaultCommitmentSeed),
                         false, kRewindHeight));
    auto result = CreateResultForTesting(OrchardTreeState(),
                                         std::move(orchard_commitments),
                                         kRewindHeight, kRewindHash);
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  {
    OrchardTreeState tree_state;
    tree_state.block_height = kRewindHeight;
    tree_state.tree_size = 1;
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(1, kDefaultCommitmentSeed),
                         false, kPastActivation));
    auto result = CreateResultForTesting(std::move(tree_state),
                                         std::move(orchard_commitments),
                                         kPastActivation, "past_hash");
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  EXPECT_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillOnce([kRewindHeight](const std::string& chain_id,
                                zcash::mojom::BlockIDPtr block_id,
                                ZCashRpc::GetTreeStateCallback callback) {
        EXPECT_EQ(block_id->height, kRewindHeight);
        std::move(callback).Run(base::unexpected("rpc failed"));
      });

  base::test::TestFuture<const std::optional<std::string>&> sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         sync_future.GetCallback());
  EXPECT_EQ("Failed to retrieve tree state", sync_future.Take());

  EXPECT_FALSE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));

  base::test::TestFuture<bool, const std::optional<std::string>&>
      in_progress_future;
  zcash_wallet_service_->IsSyncInProgress(
      account_id_1.Clone(),
      in_progress_future
          .GetCallback<bool, const std::optional<std::string>&>());
  EXPECT_FALSE(in_progress_future.Get<0>());
}

TEST_F(ZCashWalletServiceUnitTest,
       StartShieldSync_IronwoodMigration_RejectsDuplicatePreflight) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  constexpr uint32_t kActivation = kIronwoodActivationHeightMainnet;
  constexpr uint32_t kRewindHeight = kActivation - 1;
  constexpr uint32_t kPastActivation = kActivation + 57u;
  constexpr char kRewindHash[] =
      "0xe99a69a926bd0d078d39445fdf237c08ddfd3f7a59f7dc266aef610000000000";
  constexpr char kRpcRewindHash[] =
      "000000000061ef6a26dcf7597a3ffddd087c23df5f44398d070dbd26a9699ae9";

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "hash"));

  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  ASSERT_TRUE(register_account_future.Take().has_value());

  {
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(0, kDefaultCommitmentSeed),
                         false, kRewindHeight));
    auto result = CreateResultForTesting(OrchardTreeState(),
                                         std::move(orchard_commitments),
                                         kRewindHeight, kRewindHash);
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  {
    OrchardTreeState tree_state;
    tree_state.block_height = kRewindHeight;
    tree_state.tree_size = 1;
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(1, kDefaultCommitmentSeed),
                         false, kPastActivation));
    auto result = CreateResultForTesting(std::move(tree_state),
                                         std::move(orchard_commitments),
                                         kPastActivation, "past_hash");
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  ZCashRpc::GetTreeStateCallback held_tree_state_callback;
  ZCashRpc::GetTreeStateCallback retry_tree_state_callback;
  EXPECT_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillOnce([&](const std::string& chain_id,
                    zcash::mojom::BlockIDPtr block_id,
                    ZCashRpc::GetTreeStateCallback callback) {
        EXPECT_EQ(block_id->height, kRewindHeight);
        held_tree_state_callback = std::move(callback);
      })
      .WillOnce([&](const std::string& chain_id,
                    zcash::mojom::BlockIDPtr block_id,
                    ZCashRpc::GetTreeStateCallback callback) {
        EXPECT_EQ(block_id->height, kRewindHeight);
        retry_tree_state_callback = std::move(callback);
      });
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault(
          [kPastActivation](const std::string& chain_id,
                            ZCashRpc::GetLatestBlockCallback callback) {
            std::move(callback).Run(zcash::mojom::BlockID::New(
                kPastActivation, std::vector<uint8_t>()));
          });

  base::test::TestFuture<const std::optional<std::string>&> first_sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         first_sync_future.GetCallback());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !held_tree_state_callback.is_null(); }));
  ASSERT_TRUE(held_tree_state_callback);

  base::test::TestFuture<const std::optional<std::string>&> second_sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         second_sync_future.GetCallback());
  EXPECT_EQ("Already in sync", second_sync_future.Take());

  base::test::TestFuture<bool, const std::optional<std::string>&>
      in_progress_future;
  zcash_wallet_service_->IsSyncInProgress(
      account_id_1.Clone(),
      in_progress_future
          .GetCallback<bool, const std::optional<std::string>&>());
  EXPECT_TRUE(in_progress_future.Get<0>());

  NotifyWalletLocked();
  EXPECT_EQ("Wallet locked", first_sync_future.Take());
  EXPECT_FALSE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));

  base::test::TestFuture<const std::optional<std::string>&> retry_sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         retry_sync_future.GetCallback());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !retry_tree_state_callback.is_null(); }));

  auto tree_state = zcash::mojom::TreeState::New(
      "main", kRewindHeight, kRpcRewindHash, 123, "", "", "");
  std::move(held_tree_state_callback).Run(std::move(tree_state));

  base::test::TestFuture<bool, const std::optional<std::string>&>
      retry_in_progress_future;
  zcash_wallet_service_->IsSyncInProgress(
      account_id_1.Clone(),
      retry_in_progress_future
          .GetCallback<bool, const std::optional<std::string>&>());
  EXPECT_TRUE(retry_in_progress_future.Get<0>());

  tree_state = zcash::mojom::TreeState::New("main", kRewindHeight,
                                            kRpcRewindHash, 123, "", "", "");
  std::move(retry_tree_state_callback).Run(std::move(tree_state));
  EXPECT_EQ(std::nullopt, retry_sync_future.Take());
}

TEST_F(ZCashWalletServiceUnitTest,
       StartShieldSync_IronwoodMigration_RejectsSyncBeforeRewindFinishes) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  constexpr uint32_t kActivation = kIronwoodActivationHeightMainnet;
  constexpr uint32_t kRewindHeight = kActivation - 1;
  constexpr uint32_t kPastActivation = kActivation + 57u;
  constexpr char kRewindHash[] =
      "0xe99a69a926bd0d078d39445fdf237c08ddfd3f7a59f7dc266aef610000000000";
  constexpr char kRpcRewindHash[] =
      "000000000061ef6a26dcf7597a3ffddd087c23df5f44398d070dbd26a9699ae9";

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "hash"));

  // Seed orchard state scanned past Ironwood activation so StartShieldSync
  // must rewind before it can start.
  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  ASSERT_TRUE(register_account_future.Take().has_value());

  {
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(0, kDefaultCommitmentSeed),
                         false, kRewindHeight));
    auto result = CreateResultForTesting(OrchardTreeState(),
                                         std::move(orchard_commitments),
                                         kRewindHeight, kRewindHash);
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  {
    OrchardTreeState tree_state;
    tree_state.block_height = kRewindHeight;
    tree_state.tree_size = 1;
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(1, kDefaultCommitmentSeed),
                         false, kPastActivation));
    auto result = CreateResultForTesting(std::move(tree_state),
                                         std::move(orchard_commitments),
                                         kPastActivation, "past_hash");
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  // Hold the rewind-height tree state so the Ironwood rewind stays in-flight.
  ZCashRpc::GetTreeStateCallback held_tree_state_callback;
  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        if (block_id->height == kRewindHeight &&
            held_tree_state_callback.is_null()) {
          held_tree_state_callback = std::move(callback);
          return;
        }
        auto tree_state = zcash::mojom::TreeState::New(
            "main", block_id->height, kRpcRewindHash, 123, "", "", "");
        std::move(callback).Run(std::move(tree_state));
      });
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault(
          [kPastActivation](const std::string& chain_id,
                            ZCashRpc::GetLatestBlockCallback callback) {
            std::move(callback).Run(zcash::mojom::BlockID::New(
                kPastActivation, std::vector<uint8_t>()));
          });

  // First StartShieldSync begins rewind and parks its callback until rewind
  // finishes.
  base::test::TestFuture<const std::optional<std::string>&> first_sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         first_sync_future.GetCallback());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !held_tree_state_callback.is_null(); }));

  // A second StartShieldSync while rewind is still pending must be rejected.
  base::test::TestFuture<const std::optional<std::string>&> second_sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         second_sync_future.GetCallback());
  EXPECT_EQ("Already in sync", second_sync_future.Take());

  base::test::TestFuture<bool, const std::optional<std::string>&>
      in_progress_future;
  zcash_wallet_service_->IsSyncInProgress(
      account_id_1.Clone(),
      in_progress_future
          .GetCallback<bool, const std::optional<std::string>&>());
  EXPECT_TRUE(in_progress_future.Get<0>());
  EXPECT_FALSE(first_sync_future.IsReady());

  // Completing rewind unblocks the original StartShieldSync.
  auto tree_state = zcash::mojom::TreeState::New(
      "main", kRewindHeight, kRpcRewindHash, 123, "", "", "");
  std::move(held_tree_state_callback).Run(std::move(tree_state));
  EXPECT_EQ(std::nullopt, first_sync_future.Take());
  EXPECT_TRUE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));
}

TEST_F(ZCashWalletServiceUnitTest,
       StartShieldSync_ClearsIronwoodMigrationFlagWhenFeatureDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "false"}});

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "hash"));
  ASSERT_TRUE(keyring_service()->SetZCashIronwoodSyncStateReset(
      account_id_1.Clone(), true));
  EXPECT_TRUE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLatestBlockCallback callback) {
        std::move(callback).Run(
            zcash::mojom::BlockID::New(200u, std::vector<uint8_t>()));
      });

  base::test::TestFuture<const std::optional<std::string>&> sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         sync_future.GetCallback());
  EXPECT_EQ(std::nullopt, sync_future.Take());
  EXPECT_FALSE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));
}

TEST_F(ZCashWalletServiceUnitTest,
       StartShieldSync_PreservesIronwoodMigrationFlagWhenFeatureEnabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "hash"));
  ASSERT_TRUE(keyring_service()->SetZCashIronwoodSyncStateReset(
      account_id_1.Clone(), true));
  EXPECT_TRUE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLatestBlockCallback callback) {
        std::move(callback).Run(
            zcash::mojom::BlockID::New(200u, std::vector<uint8_t>()));
      });

  base::test::TestFuture<const std::optional<std::string>&> sync_future;
  zcash_wallet_service_->StartShieldSync(account_id_1.Clone(), 0,
                                         sync_future.GetCallback());
  EXPECT_EQ(std::nullopt, sync_future.Take());
  EXPECT_TRUE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));
}

TEST_F(ZCashWalletServiceUnitTest,
       MaybeInitAutoSyncManagers_DoesNotPerformIronwoodMigration) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "true"}});

  constexpr uint32_t kActivation = kIronwoodActivationHeightMainnet;
  constexpr uint32_t kPastActivation = kActivation + 57u;

  auto account_id_1 = account_id();
  keyring_service()->SetZCashAccountBirthday(
      account_id_1.Clone(),
      mojom::ZCashAccountShieldBirthday::New(100u, "hash"));
  EXPECT_FALSE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));

  base::test::TestFuture<
      base::expected<OrchardStorage::Result, OrchardStorage::Error>>
      register_account_future;
  zcash_wallet_service_->sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(account_id_1.Clone(), 100u)
      .Then(register_account_future.GetCallback());
  ASSERT_TRUE(register_account_future.Take().has_value());

  {
    OrchardTreeState tree_state;
    tree_state.block_height = kActivation;
    tree_state.tree_size = 1;
    std::vector<OrchardCommitment> orchard_commitments;
    orchard_commitments.push_back(
        CreateCommitment(CreateMockCommitmentValue(0, kDefaultCommitmentSeed),
                         false, kPastActivation));
    auto result = CreateResultForTesting(std::move(tree_state),
                                         std::move(orchard_commitments),
                                         kPastActivation, "past_hash");
    base::test::TestFuture<
        base::expected<OrchardStorage::Result, OrchardStorage::Error>>
        apply_scan_results_future;
    zcash_wallet_service_->sync_state()
        .AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id_1.Clone(), std::move(result))
        .Then(apply_scan_results_future.GetCallback());
    ASSERT_TRUE(apply_scan_results_future.Take().has_value());
  }

  EXPECT_CALL(zcash_rpc(), GetTreeState(_, _, _)).Times(0);
  MockGetLatestBlockForAutoSync();
  MaybeInitAutoSyncManagers();

  EXPECT_TRUE(auto_sync_managers().contains(account_id_1));
  EXPECT_FALSE(
      keyring_service()->GetZCashIronwoodSyncStateReset(account_id_1.Clone()));
  WaitForChainTipStatus(account_id_1);
}

// Disabled on android due timeout failures
#if !BUILDFLAG(IS_ANDROID)

TEST_F(ZCashWalletServiceUnitTest, ShieldFunds_FailsOnNetworkError) {
  // Creating authorized orchard bundle may take a time
  base::test::ScopedRunLoopTimeout specific_timeout(FROM_HERE,
                                                    base::Minutes(1));
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"}}},
      },
      {}  // disabled features
  );

  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kGateJuniorMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  OrchardBundleManager::OverrideRandomSeedForTesting(
      kShieldFundsNetworkErrorRandomSeed);
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id = account->account_id.Clone();
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account_id, 1, 0);
  ON_CALL(zcash_rpc(), GetUtxoList(_, _, _))
      .WillByDefault(  //
          [&](const std::string& chain_id, const std::string& address,
              ZCashRpc::GetUtxoListCallback callback) {
            std::vector<zcash::mojom::ZCashUtxoPtr> utxos;
            if (address == "t1aFpD4qebqwbSAZLF4E8ZGmrTk36b1cocZ") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1aFpD4qebqwbSAZLF4E8ZGmrTk36b1cocZ" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x1b7a7109cec77ae38e57f4f0ec53a4046b08361abb92c62d9567ac"
                      "e684f633ab") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914b3b55981e7bf53e10fe51aa4f4"
                                            "5fdef06dec783d88ac") /*script*/,
                  500000u /* amount */, 2468320u /* block */);
              utxos.push_back(std::move(utxo));
            }
            auto response =
                zcash::mojom::GetAddressUtxosResponse::New(std::move(utxos));
            std::move(callback).Run(std::move(response));
          });
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLatestBlockCallback callback) {
        auto response =
            zcash::mojom::BlockID::New(100000u, std::vector<uint8_t>());
        std::move(callback).Run(std::move(response));
      });
  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        std::move(callback).Run(base::unexpected("error"));
      });

  EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _)).Times(0);
  base::test::TestFuture<const std::optional<std::string>&,
                         const std::optional<std::string>&>
      shield_funds_future;
  zcash_wallet_service_->ShieldAllFunds(account_id.Clone(),
                                        shield_funds_future.GetCallback());
  const auto [shield_result, shield_error] = shield_funds_future.Take();
  EXPECT_FALSE(shield_result);
  EXPECT_TRUE(shield_error);
  testing::Mock::VerifyAndClearExpectations(&zcash_rpc());
}

#if (BUILDFLAG(IS_WIN) && defined(ARCH_CPU_X86)) || BUILDFLAG(IS_IOS)
#define MAYBE_ShieldAllFunds DISABLED_ShieldAllFunds
#define MAYBE_ShieldFunds DISABLED_ShieldFunds
#define MAYBE_SendShieldedFunds DISABLED_SendShieldedFunds
#define MAYBE_OrchardToIronwood DISABLED_OrchardToIronwood
#define MAYBE_UnshieldFunds DISABLED_UnshieldFunds
#define MAYBE_IronwoodUnshieldFunds DISABLED_IronwoodUnshieldFunds
#else
#define MAYBE_ShieldAllFunds ShieldAllFunds
#define MAYBE_ShieldFunds ShieldFunds
#define MAYBE_SendShieldedFunds SendShieldedFunds
#define MAYBE_OrchardToIronwood OrchardToIronwood
#define MAYBE_UnshieldFunds UnshieldFunds
#define MAYBE_IronwoodUnshieldFunds IronwoodUnshieldFunds
#endif

namespace {

// Spent outputs of `utxos`, for VerifyZCashTransactionForTesting.
void AppendPrevouts(const std::vector<zcash::mojom::ZCashUtxoPtr>& utxos,
                    std::vector<orchard::TransparentPrevoutForTesting>& out) {
  for (const auto& utxo : utxos) {
    orchard::TransparentPrevoutForTesting prevout;
    base::span(prevout.txid).copy_from(base::span(utxo->tx_id).first<32>());
    prevout.index = utxo->index;
    prevout.amount = base::checked_cast<uint64_t>(utxo->value_zat);
    prevout.script_pubkey = utxo->script;
    out.push_back(std::move(prevout));
  }
}

}  // namespace

// https://3xpl.com/zcash/transaction/184c1965c913a56898bad3f35e460dc39687fc6db1a0ab406fe18866530ac191
TEST_P(ZCashWalletServiceTxBuilderTest, MAYBE_ShieldFunds) {
  // Creating authorized orchard bundle may take a time
  base::test::ScopedRunLoopTimeout specific_timeout(FROM_HERE,
                                                    base::Minutes(1));
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}}},
      },
      {}  // disabled features
  );

  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kLuxuryReformMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id = account->account_id.Clone();
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account_id, 5, 5);

  ON_CALL(zcash_rpc(), GetLightdInfo(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLightdInfoCallback callback) {
        std::move(callback).Run(zcash::mojom::LightdInfo::New("37a5165b"));
      });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        std::move(callback).Run(false);
      });

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLatestBlockCallback callback) {
        auto response = zcash::mojom::BlockID::New(
            3458969u,
            *PrefixedHexStringToBytes("0x0f641d09e9026dab5c0d549a77bea74b"
                                      "b0c5df1d043f5efdf16c18a0000000000"));
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        auto tree_state = zcash::mojom::TreeState::New(
            "main" /* network */, 3458969 /* height */,
            "00000000008ac116dfeff543d0f15d0c4ba7be779a540d5cab6d02e9091d640f"
            /* hash */,
            1787570257 /* time */,
            "0105df4fda879fb1fa597295cb8f25fc29b0539a5acd6970fa0b10e65ea598ec"
            "5f001f0000013b7ad6313d13383e042b50aaae0f5a850c228f6b1f3fb61ccebb"
            "ca029e6c860d0001731e2883dd924192dd3994294861232671f6d7d07b0f42e6"
            "967b6557caaa946e0001a34c997133a6cee45be906ffcb1dc7dee5fee6523ce5"
            "601d94ffad96a01b631e015cf0b94bb3dec1deb91f5d88b20b318de5ea5da22a"
            "928560d3fb51835bb4f435017dbaf53f9acd6da7132919ee0e61c8e006eb14d9"
            "72e7ee9012750a136a38fc610000000103d1187b8d91f9b17135eaf11ea773ac"
            "8f2226a7037227c9c24546d63776c65101ab65114517839c9df32720a9f91f5b"
            "e6604f91ffd2193b3a9d16c4ed2a81df73000000000190eb9e2bc82b8b980aaa"
            "63ba44db65328553ba840c38c5011a465efd8b233b2200013e2598f743726006"
            "b8de42476ed56a55a75629a7b82e430c4e7c101a69e9b02a011619f99023a69b"
            "b647eab2d2aa1a73c3673c74bb033c3c4930eacda19e6fd93b0000000160272b"
            "134ca494b602137d89e528c751c06d3ef4a87a45f33af343c15060cc1e000000"
            "0000"
            /* sapling tree */,
            "01abcde966d111d377ad9eb242e6c6ca5911eaa56a1a16632d453a826c600285"
            "1601407922c14a38a770a53db8d62baffdc4e017fede76ab7b6f22c275f70c89"
            "d32b1f00000126742b16a71a1b4d2f24af2d972359290ef4e87a4fe13a3ddf9a"
            "1b935c85323d01e4ecf077121eac8303022c330d2e3b338f27f17ef9164b07b9"
            "5a69ef986203240000017e76c4f5dd9a3b1809cbe4e2195831b82c586120de80"
            "2413432243ab43132a0b0000017abdf6c56ab611ba2bb8ab806c3169955bb8e1"
            "83411efde5e464fae51b8fd8050000013dda000e1a152209563e47d7dedd8ece"
            "9caf5f808a9b0bd841709ad46eccc81501e0828ebbc5dcb2be8011aa76b77c3b"
            "7e4a630c587f42fb350b0b4f570344f3270001cb129832ff83e5ab567f159e7d"
            "0c58a04c11074a9d29d2f21b908fd11dddc41800000000000000013f3ddc746e"
            "57791a2cf8900143b86b9ff7b82454626f0ba633404f9305b6c32701e2bca6a8"
            "d987d668defba89dc082196a922634ed88e065c669e526bb8815ee1b00000000"
            "0000"
            /* orchard tree */,
            "0136214254c951b32c48db1e38fb2c1357cc4bb47f16c2d16adb3c895b132ade"
            "2d01188c3c624c1eabc4fb2468fbfe077a9d84e57d95d977bdeb7d6820ff8f27"
            "593a1f000183007c8ddd936c2d7a1f4652712af54be7ed191e824518d44b9592"
            "59ba084c120000000109f19344bb1d1c8f1859b84d26ac57615a159c0d18ce08"
            "d20b404939cdeea33d000000013522c475ef9b7f5927937246982aa472585315"
            "3693cf12f856856557d9b7ec0e0000000001f1294ce1ba5cd0625efe133008fb"
            "b34b61f8fee5fd47e84ea1e3aa6faf72d039018e1e8c93493395a08a8d30ba34"
            "9a6c858ca13c4bb34b4f214f99afe7e420452f00000000000000000000000000"
            "0000"
            /* ironwood tree */);
        std::move(callback).Run(std::move(tree_state));
      });

  ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
      .WillByDefault([&](OrchardPool pool,
                         const mojom::AccountIdPtr& account_id,
                         const OrchardAddrRawPart& internal_addr) {
        OrchardSyncState::SpendableNotesBundle spendable_notes_bundle;
        return spendable_notes_bundle;
      });

  std::vector<orchard::TransparentPrevoutForTesting> prevouts;
  ON_CALL(zcash_rpc(), GetUtxoList(_, _, _))
      .WillByDefault(
          [&](const std::string& chain_id, const std::string& address,
              ZCashRpc::GetUtxoListCallback callback) {
            std::vector<zcash::mojom::ZCashUtxoPtr> utxos;
            if (address == "t1KgcafpY8SQ9prSaJaLWDNjMK3jZRh462t") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1KgcafpY8SQ9prSaJaLWDNjMK3jZRh462t" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x6a201fbe4f47633371559f550fad9f08f092aef8ec5fd71c7faa39"
                      "931ebf2a91") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a91413dc27df4fecc40e45a619efa0"
                                            "c4d81a64fdebf188ac") /*script*/,
                  100000u /* amount */, 3451109u /* block */);
              utxos.push_back(std::move(utxo));
            }
            if (address == "t1S8CizjZXtyEXbusiYhp96zkLVrQjLm1QU") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1S8CizjZXtyEXbusiYhp96zkLVrQjLm1QU" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x8168e775c95d7ddc05deddc37ff728d2cb0809029ba4d442e1426b"
                      "29e6495399") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a9145a83cfa45e4899770f22d52d97"
                                            "b7adfdcb10325488ac") /*script*/,
                  10000u /* amount */, 2757588u /* block */);
              utxos.push_back(std::move(utxo));
            }
            if (address == "t1Xgp6z3tPYgsAtC6aA87ntNeTTGtKgUJvB") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1Xgp6z3tPYgsAtC6aA87ntNeTTGtKgUJvB" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x3ed75ebecf3fb2f0d71d1e6d0ae0ef712d55d1858236c78b763a2f"
                      "a790055646") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914978748a668db7815805585c56f"
                                            "981a316e220b0b88ac") /*script*/,
                  10000u /* amount */, 3447696u /* block */);
              utxos.push_back(std::move(utxo));
            }
            if (address == "t1a3UxbMRzhhNRHDmCYGKvzfjGBdmyiRJZW") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1a3UxbMRzhhNRHDmCYGKvzfjGBdmyiRJZW" /* address */,
                  *PrefixedHexStringToBytes(
                      "0xf61a9b0c003399d1a6051007944485818642ff4d13cd02438f9d38"
                      "3400aec256") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914b1604a14ec8a526556b324f6ad"
                                            "c0ca1d0d2bd2d388ac") /*script*/,
                  10000u /* amount */, 3455353u /* block */);
              utxos.push_back(std::move(utxo));
            }
            if (address == "t1dYrsWYsYMMMfm85AkRcvpPw8ieiTGCpab") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1dYrsWYsYMMMfm85AkRcvpPw8ieiTGCpab" /* address */,
                  *PrefixedHexStringToBytes(
                      "0x3709db74afec0c999cc686e6f106dd9cb8c495665ab868c04c26c2"
                      "008f049522") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a914d7d70569db3474c588f952a198"
                                            "562a7c24affeaf88ac") /*script*/,
                  10000u /* amount */, 3446640u /* block */);
              utxos.push_back(std::move(utxo));
            }
            AppendPrevouts(utxos, prevouts);
            auto response =
                zcash::mojom::GetAddressUtxosResponse::New(std::move(utxos));
            std::move(callback).Run(std::move(response));
          });

  base::test::TestFuture<base::expected<ZCashTransaction, std::string>>
      create_transaction_future;
  zcash_wallet_service_->CreateTransparentToIronwoodTransaction(
      account_id.Clone(),
      "u1gvf5rrg0e7kzcvwue2fpdrdus6xc8zn024p4te927sq438wrst99evna6chp5xxkv4rh8"
      "mvh03z07exwk9yvp9vduzuvzrll3up49g0s",
      10000, std::nullopt, create_transaction_future.GetCallback());
  auto created_tx_result = create_transaction_future.Take();
  ASSERT_TRUE(created_tx_result.has_value()) << created_tx_result.error();
  EXPECT_EQ(created_tx_result->memo(), std::nullopt);
  ZCashTransaction created_transaction = std::move(*created_tx_result);

  std::vector<uint8_t> captured_data;
  EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _))
      .WillOnce([&](const std::string& chain_id, base::span<const uint8_t> data,
                    ZCashRpc::SendTransactionCallback callback) {
        captured_data = std::vector<uint8_t>(data.begin(), data.end());
        zcash::mojom::SendResponsePtr response =
            zcash::mojom::SendResponse::New();
        response->error_code = 0;
        std::move(callback).Run(std::move(response));
      });

  base::test::TestFuture<std::string, ZCashTransaction, std::string>
      sign_future;

  OrchardBundleManager::OverrideRandomSeedForTesting(
      kShieldFundsIronwoodRandomSeed);

  zcash_wallet_service_->SignAndPostTransaction(account_id.Clone(),
                                                std::move(created_transaction),
                                                sign_future.GetCallback());
  ASSERT_TRUE(sign_future.Wait());

  if (UseRustTxBuilder()) {
    EXPECT_EQ(ToHex(captured_data), kShieldFundsRustRawTx);
  } else {
    EXPECT_EQ(
        "0x0600008098b684d85b16a53799c73400adc73400048168e775c95d7ddc05deddc37f"
        "f728d2cb0809029ba4d442e1426b29e6495399000000006a473044022016a3f05b8815"
        "c3540fca00e024e5b15fbc886dafd3545a40fce37437463a808302206d4616e702cade"
        "430f510fe1e8b19fb3f99599bd0236edbf6fce663653a9e57901210373846e01a35081"
        "9b65451715a0f0c669b108e43164583ae8a011ade4d3cfbdfdffffffff3ed75ebecf3f"
        "b2f0d71d1e6d0ae0ef712d55d1858236c78b763a2fa790055646000000006a47304402"
        "201c8fe22faa2e273ae8302fc1c80056164ce73c50c4f8e66cfae0d60c5cf2c6760220"
        "5105373231ee7a834ba0c2d92aa35b24b3bb3b3965dbc373bcc80d4f14edd261012103"
        "86f887d387339770e3b28d869b9c5d73fe7bedb1ea5ddd9ff00b142c29ce9df3ffffff"
        "fff61a9b0c003399d1a6051007944485818642ff4d13cd02438f9d383400aec2560000"
        "00006a47304402200bd8efa895980418bc01d73528345e7ef8f6165aa9c5db9f778813"
        "42237324f902205b58eb83e0f6924d8b4d246fb324a6e3f79db4ddb8de5b64f55af5c5"
        "8c23426c0121025391244702bab9ce576d093cb25886ca9dabb92a7e83e041b7f54d4b"
        "b656af24ffffffff3709db74afec0c999cc686e6f106dd9cb8c495665ab868c04c26c2"
        "008f049522000000006a4730440220520fd6fc4e4078bd6fd060461cdbc26bc37b843c"
        "f8cba98543b35dac6ad27ca602201eb14df7c120d7b268a907a5ff394eef45f6037e40"
        "0c0041b513f6ad34ebbaf70121037e920579f464b9681b99f020aaba1dbd8b11d9fb27"
        "0a7c503874dc1088761556ffffffff00000000020dc9368db6d1b9e761a6e2601fee4a"
        "653291447580d1acf452127e48d4a5ed3c2d6db1ea015944d79b9c530fdd30f7d8dd6c"
        "9d2cb16372107f5b9cf54740e429faba87a333003669c3ef180622e0305f6dab6818c6"
        "d7d764057efe1e8677ccb83d16fb0e806d6e8d2b3bca0f4880eac508c5443898c12b32"
        "4186a259782b2a250e1a75ccda182b04411a59977051f89179ecf2adacb4b58713e37f"
        "a999474613c971d1bf4699755bbb1dca9b0ff5083409bb4b42f1833ebc25fc06620573"
        "2492dbfb6cfbd7a0afe95d1f7bb4e029f9d43a6eddad0055de931328c0a7b512bb688c"
        "2c68749cf93565769140667b2460866b24d071a22ae068887c01fcfee0e90fb77ce47a"
        "0b1e407f7e61f0d233a9b4a54778e3c4f45aba624ce6b30936743f13bef489685e310c"
        "8f914d81d05967e86c61659185e70bcb56e6ca00acf5ebf50e434c7d742c58c685f12a"
        "15f1c2840ed5fc26aecf639d6b2a264ccae1df27a91691821549f1baab06a3db1a99bf"
        "1cc6f95cda415cdf1d36388cfe82dbeed620e48901510feb977454f72d5f509f5e4fd9"
        "f809abac316cd1c9c88871d9043ad8d3f7af6ca6509baff636073a946d13f8b3ec1624"
        "b630e6093249bd785fcebd43ff7e2a560b11a7e873748e92e5560aff717b3d0dbed038"
        "82ac2fd1eb0eef4d548e12a81704c745a4af93c94534b0c1eddc02198a7e3dc8f23638"
        "891583a5bac2b708cf32dba4aa74d5b442bf5b9678d8bd1bb16b66235c274f69f6a13e"
        "3186bf9b8cb919eb8dc7363ddb4bbc7432b50bcb76e406decb11a836884652935ca7b3"
        "4988396cb384c2b8cd2195a94576dcf03ef1ab7cb72c2d9c26564a056119aa8222c8ae"
        "efaa58bf8477b1b91965de6d61008d1465d957d46667a0859382cee9bf5b413f19e5fe"
        "e9b5fb04eed484d57fd9811ecaf5247fe3936e4893589d8dcd987a28e48cdca2f50a14"
        "f559bfac0dbeddc3f25d2e121f4d909c2d25d44f597ca0c6f2d593b0a4d611e09e7955"
        "8139bc4e1e4114c476ec7c0bad073d6c5d401d2074b10c72b8107509422a976d3f89e6"
        "a6d62adca29e86e310cf203faf218ade04ef6354ebb7eaac920f8a2fa8161bd830daa4"
        "654a35557dd8ecbc94f026bfc6cd4701f6ee2d764846e7782aa6118592f7a8be65b097"
        "90d8678da3170dd78559745e45046e0446bf56de8c3064e176c1b6d0c711bfb6221c40"
        "c5d925f06fe7416590fc771d7a9bfea5ae206cad2b9f0aa37e13ee5d09629913f5f82f"
        "0e7c197e9f5a440336015dca22d23ee276e3fb2ae2ffdcd718a0933568d2c918855a81"
        "9609c6ee9c9152f6ae63b6de09f4b328ce069adcc326033087f15e0e0bcc73b6e94dab"
        "5287256b936f19ad55b5d40a63425f2344d129ae6ecf30cedd4b57f7f30ddc2756a3f9"
        "0411da078bd8d3f0b3c05f42c0ef69e9440cad02786a45d88ca19b64bf37f317a81e81"
        "229f73adf978de6c921388916890274b7d7bcbb273e4019198cbaa1add6117aff9d695"
        "291545c552eebcab9898c492364d828e9f4e04ff653cb060f5bda0131e0486c19b752b"
        "4a8dfa9e9885ec8ab281eba9f4ca875d397c7729717e712ee5b8c766816d776aa021a4"
        "7defeb4751c874b361cc14b4e435691687d8d15b7eac1348b6117d42043db8a12a01d2"
        "24764949c91e66b2dcb91829c35b0a0b70aa0e9c5ae45615ed68b8d0a819a6c220f64e"
        "5ce6056773bfa4850e53a20e429fbd5100d212c0c3519541e5a0fe4ae19d91c7cb8907"
        "2a606bdd78722e47aab742a44eb8e55e10dbd15cace778533d9120fb55b80c8e18ab17"
        "5f9c6e1c66d9e33521d8c3a5fceff931bf4a7caa6e4ce751e2e947458879034142318d"
        "efcf84f4f201fbc8a1af77f5aca5ab43af0e50a116a825c298e736d24458d6920e0bb3"
        "4133703eac1b3220643e89cee61ac9e5ffb6cc9eb9f17e8ed912e861617de3220ddcd7"
        "b0e3c0439faf071baaee7bf19ec37460651ae4bd43faf386d25cc466152bc1c10dfca7"
        "3edf3fbeb2f6ab4441cad1c67f0f18e3e6647e20112fd7a046c5a0e66a6c15d9529712"
        "0268c2050d3fd6e397e1c709d37ef0cc5c913d01fc74a9ced5c2aa9b5912977069c28c"
        "ea18fca92b8c7705bfe6834905de7a03ed5e4e3fd888486dee1203686926db70d95bba"
        "e5e40e6bc52c563cf49f217887dc18ac80e74c6a6af1d7ad13f9f548d9551c0835cd4e"
        "bdfc46a925e9b01f5885242658d75cd0ed75889c7c070cb2de83b1f44d1305026610c7"
        "cf8069743f6184f7ecca36b30d42fe53ad2dc886a55c6e1d3e55ad0527783fbbb2c208"
        "4fd42ddf7bcfd07754578c175a0f8f07f0d8ffffffffffff0c50a79e318e120996f1cd"
        "b0154d72ed1b34210b3afda68facd8472c8dc6bd33fd601cedc58303a6ef3eb2b29dcd"
        "e83ef9a46e2358137fc788e536da6f747cc3a19e26cd0c55f6eb3a0748b164a6022e31"
        "8a36feda24ee2db9f42a61ae8e9bd7574a860c6ecb53a08cd6af83ac3b2f758bc24c0c"
        "9d8506f2b9b789211d1173151e4eb6e3aa708a517845c8b92785afc6c5022dac977017"
        "7fdbf4255c351cae6403059b14f3219685f8bbd4fc940bb9e9e17504c8f89676de1027"
        "7d3eb1b80e9895d88b6b7897ccc4c6e5e2b57409ae221b4b10df76a70e5c02a4f7e48f"
        "1c66155355b2d1c9d8bfc36707979d1e5fde61d3db3ef69e800c4ee9ca0dd91ed6b000"
        "3d781c26fb641b225e1f64e71545ffdf6b73f6386aa22ebbcbff272decf699d994a93a"
        "1211a43d6f68cfe98cb313ca77722b176a56ba1cfd52764143723aa11b873d3a20fd83"
        "4e355397b1ffa438461770495dadf05ad04c99db50ea2b7c0ea1059a0a27dccde88801"
        "a2edcffdc121a2272c0ccef39ec99a99cdd047ad7a031c49109f03c5b0f0bc10aaaa90"
        "c4219e975cc578791d9ddd7c14ca03b9545140cc7ceea5e23fbcad096979275e1c737b"
        "138713348de0ebe0603713dc1e205d7aa0dba001c4e5931faed253dd0cf4b69728b06b"
        "9440a06a27a44fce8dfef396c3267a0f3cd95925dab9db4756b00f1eda96dccb3cf02a"
        "118422aa4b5a37b8b4e408d0bd27b4a264c89e022ea116713666c3a28d97e663a6c4d5"
        "afabe963a49ba48da01b2cad495b6a22d2447d18a3a9f804fb93fc09d8cee95cffb68a"
        "0057de27521465379f0ad92fa3778a233da91d394aede0ab4b3f4e360fe852c879fa6d"
        "9537872f9caf2bd583a4e84809e45a0bfc835f4901cfb8803492bf7c7b83b45b48487a"
        "de1a3627f62bf5970d9e39d093e2ce3f6a20b25ecc00f42bcb6c6936988163f9ef2bb6"
        "b168ed9b383841880f63565c7524b5474fce8ce06ce76f211426d9355c88bf4f0f7e46"
        "96de7f27ac94f7f8665f1a98755e5f45ec62f6a59c2bfa0f7149fb874ed2af22ef00af"
        "373b574f5475ca4d6c0ba445ccc8f2b22f67927e449705c3229c4a80f2b8f9deba3e9b"
        "1d510a61eba780f617561ac9d0c8d8779dcc3150339cbf5d2a3a8b87a3df370c2cf3e8"
        "6d43a91a7f7d08f1e54d2639bdcfa7104cff22a7fdaf1a7833ead6c23dff75af047c86"
        "4ecacedcee33824eae83f168a07c0b03db059c8ec8bda5265b3c288eec0c319ecb2eae"
        "53c27a2de75c6c6fc97f3756b10a9e07f69e744ff41491ee7bd241a9364a4634852099"
        "c39cff03357479d0e08e08f4a400c32c54b8eaec33df5c2c9d8cdbb7fd0c313c7c8cdc"
        "aa84dee71da58eafc822ada932af6fc919988e5da9d265815129e03f3788988af89384"
        "6508341cbef6cdcf658f1ca956ec129c536d414f8f4c460547b3eba2ff6b4607015399"
        "8526bb87fcf7c236fce9d8d44d7192846336c4d8750e6f2f4bac083f8aad80aa159959"
        "c5186fcb35d6ee33a223d15d01e0fa5f6fe67845d017f8d8383fed66c716ee637ed851"
        "5ddd281f100f7661e4537ba4b2ad4cba34c957e3d3f4c7415747b74c780242e3d984dc"
        "31fa527332ae0582bebbe265e09be012fa832959bb9eb73aec3fb815085f62ccfe38eb"
        "7e7971c26f353218e94e728204f1f9f4a0320c1a30f37212f816d548f164430e835a70"
        "b9320454952cf850a994b3f7c19f9db753a03142674de792d1819cb3c9b1f13e682b71"
        "475ce2182550b077cdaff584672d8940947d8017376dd7fc319e0f9ad0d3a9c98095d6"
        "6de5978e2690243c192625245cc382e7f07018c23012832def428978865623c49cea81"
        "bab39aff9964e6d88d77896f237a1d6753988ffaf63c25cd4175d2c4a1cbabf6c66249"
        "950caf005d33fe0874b2a198eb860d9d90ebed13708f49a8badbd139f3c6cbecd13e2f"
        "7a799cef401e585e2a090ba0548348919814e8ae85af6e980df6ef1b421f5c5ff30d8e"
        "27be06c3694cb6b2a23c51a06687ec95f7e67847ee7df46f8e4c7e063d436595cccfd0"
        "8d589de42d1c35f90eec27b33218738bc66a4fd5093041ed9d8fcbb504b5a09dc08944"
        "a858f6d2ebc9b97acff16150927ed5796a8980d4ead67791741e5b79d002b98f936cf8"
        "37ada9cd5cb6a6d4fda39bec46815aa5301af7331df635fba9496c167134f9673e460d"
        "ba4ed71902a4ffa4411686be130cb96da928833c14cdebfc656b940ff88bf1e3c685dc"
        "3851e8d7c854766b7c4a2434055cc5d6b0819754eb35437724d6ea5ba861086859f0c0"
        "df8f825af37a64c2036cdcc41e865c41294f751e07f3145fe8d877764eb1d6b2ca4eb5"
        "9906c19f54552837f29f3ae9d2e93482641b66f24fdcab894abc2b03ac3961e9323df2"
        "ef22b7d82da21ebb37b511c1e28ccf1cfc46252833b8037bbd9a8ebab569e22ae9cb36"
        "6913664cb0955eaebabb629a05180e080600b59d5785f4dd19a40daf9742775b5ed9e0"
        "30391566d39186b23dae4024866d07a50dc5932745ed77440ed1862e6a17932ad8297a"
        "86da2f989439e60f4981990766dd9694648d471a860c725cc8d7456bac221b5085c0a6"
        "46ad2f392dacced0f0c10d5514b749c81b465e0f4cb9423c1264750479426e443d799d"
        "7cfaf5022f5b4abafe7068ebd9d39e893e7ba91baf406beb2725c6d24f0fc4094bd1f0"
        "945716f9c9e6909351f49e3a54b0c6c1868da5657d33c450918e40c6a68aa94568763b"
        "cc11aeb3a20c48015e7d5f58b38cb3e24cec1ee80175ad1589fd64a5907354c8c6c46b"
        "ec923524c9b3d81a9afd3cce6c0a912b319b3b0e99b94fd4826715f85b7e2bdcc52d07"
        "14d31d85c9084f59591ebb722433eefe0d805dce8bb14ef73f37b0cf7547a92ebba2a2"
        "c740707ea94ef780821e72f50002a4ea3c7e7fbe3fda2d05fa5d0998223a2cc58ab592"
        "39958364325727bdefd9ad554bfebbebd581ace9e88437aaa796885670bcda56f4ca44"
        "d91dbd3a2b420611cb81c431989ce9cc856fff558a392d29f5336b4fa616ced3fc33ad"
        "25212a475d81aadd37abc3e165e25219d0919272175a764a7f522ce3fa72f35a2797d7"
        "ed9e58e7a64e0089e2f755a46473d020acac539f35b5260785b437c1963e3fd376c7e1"
        "18f8c8ac280a49e82198f2a87bfac91d4ce82ba83bacdc7ad1a13d5c444e7fd69df201"
        "9af28e5f6fc4fafed6433b253bf7f7b4a92e998351a66a07e1037c5909e9b8b11697e0"
        "742b80b996123f6c0b58250fb7e8580712f0cb633614b343f6ee3bbdd1e31adbe74750"
        "f6e06b4050bfef5db7a94d1cbfae063c4b333ed073cca81325dbcdd602831d2d462157"
        "72298c9d6e9d2b2c7116c560a35f1260a9684af672d498193b7c537a9ce36829302cfa"
        "db4389d895c3c6b64ed6d8131c90554581c832f0d3604ae2a0687645a3061ccef199eb"
        "f516602dccb386c9093ea8dfad76c394468280e0ff38f5fd4bc88b70ce66258bc1c39a"
        "d6e7f9afdd03394f6e933704a569157604df95fcf2d7ed81441e750b60e73127dca51f"
        "74c00e41819f861cac5c05f2659508877fa52b4a0ce75578d97f57a297fa1f00c4420a"
        "91e39f29896e967f6bb0cabb25de1c287c59e4fe7306d0e75b6e95d8b9a6511895716e"
        "a266da2ec4f231e1dbc511e1beecc81decab5e6f2ebb480358faba0e2c080baab41a39"
        "6301519e43600e40e2f3eb4e6481a437691613c696c88e4dba1ebd9aabc0895cdc8103"
        "1af438a75b0b58de7d4e2fe35b81ad22ed9a3138263d3c168a29aff97d1782148aa250"
        "c72905b08cece38dfb4bff37c915c3b34160da2719fedee09f0eb1e164565610161eb5"
        "113e487b16b340d0202cb6c48338fd6d059fd9bc873b9e630fd573ff5ced5cfc1c7a2f"
        "db7e5ec59261ba3df9e4dddc7f34ffd45cdf76ce463d3f79aa47f20bdbbed5f83af16f"
        "0642ea0cf4ecd551f0072ade30b9ee820cacfc6b36e32ddcd967484d6b5f55de752d4e"
        "c41f2a3bcc91760d2551f731a9570555cde9dcf3cd4da3dcb4a99a279a471b7d038f4a"
        "e15f41d9046515379777eb9cfa266936e4c9d6cea1258ca2740d9f67516397115a193a"
        "783e3d98363c06e8cd3cef87075627e442fde7b9a7657ca9b1618b31c2b5fd155024f9"
        "e9675eaa9392a30de4506ae9c1b0d4cd012d45e4c69230e40dd7a02c51130165d31a84"
        "c4f79d734a5f91f4437248b96a31bc3f55db0dfaabf63f586dc4561591fc5dd2028cdc"
        "17ba55ab50766266d151a9c54eb1a579fb0273c692f114ab159588afb104d3977931dc"
        "3f8ac9919c84d141ef50da1657b7460781bf27ab61373868a8c1b1851f5effa7791a27"
        "f8fb321008473fa4a7d519e6fe02d445cf56190eeaa9e004b9418897a3ddd6bec0f23e"
        "7e3420468b1a99ad2d2510a346772e05465b030fbacaecac3b6b201aa6b61630f6ed29"
        "0a6e0cc9716a13880af527fc352b1ecf117c6d9459c05efc248ee37664b6f6f14026c3"
        "2ac0aafa1dc86c993d2f821cfaddc3f641d1cc69ac19b6299b6e15caf8d0ab3d7362fa"
        "f9108e1d8dca241efdf2bdfa3c3e90c3d3cab63d915633b343b39c4e14d73f56e2cc2e"
        "1966b638d7e6e8aff3ad4af23627056182676a1145c5d1889a119ee5f775e48342142c"
        "0b9d858c53db67567e25428dd45226aca53f4b71a96c91e076287125acc136522a4913"
        "e26113c037fe2cbc8f9a201e63b5be5f0bce6ec443892e7fd836477ff21a41ad06e94a"
        "16d7fbcb3722184a9a3ed3dd4839f5b825392ff762aa20bb8f4621ff2fe541797d8e53"
        "534464e412ae2ae15aa7078baf116faf46b7ca2fd05ae01c9172b5bcb810189f355466"
        "9ec6b1adbcbecf73e2065f0a00567ce3758e899c392e63a31fbcc5dc5ef81a91255b0b"
        "16222051c08893653a0b6b3ba6b7e7d3352afdf5c8c9822607dfb16d5461782c48f490"
        "a33ca82b3818414d3583998424ca014e20f60d4f8fcc7c2f41e08a29292eb3891271ec"
        "54a44690c63a43abc02bb4141776015e1ba6ef35a4617489ccf48c2bb2944114cba2a3"
        "a2b012de7a20ff230ef9dc1c1e5f85bd2e6d7b8efbfd431eec20d83b44f4347b91fcc3"
        "51886b498d0ae962c0444fa549d5aee45695534c091ecb4cc53262a2b9fbdaecb8386b"
        "cf5c1121a0d52d97164797e024f92db47c57814cd1e1ea875b0b86f89b9e6aaf22232b"
        "a8e7193c85e25dc2f34e7855aef9456de91a387ba451a58f972ebdcd4897ae26ad1fa3"
        "1420884a3f3b966b6a995e392573a3ced3ee9d4a09170f28b48c90b6021bbddf7beb94"
        "fa7e5858a4748b368a34ac9808a1423b3e518235ea70753a0e29439bcfc3c7ad22926f"
        "0133ceb8a361c5fe25f7a5d5499ec46aa525eab8d0c6103156368934fbed58993efdc0"
        "f3ffa1af7cb574a10b3b7109cd86897a9447890e5f39117b8c306e94d7ceea433f670c"
        "439700334509740b167e7dac22e1167727f2c89b107820d383d3b0ca07bd415c523044"
        "46015778fde2fd80b82fc163612e242e1121408bba533cd639683335f82b1f1715729f"
        "648db88b35893b2f235e00f95d4d53c392e1e3f7213bef1552af201c1450d9018812a0"
        "e77ca2375422493431a8a1ab29d7829b671a438c29c5dab51929252c36067d23fc00ed"
        "25851ed13a5db9d09ccad0705e55c5dd6508ca0a86f3e0b86d8083e1f42d74ae2d0563"
        "ed3379c9a6587728680551203a07721e9713af675834ac7f3afb5069ccc3c2ac6738ac"
        "8b87d9e4de720d29607c37d517a2a07cb284a001581339d2224062fbe80830267a18f5"
        "ee6ab970baf3bbfc8195ec26bc96a8871433e1b16a6a161329400226458081c868463e"
        "18c9ed550dacf21689042bfa2c010df7e3759fc59bbd635613ff7066fe76c38a04a9b6"
        "eecc8c08f5d4e31fabb4ee927439d2c47b188b886c150fde7c1ced38dc67edb9d2811f"
        "b4ed48802f5b4f17dcea8cc6faf1736aaeff2bdfd89a6d8a6b93821da976ed01fc925b"
        "61e83890451d16dfde7b8d5e65d3502458c088f876d855c3c5bb6c5562dc9b15c17a67"
        "4416872be796153cc6239577073323bc495ea5f454bc4e740d67405df09ec4b3079053"
        "c85780e5aedb8f209b17fd29a3b00414b2e3016a79ce628d1709f8d80a87f0f879a2f9"
        "03275e11bc9c3000e1cc0c7880b1da63672fdd3d116235361461f2227866c5166844a9"
        "59caba28552dd746ca69247e7cd407b62ffc1b5ce20603b16927e0ea3d2c3e1f83acf8"
        "0f7359743ecf67ebd1519a2fdbe54441eaf0437c7a1e1f4fb68e3262952b03b42e012d"
        "28da16c1fa90e380821a247794f1c9e384a912cfefe43e63dab2b175901b9988ec6f5f"
        "33888e396568bca71d52b8f9d46cb433cc6102643937abceb71b2fd4ea98d1135f6fa8"
        "86c52e8366d4251ea998c752dd8b4b17916170ea79907211e2f6eb700eab52b641fdcc"
        "262d65b633d90f6a87b8153aba4b2beb50de267333112ff635dcc29957c80958b6a5cf"
        "4da0c9f87d5e0a44e74c83b54367c56d513538784f88e2d1d969a0a8add7a5dd18da4f"
        "42af80669f39b0ed101fec27dfd21312023bc9cab580c2fba50b1376baf5c78f7955b7"
        "b01879de7a218c971854ee02c15bd472e4316687b1bb76cb6a246166a39fcc0e3b11da"
        "4c36869e51a16d4733bf784c1cd78c1e19a807ebc0ca8f715a99df61cf5be9e9cf56fc"
        "547fa4c3db12785bfd43441cf349555cd12c3404dee4389c22ba5b8df9cdb4fb846c54"
        "b40a02d9481c3d76213581e8b07edf8782d5f082a72a8d472f411305525822a4bb8b3a"
        "5622da4381d7658f35f7e4a82be8ea37f21a6996e358823c2f888e9c7502e30f0e2e27"
        "776283671e967cc45972f80761973feb139fa525c491d3aa6a9b91113e41b951884789"
        "faaa3aeb8c012a6abb5102e9d6382c8a79d9df6487bb3f9be510583a3335e4f322aa1b"
        "75e21941a0f887ff40abb8a34644e41b6ccc8641280e1ebf50e1365a632770975ba5d9"
        "ae97febef54d31060edfe20835f3da72d8b8ee3ec9f35c8a3257f0f014ab6e82a0109b"
        "aa5d7bcfa4452a0cf1cfe05669e5f2da0757ef818cbb59aab5d2a2e8c2e00e216617b2"
        "fffdedf520422353da4383f9d02ead7e574d9b08eb78d34caad2b2f64d484b2d4f932f"
        "1da6ed3748799fce336119be86cf5e6fe7334adfe7c46973ad874b6dac79a07f9b1cd3"
        "78947c557a44c30c866a9414f83653e50551273b29a7fcf3e4bb8ad4538b920d38f947"
        "3d76ed8c12eebd5743eacefa1c3ad83d7e7d43abf7f86c5ca01984323ea1606015b505"
        "7735311b228443a4fd869ac3cf7efa814b811bd8585d40c1dd1520c5cf289853cc1894"
        "4df56ab4c536c29e930c281f9c794da19ef3e77df82504badca152d2e2731942f12c6c"
        "a64685d58f175c82615f55ff0e1613bb747e24ef55b36928557a9a33abca548e049a11"
        "056c2eb02e905ab439f338e422eaa9736bdc9a432d7c642b00b6d42c348c3ba4933012"
        "7aa4e978fc4d7daf33236ff0899b38fd8f01c010b401fcd7ea9ab548cf0b8302737e57"
        "044139bf56b5757839560430abc83c02b5550ed656b38dda1b6f53c18bfc0d03340280"
        "d21417cc28ea6c68f5869f98a9fa3f1ba5ff4ae4a99f7ba17ee455ff10155a3be56d96"
        "aa12cbc245240aa3b74171a00557a6921f050c61eb53e7bb8cd6cfd5eef2c3eccac426"
        "0c2fd71e68bfdb1a9f2bdd827330ad3c141c13c482e6cce70312d03982ec46f83be977"
        "74def73de223338a798d31df6dc024ce66172ff608f0fa7ce16937794d652fb875e5b6"
        "79b4c1007bbd9977563147e7908db89796ffd0dfea231541b7ff5ca0481db1ba7c7287"
        "1a284a86b0bab1d3843a1c648c6bac0929e58bbe4456cef43e68a3818a1899d509ce38"
        "17f632ebd7d7cac298e6b741f7a3a8906aa7da2fddcd035867fe087c2b11e5262ed5b0"
        "28997e6115e727e1fa792adb0d1b94e39d693c6f1a1602c7a49a1778d5edf6ac372a1a"
        "bd9c2a9e3fc779e4a18895999f67fb9cbdfbc45260d5de0b7048c2e65606cadd668f1b"
        "fd9a9f6c7c34faf6b0eaadea075247d9ca7558ce2d0e44260f6ee43610125b00c4e3d0"
        "7fcf2680f14cbc95b0ed608c1a91628de723596d3348b757a2d95b7064ad00fddee8c4"
        "e9ffedb645088eb02d651752e3ce02797de2546d642a3f7f0f7e3ad0a4224bac9770de"
        "851cffbc5cfaf477028db017490003f3519cf1153fb46a0780f340b631ec4df529fc70"
        "401516db9c7b2e9c35aad2393aaf695ca3ca1594d6e1c3020b06cbb3ebb32bae8b8517"
        "f568111178045b03f7bef8f23193ac1dec3843a111cb46c0b7ace5812844ab9f97bf42"
        "b2431b1a4bc099cc47f7273bad777f1c0902688f76a66bd75f6473c513da7c836e0113"
        "77b458ba80b4233e3ac303201c871f8b261171f5e0bac2b1d3b8828d87f0d11675a192"
        "b5877aa3f03614f04ec22315e67e799fbc77260d0abb0fc71c80d0e43d009695c8efe7"
        "b247e5f82c9bb73a33e80d75f7b0e49981dffa60f6b0bd112e13e66bf3b94edb7a21e9"
        "116f8b79228b7fc2f593877c16f255a1ab0560e283c63a24fb5b6d8ba230211ef30749"
        "d58496e14efcb2b0b13244a2727d3069b3bac9070fc40a51ec0f06795e9612ba6f5433"
        "26d5ff96041f33bf5abf07c6ca581a9439ac50a87d5f919051fb531ed2227f11a25cba"
        "9df7341a2c264813649a3e7dba0bbdd84baf8a287defb736b493ef61e25089c3628295"
        "fea899827ecbf66e23fb2185278902bfc52a2dc803c15101cf70c5c36010e283c44254"
        "e7aeea284ed63604d118fce1198d9ba54a9fe998449c45d67c378d3a2dd9dee73198ff"
        "0d49538101dd55c343751efa29011f04c0bbe7f17ca9a9dc000b153ecdda84a6ab2584"
        "892492223fe2032e6d5dbeaf9264307ba439244a48e5c850018f5ec7b9a395947b3182"
        "f848d87faac7ffdc04d8f1dc2d86966884d2196d290ca10f7722f34c0cd21fa985fe33"
        "9cd7997b003421a4ffe353a6f8ed9229cbdbc19ba710ddfee996d693e19cd7faa3e761"
        "55fad87b39ad2c666dda6cdd00df7af0d0c4fb46424cefd32e3ecf5c97d80c44ade6e4"
        "22190b194ab70d7ecc641d5cb57eacbfd075e3d89a2fca5dabd63cc888f1b9333567c9"
        "e4647ff87d99b45c0ad6fe8bed8153e412e73380d299f703107f81b56a83a6b00c26b8"
        "76816a7639981b0ce6648b08454329182992bb8ac16beef2c2ff9bef5d2cb6d66d00fc"
        "ff78666478344543618679e32000ef0d5ad111b54d003c27c30e940f7a1b37f886db75"
        "8eafae8c143ad3419ba58f54e8402699daf92ec685d9a76e2d19f2503a488f5d9b2a09"
        "8bb31e28df75a74db0d2a3adda2dc61361f36c67e05d20a44fb56228b54c120015c1d9"
        "17e0750410b08d7eee8437b0e2efe83499e9c39b4e41b17db621ba02fc61ce4f234d1b"
        "9efa7f5234a3d38f99130880b69e3484f9922db6610924439883b96c4c430bfa2b23a7"
        "67ec76c65863a3e0ff86df1054442ceb5c8758da45b7d374d4d5c36b2f8f4752425843"
        "fc2cdde3b2bc3dffe5cb14a0d45d4e92acdc21f14de4a8f365cc14e7b248aefb1a94ef"
        "a778c8e36734447ed5a3bae40661226823c43d8fe757ea072e3caef72ef02bc078a4f3"
        "51ba061d50550fdbc63007aecfe7c9c287767366839e2e810b1ead2b0a3e180708d0a0"
        "2aa79c604b5d838c282eb28bd4df224aaf26103ff1b49a83ad0e0df187ef4f766ccfbc"
        "29d2b7c79a8d94f4fa09ee0a2d2535e461b98a8ef8fda168428a3aec97417cd06e7db7"
        "740e2cd8bf89e8dad38433b608a98c4061951c6c30f23f34a8842e43a24c911cff1ab2"
        "923205ab481e31b3394ded8846c5d5cd1e8c521f9cae14f6ac9af40c9866c389a6a737"
        "4e0c5480d02399a9a39bb1cfbc746552d1a2d15f42fef8fa52b928cd87d19f8d3d577a"
        "5265b1f03cbf07ae49a9aa514b014af3af6147103d44c138982ed221b5a6bb4984bdac"
        "40cd2fc4f380aa3b1c7007d13deb182927334b1af8ccc3f09665214b3bb3f01755afb1"
        "a01299218057dbcbf76aab2a2dcdfcf2aebc9b16d6a1e2e7fa0bd2a714b9c50c63bc44"
        "8301933d541171d4ca3ea5959e1f4bd838dab5848077738c0e3b7dadd8f6d75198f649"
        "90b0e133617f55883ba93a97d97be7f915343d193c969d89046d809c95932f5666dc4f"
        "39575113854e31ad6d32c1e6f643806f5ee69dbf8a2f4bfc8c11df1a9ce34156663f05"
        "19c17018406d3d8214c78f3803182263ad68dcb6a2a65a4e29c656b3805b7f5d118259"
        "fe55a28ca6ed52e8064aebc89735f9186519ba9f2aedabdcd7ef103126cd3d4dc39a78"
        "ec43974bc4a0301543151ccecdcb5737d9fe6bcd86f17f50cb64d715db896a11c2cd54"
        "111fc7b537ca621d8ff66efc79cc1f90a4e6bf7eda40002ec521d02f81967a1d1fc4d8"
        "4135b5f31c068bc5fc4a5a6e5f3038ff64eec1432e003235d62278de13bdd273a5ec16"
        "8c3238ec85163cb10a98cdf94e60ac1337cbfc5b5ef6a27ec748f4214ff63425ae1bcf"
        "353cf14032072226cdfe3c9a6eb4b0df5bba48a8a583688423047e5312580a1ab74d57"
        "78f9c2820212c28451e05f3e3fd875365bd3b2abf34334b8ad7d1b9b2e080a8ca77f40"
        "5064dc00900e839dee34c740b3d6c3a49e66c299752c58ce38",
        ToHex(captured_data));
  }
  EXPECT_EQ("",
            orchard::VerifyZCashTransactionForTesting(captured_data, prevouts));
}

// https://3xpl.com/zcash/transaction/b398228422beaf93113769d69005ce682cf9825baef999a87bbbb695e23a1400
TEST_P(ZCashWalletServiceTxBuilderTest, MAYBE_ShieldAllFunds) {
  // Creating authorized orchard bundle may take a time
  base::test::ScopedRunLoopTimeout specific_timeout(FROM_HERE,
                                                    base::Minutes(1));
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}}},
      },
      {}  // disabled features
  );

  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kLuxuryReformMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id = account->account_id.Clone();
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account_id, 5, 5);

  ON_CALL(zcash_rpc(), GetLightdInfo(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLightdInfoCallback callback) {
        std::move(callback).Run(zcash::mojom::LightdInfo::New("37a5165b"));
      });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        std::move(callback).Run(false);
      });

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLatestBlockCallback callback) {
        auto response = zcash::mojom::BlockID::New(
            3459236u,
            *PrefixedHexStringToBytes("0xc79da7c1700467f8eaa77c8fa416215ae58acf"
                                      "13b207b5f1decb330000000000"));
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        auto tree_state = zcash::mojom::TreeState::New(
            "main" /* network */, block_id->height,
            "000000000033cbdef1b507b213cf8ae55a2116a48f7ca7eaf8670470c1a79dc7"
            /* hash */,
            1787590517 /* time */,
            "015f29879834793579b3eecd6c635144bdcef3ba58ea55e7d19808f833dfb220"
            "2e01883efcebb77313cd9b5cfb687188422b6417b07cd76e2d80e82540ba3a97"
            "f12c1f01e58dc09233a19ff7974a08c1bd658ec1aa4e0f5361bef5f925aa3acd"
            "a9349373014f46038118062d31db8a57a4b593926c111e1ba2838269f5df0d91"
            "b1ed92644c0000000000000001d5ec124db8a1d299a90e423001be38fb902ddb"
            "59bc48f7a514da8566afdcec3700000103d1187b8d91f9b17135eaf11ea773ac"
            "8f2226a7037227c9c24546d63776c65101ab65114517839c9df32720a9f91f5b"
            "e6604f91ffd2193b3a9d16c4ed2a81df73000000000190eb9e2bc82b8b980aaa"
            "63ba44db65328553ba840c38c5011a465efd8b233b2200013e2598f743726006"
            "b8de42476ed56a55a75629a7b82e430c4e7c101a69e9b02a011619f99023a69b"
            "b647eab2d2aa1a73c3673c74bb033c3c4930eacda19e6fd93b0000000160272b"
            "134ca494b602137d89e528c751c06d3ef4a87a45f33af343c15060cc1e000000"
            "0000"
            /* sapling tree */,
            "01e6b34dc50c2aa70c681e21b0fb6ba865a088a6153df790d45150232bb43bda"
            "05001f0000000115233ca4e8f48647786bfe4fe9ed5c1dcadcc7124f5422eac8"
            "af9d21268c803d01f26993b77bc967e7908ad3d71290731368d378c2a6100311"
            "3f9be34ce4c8c21900014462e6bf4aeba1c8220bccd4a2c8133789a8124acfcd"
            "b2c590fbc6b61dfed81200000001301c9a99911227ad85b4a1ca524900638cf2"
            "1845e410312f8b57173b6de7a83f00013dda000e1a152209563e47d7dedd8ece"
            "9caf5f808a9b0bd841709ad46eccc81501e0828ebbc5dcb2be8011aa76b77c3b"
            "7e4a630c587f42fb350b0b4f570344f3270001cb129832ff83e5ab567f159e7d"
            "0c58a04c11074a9d29d2f21b908fd11dddc41800000000000000013f3ddc746e"
            "57791a2cf8900143b86b9ff7b82454626f0ba633404f9305b6c32701e2bca6a8"
            "d987d668defba89dc082196a922634ed88e065c669e526bb8815ee1b00000000"
            "0000"
            /* orchard tree */,
            "01a016cf287616ba3582a85f1c93e936fe67e97824cb4506f19acda68365323d"
            "25001f0132fc3355ab6a752178d1c551c3918b1809794b48e6fb4f654f4b4849"
            "96f6c23301418e2e3a14692f3f420702037508ac717285ad3f4c405a8904b1b1"
            "08a772762c01c2cf5ff0b7510634f9f2b259a89ce2d6846ad2bfea07297583d5"
            "d9f0aaf2fc2100000000017f938e1bd2cd570bd64eb69f418fadb5cc31319263"
            "dfb14836fe5aaaefce8710000001c1bfa72c7fef883fd72bb1339f5fdf1419dd"
            "514850edd5b7737563d5d47b7e0000000001f1294ce1ba5cd0625efe133008fb"
            "b34b61f8fee5fd47e84ea1e3aa6faf72d039018e1e8c93493395a08a8d30ba34"
            "9a6c858ca13c4bb34b4f214f99afe7e420452f00000000000000000000000000"
            "0000"
            /* ironwood tree */);
        std::move(callback).Run(std::move(tree_state));
      });

  ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
      .WillByDefault([&](OrchardPool pool,
                         const mojom::AccountIdPtr& account_id,
                         const OrchardAddrRawPart& internal_addr) {
        OrchardSyncState::SpendableNotesBundle spendable_notes_bundle;
        return spendable_notes_bundle;
      });

  std::vector<orchard::TransparentPrevoutForTesting> prevouts;
  ON_CALL(zcash_rpc(), GetUtxoList(_, _, _))
      .WillByDefault(
          [&](const std::string& chain_id, const std::string& address,
              ZCashRpc::GetUtxoListCallback callback) {
            std::vector<zcash::mojom::ZCashUtxoPtr> utxos;
            if (address == "t1TaxLKgMGkftrEskViMbgDeVRG43DfvdYS") {
              auto utxo = zcash::mojom::ZCashUtxo::New(
                  "t1TaxLKgMGkftrEskViMbgDeVRG43DfvdYS" /* address */,
                  *PrefixedHexStringToBytes(
                      "0xd78797b93c196f10683481e1299f56d11c0cda7e3f4c249912241a"
                      "8f3dce1213") /* tx id */,
                  0u /* index */,
                  *PrefixedHexStringToBytes("0x76a9146a8b27a8c0fa0e9bbd96dead02"
                                            "4448a56c2ca00c88ac") /*script*/,
                  55000u /* amount */, 3459127u /* block */);
              utxos.push_back(std::move(utxo));
            }
            AppendPrevouts(utxos, prevouts);
            auto response =
                zcash::mojom::GetAddressUtxosResponse::New(std::move(utxos));
            std::move(callback).Run(std::move(response));
          });

  std::vector<uint8_t> captured_data;
  EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _))
      .WillOnce([&](const std::string& chain_id, base::span<const uint8_t> data,
                    ZCashRpc::SendTransactionCallback callback) {
        captured_data = std::vector<uint8_t>(data.begin(), data.end());
        zcash::mojom::SendResponsePtr response =
            zcash::mojom::SendResponse::New();
        response->error_code = 0;
        std::move(callback).Run(std::move(response));
      });

  base::test::TestFuture<const std::optional<std::string>&,
                         const std::optional<std::string>&>
      shield_funds_future;

  // Ironwood bundle creation happens during signing; pin the RNG seed from
  // shield_all_funds_test.txt so the signed tx matches the captured test
  // vector.
  OrchardBundleManager::OverrideRandomSeedForTesting(
      kShieldAllFundsIronwoodRandomSeed);

  zcash_wallet_service_->ShieldAllFunds(account_id.Clone(),
                                        shield_funds_future.GetCallback());
  ASSERT_TRUE(shield_funds_future.Wait());

  if (UseRustTxBuilder()) {
    EXPECT_EQ(ToHex(captured_data), kShieldAllFundsRustRawTx);
  } else {
    EXPECT_EQ(
        "0x0600008098b684d85b16a537a4c83400b8c8340001d78797b93c196f10683481e129"
        "9f56d11c0cda7e3f4c249912241a8f3dce1213000000006a47304402203ecd855a7157"
        "62ea5bb619405dc9fc175be282c8c21aa9f1247dc2a7df655ff30220406024385bfb37"
        "0e915365ae1b117ce5564b7699c3be54d163d8268ad1f8c2280121022974d8433874e3"
        "18b47d6d3e159583803784686b2166229e74c92dd266e67e44ffffffff000000000272"
        "309a8c1a527f7522fa6cfa6197ba6fce5d35b14b6cc6f2a36340e99f89aa0fadb4984d"
        "9c79e708f24f5b18bc86b1b3df70442cdf2697af4055b9d9c4fd982a36add9af365257"
        "107ed0003fc0fe0e8870c88eb718072dd27e6995ad05ce3239a8ed511eb1065268a900"
        "357e02ef6a28850e6abfe07b37ac978d552e3e3acd04225c3575daf43f69c346298e29"
        "ddb75fa2479b2ae757cd6a2236d8f68f447b8ac576c8984442189340872013b8215750"
        "0a8a0c7a80cc22bb9b102ae4285b82ee07a80de716d5e67fd1c391645e6fa28d92466e"
        "108443f94eac732e68a508e9648158b847de31eeb2765cc901cbe588b3b9b357bf97e0"
        "6761a19b4542b8f7ca1ccee14d50c0205511b7f8f2838e060d581522be1025f5b36f74"
        "47a3f182ed5ab650da7a801e65a6f89821e1f7b1da353b5f202ecf4a1478a62c3544b3"
        "97cb1b3584e992888cf428b3d4ac6b0100bd2bb2b5aea20e395abb8aed13422f18cc0c"
        "4f2e9006ecaaec08aa1293d30e1b1b3b13ca2c971eca452158a156a5824f51e11d042f"
        "193a2000e63353a953dd0d36913504780711a340950e6ae08ee98c43dad34751c1ba5d"
        "2a338a731b7ccb3cbe6e9d27d264ec5c6a1184f7ed8ba860be34c46a4da8b893d3d5e0"
        "dd392dc2b15935576782d50efda03068832ecae87edac59bf9d1ff2ab6c43915b64547"
        "f7ddf39fcbfbf6ba2514b0b1bd0816b138228b3640f9f0b8a581a37af2ecb50785ab9a"
        "d915003a83b4ee086daca705ea5a85354489a8f09bb99cdfa18067f08f96c83c6a0a75"
        "5c347ea9091fd0c3b7ca079deba15c8ac8204ca761407ddd72ae2026631ff1ae154b7e"
        "af4d7f3d0cbf3ff13453721b9b59437d45eb52774125a6baae6bbe6c0225cf5376a87d"
        "3f57f990b6fd3da4faeebe7a81e80d28f1dd6e72aeb6c2f77a5a9d91ddf092c8ecc77d"
        "1932cf9ac38909b838d3e7e2a338db22cc7b4b83fb0389a7b918b3b992630678118c80"
        "4c05187638d9c455a8e93273833d335ecc47439517ff6983f279d7061b257baa777dd7"
        "a30893b501d2560b38a774fffe111fe65c44100a3d05290ccc05a3224effb92883e94e"
        "a2f0e21b1ab72a408fab46899dcb4d3fa8a279934cfdf6d1fb8c013bd9dd82f33585c2"
        "504a63b62ef19371cf40e6a980a090b406d707c364919e0f1113e0b7ff20eda18485f4"
        "a8e34625a13f1f905ec2a831eb3a20ed50ca95a59b35dc847238c77c1eea6effadbca3"
        "1dcbdcb80a279a18e1e450425c05a561c9a8e6a6de79bb524e1ecb694fd8bf327f906e"
        "d145a9bd9a326bd6e57f74272eec6a5b5a2af821cf27cd6cdb74673a8b70502f7518a2"
        "5828ce7ae17fbd2c8b9609c9a905dd309224e4eb163e79da3f0bc38c6cde88777e26b3"
        "e6e1ec760590ac3559e0e53152d3c587df7f6ef0805131b27f4fca90deb3e31dd038b1"
        "43ba50d76f63d9cdbca57f4ac2085f2173e9d6e4a84489e6c44be47f9d68fde168f9a1"
        "bd200142a98ed4c421c9a6207a4321e3c4e1400d25a8ee9f221b4b252510c2c06d1915"
        "275dc2ee6d9e3f355b5f741198898ab0569b8edb5b1e9c3a113e17fcec882c9320eb02"
        "3a3e885e3c9b6a1ee69716142fcc3becc60c4d510a5aca66eefda720563e8fb6657890"
        "17abe8ebbde1e705cebe1fc6204640a07c1e7b741e42912d152e9a18be02c8d00c5249"
        "6957ed6e3c2534e24e7fceb8bfa734c32227eb12bff8ade01dda31dfbdbd20c17b18fb"
        "6547ee469db77eabb85f56122fb01fd6e6acece0b117090fc4e5b8c9c9bba0688c29b6"
        "a76c598c67af2ee54b2e9659456eca5b6a0e1705fb147b36260b44b30266bc5d211d85"
        "4b1f5d3e3fe857b1fbe88c7af8fa1dabf1f4307bf5d2146656d0845642ea7124f41cab"
        "48980a761b0963cc20a2e1e32bc270e424df8f494ea84c3f0ed1af9f9af642fae67b8b"
        "2206c799a5e9a73874fdf7e0c9c11b33275f4559e1122b013e3420916205d859b96ad7"
        "3c3df13e2633345da61e53266c45021ecfd14802c8d721312469f7483943e01697ee9a"
        "6f4873b3e964b01fd7a21cf285f01535f066f550a447479085b330dfa9ff4c593bb480"
        "51448bcaf65341965d921b23bdd51e873d8129c6533d2978d213dbae11878a66e77404"
        "1b60bd8d99018c93e342d8939d3a35f5384b75aa1ec2fe8ad1f38ac0b2c937cfa7264e"
        "f4446416d9ebc89c081ca3057ae2123e6ad5d6fc1b70780594051a8745c0435bb0f468"
        "91311a0de8727376c9a6bc817daae1632ef6baba43c63fc7f530c59ae3c1ca1716be00"
        "0834c4e2a8f47f80c1b095eda504da0011a4f2f245c53d59fb63dea7ca07c063ffffff"
        "ffffff584892f895782f57de9151b70bb3552875bdeca10aca40912c6da07e2eb6b50e"
        "fd601ca714846d4880ac0dff1884db9145ce4fe3cd1242f414ba3034d21f31f43318b2"
        "a0aed4653eb3eef00f3015ca64fc9c8f888c9841d12d0f81fca739f8685e57a86660f0"
        "3ce990f0972a5b2bbaa3ce593842d0d98b233c2c2a86a2f61e7fd600b0664a59c21438"
        "2d54e243f697c879d50690a58dc884e9b6059bebf48c2fd1b597504f30859f178dc2ee"
        "07eb44204c5ca476bf2891d969a1e402c1293a45f08021c026e880b64555f483dae69b"
        "0df0b554599551383e51a912f7b2e88cf2eb2382a5809b314731ce2ae2e41c55ee26fa"
        "19a09912e998020366221afa48a8590a3703dc36e27d1466a3e3fa886185fea31eef8a"
        "9c57e61d0a997d2ce52f2e05fc0be09d15cda0d8507dd32159138dd660752b8dde12dd"
        "206934b14a44fab3c9769ac56c2c7a00156dfd106a7200583228b1fa59485729676803"
        "1c56a53278ea6d957ae9321e3592e0513f1e83e567fd1dbce037360c667d40c8dd7075"
        "769daf000964af70157ad0db6cd303eb1f77b92342343947ff9f28bc20f7c7ba03610b"
        "970b18a3f8b5af304bbf1f933a358a240ea2fd8cb4100b952d0ad4f784bd2566891863"
        "9d033e19a2ea25ebe6a4ba6f6beebcdfe2a80d868e0ce3d35a102aa75ea2b5880595b8"
        "315c995f63311528576fc0824eb9404d9b35a4523a08db91320183902fc0624e1a095d"
        "94db510f64ca9eed5a9fbe271aed1650d16bfd4119499e33a7151483907f21ac5a0d6c"
        "04c227c65ea96c1ba4cfbae41e8809ec4cf8e1cd398a8a210bab68ec04e296e89fa709"
        "995f3a5d57f784549ca2b382a659522a74d90ca38084a23712dfd770d9ae71f2a6d5f0"
        "b8bb54959575afdcd10a69ef547df10ddb345e59aa96fd8e43764ce4de5da82680b001"
        "6389a8bb6fa786afe58bb16409df913e9ed4c30cd02dd30f73cb621fc8762d318b6ccc"
        "69f37c7d38f28654522a0577cf451fc496ff8d712b8c83c82bee1e919b45b4c8332c2f"
        "133926f2a0de1d6a489a79a10aee0279d2eb3518a30cad188da5b4ffe7b37450f848a4"
        "70a9803a423db0a299d22d3ea2364f26705610a6c03750df474556f6edadc3b9c0bb8d"
        "32061ce08621f7feabd356c416f0f0879bd1492af507d0ca3bbf1794f5a15d4581c805"
        "ace5cd00fd38509390f78f5d4021e08c5e88896c2dc1daa02231152f262b2a0f85c1b5"
        "5c4b97a5cd369a676da93d96193ee149a67a8285592517bb072e374af6cde4a2f5a065"
        "eb495c4ecdff98cbbc53f0a665f03d0ddf8ad83018906217950a04bcac0b4d69486613"
        "61b8a6fc1df1a983678863eb3dd76041788d64b30f9680d35362888e837f387561e48b"
        "a5c56b0d900d8bdbf6585c00ef592302ae989fab6e358cbb86fcfa2db525954d506274"
        "270485d7b58708fd2e5ca9e7f79014e18c405460976b41630748bf5d4228e1a81604e5"
        "8e2634c56e8d7ca486a5c32bd5dbe74b27c8a9f985d979ee3a8e9a6cec28662aa7a2dc"
        "b96a798576d2758d34817d4ea4e5ee9019eb493bf9c227a2eb80690c057068f00793ee"
        "f701d93b6fb6ba090481f2d9dd650c4510e978dcc50f0bef29037216c532c635fc03f9"
        "b3918c6fea40ef97d997f3e1a3ef7e3b520b5f8795b8976335e5931b6e9920850bf838"
        "28068378ab63e351de7905ecc9deab5deb1ed9ba5fbd142a6f45696d7c74fa2b357278"
        "4a60c0c1c2cf3f5cc4887b97e42430b69364d49162d85459d448144e1eb509dc22876d"
        "14300fd1b2adaa45aa3fba8038cc10f9f9c9722f59f5482aae97cda9467a699abdc7db"
        "1bfe1f6f9f1914f2ca536297d69ec945070c5dc7ac01a37d47fcdce405dd8bdfd321f6"
        "69c79d26e89fbcb4eebc9639ff9fa3e1daf5d727cb3641ee5708fa358079d90e5d38a6"
        "6476a84331f3e0a0d96ea65b88928a75b8c4c06fd086c2c77c9a142071d261893fd32c"
        "84525d5e5f4fe7a71742b6276c8591845359ae2e7f16b8dc48b073f44bcad5e4fd409b"
        "0915d455413577a645aa245e9b709a8f92041ff65abd256e3e3d3c40b6b92b8678a071"
        "394deb74a3ef62aff0c77d5418d6c0e0a60306da52d99737513860c104d35ef75281f5"
        "3c365f58064a9c9111741219976c1f4f23367a99b5ef65d2124c52f2b6af9b6f8a692f"
        "39a37b8436204d8718d3dd7adb467afa5834b22f8d0cc7d9e99c6076e1836c4ca497c5"
        "d5eff3e30cc9b60dcc819affdd3132b395a2e51e8eac3c6cecff9395eeb28080d5fa37"
        "d4ca90d411bed23953805f2a6de0014df82736ef4330542c269ab48c3fc1e6e126367f"
        "42b3f352a5c4c4087bd6ec87d0a0db93f15216c1be4a1a4b9cc6e77ce5556278938cdb"
        "0f846e7ec782dbd7aacb82f84c1fbd9b9467f189c30f45c6899a692e83178b657af8ba"
        "b51db2304c362c10f28da7a5f679cd973ec5199d23ddb16579aaa7767772b887c1a3b2"
        "cad8120adfb71bd581de79596cf40d0ebe7e74a49114e50fcaf2e94f3523807489647b"
        "6514f2070f51abd9b27f8a641b22c9de6f0d7fa2d68db5924806b0d80de4ae6be6055f"
        "156dbbab607c1282730efd0da2760559eaff13be1b8982b6abad277f6dfe71a3530491"
        "fa38519bf8b30d3dc1d04301347df03057768143e0ac81575bc3ca5e183e8543251667"
        "8a0eee0eed7a34ca32b609abaa74af6084b0707ff54a57cc1a3678440fd77042ff569b"
        "2fdc3c0300f9f2434d8650086dc11a0089925eee33e5c4b94dfbbff9ec3b978a23e10c"
        "09f2215630b1f0c987db5bea69e22f9192d170055f8ed4b452ff2945ea3822fdf62684"
        "0908b1b3886c0416729a5b3ed709b8191e5644f157304ddcc3510ad48f2bb4baf402d9"
        "8bde38c756247ba07252d38a43cffbfcb5b5aaf95d0a643ab241ec035ea1c979f98cb5"
        "928da3a14c5093e5e55c9b59bcab90dd44373eb51d9c6a09d4e89c870ac998ebe13e82"
        "adad490913a7f4b395443a5b53b735f6933c992c8a1ea37705d4dc791e251858ef1d9a"
        "e69f64edb00f3833e0246113595238ddb77a2fc4ca253027a80b8763e2f6d389800b9e"
        "0126197c59dd75bd72fca70418b62b1bc89752cd3777edff6f62f83eb247de1b2e25e1"
        "75b94820c556b0453f81e302e9214cd41bac4611175cb352a27b8146348618a9080884"
        "c61a70b06610daf1bd6894210ea4922d15fe647dec58ded746487df22f60a7a2146e4f"
        "e14c3d9fa1853a91ea6ede45bf1d6645b8328836d4522c1f971b33e68ae3cc547a3d3a"
        "d67cef1c9591a4d0a8a21748ef21c938d2fc39559a2fe0b4eb101d71514c22286e4211"
        "78d87f4ee3624814077cb03cbafafc6548dadbac183b87ce8c8e3ef710888b93dda155"
        "1933397934f7ad98e49b71e795d9d2492e9b2f85e4e9bc19d32966917505ef12592dd9"
        "674402320e8a4fbec357572379f73facf0f215bfb89721ce943925c7f94506391f948d"
        "7779ffb1c0ff692a3cb1fe62e39895ce07949e000a2dedb5023598f164e56c73db6b78"
        "db8b8ea0961c14becc4404806ab26f03233c3412be1594f03112c47a5b3f7c6daa6ec0"
        "0dd2bf21345d3c157acaf2b6d904812e68f7ba6f02047fa38465c442c1169f5894f75d"
        "59ef115febc6f1d9484e285e0a3f29321848479a61b232c79e6ff6b28ddc7501b55f1f"
        "961628453ceb403e67e1497deb127eecf6cb1cffc89852d69cb4e8c26376510a5eae31"
        "f894816315c1418b054240c887551166b7651142f915e583112658aadc973854a3be34"
        "1b2d37dd9a683f495e1714839cc4711eb08e5e876a257507fa9fcfec09ee5ef0a010eb"
        "1e7119b0b946c98f70d96cea920d2b08ac9b487ce9934fedd016293868bc3670382205"
        "a44abf6b9a27337f3ac3ad60eed63716006adcbbb6c06fe1ba64d439aac007ad97e0e4"
        "e7110223c6fb5b8b4ce146d5c04e69b0f2fb25918e3e99db0f3d72e82749c392b899e7"
        "f4ba59d6cd4fd5d48af5cd9f4d054217d2c7259b6626100c1b96aace4dfefb9e33a028"
        "62618a9f19b3ef5da49729c10df3d56bba140507639ee7dc0eb64004c736321d5c9603"
        "d18b2e982ae8faf32707980ee1333d2da6523e1008b25c5fb30b7a201555f7c80a7ae0"
        "ba5d95537d896364d348fe5a2699c1dc6834cee0fd43fc39dd0031866363560db2837b"
        "a7ad962393761d4e9a19af0e18a4e45bbfa3027a2a223c726ef657dbd594166a16243c"
        "3837e74d3e2a2699f7929e79818e0d53f7a309784bbc55df94b8dc45eadd670d69c143"
        "686ce50b7628d9ad39e0b8ff74d650fea0e78d7d643c6ed87dcc826f3a16f4666954a7"
        "024fed261df3539ffc8599986b9d1697948dabb324f45bf10934cf1038543dc534d2c5"
        "ae82b06696a96a064ba3d5aa9568d101936cfcd7224164f187811b5a020772a9a06274"
        "92a49883dab5f391c498ce062b67f576a78106e85d52ee9230c315f31dd3d75d84c43c"
        "599d33703f3c434f72f07c4095954c01c9a874a7aa16eb23a1bf21098c46a0a44758cc"
        "3e7c98a0a8bfa979326f51f73869718ed38a5a8708abd6a0522d2619098aa87c93ec65"
        "3b69bdc26f3e9b916ef48e10cd0fd250b33a7e003fea0484ab0a13f23636c849376be3"
        "1eaa2736c1c8625c29ec38d17cc037db4f5f342e610670b034be89431e571e262b4c8c"
        "5f846246df3ef6e7fef804298f95423ed057089d33bd19aff0df0f560212b0d648837e"
        "4844fbecbfdc9644306700c1691002be415c6c39ba3066d8105dae2e6d2a11debed37e"
        "ff4921e20b17290a73e449a81753d66e6f984bbdeb400c89d6c5ea04f69150ebeeb5a0"
        "eb0300facbc22c0bd8c07f985076dd742c903e390f46a7aa82b14fb00737340bb76706"
        "5c0079b272d48d75e6c0ac565b73db7fabf558cc852483877d584693d14bcf237a1fb1"
        "c5a3405069d3508898665795538d6907d473cb02399d2cdac4910d5d3024251b0c7496"
        "9a5735675cc70614d9ce69133a628dae978641ca6c62b972a0251e7344e5a687399cd5"
        "f778e0349d0a6c2c2c73b40b1a84ff3e5a6cf0661d9a143a645311c9c122072895db9e"
        "381a6c4c77bd0fde391ff2e7130e94c4bfd61c2e2007712e24d6458f483e7a87efe5b1"
        "45d38d1f303bd4de15685a46d7bb6475314e51d6e4cdf12be2d5640e7963b4b16475ea"
        "98ee65046d6eef37ba186539e90946ca0fe1a87e12b0bd08dfe2c07efc7477ceebe9cd"
        "a7204f98c77e7deca05110fb45f73a7afd5dcdbaee5ac7c0f41b560fe415ceeee7190a"
        "8595c5ed0effee1944a5c91914c34f5ed5cc12e7a5bbbe0ab209f1c9a03176d87ba97c"
        "f71edadb20151ed4033cb8ce1352b926b7d69b76d0b74fe65e7d8f7a0233a99a140dfb"
        "332e8a98252f533d93e984c2c6be1f8f2ad4686275e09d9e2f1148c6a958a985bb1e68"
        "db074045fd95dd6beb697f73601d3c1e89428d7dc2fcd8b07e48bf38990102e697b787"
        "73dfe4f3b8bcca7491d647b329721c54afe5a727051992420a9a0f31294f08e62239bc"
        "33c7631fb40d0d2ea401896bdebfe8a728dd382fb7881f7532afdc33e5c6a6d2dfd209"
        "d7bb1288e6050d46de2e6b62d523062cd724e4407729012578c22f9d517eff0be5818a"
        "b8a71b80c8f699b053b06e989512a74f9d07048948f0f60f53ee7e349894add7ac6794"
        "92dc78d1ce4278c323c97ed58491dc3f53484b7899cb7278086cd46412ce6d6e5ca5c6"
        "c4f8435fc5c030f9d09e979c1166880bdd36b2abac97698eabc05f52e4eaa2413c3bc8"
        "4168a8f51b54cd16721a7372d0384fa151d50bf2a9a358fe1f6a763f512f0cd12c7e33"
        "77b795cef91713b97921bb74267eb6cfbdb8a5d937c4d45969a772e7856578fdb6fd44"
        "96854538c8027204fbb82107634e6950462125042b74763fa1dca1e953a8f6c65ecad3"
        "022f381a8eb2831bd74ba29feb244dc2b93f3c2cf19b4aeae267294300f4f553130e09"
        "56127aad770e1db9c9dd7481166ca8e4f89179e186897df5aa2c9adc653e3316a4cf40"
        "83a0be2c9915a8932314fb69c72233072576e4ac7b99c6dae19614034ddc3a8deb0f24"
        "49e36239e13f456424e881cf8c186b1285b78c0b56c6a11e9bfcf2cead6008086eac0a"
        "ec991b128de39f300538f9811b0c712300eb775e10d5d644ce8a57734af0281d3bd7de"
        "a0c85da95e25d71a3addb2df7d7d3ec0c2070368adbd41a870028e4905b7306f46abfa"
        "b504a90a6d295cb43ec3a70b93e92e4a47abe17ed6f68de6f2a7b59eb057cb70dc7223"
        "faaa2088cdfa55b06b769938e32e7060e06d31bc45997461901257e37ea4b621f5338f"
        "50c3cb8925979c79213f42a8379610123aab380477177e93ba3e176d85d28d84c0921c"
        "db12eb92d404bced10c0415148678275c2eef4af085a41825f9bd7c83d040a370ff99b"
        "162b317ec8c20256a4f04da9103205134f6053fde26e3791eac03bfcec011aee81ba15"
        "b5caf13e7b09c2575520f04798c76ec883d4340e646d9925902ec7e01e6be6390019cc"
        "a0f654333298e90f45c82e08e4b88a6aa8e29204dcf12a8842f67e480f97c19736e1d3"
        "876ac36ad2bc164fd0a5f260811fd4a2e38956e297172309d61aa3b9412e4f533cbff8"
        "097cf1cc2c08ce75c48a8ec4866826cf18215b74adb608462d9117ea895367e8adb337"
        "0aa813e338520c34060cd1182d6625393f74ae37d8ebf275fc5fcc7788ff5e623867a8"
        "e337c19f9288e6f8998e387909a0c5f83673277a756a699edd8b0ddc963f805c4d3e1b"
        "608667359a41cad507c8a4b08603d389c8d446065f258eaf2b16edbbabd912fbfbc355"
        "c7f5df384a7f3ad59ed721cc62d90243273939262f02029372102a90339875d78fa1c7"
        "3abec942e5907c2e956f6e19ca5d199729a2fac0f4787f2ca69af8c61b83c91d23641b"
        "0bbdc8d62a8dd5c96e0652123fdbfe61edc9cab23d83cf2c8cdb11c33463f23e603fc7"
        "092e31d9a4ce7bf9ce82ec9daf0f0e6a044a0a8e11499805029c41607f45a4001f1ede"
        "638431ada0431f8753232db8fdf6fed50b9f844e8517559c006d678c56670a5b998729"
        "ee9a43827c9fd352861ca3e39adbe87c6f87bb5f3830acf76c26fb369cdbe8b61db15d"
        "2c43de36a5c3ec0b59500f660053bfedc31363961806cb60151b4423fe485c92f270dc"
        "93612ad86452b86237b0002996e17659d6ef0ecfca2bc026062185faba87adab500ee5"
        "5ee9623bf4fcc4eea347f7d053bed115ab5a2b12d8557e4eb8de724b738fb3fd849a05"
        "a9566ab969dd8684f03b8ebda8696e36b8a01e9e9fa7fd68b8fe7d853634d0bc44dc5b"
        "f2fbf9406b299954bd99add31ec1b494edbc67d597d706fbb73a695b3fb446e0645514"
        "5c2d2aac8c1d35e590258fe2a5cf79af2968a3550b6901e3eaa7fcbcac1c864e4994fe"
        "9f007261e6cf2ea86b22c340aaae042f1851137b894707df168f8f06871a099d924292"
        "e1f5df1571d6f308ea6eae3935e5828f1167802cc9d00f9aa4d7589accb207291db5ec"
        "36d01c6c90c941028883a1abd8864739384b052cce93a3f852d6d20c5468efe1099d57"
        "63330eae10523ad2762d47e5bed173c7e212acef4922fbaaabe67da92d0343bbb9d178"
        "d449842472ec2df5437c688ef94e946e4397fbeeec698076132a1d276d78829121c6fa"
        "13824b3e2ae82b80c458499eef70c961e4967730f1db483427f044fd30c99e06a4ec9d"
        "42b8c153a2417d617ab44033dfad74ec9715bfa50099f860e4c73220e9aa57498ab10b"
        "df8df21c9cdffdc3ee6cac9ce6a2ff68651de11d9f781aee1aecee067fea38f3ce4de4"
        "fd27e9d469f5c817c5b8ba89fe170b4e47dce612718df97bc8b6c04617fa96f383d6c6"
        "6ff0d3c0ce842b73d0bada3dfb9f505710a9c9b1ff517f904d3b6e35364ea8d3ddcf6c"
        "08dbb1c91db1042601d21193ecdd0dc953843f0e39b1ef6a5782d86d4982065f10d11e"
        "f4fbd552ef3acf823aba925d1f35d6ea3b3f1222cc39660bf91d2ec98e0a862d8a9112"
        "0e0a0835361ebbe406024fa72ac6c13aa2aea31f4eb3a451f80b632e514c8c0eff6d29"
        "64e401702007b03e1ecf416dc7b7d911a220de14d8deecbaaee68b8e4578102352526b"
        "db41a05ef580b4a1ecd513e8da1fa35a9136c44e8198b1fc4b90d5b911fca992bdede7"
        "45763c65578f36689c8dac57fdfa0775507e11f0fe6afd44cd0ff210f94a53a531dae5"
        "c5719cde68dc5e15141745ecc5ad46078e0360693950113ff4c66ab40c376267612de6"
        "7b93d736d698d0dc79e96fac79c9fc9d07b00b26b34a1ddf77268428b0f058f53f3d42"
        "22feac284928eb27e2507ad0b6ec2a182360cd56107acea20cfbcff5effbea7d529d35"
        "5af5449cb0df0949c63b5984da219d16cc5814a826eab2c80c6ed5a91267c7207fa9f1"
        "fec8c658d8d7dc3916d028d608ab2b67b7ac13747c71a43906a2870c30005694c28b6e"
        "adaacf3d38aa5a044c9e1ccc74d03be143dcda3c4edea2b1e0070067aa442dc4067dd9"
        "62a9542914ad0396b7886cc7b9c3ed3505d0ff66025a2b36856df25f06ea261767d083"
        "e62b6bdbdebc8c7e1e596a3115beb819f511fb09a7b0fcd74bfcb61a45d0112ce11128"
        "783b51ec7d393c8a69165fd333c5bc04ea2837e9bd95ac94d2258361f2f812f6ccc051"
        "c03d3dda1ce2b3e553241cbd86f00b6f03a6891b9812d3ff24c2f525a664bf5d37f930"
        "9c1e4fa8e33d4cb667406f54a837c6189d4d8079e70f6fac09193886171f5e0244485a"
        "dac7492eacfa584a6cb4a515c94eb68267cabfed6302fb09e93a83462864b11324e9dc"
        "ef94d043978ee7c4bd7b00a0764645a10d091445bb7cdcc530816740887bfada2dd4ab"
        "3fe58abd007d28d7ebf321f0dc8d1311588c6d680568f156267b5186109b55d9196ac2"
        "c9a0a6c19ac31421557353fd0ab275913b99771dbe77f6b9eb0b49544dfda55cfb5d92"
        "bb39d9f794c6b6e3cf3edf38e7f628d604dccf858012e754b30076ff551603f3f8d503"
        "e0f546611c1fa6331d01470795958878af0225bdfeee23877a9277ef0b1dc655c6e640"
        "96bcc62581452ce7edffce66ad0c0c678469fb6b887634955021fd54411d1d50147f51"
        "281e5bea93bc0a0a7b1e613ac221b25bf431f020aa53741ec57591ca91809cf212d96c"
        "e0434973f3978401df3724a720fea4c1707e69eb115cccc13ab632792a09781ae70f85"
        "e46d5fa3b2d0e467afc8cc04870c5ebd81a68cc41ef95b7f21af2281f19ebdc9d97cc2"
        "8fb50d1cd4bb596768e2e6d8416fa02a5636662c450cb0ad19367a9cd609da5227156a"
        "898ffa99dbcdc6683b6e99515ec533d627e50f00a89a3cad535cf382b5e5de806595c6"
        "85854c51228d5c7229925d5f0372f44b9b15bc4daf1decf6c6ad43c2a1385c9e6ad38b"
        "7c58e7793317ca3c1a9cb701abbc8b4fd7199013200b1b9bdb745b3fbff6c6f1c79869"
        "6968fb82497c7ebe9c6dc4bccb566ed5031b220879a246c265f1003a069d84b507af56"
        "ac4a322683d6cae413fba4fbc9f401c9ba44290eef382b202086e0f9b4ab83ba3d0abc"
        "9f08dcb4eba06f48a4762e155e27b1147c81cab9c02f6a9fa5c8212fb45f1d92f8add4"
        "40d6a02973e54183b1fa806c981e9fb2b797d561db6dcb9442b99244c54819e7c3e0a8"
        "5b9a6c6788642db11480b127523da0e2b1fe1c17742e105cde93c7cb99c1ff26841d43"
        "ce9dfe278e5214bb09cc702c9a3df329e350614bd092bb10f07ea61c91c9d7a74e4a1f"
        "f6ac9d8f2dcea586ce28546351cdedd6b541ed0af5b69c6bd131717aac73bd0f3e677a"
        "ffabeca012d929afb56ca80ea9de62ad3410c59d7fefae12e9be92c44f53030f948de2"
        "d58e0b1871fffcc31ebd0f9e4694d23b25f63201ecc8e14fad2b8353a07adbc5ca18c0"
        "48c880d98f5acea0f386e2e17c24837c8d13eefedb28d3fe9b39ecc24a3fd9e9827d7b"
        "4550b97ee2b84d4dc81dfa0308b3efbf7eba97546f26934695411e7d73d009ea9a3564"
        "65ddb6e09beb4360aa8010c102f4051285e5e48721d0f09701497dfefecc9f4cdde118"
        "4e253dcf3917f02615e3ce44544696a9ed9317f79f4b153507685b95f453c77dc1cad4"
        "d9061f46363b8537bff23efa1081506c8250983a328f0a1e9d0dafbb8bade5e537af8d"
        "a31009eeedac0dcea0af324bef54afea954f438c207ec9da4ad91ae84f4ba8807cbe39"
        "23d26dd995fe90e06e101e511eecc9edd01c3879c5caa714f210526e73da87a0c1a0d5"
        "1a60c65fe105d1589ef404c42b51743957b5702dabadcbd0ffbdb6aa5f69f87039d861"
        "9494e21180462de9a3741b3deecbb821f3c8eb36b313f8e51d2ae635a4629b5684beb6"
        "a4950b16ca2001b10f473ec3cc807aaf1f906386a2316551d77d0e5676e2b0d074e4c4"
        "cb3ca25bccd24ecbb624b79ec51acd113b1236fd647db6d924860f62a1685c55d66455"
        "04f5f2cbdf4e524335c3f00546e7e1138ff4ec86bdd72a724243f057920634a88a9826"
        "fb507a369d28f948ce5e2f999d082ef833871792b6dc505301d177b1c5e34e345a3cd7"
        "73bf130eb5eeea1b6b208d6accbba472563ab3297a1c5a34ba8012807483ed8765fda8"
        "458fa4d7f4b73fa7142b99384bbdac8ee12ab44a2140e9830dcf42a02063ddf4bcfe97"
        "0c397131",
        ToHex(captured_data));
  }
  EXPECT_EQ("",
            orchard::VerifyZCashTransactionForTesting(captured_data, prevouts));
}

// https://3xpl.com/zcash/transaction/aeedf7db7e1e50b44cb73a658e57751a4142d7ec1c402fda2eb038e617de3987
TEST_P(ZCashWalletServiceTxBuilderTest, MAYBE_SendShieldedFunds) {
  // Creating authorized orchard bundle may take a time
  base::test::ScopedRunLoopTimeout specific_timeout(FROM_HERE,
                                                    base::Minutes(1));
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}}},
      },
      {}  // disabled features
  );

  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kLuxuryReformMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id = account->account_id.Clone();
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account_id, 5, 5);

  ON_CALL(zcash_rpc(), GetLightdInfo(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLightdInfoCallback callback) {
        std::move(callback).Run(zcash::mojom::LightdInfo::New("37a5165b"));
      });

  ON_CALL(zcash_rpc(), IsKnownAddress(_, _, _, _, _))
      .WillByDefault([](const std::string& chain_id, const std::string& addr,
                        uint64_t block_start, uint64_t block_end,
                        ZCashRpc::IsKnownAddressCallback callback) {
        std::move(callback).Run(false);
      });

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLatestBlockCallback callback) {
        auto response = zcash::mojom::BlockID::New(
            3459279u,
            *PrefixedHexStringToBytes("0xfa032aa48ec4c686e744350678c8d2f372b496"
                                      "3fd95ae6a7873c0a0000000000"));
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        EXPECT_EQ(block_id->height, 3459275u);
        auto tree_state = zcash::mojom::TreeState::New(
            "main" /* network */, block_id->height,
            "0000000000557b70290b2bd4b5065457a408288140de85c1553fee9c3d6fe4"
            "d6" /* hash */,
            1787593109 /* time */,
            "01da30492163078da60d3056c85819709bc5a90e6eef8887d25c1fb7fd7281"
            "da2b015c3a0791193b8f88f215bd50ac67ffa45143cce9030dc9e1662f2010"
            "ce4922381f01d4e26d4f8d68a8437462f8f25ece7de09a425ceffd53863053"
            "95420fc69ebb6201aa6d260bc6ba6d8dc33027becb6aa1bedbc91267ff2728"
            "91166b2266183e8a0f0001fabed41d6543301f233009f057814b81eb96ad2f"
            "8778db16567ac539d892072a000000000001d5ec124db8a1d299a90e423001"
            "be38fb902ddb59bc48f7a514da8566afdcec3700000103d1187b8d91f9b171"
            "35eaf11ea773ac8f2226a7037227c9c24546d63776c65101ab65114517839c"
            "9df32720a9f91f5be6604f91ffd2193b3a9d16c4ed2a81df73000000000190"
            "eb9e2bc82b8b980aaa63ba44db65328553ba840c38c5011a465efd8b233b22"
            "00013e2598f743726006b8de42476ed56a55a75629a7b82e430c4e7c101a69"
            "e9b02a011619f99023a69bb647eab2d2aa1a73c3673c74bb033c3c4930eacd"
            "a19e6fd93b0000000160272b134ca494b602137d89e528c751c06d3ef4a87a"
            "45f33af343c15060cc1e0000000000"
            /* sapling tree */,
            "017126820af9c53dbd69f688430e8f73d23fb0cb17dba0cf6fcf05208b3177"
            "f32b001f0001f5f3703e8516c75fcbe0b2836bce89bad8cac9c6b240c8a086"
            "836cbb3c9a2b0e0000000128592c7ab6891effd017be9b5bcb31cde0515d9f"
            "1325cea3b3ef45ede7d25d2200018c046edee47af312732e21bdd9980a5f46"
            "a2056b512f7519743ab64c503c2f1c000001301c9a99911227ad85b4a1ca52"
            "4900638cf21845e410312f8b57173b6de7a83f00013dda000e1a152209563e"
            "47d7dedd8ece9caf5f808a9b0bd841709ad46eccc81501e0828ebbc5dcb2be"
            "8011aa76b77c3b7e4a630c587f42fb350b0b4f570344f3270001cb129832ff"
            "83e5ab567f159e7d0c58a04c11074a9d29d2f21b908fd11dddc41800000000"
            "000000013f3ddc746e57791a2cf8900143b86b9ff7b82454626f0ba633404f"
            "9305b6c32701e2bca6a8d987d668defba89dc082196a922634ed88e065c669"
            "e526bb8815ee1b000000000000"
            /* orchard tree */,
            "015b619fc8231fda78208aabd8046126097737fb42c9c0060a630226778061"
            "0012001f0001ea3fc706ac1737c1059e3905aaa3149df23ce2654df7c60b3b"
            "16f4b97e4fcf3f019eee6a4dc8be3fda85e5ce15cb535a91a424c9422addb7"
            "d26c625611df085a39013b9b7534cb2d715273ac0328944dd39b1e93fa7455"
            "b63a8e4fa2de962a3f950b0000000001b5b2ab4c83cc7d7ddc47686b7496da"
            "2f8b41a175a4584123efcfb4786e29da060001c1bfa72c7fef883fd72bb133"
            "9f5fdf1419dd514850edd5b7737563d5d47b7e0000000001f1294ce1ba5cd0"
            "625efe133008fbb34b61f8fee5fd47e84ea1e3aa6faf72d039018e1e8c9349"
            "3395a08a8d30ba349a6c858ca13c4bb34b4f214f99afe7e420452f00000000"
            "0000000000000000000000"
            /* ironwood tree */);
        std::move(callback).Run(std::move(tree_state));
      });

  ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
      .WillByDefault([&](OrchardPool pool,
                         const mojom::AccountIdPtr& account_id,
                         const OrchardAddrRawPart& internal_addr) {
        OrchardSyncState::SpendableNotesBundle spendable_notes_bundle;
        if (pool != OrchardPool::kIronwood) {
          return spendable_notes_bundle;
        }
        OrchardNote note;
        base::span(note.addr).copy_from(*PrefixedHexStringToBytes(
            "0x037f9054dc0deb4c01dfd4b6c47aec0d2b57f9260b6d35f70f2cccbeb39b0dab"
            "9b253cfaa51f12fd428a83"));
        note.block_id = 3459239u;
        base::span(note.nullifier)
            .copy_from(
                *PrefixedHexStringToBytes("0xbe914ad4e52c822c2252cc24cdbd344298"
                                          "276a6b7c083efd9dc58944a9717925"));
        note.amount = 40000u;
        note.note_version = 0;
        note.orchard_commitment_tree_position = 100641u;
        base::span(note.rho).copy_from(
            *PrefixedHexStringToBytes("0xb57c90b512efbcc94098fe4df5c1ad5cf1b1a7"
                                      "e23daa64cc94f245235a081a12"));
        base::span(note.seed).copy_from(
            *PrefixedHexStringToBytes("0xd695030000000000d795030000000000d89503"
                                      "0000000000d995030000000000"));
        spendable_notes_bundle.spendable_notes.push_back(std::move(note));
        spendable_notes_bundle.anchor_block_id = 3459275u;
        return spendable_notes_bundle;
      });

  ON_CALL(mock_orchard_sync_state(), CalculateWitnessForCheckpoint(_, _, _, _))
      .WillByDefault([&](OrchardPool pool,
                         const mojom::AccountIdPtr& account_id,
                         const std::vector<OrchardInput>& notes,
                         uint32_t checkpoint_position) {
        EXPECT_EQ(pool, OrchardPool::kIronwood);
        EXPECT_EQ(checkpoint_position, 3459275u);
        EXPECT_EQ(notes.size(), 1u);
        std::vector<OrchardInput> notes_with_witness = notes;
        OrchardNoteWitness witness;
        AppendMerklePath(witness,
                         "0x1ea51094434bb0e6e016c826177e3a6e21560526eb555887acd"
                         "50ec189366419");
        AppendMerklePath(witness,
                         "0xade4bfcee33d94856c8f4a82b3e4d0c8a9aa7f5adc005193943"
                         "0bfd9365c3907");
        AppendMerklePath(witness,
                         "0xed16f252146432d1fd582fe2bd1c789aa24470d2b8cf90cd37e"
                         "dc93d9c8fa43e");
        AppendMerklePath(witness,
                         "0xe3cb6399027d41b37319e45e3fd9c9c1e99caa37897dfb55752"
                         "0cd7817bfdd0e");
        AppendMerklePath(witness,
                         "0x3363ea69fe7acea0e738af744b6cad243411a3504547adea620"
                         "e43c197825700");
        AppendMerklePath(witness,
                         "0xd3c16a51a066a2b4663e136b5205d451b327da86a7d71feb6c2"
                         "863f9fe4a3c06");
        AppendMerklePath(witness,
                         "0x6a255899a41d43144ae3eea9d11a1c8156388a24ec51f08815b"
                         "a2aba59b3b537");
        AppendMerklePath(witness,
                         "0x269b75aa2941216958a5579f2def35e711ba3eb0b37e2275cb0"
                         "520934adb072a");
        AppendMerklePath(witness,
                         "0x7f938e1bd2cd570bd64eb69f418fadb5cc31319263dfb14836f"
                         "e5aaaefce8710");
        AppendMerklePath(witness,
                         "0xccf5b808d602c05deeb3d0533726546356690aa5aa42129861b"
                         "88b11aee10417");
        AppendMerklePath(witness,
                         "0xa3c02568acebf5ca1ec30d6a7d7cd217a47d6a1b8311bf9462a"
                         "5f939c6b74307");
        AppendMerklePath(witness,
                         "0xc1bfa72c7fef883fd72bb1339f5fdf1419dd514850edd5b7737"
                         "563d5d47b7e00");
        AppendMerklePath(witness,
                         "0x22ae2800cb93abe63b70c172de70362d9830e53800398884a7a"
                         "64ff68ed99e0b");
        AppendMerklePath(witness,
                         "0x187110d92672c24cedb0979cdfc917a6053b310d145c031c729"
                         "2bb1d65b7661b");
        AppendMerklePath(witness,
                         "0x3f98adbe364f148b0cc2042cafc6be1166fae39090ab4b354bf"
                         "b6217b964453b");
        AppendMerklePath(witness,
                         "0xf1294ce1ba5cd0625efe133008fbb34b61f8fee5fd47e84ea1e"
                         "3aa6faf72d039");
        AppendMerklePath(witness,
                         "0x8e1e8c93493395a08a8d30ba349a6c858ca13c4bb34b4f214f9"
                         "9afe7e420452f");
        AppendMerklePath(witness,
                         "0xbd9dc0681918a3f3f9cd1f9e06aa1ad68927da63acc13b92a25"
                         "78b2738a6d331");
        AppendMerklePath(witness,
                         "0xca2ced953b7fb95e3ba986333da9e69cd355223c929731094b6"
                         "c2174c7638d2e");
        AppendMerklePath(witness,
                         "0x55354b96b56f9e45aae1e0094d71ee248dabf668117778bdc3c"
                         "19ca5331a4e1a");
        AppendMerklePath(witness,
                         "0x7097b04c2aa045a0deffcaca41c5ac92e694466578f5909e72b"
                         "b78d33310f705");
        AppendMerklePath(witness,
                         "0xe81d6821ff813bd410867a3f22e8e5cb7ac5599a610af5c354e"
                         "b392877362e01");
        AppendMerklePath(witness,
                         "0x157de8567f7c4996b8c4fdc94938fd808c3b2a5ccb79d1a6385"
                         "8adaa9a6dd824");
        AppendMerklePath(witness,
                         "0xfe1fce51cd6120c12c124695c4f98b275918fceae6eb209873e"
                         "d73fe73775d0b");
        AppendMerklePath(witness,
                         "0x1f91982912012669f74d0cfa1030ff37b152324e5b8346b3335"
                         "a0aaeb63a0a2d");
        AppendMerklePath(witness,
                         "0x5dec15f52af17da3931396183cbbbfbea7ed950714540aec06c"
                         "645c754975522");
        AppendMerklePath(witness,
                         "0xe8ae2ad91d463bab75ee941d33cc5817b613c63cda943a4c07f"
                         "600591b088a25");
        AppendMerklePath(witness,
                         "0xd53fdee371cef596766823f4a518a583b1158243afe89700f0d"
                         "a76da46d0060f");
        AppendMerklePath(witness,
                         "0x15d2444cefe7914c9a61e829c730eceb216288fee825f6b3b62"
                         "98f6f6b6bd62e");
        AppendMerklePath(witness,
                         "0x4c57a617a0aa10ea7a83aa6b6b0ed685b6a3d9e5b8fd14f56cd"
                         "c18021b12253f");
        AppendMerklePath(witness,
                         "0x3fd4915c19bd831a7920be55d969b2ac23359e2559da77de237"
                         "3f06ca014ba27");
        AppendMerklePath(witness,
                         "0x87d063cd07ee4944222b7762840eb94c688bec743fa8bdf7715"
                         "c8fe29f104c2a");
        witness.position = 100641u;
        notes_with_witness[0].witness = std::move(witness);
        return base::ok(notes_with_witness);
      });

  base::test::TestFuture<base::expected<ZCashTransaction, std::string>>
      create_transaction_future;
  zcash_wallet_service_->CreateIronwoodToIronwoodTransaction(
      account_id.Clone(),
      "u1ymq8s3fku2lgecm0caj9wacyhp5q0mahrseawalpjgyxl83xaq2lmxhqhf2d8l8zftwq7h"
      "zz39qr27df0pylftghnh54umhscs07pa0t",
      10000, std::nullopt, create_transaction_future.GetCallback());
  auto created_tx_result = create_transaction_future.Take();
  ASSERT_TRUE(created_tx_result.has_value()) << created_tx_result.error();
  EXPECT_EQ(created_tx_result->memo(), std::nullopt);
  ZCashTransaction created_transaction = std::move(*created_tx_result);

  std::vector<uint8_t> captured_data;
  EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _))
      .WillOnce([&](const std::string& chain_id, base::span<const uint8_t> data,
                    ZCashRpc::SendTransactionCallback callback) {
        captured_data.assign(data.begin(), data.end());
        auto response = zcash::mojom::SendResponse::New();
        response->error_code = 0;
        response->error_message =
            "aeedf7db7e1e50b44cb73a658e57751a4142d7ec1c402fda2eb038e617de3987";
        std::move(callback).Run(std::move(response));
      });

  base::test::TestFuture<std::string, ZCashTransaction, std::string>
      sign_future;

  OrchardBundleManager::OverrideRandomSeedForTesting(
      kSendShieldedFundsIronwoodRandomSeed);

  zcash_wallet_service_->SignAndPostTransaction(account_id.Clone(),
                                                std::move(created_transaction),
                                                sign_future.GetCallback());
  if (UseRustTxBuilder()) {
    EXPECT_EQ(sign_future.Get<0>(), kSendShieldedFundsRustTxId);
  } else {
    EXPECT_EQ(
        sign_future.Get<0>(),
        "aeedf7db7e1e50b44cb73a658e57751a4142d7ec1c402fda2eb038e617de3987");
  }
  EXPECT_EQ(sign_future.Get<2>(), "");

  if (UseRustTxBuilder()) {
    EXPECT_EQ(ToHex(captured_data), kSendShieldedFundsRustRawTx);
  } else {
    EXPECT_EQ(
        "0x0600008098b684d85b16a537cfc83400e3c83400000000000002655f64786168"
        "b91c4cd2d9c0861d0e5e391736fb99d1d68d92e18d1130cca7b9adb4984d9c79"
        "e708f24f5b18bc86b1b3df70442cdf2697af4055b9d9c4fd982a401ae646fba7"
        "545ecd641290f13d74d102be3025621aa90a4ae85721cab074bcaa9d9bfaf0dd"
        "d78d9afb1d9a680d8ee849758deff2ed1d3e00365e5bd70daa21166860b22f6a"
        "ae354607a3c2166e63cbb47a7ea6058292bc4ed56fc25f212b3c606874eead7d"
        "2837aa89dac44a35eb94ea70124c0592cd73160c308ad7f8e456ea5dc0be8fe4"
        "a6f75083fb613ddf3bdfce7062515d7bfb37a4bd930f3129083c8e26eca8163c"
        "1117933a892a2194ddcc76d97bb398a6ef60d4c30de5c113681aaa68ed776c13"
        "4d6d751f42b24b0192ed7204525e6bef09d5c7b0de4d45042ff4a9b73f2cb975"
        "113fe1f0dc399e66fe5f6184b7330834a3c4be2c620e1b9856d5991575bea8f2"
        "b09374c882ed5d41ad7773950354636c0c4485ae51aaa0de3bdd0d9dad20b345"
        "fadbd17eaca3d787f13adffa621a7de981cebf3b6e7d6ff0b27b98c0eec16d58"
        "0dd86d3e97cf374f834316c2c7bd5c65f5289805aa93ba9690fef360675992f9"
        "677b7b763e89e9b8b8ec6da02a14e61df18aec7e064cb7714b152743f2446099"
        "c28b575df923ecba7f2a6033cd7b8a71751bea9cf22b239eb79e18d6342655a2"
        "2a6c6b9112849d0d191fc097526da0eaf50ea92e4046b2ec6d8b6c5366a3feb4"
        "b39180d1abc4c7da1d6676e1d9f49b741e6807e9bac1b69da4a5652c6037d269"
        "4acf55dc2b5588a003035cd6f1dd2e53a6c3383870f1e83f3c83958e12d84e25"
        "5e9a3a91991beb0f5c68c6cf947a877b3b91a0f853650183a76f675d468d33c1"
        "8f774879a5adce5314b8569b12d1844d778b88b338799070cfbda34cbc2c2843"
        "f6d1189e20b2a7ba733311f77b47c50c350479b7fc4fb9bbaa81a52d4d3845e5"
        "753a90c571e4d6707e29576eefdc71eb080d384a47d2214774e89129fd14f787"
        "33f083e941fad2112a845a02a6b056909764c1e164bc558562196b77bca10d99"
        "71899b484909eadf3aaf51fc9d6d305c3e2cb22f8604727b6fa922ad249444b3"
        "0fb0c064b49690fc22f6ad080bfeee420fae0909d0aa47423af27b8ad54d6d47"
        "a76d94ca9f20b5aa4a51f1f3c24cccafb99dd312e94cfa20abbf0a1d7e72c38c"
        "3b35adba7a206b4a6bc1ee0b1f94be914ad4e52c822c2252cc24cdbd34429827"
        "6a6b7c083efd9dc58944a9717925e1bd7830daa0de5b38049788748fc19cf613"
        "301f5a7a5b1c87f2e7fbcbc64e839e2952115a6d7211d6d56b6eb03f0d3e18fb"
        "b5224b06d2253792cc953691583799ee318de039a64a74c3c1a3107394484d30"
        "074240e6648c7daff7dfc5ef5621408636c00f41fa7fd71343a2ca63c1933780"
        "8a2ea1f45ece6a7dc062bd653f0d27ab8d6a2b863cbdc60c21d543a03106b77a"
        "76308513bd084e18e0bdc508da964c80a109d6ca5a166fc54700ccbbc237a764"
        "13263f1b7ea9c33a32f97091f0221e37fab3131690199b5e0162f48a908f5f06"
        "e300c8b12d310b1717f5a6eebf28d9578a62333e255cd9e7db15a16c7276e803"
        "a1d8580b837ee78bbbc21501ce520ce4f73d7005738cc86de2dd2fcbfc61a3f7"
        "e35d65447665845bbb4b3fef73f62200a58ab29e3bcd2b1cdb348e4f6097ffb6"
        "66bbf2632f6d7bf925a74e7a16b9b49ebff4dec60f0cb4a73460313d28c4afdb"
        "e638d3cea0d608f74f59476a3707b9e4771ff06ab214eb141578dc0bcdd5049b"
        "1e6570c7fbf9a76130986592d26eadb3c7bff6158676681810976d49f6347790"
        "a7489e671787fd7e350ad390eaab43426059930df4cd75201a2f7b75196344d6"
        "c196a20f7c5111245f963fa268e39ac579793fce477f9b0c30e0388d1f250048"
        "d63d9adec6020917574176affc6c4853328208cf8a0f8f415953a42b1fa7468d"
        "506b1f026d7ab3ab699deb83fc23a8f6120ca9730a5828b1c8b4b4cf73a7fe4d"
        "d868277378753a338e95d57fa94650bd8f070c00031294dcb380116b240a9e71"
        "9fbdda80afbea3885dce6faa45c97310a4ac1ea6b883dc8aae7ea3940d9d0c51"
        "81234a437020be4bcb138766e0b16c67155b395f65cb425e4ba44a545a70a496"
        "cee549b03d40dbb1104c21be2ec50730056e038eb1b6c78be6edb96992ebd880"
        "a3d02690339142517f033fe8ad25d656bb251c0065dcdb2ad4ef896321327382"
        "5c2059ae08d7acde6928134d5d288e4752dc56552acd242cf678885b10e2e8a4"
        "e69ecaa373167244a9c37fb0f42373b4ea885b1ec3883ed8125ceba1eb108c7a"
        "4ed1071027000000000000393752bc8e3cf11438c1f1b4aa62d11e20c8e934d3"
        "68cb578958e2451bdf0d2cfd601c17e951dd28986703bfd6e81c198c796d06c2"
        "b2c48abee48564849aa4844c7ea892a6c73ec2c0900231f43295f3000ca54fde"
        "4c08035894df3cbed67aa6b89e9aff00bed0cffbc6ddb7b704ae4ad56d230bf7"
        "07d1c73b57ee28ba6063fb8efe0069ed59135cd29a524c7cda3f821b5ad42b0b"
        "f2cada4ba822d087b7d54727762f2c96d365cfc5b32634d054c023f41d1c8970"
        "9df5eb49ed319c34e45351e35a208445d3047a82150363c84d7945da369aa076"
        "e855e4435710675fde830b1ae98369dc010aa09256e4cab33ef8ae1cb72af2da"
        "1eb5595ff020c69da3d1227b63ab349a3520f9a03aaa6eb991505d1e723c9107"
        "612a1b72f8b7155866c77881020117afc0595db09eae37bc0cea4e50d3885061"
        "d643c938aef0dfbb73a504bab92ce8186ed991ae62d49c3c0eddc34780e7495f"
        "7e8f8a4091c4315c4d5f3f94e8041a812d522a2f19ce51706214bc7c264ae3f1"
        "ddd643c4f51bc32cd77da794b422b49c668ee13dac581c5f4cdcf2f32419f9e5"
        "e64bf994130b133d92942a2309882f627986893b40c4a7fd3b4e38b2de923c3c"
        "0c5e14e40b8a429d45fd4b53d0ae301e809b47bb99888dd48f2e92d674020086"
        "ca469c44998049ad3f8134b0d484da99d711353e346df92951b3677b311b1096"
        "c2458b1272f3d591b5276c03a239faea2aeea88398608c5ea6c1260d8c62bcf9"
        "37bda92f123fb0a2b379d13fa3084ba59fe27d8eda992d47abcad17a46e1aea9"
        "68ac6c264827e46921a68f5ce7ba27e398f53954df0215a3688d1911b86d24ee"
        "92b97423cc219af12836aa2f8db4bfef9359b04ed84f82b1787fdd6abdbf9fc6"
        "48fb84f27b5fee0a529ccf6c3dbfb65b03fa8a63220e6761543bd50fd03456be"
        "41be98387fa038cc6a2b2b2140a04bfcd780b7155ccea4d379152093b2495c50"
        "2057817c67829de0891b344c8b0c03b06924d3bb2c4c41d5c9ab21e724849bc2"
        "8cb66471d273f6eb4637dd45a919b60312a80544e91d4eff2c1d5f0581414c45"
        "eeb8afa3cf2baba4f3bc26882f3e356a18085cbcb42c4100bb93bcec9f6ee2e5"
        "37e626a5c52b29d0e7a26530289bf1e2e1bd45f9350ca3cfa4a896402221807c"
        "ae875651be387a69e10dac31099a14f3e631c7cba786e9877b44b94dd922042b"
        "6757396a1001dc09c0d0b9c44997a6eac556c9f85d3558799e175429c75b901a"
        "c0804ca28a6ce1733b2f58acf287b92dc26b5404d50bb1b8aaf9d79bb05aaeea"
        "a9764a5fe1625e782d1bf5583ea3bcd6971d64bf08e8c8f49fb2d7130fdf3808"
        "07749fa826b212f2a884da326610b30b2f81c6ceeb43d988b0957fdfdbc46ee2"
        "410d374db9890429c597bc1057b2c96ece4dd335a06558b1e99eff98d48dd78e"
        "8514bac38d9350bab49cd3671b3bf95c3dedd72b8b8640b21bf9ab4c4c06c8b8"
        "9ec0de0032362460bbf59967b49d0dfc7b78e992fa7352aaab66f87095c08ba3"
        "a3aca392a871b9ed5ee83d71b08f662f3e864e653e5938a7c269286782f1f787"
        "97c5c5e5342c94f1d47423d160836aca4131f13d1f20a4d28719dc5f85abb0ab"
        "69afc8e85cbbe26b460a5f18278029e4eeaf182fe7ed30ed5ff92f22ad32db95"
        "7a81c32b78726ecfd8f02a2856b8ffcbcdf120bed1a132b5116a25287b27410d"
        "9601800cbc9fdd18f6f4c85ed38bd44ce31ccebbc83d8ca1d088bd5da1f70732"
        "69a8a950af1f457165bd2575e61dcb02e3171dca54a4d212740f68e2f0206752"
        "3f39935941416deb9b73b68cb3183358094b1d1f22b774e6464ba4e9261cd4c3"
        "a065662eff9d656250c099cca7b49d90970f3591e5bf0373540b9ed172b5e2bd"
        "7b1dad39d252f99d05e33daab4281065af1cdb88c0f4133df9d788ce5169d10b"
        "fa77b6ab51770fa7e0f43d6a9482d3be91b5a1b1673c3bc45f50d4ad3a83773b"
        "87941c8378ce19aa1d0d12b0eb83618d5d9565ca919593cea1ee39d8db4c6921"
        "11546437b81d23e44e12a1c1021310eef8dae67c8361c2b2a4edbfb7391af3bc"
        "3c875018f56d4e3b0f34cf7dcf293db4577a9c73f27288d884b0a23dd6d73148"
        "c5163597221ed9b5080a661f1c31aa9c591753a493aaf1c84d315f8c0acbb504"
        "1e85ecc0ea4610199957d8285c0d117c900f72439133f6f413bb20c124df5ed7"
        "bbd594a468973b91050f41e818b5b8e9e51dea3f7a981e1f1e305039685039dd"
        "9c2d823d800467d92325795237b261a7faaa0ee427ee21ebaf90ef2426cc086a"
        "4198890cf0215deacc09faa488887b4bda439691526a1a4f1b2b7aa18be175a3"
        "21407dbd779efd89ec9594ca29162e50cdc5cebfd9599fb6bdefb62f5c69dfcb"
        "ebc4118c5f74d64e263632c1740337fb72b589e25eb5b0753809535feac4f69d"
        "007aeb507763d9ac7851e312d03af1541c267faa29275d08a5e3c970d61d33be"
        "47cd05ac00ca0fe0245a757e133625644a929f85b0361f2b81e794104fce80dc"
        "012c5e4238ae3039161eec4484094928fd9e6f529a1b6df05129c5e3cee81e44"
        "a653287631788b77098287ce72013dd6ed5a71ec6eb8df830783bcba5fa7add7"
        "032b3313dc4bad1ffad05345c71f108d51163ac9cb63b0073d21fa2e1abaaa36"
        "ac64cf1588672e59792c4e242202b27d4144113e09514e2dcf607ffe1b83bc92"
        "ac105a9548a7bdb919af86b7433e808154365804f3420b1d8de421db0d07996b"
        "729639caed1eb84039b4c42bd105613a03508cb9c2c8306d9d067962a25ae7ee"
        "5f18b6c0fb4efa488320a42cdf30d9200e75a74b5e97496040e0daae6ee6cdc7"
        "f4b168cb9400e9dc8e439f513224b5f184f250b2b3310a71d06c7858868a296e"
        "190df9ee1c07ae5d017ef7ea0a06c959ef78ecd25b06fcd770db6746b10922bc"
        "8ec08fd68391c8af7e2b7daa262b0bde751b1ed462bf4f56be2cb8f727f47232"
        "5f4458eab6fc031467018db4cf33e084c4f0b5954bdb3883999c8a45b0a41d28"
        "ac787a325b39b29191c78602f21b09e6ac861289a1d0bfb5f8315c5131d675ea"
        "b35ca9e34e47051ff3f7d4c8ac0ae63d38aacf5318bf234a67b90d69867c6d53"
        "f8e9ce6e60baa311e7bbb2f7932480bfcc2c7f08008d2fe7751af5e61879a105"
        "a3f48fd77cab94a8f0ecb3c6ca064e4d94b5f279c2ac7a553177c9c95c746807"
        "197c14d28703ad5cf04244119d3317dfc9711ec8d13de09ff0d6eaa8173e8c58"
        "6178dfd562b2e93c56f778bde001f46d6ce1a5eb57f165f2c8710a87029a874a"
        "2c0ad71a4dd1f84f4a97d31a32185e81a611b4537393e17f010f84afbea38793"
        "c9c32a2cc4184f1b8edaeb9ca9307a4e57f55e749a9f73e2e419f873a5ceaaab"
        "1d4d97c361488c9d788032fcff1b0435dae4fc6cfdb8ec91c9c558d66b4d30e1"
        "02ce8eba5ae49ae8575aa191b207f7097c2972c73b3b305a10febd69a17a34db"
        "8419154668ab3410f5586f49a63d197c06f588fa01d024ad7da0684a40a4d688"
        "55178d13ad06dc928db8759e6a1b04f5c4b36b8bc3e972bd3e8199bac6548f00"
        "2e9614167a4328a8ab8302ce462f20142f295bd01137628d515e6f2123dcca91"
        "a76de65e3e8f2b9d9f7f64448f1e570ebfebfb178914bb0c8f192578ccdb9970"
        "992b3d99742ce500d4509114f00a6747672a51bc9247ce61037f78caef13aa55"
        "d7338b5c0524110c12660b305b2b33aa2cca4159e9d395898f303e6c9694cae3"
        "025d5efdb2f8a3fd9f4ec6e9ae1b16f2f37485cd314cd69f43b4d9abc5e34be9"
        "eda38b94c7ce0c4ac0b54eaa33298896a083e7038ea2680e766892d518b85dff"
        "22a43ba11e09904d2b46283ba7238b1235db0b6139fe544bb4874bcc1e562b8c"
        "5f093eb9790eae855e7b2cf0473baea99d535030cbfae59dfb5090ad5ac546ee"
        "13c0c2e67908f7a6b1e8b6ed7f112851712d8762a29e771d2966be94b4a1a285"
        "6ef7de32a4ccefac15c3e858bb075939f32fb9e0149261dd83ac450c09ccaa6a"
        "fa4841a2d5a3d41b6759592b7a266143653f543b03a4ff8684bebf24c91d1af5"
        "79dc4c7e05f8ff9e23055b69a827a617b7fb57a6a9f5c30e969e54f807c7223f"
        "a4502745b25be0d42f70833bbb3f6df097b689faea2542f3868567ffbfbfa710"
        "97eab64b1ce81f6914466fc9193fe0b38e0510c3dae70a881ba2291047ee637f"
        "d80009b70b0151b9ff7fb9a0cd2c4a6cd6a3825c703f018156393023bfeb29c3"
        "5312274787f287c72b677cc25513cae36597e46e1d6ec62bcf1e9c42c7904889"
        "ec4eab687d5060494c4a13eee62ef91b99bec8826761812a01026e2c09401f22"
        "aa6e83bab65dbe360a83c6abb937be764ccd1d49d391bc602f5689d1409d3ad1"
        "3014f651c03eb81937fe4c4f570333d16bb3af688ddd09c8f38ad7f309c46ffe"
        "cce0a29ad7903e8a31ff2b29e630d6ae5832a9c8574587b35ce7de493b926e0d"
        "03ede292ca1bcda27d836eec0228263c0f01f8859192b75ea4b413569e2e2633"
        "c94260f40f334c0fbec8ffd1eb074a59f2b12d58c6239871e0c8ad6eb800c07c"
        "9d3422d55b59261483bbba90ed0bda72db11c5bf3b303d6135182e52e6c0e4ef"
        "df9a051495f64c0ef786f591022985ac11eabc0c43b87a699fb093b8a8d90cc3"
        "95a3cf8993623a3989ee8b465a2b895f318cddf6c4abd1eb481ec1c28c29ffe8"
        "8c2228afd51a7ccb76d12e62bd06f926c6bc96d792680cef1130673fdbf464c9"
        "564b47b0c78af9ce4e8fea879417b6188e6305c88690cb1be1112801b8995365"
        "94271fb5b0d25df2d70bb443410a80c80348f1b6a06138a0327af3beec5ee42a"
        "1550b317881c025ccece92eede33576e21244a258a5e6b77c6f3202e80464b4a"
        "2a681dfcc892dd926fd5d55b30281a4464367021c0503bea8951a3c369b96b6a"
        "167d5acd0c79e3337ac9b39379299259d17492edbd9b6a8db6ab7bfdbaf2999c"
        "719c41742f5fb18391007e449b0f5e3d3805b7e6d611906e6e64b3a0edf3aff7"
        "7671f6ccd227ebce684dbd0fec089dafa4514b754119d0b1222b90976568b2fd"
        "3bc583d9cdb9e4fc3c3e4038453696e313eed5518a9fe9fce70a410738e804c5"
        "cc31286f52c2e9dbef117212ea0df95dad3b33ef5341ad5c079befc3127f1f00"
        "29af2e1964c26c80a10b7ac6ba0d5ea97e004ea8e0d8ea27a3eedf8fc2baefed"
        "43091805b19367f243a4e68abc2c23b7c0b3d1f2062e66c5ca115a8ab7e1d454"
        "29bd16e6c16f13c16f4c8effdf0703ff9743122d70ac4ab522ddbec024e381aa"
        "db211f8c226d7d5a32da35b04301ecac8e3dfc92c67a938786f61aa860adf74f"
        "d68514c54b801b1b030e515ed81b0e62d2f2a5503be34ce44d0ff6c95c432bba"
        "ff2bc92518675024b83c38cf1f345277cdcce4d65dff7419420290c2d9b9c129"
        "3d9dbf7d0d566a6ecedf3b186a04223f4c44c56bc46f1daf52b7d780cd7e278e"
        "1ecd7d23da10fe2eadbaa24a443b97c507f5980013545b29f00e4d1bce6701d6"
        "875974b4e5d5f24e59705084d829ffec03a7150ca813448c078c44139694cb01"
        "a5d4dd53c9cfa7f8ee6b04feef2ce24a6c4f32272f03ec4eff2cf3d425f455fa"
        "30101a7cf6a8a7e715815a9b6d22100f200be4a28592300d2abd8930cc512af4"
        "9dafaecf0d537bd24b0e2ef5763b6643743c3a0ce66b3d41e03b2214e079405d"
        "ab2aece350bf72fc393bb9c034186cc7a7315dd376f3ac99339d91f704d019dd"
        "0a5096bbacd47282674eae223908c1f4d9ff7360b34510b3c4c6c34cceafcb74"
        "84bd45d04fa743f9795c66ab61041f2230fb546b74bb691318cd3024a3a0d5ca"
        "2e5dab90fffa91138d7712237112d46ecdbd8df804d83615e781cb37da6cceb2"
        "9266484020125888c64897c64432009a4c92a2dfd610a424724de884b450acd7"
        "1024fafbaf290d834831a0defa39a943897e3b0ab467b83b23ffe4bcdfd7014d"
        "c7e03bd7eff8f3c967852c72dd21f5d71b4a50a340927ebde74b0e922d2131eb"
        "8265d8d9386a03e95f1c1fa68c2f532e709485948f0fb67be9c0e0c5faf320a5"
        "d7a83e139d1138c5d822e3ce6d0a21e1a69cf2090a8f499af7faba3ccbd0fa7d"
        "58094e81c1f070752763f92a222e488f5c7e7787075850bf0e528b300d3fc765"
        "4643bd57da8b41efac94e1e4440d62ee5b017aff9076e2121b2ae4dc66167a99"
        "758b73318a0efc07b1c70b23642706278d042a766e4083f2832513e809130cc7"
        "42e49d940874d05c4017a92b9c3626e02ea0e40c7f573ede79800ac98c63f3b9"
        "2f3b8b927049cb48a44c7c46f730ef2f8334eb853a27fbc9da48586b9ee913e9"
        "30fdbb445daa7fb1aeac272ae60612375079860a04f4ae4c1e57f404b3213ec7"
        "47468354a6ff907e426718dab32f8c6708bac0130fc43e4634bf95e0b4e9d32a"
        "8b4ac5ee152e789224160524760e551c789477cb48455d6fcd9b46d92588d719"
        "d083cc7bfd68e24962095638fc21efac25b51bfeb0ede16f9220c8bee2099fc0"
        "c2c49d1a1ce7f5fcb509fbf3071cd1c0daa099fbbfc36ad6388ca441c426e77d"
        "610c3971e86a9609c1c23847b71a24d740e23e6b68cfd57d70a7ed276716d047"
        "9fd430d889319bb902dd44b4ba16bc0f0c0566467d712b6cce7a4a9e437748d8"
        "1f98f2f34aa4c9fb22c533f48f05d471f5255c90b9ac52ba4d4e181fbba0c808"
        "dedf73199961f618ab31e02d1720f20576ffd88228d0f55cbdca473ab83a7950"
        "952855177e333e080e0ac8f4342f938022d5dae4c48aeebed68532ce34b0f900"
        "72ca6150c4a10d68d06d87377f160ad63edee837b01ecbd0e15c574124327a70"
        "b99cf3d0ff6fb6645041b4a97e2a2a1b92230b4333e4e5dce15eb844d3292ef6"
        "d2f2af0b5b873a321ac9459b593b64d53bf5630548811cf98e9ec295f3e03c35"
        "c772cb096db4acba33df443af60d88ebe81cf1602731759fe0efd18e9bc0ae76"
        "4619eea7e82267a97e45006a0b2e01adb649167431501cf18f31d18153bbb789"
        "09ff23d633f8f611dff8d871f60f74d546a98fc62cca416e92160e48096f551f"
        "2b6d7d735458d87a0f8de432fe07bd52ba30c8062a1f581e8521874983672eb2"
        "3b2800e02509baa9fca19672ea3551256cbf2ab3fa6a9f3628e20948e315c2c3"
        "7404d98c4663287e94b54573b62633304c50b3c6fb6902587968a69fdf1bdd36"
        "7a9c25349c986b2f443f17960432543ce9698b7d3d9b5d6e5bc0214548c694c7"
        "aabf24001b61a626329fc6491d00f23317df3721c73b34f8d9d1fa73f36b832b"
        "dec1dc590dce80bd545ef4569523a659c6a86847d5e682cca5049cc827324790"
        "1016635a73d34773855231beff21d2f3a9310ced0d299d3f59495690374e58ce"
        "3da6c679c1d6e599248acd30390c6fb49a94b52998cfb67b1403ce65fc489a56"
        "97f5de171ce21c1abe7c3fec6b35f1058d4779a16500941778b6b16f8e9a8776"
        "63be3a984625872aabf9ca156812763e271e40de5b619635dce6763021d5b524"
        "630bad74cc6c11c1375490814d308654bac0ea08197667bccc8ea6c52e54e56a"
        "8517657a9667c328c1ece144b201f4afcc904411dcda11626a2e70244cb11a4c"
        "aaaea1adf458036345fccb75d33b4d7e10b182f18a65086b2223078dc6eb6789"
        "a1735bcb0701b56ebc08582c5f0f5f6c71c6624a3bed305b7040261f29b8633f"
        "f7581071bc724f26d6562499d42bd304dedb98697d2a6d2b1a311786d9935249"
        "e12c8605fedbb398928971ed780fd271fc8133631ab14f0fbd36dde5d62d5e77"
        "0f808a144ee4fd49dac6c69d393d87c492a937a3916a486d1f96c2ed195dc347"
        "b55b5d83527230d367f49d4705270c3f6b3bf2a1ef7c238402bc45f563405527"
        "f12d0e14a741591708ab7945d706ce5f4732e9496bfa4bf80fc618399aef1709"
        "3fce1049d9d52b5ba6e971ac122a843281ad5441bd3ff0e82cda90f302be7d10"
        "959ed746113a80e0a82299b7f40a87f5898a9bf358d4b6f4329ec36370abbd42"
        "f47f28acbc5965d558081421343da1b19d2423f1d65997588f179d0e4d3adde3"
        "3546bb9885ecc5ecf90d8e620914d23238ceefbbd2dab979e901594ba16fe60f"
        "051335c970af23fbd36cea3a1239cb98f7f7cca7d28f979b9a3cd3000d14b9cc"
        "ae3d5fd925ee18fb7d077ac27c092c3bc1974362678cbad8eb2b3b8664a47af9"
        "75a4f281e4d5b2924327386b3521717f17e1e1ec3d98ced4c84846f04d9176d6"
        "629b2262b3e9c2f598aab687242b4a3cf9b6fb95a811ec084c3915f5b26b3cd4"
        "889b6b3ecd7a28a0ce212e61e00cff325ab3c6e8c9b2772e4df99ac4a2bef2dc"
        "461546f8ab066b53c62eaf50b834c19d3c9e911410c275f9f9215f8e3dfa685a"
        "dcd11fa6607f4c78923586bd4b3709ec88bc3f994c5447e7904ddb8e2e061ef0"
        "d1272163407ea4f97cfbe5766b02d7dd90f4ea44cd08b3a468421bca49a79cef"
        "df25f383e17338255c1abd05650fc89db75588f8994e94029e02844871b1a25a"
        "c55ef24d0240652b5f1726c94309c6a6487304f9beafbf82c6ef1c7d248b880d"
        "cd15dc286c9fb0b0d5882770b20ccf962a5792874d598d7405dc212fd40fe7c3"
        "4660bd3701d0d14450cc06ea5f3f1de33b95dcef0d620d78c95b0d9ea0948a63"
        "db713bbec09307fb7740c7bd141655043e6d4e3d29b4b692974005e6e9f52fe9"
        "a4cbf4aa25aeba14ac997f93f120c0eceb028becac28a3d055f8366b07ccddf2"
        "94aaa76e0edfebe4bd147628a006f1cc60b67b76a9afc492dcf53ff3e9edcccf"
        "3bf5d6900d905a9d61f333678a15b271fac8cd36680ee64a4809facaab6eb7b6"
        "b6134450b8ddba635dd3fe8bc83a7eca7537e3a5e173828881574d5541b878b6"
        "ebbf591c7e9cff592d8d91e6042f5186f231587ed72af38f583540d0a2e29192"
        "455720a069b2aadd8de138b6e40ca9a66bba48338eb247d62ee073e378deab6c"
        "5188aa989047cf018fa3705860b5cb3146e6814e1642955d4490b213aab01858"
        "a7158e33e6d23d8f58cc3d80fe1ae6294984f717000e812eb29f0d121acedad2"
        "ef79408750334bc85e10df39a52036ca591cb1a27506513976bdbde1aa0015cd"
        "d808b9231edb56683a258402ad0dff0655029be9104dabd780dba73a3504d99a"
        "24724e886e7ef6a2426d1981ca0945543d167f8d50c58455f4224f0899f1afbd"
        "58084eba1515a0699308956f3807dbb5e4af7cf397b8be17986d0a11976ff946"
        "6e698708484e6bc57649a83f4fa9e2d5c5c16547a2d343f4cf635514c4b36af9"
        "9745f8ed2ef03a2870fe3a999aa1df4c166162d927ec3d57c661ca1372c27c93"
        "5db8d3db0b86f259be8953e928230f2b52a6398aa7678e9c26411982e571c068"
        "78c3d455c1fe0ca7b973ed702693b3b0281480e073ac17e8142194e0d0fd07b4"
        "d9bddeefd18cf4c8e91035c0e69e61394ac81272c74661153a3f072e7b3dad20"
        "f6a635b10f47db6d97a2e5c9382276a6bdd36edebafd498c8bbd17059cbe3197"
        "e2527ce754cf530565b3bf80629918f8c790aef69c99bb4f9ea59811f21dcaf2"
        "9eece6740894728f719d699bdc8a49227f318988fb3034bb9ca3b6e3c84fc813"
        "ac7553c02400d7b4108423b4dd31377889d0d8bd27208a7121e7b9d7f1b35f25"
        "62f000f25a55af957b2792e556972e590b569d60c19080764eccaa42b3c679f0"
        "e23b7e241d58a52c50df281d808633e94b9889aa755094ddfe3c318b05957b4a"
        "ca24e602ab28f507d8fc57d960083903aae7c38827a18649f27c1ed1e09ef112"
        "cbf876f077988633c30a57a74336ff63649f8a13cf60bef0c28ab99cf81cfc4f"
        "d97b37974207c00dc24e4ee9c893805db50f63cb3da1d84da2eabb4376a9af80"
        "c148be35d61961cfdc17c069b71e3a9622c67a2940321101884475b21d9edfed"
        "764b4391d3addf4fc96bcfdda190c016293823a710a9cfc81454e27b13356335"
        "5fcd31503ceb86885b23b0190c1c2e191dbb69ab6c7c9eab0a5823a2de00b5e7"
        "a3bbb878b77d42369d0dbb09d51fe119975aa68308f921ea8ea11d7f26b9cd6f"
        "b36083cdacbac13194e8b8a2b69ee1cf0526f0d189beb59c8211cd6ba89572cf"
        "5de9677da53df437310cf59a2b849e83501a9370dc12bf766195d69add8165ca"
        "d0979279a1a435c9a8afb5aac22f44df480121d44692b8ddee8f8983d07dc131"
        "6ae14d808de3f74a94029238be2f7b7dc70030301a3c4f109eba245927010852"
        "19725f67425e498a95743ec9c6bd78113af1cc27b1a04fecaf37c7556f31dcd0"
        "0eaf39b77402d7fb7d04f108002e7b19010e918020d2b548560d11688c1c3b87"
        "d27c71ed9b7915b28bb7de992a00f946f20bd261a2db8d391af7d50d070d0f44"
        "8da80d5e73454a5298f7fb0c9f31c8197fbe5153b86f610675cb3d5c288f1f9f"
        "9b603c5fc668992b603d502a1d1bc046710ff9bd83fde8aa58848ebc826530fd"
        "ede956c94299de5fb36276feb90df29b0cae2accf2c6e4dbf0215e5c42876b7c"
        "2ff2db14deecb1ebabef4736ad17d8d95cc24b3eb28aa4ae40abffe71102a0e5"
        "7e9e30729c7958f0dfd88586709e1ec7dbe7955e2fa900ce62e3c61c4bfd8627"
        "92edf0af1f2e326024404d236f1e",
        ToHex(captured_data));
  }
  EXPECT_EQ("", orchard::VerifyZCashTransactionForTesting(captured_data, {}));
}

// https://3xpl.com/zcash/transaction/51c140f2a42f5d163c9fae8ed68cd54055260b63334af9b384f6872f8acd4712
TEST_P(ZCashWalletServiceTxBuilderTest, MAYBE_OrchardToIronwood) {
  // Creating authorized Orchard bundles may take time.
  base::test::ScopedRunLoopTimeout specific_timeout(FROM_HERE,
                                                    base::Minutes(1));
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}}},
      },
      {}  // disabled features
  );

  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kLuxuryReformMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id = account->account_id.Clone();
  keyring_service()->UpdateNextUnusedAddressForZCashAccount(account_id, 5, 5);

  ON_CALL(zcash_rpc(), GetLightdInfo(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLightdInfoCallback callback) {
        std::move(callback).Run(zcash::mojom::LightdInfo::New("37a5165b"));
      });

  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([](const std::string& chain_id,
                        ZCashRpc::GetLatestBlockCallback callback) {
        std::move(callback).Run(zcash::mojom::BlockID::New(
            3460502u,
            *PrefixedHexStringToBytes("0x72c481fd571c6b88c6275b7b819cf5b623fd7b"
                                      "763b8c7d4660014c0000000000")));
      });

  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([](const std::string& chain_id,
                        zcash::mojom::BlockIDPtr block_id,
                        ZCashRpc::GetTreeStateCallback callback) {
        if (block_id->height == 3460496u) {
          EXPECT_EQ(block_id->height, 3460496u);
          auto tree_state = zcash::mojom::TreeState::New(
              "main" /* network */, block_id->height,
              "00000000002028f08675e3bfa521f5da266a7c48e373f5d417ed7eab7461"
              "9405" /* hash */,
              1787685639 /* time */,
              "0133a0b2cee1c11e73d1bdf9cd0fe0bf81cbacba331b7d622a0b6432c425"
              "278502001f01993d4ca90b979b5fbddcc9325a78fbe01b9bc779aaae311e"
              "0d37132bf0875617000157b0393349c3dff6c9f0f337eab38534c6d391b8"
              "adf63ca2aca9774380a1ff330001878d96cc87c7bdb052be64d6ca1d4a03"
              "5a9cca41d6a45d162d45c6af3e40aa4a01429cb689a47f27d2bc7454e2a7"
              "5e2e0f6c7ef04d72cffc72427e78caed63cf6b0157d2d07564559b0c88e3"
              "763bfd3b2bc2eca8a8d61eeeb839239e7bb01b69104a01e51346b2597bef"
              "3c69f5c29eb947726536a5a9ad684985b6edc2f18a80eae4720001d5ec12"
              "4db8a1d299a90e423001be38fb902ddb59bc48f7a514da8566afdcec3700"
              "000103d1187b8d91f9b17135eaf11ea773ac8f2226a7037227c9c24546d6"
              "3776c65101ab65114517839c9df32720a9f91f5be6604f91ffd2193b3a9d"
              "16c4ed2a81df73000000000190eb9e2bc82b8b980aaa63ba44db65328553"
              "ba840c38c5011a465efd8b233b2200013e2598f743726006b8de42476ed5"
              "6a55a75629a7b82e430c4e7c101a69e9b02a011619f99023a69bb647eab2"
              "d2aa1a73c3673c74bb033c3c4930eacda19e6fd93b0000000160272b134c"
              "a494b602137d89e528c751c06d3ef4a87a45f33af343c15060cc1e000000"
              "0000"
              /* sapling tree */,
              "01530ea3f8f03f1a859967f87adca3b3f382dbcffa3eb42e14a4e038a92f"
              "442a01001f016a8781ccfa8e1794bcef3fa26fde837189c3b7894a56dc70"
              "1c76e84aec81d20800000001d872a37242bdf5861eacbbd93dfe924a67ec"
              "1d504d2ca153532097c1070f3a0700000000000183902b4f1843ed7b6d0b"
              "47eaef5efa82237f9533889650855fe60cdd10cd650d018b0cdc0969c2c2"
              "070ca79277185757e8094801a44fc3fa33c0eca6373bdeed24013dda000e"
              "1a152209563e47d7dedd8ece9caf5f808a9b0bd841709ad46eccc81501e0"
              "828ebbc5dcb2be8011aa76b77c3b7e4a630c587f42fb350b0b4f570344f3"
              "270001cb129832ff83e5ab567f159e7d0c58a04c11074a9d29d2f21b908f"
              "d11dddc41800000000000000013f3ddc746e57791a2cf8900143b86b9ff7"
              "b82454626f0ba633404f9305b6c32701e2bca6a8d987d668defba89dc082"
              "196a922634ed88e065c669e526bb8815ee1b000000000000"
              /* orchard tree */,
              "01dc433e1a776755491150ed21e05699543b66b65d41ccb6dc5aee6bf895"
              "9f852a01b18d4674c535f798238ba68ac2cb43fa3b9ca1cf980431419334"
              "b2df73b119081f000194732a42aac9a9ee4ffdb20892422126f1c36c187f"
              "6a228bb810c9604a0b0500000000015880c0784722f97ec2359a1dbcfa5b"
              "d3abae8ded577c4facc2a70798783a011301fe66c60617008d6ce530558b"
              "384c936b9c17f09cdfe81426cfcbe6ba98629c150001b1b53cc49c78037e"
              "0a80b96e740e2861593be984e06fdbed77fa06b3defca40c01993aaacef4"
              "6c4c0b5aeab79b7567728f4267752b184a95987340e024fd98500e01b84f"
              "db5b5c21852b8bf828622344a836da0e7b8d98d63c297bbe713394da3430"
              "01aa72d28a1e3fde14a1639af23bd8cd97700d826c5ab8c4ab9cbe202424"
              "5ab015000001f1294ce1ba5cd0625efe133008fbb34b61f8fee5fd47e84e"
              "a1e3aa6faf72d039018e1e8c93493395a08a8d30ba349a6c858ca13c4bb3"
              "4b4f214f99afe7e420452f000000000000000000000000000000"
              /* ironwood tree */);
          std::move(callback).Run(std::move(tree_state));
          return;
        }
        EXPECT_EQ(block_id->height, 3460502u);
        auto tree_state = zcash::mojom::TreeState::New(
            "main" /* network */, block_id->height,
            "00000000004c0160467d8c3b767bfd23b6f59c817b5b27c6886b1c57fd81c4"
            "72" /* hash */,
            1787686117 /* time */,
            "01bb676d335d49acdfc34e30301e0d7e35c87a88539b7983d56de9382019a2"
            "0452001f01cf37baf809350592b045b010eac53b7a6cf5f3d1b42422c5f61c"
            "e52fd277e924010defc193173e5e11e4164796dfc678a8bfbb4234790429db"
            "6d2536cd4f0252210157b0393349c3dff6c9f0f337eab38534c6d391b8adf6"
            "3ca2aca9774380a1ff330001878d96cc87c7bdb052be64d6ca1d4a035a9cca"
            "41d6a45d162d45c6af3e40aa4a01429cb689a47f27d2bc7454e2a75e2e0f6c"
            "7ef04d72cffc72427e78caed63cf6b0157d2d07564559b0c88e3763bfd3b2b"
            "c2eca8a8d61eeeb839239e7bb01b69104a01e51346b2597bef3c69f5c29eb9"
            "47726536a5a9ad684985b6edc2f18a80eae4720001d5ec124db8a1d299a90e"
            "423001be38fb902ddb59bc48f7a514da8566afdcec3700000103d1187b8d91"
            "f9b17135eaf11ea773ac8f2226a7037227c9c24546d63776c65101ab651145"
            "17839c9df32720a9f91f5be6604f91ffd2193b3a9d16c4ed2a81df73000000"
            "000190eb9e2bc82b8b980aaa63ba44db65328553ba840c38c5011a465efd8b"
            "233b2200013e2598f743726006b8de42476ed56a55a75629a7b82e430c4e7c"
            "101a69e9b02a011619f99023a69bb647eab2d2aa1a73c3673c74bb033c3c49"
            "30eacda19e6fd93b0000000160272b134ca494b602137d89e528c751c06d3e"
            "f4a87a45f33af343c15060cc1e0000000000"
            /* sapling tree */,
            "01ed851c205f65ade80eabf87e25364a28441fac6f0ed2c313df1d8287d796"
            "5429001f012d9e98343148a2f226a1910b18524660a96b92ddc5ef7b6b7dad"
            "04d17e16e22d01533e4c900d7155730de7b719874bd3977ed4333e2e9c255b"
            "d1da174ccb60f815000001d872a37242bdf5861eacbbd93dfe924a67ec1d50"
            "4d2ca153532097c1070f3a0700000000000183902b4f1843ed7b6d0b47eaef"
            "5efa82237f9533889650855fe60cdd10cd650d018b0cdc0969c2c2070ca792"
            "77185757e8094801a44fc3fa33c0eca6373bdeed24013dda000e1a15220956"
            "3e47d7dedd8ece9caf5f808a9b0bd841709ad46eccc81501e0828ebbc5dcb2"
            "be8011aa76b77c3b7e4a630c587f42fb350b0b4f570344f3270001cb129832"
            "ff83e5ab567f159e7d0c58a04c11074a9d29d2f21b908fd11dddc418000000"
            "00000000013f3ddc746e57791a2cf8900143b86b9ff7b82454626f0ba63340"
            "4f9305b6c32701e2bca6a8d987d668defba89dc082196a922634ed88e065c6"
            "69e526bb8815ee1b000000000000"
            /* orchard tree */,
            "0154e343e94285ec6556282add6b077541e8dbf9d1c211f6b8c5d027e33817"
            "a733013ef9381f27911692574aac0e95029a03be58d3f85b7981c095d33303"
            "51157e3a1f00019f886cebfdd2b8969069afdfbe775dcb5003f12456278f46"
            "1f51e7ade71a263a000001b47639595f71acc0ec899e0881c8a0187b4aadbd"
            "d2798e72b2247dd785be6200015880c0784722f97ec2359a1dbcfa5bd3abae"
            "8ded577c4facc2a70798783a011301fe66c60617008d6ce530558b384c936b"
            "9c17f09cdfe81426cfcbe6ba98629c150001b1b53cc49c78037e0a80b96e74"
            "0e2861593be984e06fdbed77fa06b3defca40c01993aaacef46c4c0b5aeab7"
            "9b7567728f4267752b184a95987340e024fd98500e01b84fdb5b5c21852b8b"
            "f828622344a836da0e7b8d98d63c297bbe713394da343001aa72d28a1e3fde"
            "14a1639af23bd8cd97700d826c5ab8c4ab9cbe2024245ab015000001f1294c"
            "e1ba5cd0625efe133008fbb34b61f8fee5fd47e84ea1e3aa6faf72d039018e"
            "1e8c93493395a08a8d30ba349a6c858ca13c4bb34b4f214f99afe7e420452f"
            "000000000000000000000000000000"
            /* ironwood tree */);
        std::move(callback).Run(std::move(tree_state));
      });

  ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
      .WillByDefault([](OrchardPool pool, const mojom::AccountIdPtr& account_id,
                        const OrchardAddrRawPart& internal_addr) {
        OrchardSyncState::SpendableNotesBundle spendable_notes_bundle;
        if (pool != OrchardPool::kOrchard) {
          return spendable_notes_bundle;
        }
        OrchardNote note;
        base::span(note.addr).copy_from(*PrefixedHexStringToBytes(
            "0x037f9054dc0deb4c01dfd4b6c47aec0d2b57f9260b6d35f70f2cccbeb39b0dab"
            "9b253cfaa51f12fd428a83"));
        note.block_id = 3455353u;
        base::span(note.nullifier)
            .copy_from(
                *PrefixedHexStringToBytes("0xecfdf10af714feab31084926e5ed0e04a2"
                                          "bf901e0335d37b27c67f016ee74237"));
        note.amount = 155000u;
        note.note_version = 0;
        note.orchard_commitment_tree_position = 50401880u;
        base::span(note.rho).copy_from(
            *PrefixedHexStringToBytes("0xef8751c34903a0e3ff0ddac1bce8a3dc3a02e6"
                                      "7ec8749fbe93326aa22e311f38"));
        base::span(note.seed).copy_from(
            *PrefixedHexStringToBytes("0xd438146954a1393dc488b6ce44145be1d8e8a2"
                                      "c73caee2c9621d1551119775f4"));
        spendable_notes_bundle.spendable_notes.push_back(std::move(note));
        spendable_notes_bundle.anchor_block_id = 3460496u;
        return spendable_notes_bundle;
      });

  ON_CALL(mock_orchard_sync_state(), CalculateWitnessForCheckpoint(_, _, _, _))
      .WillByDefault([](OrchardPool pool, const mojom::AccountIdPtr& account_id,
                        const std::vector<OrchardInput>& notes,
                        uint32_t checkpoint_position) {
        EXPECT_EQ(pool, OrchardPool::kOrchard);
        EXPECT_EQ(checkpoint_position, 3460496u);
        EXPECT_EQ(notes.size(), 1u);
        std::vector<OrchardInput> notes_with_witness = notes;
        OrchardNoteWitness witness;
        AppendMerklePath(witness,
                         "0x3afe0ea889600524e5b9ee41fe163209d1cbce54a199de615a0"
                         "9e3460a1fa11d");
        AppendMerklePath(witness,
                         "0x1db428335de79e952fdf1e7eae6d0c22d751c65e211d4bf22eb"
                         "03ceaa30ed70a");
        AppendMerklePath(witness,
                         "0x20f389af330a7a28d7c547978243a1cbbaa17f3cee62a9d5a75"
                         "8ca8c8a5d5e04");
        AppendMerklePath(witness,
                         "0x4a817e76e861ca39c6f1e915c89abf2b6db65dc655718f64482"
                         "929bd3c760813");
        AppendMerklePath(witness,
                         "0x6857b7e8d966a86e055ad80ed8c81d041100ef50688eed35ceb"
                         "aefcb64d4e305");
        AppendMerklePath(witness,
                         "0x799995660e4799a0c8664bc1ed6d5d2b42ac8893cc7a659b9a7"
                         "09a1d1735032a");
        AppendMerklePath(witness,
                         "0xebb55817d10e729b61bfdea7831af5112767e8e65d188016b48"
                         "283afc4205603");
        AppendMerklePath(witness,
                         "0xc5d43c6f1f31e8eb6da4c7dd423028e2593feff9a162cfc7bd3"
                         "89ebde667852d");
        AppendMerklePath(witness,
                         "0xe55930d7336e314c26cebdc45813dac5ee15e07250fc4b06801"
                         "6f3719924063d");
        AppendMerklePath(witness,
                         "0x778817a6b1ff35920b58b5c8b7ed5d92e80453cef9591b98754"
                         "d9182bd6cfa2f");
        AppendMerklePath(witness,
                         "0x4d4499803aed438f90326fa17990a46f32061512aa5704112f7"
                         "f26b52e482133");
        AppendMerklePath(witness,
                         "0xa58b9412b50437866ea0052d11ef08645779fa70b139d63d392"
                         "2435bfb700f3e");
        AppendMerklePath(witness,
                         "0x6bbf7c03a6649e73b9a0165fe3d61106d66b790161af59e19a0"
                         "2532b5b7da216");
        AppendMerklePath(witness,
                         "0x37dd26bfce3e3d691daf5467c11d8b5358f48221616be1778a1"
                         "8b56c7122cc0a");
        AppendMerklePath(witness,
                         "0xe00a1b780969c97ec779969d534b484dcfc350aefec2240aaca"
                         "d29f8b38a7c0e");
        AppendMerklePath(witness,
                         "0x63f8dbd10df936f1734973e0b3bd25f4ed440566c923085903f"
                         "696bc6347ec0f");
        AppendMerklePath(witness,
                         "0xcb129832ff83e5ab567f159e7d0c58a04c11074a9d29d2f21b9"
                         "08fd11dddc418");
        AppendMerklePath(witness,
                         "0xbd9dc0681918a3f3f9cd1f9e06aa1ad68927da63acc13b92a25"
                         "78b2738a6d331");
        AppendMerklePath(witness,
                         "0xca2ced953b7fb95e3ba986333da9e69cd355223c929731094b6"
                         "c2174c7638d2e");
        AppendMerklePath(witness,
                         "0x55354b96b56f9e45aae1e0094d71ee248dabf668117778bdc3c"
                         "19ca5331a4e1a");
        AppendMerklePath(witness,
                         "0x7097b04c2aa045a0deffcaca41c5ac92e694466578f5909e72b"
                         "b78d33310f705");
        AppendMerklePath(witness,
                         "0xe81d6821ff813bd410867a3f22e8e5cb7ac5599a610af5c354e"
                         "b392877362e01");
        AppendMerklePath(witness,
                         "0x157de8567f7c4996b8c4fdc94938fd808c3b2a5ccb79d1a6385"
                         "8adaa9a6dd824");
        AppendMerklePath(witness,
                         "0xfe1fce51cd6120c12c124695c4f98b275918fceae6eb209873e"
                         "d73fe73775d0b");
        AppendMerklePath(witness,
                         "0x3f3ddc746e57791a2cf8900143b86b9ff7b82454626f0ba6334"
                         "04f9305b6c327");
        AppendMerklePath(witness,
                         "0xe2bca6a8d987d668defba89dc082196a922634ed88e065c669e"
                         "526bb8815ee1b");
        AppendMerklePath(witness,
                         "0xe8ae2ad91d463bab75ee941d33cc5817b613c63cda943a4c07f"
                         "600591b088a25");
        AppendMerklePath(witness,
                         "0xd53fdee371cef596766823f4a518a583b1158243afe89700f0d"
                         "a76da46d0060f");
        AppendMerklePath(witness,
                         "0x15d2444cefe7914c9a61e829c730eceb216288fee825f6b3b62"
                         "98f6f6b6bd62e");
        AppendMerklePath(witness,
                         "0x4c57a617a0aa10ea7a83aa6b6b0ed685b6a3d9e5b8fd14f56cd"
                         "c18021b12253f");
        AppendMerklePath(witness,
                         "0x3fd4915c19bd831a7920be55d969b2ac23359e2559da77de237"
                         "3f06ca014ba27");
        AppendMerklePath(witness,
                         "0x87d063cd07ee4944222b7762840eb94c688bec743fa8bdf7715"
                         "c8fe29f104c2a");
        witness.position = 50401880u;
        notes_with_witness[0].witness = std::move(witness);
        return base::ok(notes_with_witness);
      });

  OrchardAddrRawPart receiver;
  base::span(receiver).copy_from(*PrefixedHexStringToBytes(
      "0x3cc201134a5242b938ab8d98ff2179c96a733321d58563320a1777a57fdd91693dc55c"
      "c06798259ccf63a8"));
  auto receiver_address = GetOrchardUnifiedAddress(receiver, false);
  ASSERT_TRUE(receiver_address);

  base::test::TestFuture<base::expected<ZCashTransaction, std::string>>
      create_transaction_future;
  zcash_wallet_service_->CreateOrchardToIronwoodTransaction(
      account_id.Clone(), *receiver_address, 10000u, std::nullopt,
      create_transaction_future.GetCallback());
  auto created_tx_result = create_transaction_future.Take();
  ASSERT_TRUE(created_tx_result.has_value()) << created_tx_result.error();
  EXPECT_EQ(created_tx_result->memo(), std::nullopt);
  ZCashTransaction created_transaction = std::move(*created_tx_result);

  std::vector<uint8_t> captured_data;
  EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _))
      .WillOnce([&](const std::string& chain_id, base::span<const uint8_t> data,
                    ZCashRpc::SendTransactionCallback callback) {
        captured_data.assign(data.begin(), data.end());
        auto response = zcash::mojom::SendResponse::New();
        response->error_code = 0;
        response->error_message =
            "51c140f2a42f5d163c9fae8ed68cd54055260b63334af9b384f6872f8acd4712";
        std::move(callback).Run(std::move(response));
      });

  base::test::TestFuture<std::string, ZCashTransaction, std::string>
      sign_future;
  OrchardBundleManager::OverrideRandomSeedForTesting(
      kOrchardToIronwoodRandomSeed);
  zcash_wallet_service_->SignAndPostTransaction(account_id.Clone(),
                                                std::move(created_transaction),
                                                sign_future.GetCallback());
  if (UseRustTxBuilder()) {
    EXPECT_EQ(sign_future.Get<0>(), kOrchardToIronwoodRustTxId);
  } else {
    EXPECT_EQ(
        sign_future.Get<0>(),
        "12a11ef57becd81aaa89ae34fd0bd1ce48e518a415823040eedb28d2c269bc93");
  }
  EXPECT_EQ(sign_future.Get<2>(), "");

  if (UseRustTxBuilder()) {
    EXPECT_EQ(ToHex(captured_data), kOrchardToIronwoodRustRawTx);
  } else {
    EXPECT_EQ(
        "0x0600008098b684d85b16a53796cd3400aacd340000000000029a860f79b1831fb89f"
        "d58aa6530a538c32dc028841218b15824cfc8f74d69629ecfdf10af714feab31084926"
        "e5ed0e04a2bf901e0335d37b27c67f016ee7423746dae6dd6330ad51c9c51b59fc9a6c"
        "4f3928e7dc1b35fe3811ca83e56b8587b1ddfb54e772c4a1edab18f5a5e2bc0ea5eaf3"
        "4de2a822f0971a9d68dd1367bb20aa2364c39a550a48c947f8b34b4b8cccfb4860519f"
        "0c91b7429d3640c2673131194f4cf0ee510b4c6059ee0702cbfeb394da711a20712f57"
        "eacc64b965b13175021245d4eaa87535a7b0167c72378b6949e027ed7a9a6e5511da01"
        "b2ef1a416637e9e970df13e5c8314800292580f9996b2da133fdc27b8b04f62179dbab"
        "1c9e105684189bb54c106b86712200516706df642bfa3f16a9eb246133b412ff6103eb"
        "1cf05aaa49d57dc4c2e1404619e4db7fff255df2d2102f16a716cfae5f35809cec3ae9"
        "12d1f847b3bd177e197a0a0e3dbf5bb8bef66c47924e8358685fe8da1b440993a27f7c"
        "576acc38ed50e069abb0b31581e30bae6755e1f8eb9cfbdbec4dba2590ec934ea8b11f"
        "39bed158d43daa11a359357b0e2cac0fc3f6e324e70448c0f7111afaaf91f33d77ee9b"
        "9abe7323d04aa6346ea988a2657baa98a4955d6545549fd898fe80734927cbb2f88442"
        "fce0828b759c8e63058e47f61d9d08e23d103497ab0bda68da1bbe3c97122446318f33"
        "b891f1552acaae96911331ba1603b1680b9ed65abe89e9382e1480097a270accf972cf"
        "e348de54ff5fdd1c72e77b4413f5caaa6487040b9cedcd55286bdb2876f05413f55d55"
        "4ab3d52c30f9e8f410d93e7817e977913074104ef5d958a8bcaad07aa189651132b93e"
        "f1e3a0dbe4f94677b46dd6cffb9fb4b2860b55ca6f02e2fd9ed5647d6a36e5d131e88c"
        "7d2fd01b655cd617fefacccde3038dee20ffa4e59e21c780c80103919ec6790a1c1f7b"
        "364cf4d19ca7b25b111e9e9d3c4a06dd77af7af94d67d3383fe38e16c1825b9849a56b"
        "e953777e86973193f25efa48968aae9fa50eee1b6825951530f1bf7e2dfd43dcdeaf06"
        "470564e7d17654abfdb7b0b2c54cebe7eadbe5a8dbe33e5d25bbcbc6ac20cd7e09021d"
        "e6955df0df7e6af80e5a3db991fbe9062c187f49caeed58fb5e86f10da70f2171809e3"
        "b5516b5dd6feb8d066a6cc517711d3cd0955d3976ac013d8244e6fe689654080862010"
        "d93e2f4fe75edeb8f964bf0ac1afa66dc9cf850d86841b4fd3a0b16c4c713893daac32"
        "a57be2af7eb94d4f1415d3068b67dbd544cfaf552b7f552da50d220a084cd8b19f133c"
        "22ac91213e948cffec2bc15c47bec242cc6419290b3940bbbb5a46ae1a79714e90d7b4"
        "0168b5de15335f5014b29e442e420c4b5146c5fd156f1ba18cbf5e1e5974f742c3ea56"
        "5144bfbeea0c1e7490d27ebc7e4ebe5324b35fd377a87177517458c16028334ed8da11"
        "890193783806ce5540aa8e74f845d4ec3d7a55a888cbf120343c4ffda08b0cd75d5a13"
        "085f1c2aed9031b469e2cba612d4a911d19e2ee2b5207401d3594668b19825c7260a33"
        "2c1aeb83337c7f000550d8ba008f84d04d2b214f94d11318c365f9644f4c7e4a675eb9"
        "38d963021009fdc5763ba2802a4271333adfaf11e68a45c87e3a4669ba04c86941b0a5"
        "0663f572ac0b9aebe2e2ccf9ca63d0558723eaf70235d45bea831709bd56c5797c501a"
        "aa01d40e293e073a5a7051f76aa843eac3a81fa2e1aca09da7b00db1514fe323b51886"
        "d9e5d8f8c8eef3396524a49f3e935fa2fc4f171842101103030307e6aad8c2066a9fd4"
        "e694113db64239fb1281e0ddc18faf6714c622b1fc95f5ab1ff2df2112e2da470e284a"
        "bbc7b70d4ba0d23233a7e7e7e08026fb0129b5717b97261db378e3e28f4c0e6d5834af"
        "22540ee84704f2cd905e3400b218d1d513a0107ae515bad93229ed0709f42baa11624e"
        "610e99e1a16f75afb10db17912041b34481839468195ef465eb26103cea0598a346721"
        "c95c08e9aec06ad9a33920fea44eab4664ff1dcd58532da5fb8c25a0066e5db411b705"
        "9af81c8fda2cf1bb7fc4beb06c49619553ccb9759dee4c239b96f81fd36f49732d418e"
        "0f9cc06e7c57ee55e891c223d075c64bbb86a3c4b9be4e10b49cd95577c370678e1032"
        "bfbb0e15522c68fdd54d8f9c24f22a4fc1f1474ef7e2c972878a7f70e1e46927a215eb"
        "ceeb49d3793493a25d9a182d25d7257ec248e1f1364f8b209a22124b56a735fe1f8e39"
        "7da310ace4bc3660e8ac7bdcfcbd7bd79cdfca908647950f4afc4b8df2480a4eedd342"
        "f7d784e9a296144db15c1175cbd58c3c27bd4a1c0a0330750000000000000ba249c6bf"
        "0c8b2a21725f7e2a5dfc35d61be610c8e34afea0502b511927f61dfd601c28d0b3368b"
        "ffafa3259e34315a89a29c1727301e9082218ad6380ff61ee67ca81adf57e728fed3ef"
        "5fa13fee842a6c606b483a6ead58cf19f152e4e72941629e5fe69b2ff8adfdb8d12437"
        "3acb26b0369cd2ce570bd86ab28225b83d33f031057cd10abfe135cfc4a0216ae2c0f4"
        "39c13574bf37b403b9377c5f04c245f093985f2a4d777c1455104521eb030e13ce88c7"
        "1241efb5d5be09dcf9dedd2c54f9838e2ce49a350c22296aeb0c6d908f9299faa443bf"
        "d8b5622b9e7e193ddf1a0a1191cb692d9bf30fdbdb595f1326138f8f540bd1c52d2b94"
        "c865d8d5eb19e3b3ab54ba0edd2c1079bea7a69b4eb4b7eafc91937e7e5459ce59fef0"
        "d069c80cea35508a5466e4fd583b505c099ccff14f081e6e05c61c5c2232b247c5eb79"
        "8e741aa71e0e4dbb4a52e5678fc0d2dc4252faba9d85f0b8c2082603173ec45bb0f027"
        "d543d8f447aac755d222199fa157d75ad7a6b5b7918d4ee2372c2526f6b29108328495"
        "70557e6146125d7ee75d005350d267b277eb84432ed79379a692a4990f6324dbdbcd30"
        "9bacaf49a1d8c903b921660d18f9b0427b20fa7fda2bdfd0bca0eaa4b6dc9b49884b93"
        "2e6fd4447e6dc0dbeb4a885c88d6ce080a2450e6d6d68149856740253f729a6763eca0"
        "41a14f7f727be27873e0243dfc5c799b55a5831bbeeac24be223d24144014c519fe28a"
        "7fe9c256fe98f3cfa25ba2c67edea8c7002de5bf42f62eaf224d13fbe3e0d7393661fd"
        "8f2776253e9e4028e0c9ca24bf8331b1071c961274615dbc3bf3c2840c9c08b53771b4"
        "7328a2868babed361a39869be29bde8175300f2f7ece1e5738751ab4acdae05d18917d"
        "43d9acb4da8054842a61c86caab093dd52d78d01ac14b7a834b955853be9cc8ee9270b"
        "c4c740900a80b83c776389391ab18553d15efcc249b79ed7dc6359084ff936a5f3236d"
        "a92520455babfa4221bd3482cf71c194002276f08c653c090fae90c4d45295bcd61c88"
        "e131b75e88fffdfc5ea38cca418fa0bbf69add555a89112544f8db58b493a9cd636a9d"
        "f530f6644a4d9838bd4e0bc52bfeeffc3f2ffdde6009dd773937362c4ac887208bf80c"
        "2be21a0c86720c7da0b247aacd698900fce3ad6b923fc0ac8f38b8456bce27922735cf"
        "a3f2cff9561950115a6e670a40eedec19e81d554d6029d86b02ff916eab6376e155f4c"
        "5f9709dea7b8cf436bb8159b0bc62e18a79a9b58135ae201f5c38b365ab3999be73216"
        "81e080035f365b83c21110838e4d941cd14bcf2a312e1705b63dbd5a5c0bdcbd014612"
        "0c459cac018e81918442cfac0ca5b373464f77bec69875f3cddd62ebaf29f96f751bc0"
        "9dfef97fdd529ed2a4121f0bb1abb1a1ae8c7ce0447660671274e69cf8151dfe58a94e"
        "6496efbd614b10f666cff607bac778650ee4ec5d034ed635b42c9402bd404f447b5a12"
        "2f88cc98be6ad1608e2e43c035f6e012fba140e7155f162a2c7aa48e3db90ee4b7d602"
        "91e28ff886d48b837f617597545f238879b1e4471576f5e967fa0be939cacd8d0df503"
        "d762c2d1527e4aa1c7233d7f558c68d3282c57055ad64d96e5b30cebe18bb9631794f7"
        "a8dff4b70cee08963d51422b1d21ae94063b57d3fae519262a3c07247b71f1a0b0c954"
        "8b9a671bbc84e897a90dd0ce7cf03404c3652d1dd448389bbf8d0529606736c71bfa41"
        "5140d318b7a3f318a6aa166a4bbd895e1963839f1bfa14829b7aa94355448daf1730f2"
        "20bd82fdf668586ddb95b2281e0b7c3c078c96c7017ef3d0fdc3747e9b4cba54d10060"
        "1a18c100b7bb3673a1c575d74fd014280453c1a3f14642ab8724d434d8c66db51e47d4"
        "1a30ad1f22b68745f1ba221dfcbeec933e7338b0deb51a74693f6521e4f55aab1fd4fb"
        "e5804b3016ee49f237e859585317122a52e76d48c37e6f904bf217813fffc616a56beb"
        "2fa8802ba03884010ee187ce649a7517d04c6249c59fee1923b7a1a5742edff6d2fb42"
        "7734a4482803402fafe25b0c4ff65cda78a5ce83927d4588bc51e40073e738c11f80b1"
        "8719cfb63c1fc23cc7d8da8b1c782e3943e1866b907ca5dcf23bf82eeed1ac84d0df05"
        "4b2f678c0aaa9d2e83eaea52e4e44d3d19eeb27ed4810efc73a0dcf79a78546b4886e5"
        "a9eb1fb13bf2f38570acc75a80f2bdd66b044fcb224f051c5a8c4e7b0da571bbb5950b"
        "44c5ff722a3ed9c081b1ba2138ae14b8ae8e6d72f674036a595e48e370c9516cc05849"
        "60117a2eb80a27fb0848c33faca0e7d613495bbfbd7199d391b82e11e34b8fb6b906bc"
        "dcc04a69206cb8e4561a78c0e28cdf302f742a7140b53f8a6ea7bfeaf0cad1e9dabb87"
        "d13afb42d5b4ee86be986ca4cbbb1715f8956dc785c6dc5ec1ff1564ca6e276a6f6792"
        "9b423feedb59769e5e18221540a8c0401fd1a3a7147122dca29c2fe11e5cadc6bfde8e"
        "bdf9cf1d99e6402f48d8f90ec6417319b2a93035431d128dcaea4e09b140e53684049e"
        "20104d4a21a5c386c856ae515e3eaeabbb4644fecb16fb65fe82b12f6370d8cb7fb583"
        "ed3244ec7f45f778a4d37e1210c4bb4f1d78374150c2e647279e0afe8fe01336581c2a"
        "1d5639f0a9817457c7bd40c85071c5575572c5c7ead64f82fe7338b9945233a9e169f6"
        "74ef697d0280445adf17b01160e4c664b9692b1055017f64656d8f130e595e97230463"
        "000c1c14137d5b680490981903c02eb4697098d37d8fa5112bebcd568ec36b64dd9e12"
        "950bc10c3dc6b2ca09e98db511a06c72ba7a3bee0f071eba4c4d2431f0dae533528b37"
        "fd94125599bce13157a0a3a3e967e59a39720f3354a9151b073d93cc431d1911faf611"
        "009ddee65da36669a645ad34114e0e3fe402ec68818fecd748e3b960ef4c21189dcf8a"
        "cc76b030763a804dba2f3a3c2797ff88f9b5ded0f629d7a54d3ba73c0e1044a925eb91"
        "3479e52ff68af7be4001b4c139765936432f0a60ab2a1e3315d24f68c635904b2d77fa"
        "3f970233bc630cce46e47bb85890a830b857c5582924d73edf459f3d4cdf5e71eeb017"
        "ed365e1a144fc5d2e48741acd7413ec1c0cb005f3d5d230958a80d6d9ece12eb85d229"
        "329480dec553f7fa8692e3c552c7e01ee66b0a162d18a77cc5c3715b3bb6e9f50b79c7"
        "3470237cb9bece1e7381e51db87b19ea9203407a0957317e68172a1f9a258511ffae87"
        "db6512e230ead6c0d2083aa42368698e73f3e604797c6c35809f036efae794681a9f50"
        "cc79b97e76d939717d97d0997a26f4bf1dbf95faf427b6072c93a7db93422a4f96e220"
        "6f196486f1ea7435fcbc4e34a76c55e256bef2ae35e593fb4325dd7a494204895b85ff"
        "423195e4b0769b6d1222317487e776407a04b2d1a79fad937d11dced5472f40a134815"
        "04cd0ce04f9c5572b909ecfc4dcc3abf03e9e01a25aea907946b8a0a458c659c7d4056"
        "149b1bf93cf3fb233fc22a1298d63309209c31e0c37c0c65c7780a9b5a496be8aeee31"
        "1957eef3898bd12c242efd700183c45c0dd29d9a2c214f68951c2dc2809cf48a82902e"
        "f9be05ac472845e4dfa67bcfa0295f666a695dd48e4294fcf2dfa9574a823bfcba5f59"
        "bbac1c3d71802e1da819a39b600b295f43b6a3cbb08440e54e9b25634a4986b7a79e21"
        "9a784a81d20d7c2207aa3556c5926309da6fbbc290c14a0cad1c451e61afe50e8a4bc3"
        "8580697cdbe73819fad4a61f06d917dc937c63453a4748c88cf8d7f020694a29827465"
        "4d5f1c9ed5b40adecf4cd60fd4130f8f5cee33ce43398bd0f2315deee8bac34f8f3c0c"
        "c5feb8b6cff31ead29ea57a0b425b22990a82659f62b26c756631fb51cb62bcfdc475a"
        "8d6079bc190ee353e2d6cf851ff252c617aa932b227377004623abd50d13c6c7162158"
        "82f9d9b1269defbfe6e7d760e1d9b4f424096eb6024575d1d169199fa12ef6505211c9"
        "76f9d7156e3e5a746766d60e9220bf70d01e4c75ea7e4f918f3edabcbb81865385e2f0"
        "a37db524cc3b8e24894e1ea36ba1662cf45838de5a06ba99d4885eb690961ec88f6200"
        "5afa5cd20e8f083065bcf5aa32eabe3fedf0a9cd4adfc43c5000d7c30a7adda7f2bec0"
        "a479e4792a3c62c6588c057952f2cf4917a079d486329d59e425cdae9216896d75ba59"
        "9e147cda0767138208d80b47b0dc8d7e4f176251eaf400b31ce39126a069fa6182040f"
        "d8c5455936c5958e7a81e2d337e77cb96f2ecedc630c8e35143bfe10f3db34e7e5afef"
        "dadc03c4720b2e6059c428ad0c72208f72a99c90e9f9fc6af4178d246481517e36d69c"
        "4e8c1b021fb8736a006221354b36339823ca83115a071bab3e23a3acdb8adab523c714"
        "53776dac66669109af1da6aa5002ff8df562b258e81379fe87f73f09df7a67aeecfff9"
        "6da868f38c05afab1ce1f3c85f051378340523e18875deacb5c3ade78ca4f3951e4384"
        "2d352a34526787a8b5ac3e9546babf05ba34e0c6e15034a3bc81006ade3fd8493242ff"
        "8fcd9480216c4bc9d3320b121636b84504c5b8d6fc6b8e789ab6b4fb213457dbdc6e1e"
        "810e5c74ee8fea2290211ec9f8795a048c83c71619671f4ca5a50b7e277504f7589db7"
        "37611fd410f52ba2763ece83121f6208df2f79c54cb4f54b54c2cfba640bf18243d594"
        "8d41e82153c84e56bb63e017b950bd1f3c2f478aa2e87ba8f015dad58d2e1f5505830f"
        "35885d006b64707ef8478f2a0b6368c8d266fe4b5571169b0b5ff38b85bd7cbf2daba2"
        "4dc356f1071141f54cdde722af04488245abaea1594a44a175150ebf32191d8f455724"
        "15b6715f7bab11c071b1d87a380c066fd4f662f8590765f7010f0b20c37c85a4d02bf2"
        "533f55c0253ad255f30a81469d3c264be3f0e8b3b7874328e55782095dff989ed6a199"
        "a4e5a5e01e10df855524fe08ea16d4eabd3a943a00ad8f241a5a3c1deb50e8e09eab84"
        "3d6e5d4e43fe27ff532be6d2f4a1a0b8211ba9275100e6f8a4b9893e012baaaee8a874"
        "436aed82eb65b66c1571ef98f1483507021cbfb34d0c29a280ed385105a1cc8d9adca0"
        "b40781783dffaad9c36a1b3369f006cce99738a12b9b0f5ccf6cb976ecbbbdbea3da27"
        "8e5d6253219cc91e3a697a9128220d4c50eddc6a84f05c02ec3fc3b9c4a6fbc949e715"
        "9a66c377e43632064d7f1bfd0a70e5c4436b91a97854e577afb995622d00c1e49b8256"
        "49b22cba6da78b2bfe0b0eb0616968a4d0a353429d0cc62e7cdf9009fec7c4f2744e1f"
        "c58a1ffad3ac21849a5b7fe92cea02ab13c9dad9306ebbcb135a940b591c5718e6be3a"
        "68afc39c726c301c425740e0174776e7f4ed461a68dea9776fe739aa0926179fdb7f72"
        "4567a29a5db2174e67ce23d31d7586dd28a71926a9438d19e216953e1efcba84c0c4a8"
        "7912a1b70f0d4948ee9c470eb896177f7ff58d1e67f41a3e1f78c06c9514997ce75249"
        "c783bad0bfb3746a7fad2c395065fe3258d5ef17bb6911af7ee0546a07aaf7586d182a"
        "11a05ea220136edd8805428a2d1f09150df410171293dd65bf65abee1e62813e869191"
        "fee5ec51273c508ba8c2a00427360bb7b474df59e37dcfc907fd33c71b958c4a0fa333"
        "c5bc910488a1b310eec02890acfb68ae65e019aed16fed498b05ee26b8f45ac0d3c7fe"
        "cc25deade0f7772937288a4dd365fe219df54cbba85ff4b352462b65a84f866f5f62e9"
        "3885c9a1106935bb0c39558f6b0721a2669524b064816e6a08440b994f4c4eff41b010"
        "e42a6c49444f9f45810861c75e1ea1ab88554158ae83740a96f1f139adc92e812409c6"
        "33375002d0037a8bd6024b5b0afaea2e13934d425a3a2f4ebfac62b9e164040837dee9"
        "ddb8cc50c89f54b1e59ec2d1cdf9baa3f345cc6ae250d437ebc9671d425542b256a23c"
        "63d9f4102b2b4f3d962a07f21750ba2c804c5fb934eaa1970c10a2b810b492604b7e3b"
        "b220d8a9b98124d16445702e74124981b371b889ec272406c9b2fcfa9f9aeeeb10bae4"
        "1898de2f899db392c1cacdc0e228c0dcfb1f35390d9e424d7d80e81ea1be08a6ce57df"
        "1d78cc663f956055852b020078b71f32a5407d924b324c75904af517ccab320ac8f991"
        "abaf14c9ace4585b6a13d4d93038910620c6c029cfef3e9a4bb2916bdb4a78d8a3d07d"
        "c9c9f9ea2ee39a519e1f293394f7579aa1d362fab32262f917b0eb5b9d44270dc19d96"
        "ed62dfe083ea3481bf8c2c50369ac00a57d53db0aa51c4eb90e621837b91b77b4e5181"
        "f2f9fe2e991fda50ac39dd6c87c3d0874bbeeb44912b8588c4733e954481d1df0ec784"
        "05e783c0b27afac70a55e73466e129cbbcc922c2260075599b1f6523462684a93fe9ba"
        "3a45b623a99cc6f1bbaaba48e92df45047c8b45e95d05bfbbecd63c5fa014f4e7eb308"
        "4f63b9ee381dd19909f275e4d1e66189491a66aff2545fa195421b47a75665026f3e8f"
        "43e60fcb1c92c34b615c8064108548f1e5b7f4056d1ad7018061af6632e6ba73f34556"
        "cb9ce0310708783a5eda26c37b866956136bf86d322fc15eb82dd7f6ed3aa4b3477a53"
        "f086b908d50bb2811b779db91a4f9eabec37a2eb8bc24a12b469dee8ce908ba0ec18d9"
        "848504822b59e0a60a484f877a3b10516688a9035c23762f9aff8bba863fb269c1e244"
        "ea8649bf8f76bd0395a6fd0a7fcb122982d994aea1bac2180841f04f38b7b644116334"
        "c70b72a51af276d02c35157892b6979257cc2662a15c1462c5c1ebf209fcde93107e56"
        "305dd6b89d279d94fa8d3ecd16120672f5eb10ef4893520e4b6ef493aa25a36ffa3715"
        "69140261c877c88081bf0a2219c8c3ca6593f608f66274ffbb704887f810be35ec5a31"
        "abc2c2d8f088aeb073b1e304104f4be4c72f7f1d53ff4931b158a4a45b7d050f2e4f96"
        "db4e16e08e5742d422e777b85ba6b24ec63afdd58341775b6a8528d518868f753ccffa"
        "f12a01bd0fc0b17880514f582107b316a5526f65c6df9bb78f0f75c1f61c0ae3f2cbb8"
        "667b9fe1e19fd8267a73f575d9c742e1db7a19066d45384c8843df3f818c127d75b1d5"
        "c258ded28d5b0881fb53cceb2da4a5873dc33014314110b75fbdfb02a04e8c70d48c20"
        "3ba68323c4944ebc519439324bbe437c3ed0481506d84868ade9b3a712075426e0922e"
        "a7adfebd115e8450a5fecf04110a69f4b04609a2f6af5fbbc7d2b26573254205afeb1e"
        "c818cefec1635c290a8e3c7399881738c9d3580c5d67d49674307ba90eddfa38373e81"
        "b2b71e432b56402f9ea915479e754c557eec2f4e5c667544ceee76fb8084d11a7fb1d6"
        "d44bdd4e0aaf788141c2ca69d65eb20e63631a49cdf974cff603f057fa1069f4c482f7"
        "050217ece44cb9dd9f12e6788ebcca3906e6f5f5860eb80d18e4962fa093816c9319c8"
        "c2ebc48a137eace2bcf3a82f00679d61250ba2c4aee603a5d32c943da0f93247bb86a3"
        "08428c574a3d4c55b30adfca6b518242cec5724cf89aeb16f279843d8f07bf830a56e7"
        "614d74a90176b0f243b0baa144981bacba03ea541699c2572b17b1218ed35ef00a19b8"
        "f1afc4ca30a10b10d5bfcef28cf7a38e52a80a8ec0125805f5bbb646d83f4aa04661ca"
        "c6dc82dfebaa0ecb65bde7ba2458d97250f60ec339b757f16c1daf3f9052da7da3ac9b"
        "f4b59ab698ef512c1c346443c8aa0c03a7347c54c02e5bfb3f8f6fd8bbdb56b2ce15cf"
        "e309c05fe511c377b8e541d41bfb1b17d92a5cd068466153a44117a8947e8eedef214b"
        "6bcfe84b38bc83086f3b9488ddf1808a7e88b1f151e2f20cfa0c3e9f129066c6096642"
        "593320fc096c3a144f0c7c39da00829c5c451711f99c3a39bb8a74b950b6a26e945228"
        "072737164550d04c05c76a2c9bd6ccaa5e8a91eb7c95b49c57378dffef549f4f9f145d"
        "31ee40e91acf3d8be33c266d88b5a24f9c0ccb59f4d2dfa2ceb6ddd9d17ecfcd28e6ce"
        "975ed54726e0ed327e1db5444fe702f6072c187a56e21ef5b7aef7f6490279eec130ff"
        "4c6277f103f23f1339256aaadc06b0b11f4ea919565022a0ddbd1e65e8c8b39511b56e"
        "76b9a93ffbc78e82867a63de168ef07d54fc4cb21ccdcb146684791994717421f2e40e"
        "4f52d630a0ab976533971b78565da673c262caf9391a3448f4ff7a538233b34e6348d2"
        "eaca2cf54e673093aedf6d81387a1fbcef16f1c42111fd6af7e240dbef2b64db9a2b6d"
        "c5448855252636616da29a8b6394131fc28b7492891f2877b47020c1df8c60d80735c0"
        "e363c4d474a4e27f274ce4225c9974b32952fa74ef391636d95540b66d87b92e2125ee"
        "05ab4f116431bf973a0d36fa062affbe9d4eb3329feab22d75e1d3d8a9e38916fc36e6"
        "8e1daf1326084b85edad57888569fb3b046727f375dbe76ce1d34eff8709df1a7fef28"
        "e28932e3ef10a0f23a03944ca48ebeaa3d6356b4b6698c56322f24dc03d122a5aaaf03"
        "8b2e31229f0f76fde21fd57644155bb7a4e6461ffd416223ce16b5bb347aa12c4ab4b5"
        "39cbaaa456d4f5a56ff8bb1e4413fe9b670da64b5e5536e9d18913ca2249ffdfe672a9"
        "c879efc16f1534c0b1aca955391a67b0d4296806820c2820f92178e8bb0fce0ccf8311"
        "69733352781ac17b923c9ac0059912e46895ecd2407c291991c12af7a724211cd35c07"
        "5d949ddd2d41584cd3dd5d03dbf0821ed265951b4cfe1e7a7c85d24c135fd985b468f7"
        "9a7c03ad63c862a5e8680d85e59f92e52f687eb27c784d9a3a7b0486379384353a0ea2"
        "d47f418b6422f4439c3b6a26133c4419364ad51e6a982c3b93398676070399ff765db5"
        "2a16d7ca1f28fce3d72e1756a843f4c05608e25261d0ece72ddef7032485754205f53e"
        "91f9b7237b2ea827157a86f82c0dc5eb80636cca8dbf1cf443bb8d7974615791f1bc6c"
        "f6f66ba603806cb7afd7f5757475beb8614f43263b2cc74fdad4cc07a131f00caa6296"
        "9b38a3405019995e935bfceff838dc08b2e9cff803c46db0db9911268aba19d06bb5b6"
        "b60895cdfdccc89513b3abcc446ec1b9505cd2e5d420fb4800d3e4fb29af20e7325578"
        "1b8e4d1e7df23eb3067c0beec07500937b42f2e7df7011d97356cc22a5087ac5ba14e8"
        "3ccfaa80e26e687e35281b9426f6fabbaf557de9b82b57610742f3cf75518b9e5aab23"
        "45b7fb901769718adc697d0ff5e5ad7de20626c4d50ab6fede26e86aebe89676f617c9"
        "bac33071e7824e450f6eddaf316ec219d8af04ee38ac12d7c4f871fe52b7950507a8b0"
        "e2c7ba7da4a881297cff0d3d096d0a2bfa81bd22ac4e2d12dc95597e914a57182ffacd"
        "9aad633a20566cc8e2d338ca2da4fb03a7de6c5ea1a55535809c4ec394244407ce131b"
        "c5e61965d9a99cccfeafb604249311b69bacd0f1fd83917aa7e035aea218573a7cebac"
        "977cd032ceb4369635d851a665420a41d2350c1407ce48293b6791b9f6a47913a0ed04"
        "c16ecc81517f8e7044ebb939c72163c53b250c4456f81def2822aa4cd3cb9ff0307a75"
        "9641c90e85755379f638618914d1a4a8c857a470e79e3a9d55baefe19e3a6f8b9ade64"
        "9ef36f87b4d4893d9bafe6d90f3944a393c242d322ec7697223678c7d89de9c54649a5"
        "99bf2318d0348151ba52fef9aa0e8563508a8df5a3030d796564b5fe8f06f4b7ef348d"
        "ee899714a195d38ae28acb038d26d1e47f07a5b83729f0b28b0e30b4819cc1681763a8"
        "9cf9247b88011ebf8b5192242699c30fb74403c59ece98b7c4521257ba3bb272bc1a9b"
        "f857698d8ecc9e4cf019d8b259b84f5f20ac76f50873551194e8de5722ee405417974b"
        "f9c84e3c0903bda45bf9affbb015881112df84d905fe9e1bf079aa74475144dd07069b"
        "336dc6043247f7c969b8bc0bb8a47241c63fbdbf326bc931374d0214dd7b663d7e62e6"
        "d27c9c0d36055ab70a138a1b3c1cd7c099eebc52ad8d4a7bc9ad35e380b98476e6c746"
        "1afc1cb43b01526e860e578d810bde31cef1c094eb0d1e588638064833f289ad558874"
        "80268bc50fbd74f4ebc4e152e2cd950ecbcd53d1b930c339e5960aee39bc09047d61bb"
        "ae0a748d666788578fb09eba80b1e4e7c0c91263ab740396e2838ab3c38dc39ed78c3b"
        "aba395d5f119ddbc52fda8e889a34c3b6bd9e5d0131a861af1b66d3698ab3c99964feb"
        "1719a6207d00d6b56d7c87b0ee525de9defcffa81b6f71e9b706619484e7b77d9fce1b"
        "beadf9a8ee338f58f682f019845151463e740bc9e95900bd2c2a15ceec630faff54a66"
        "bc4e55dc874c1015565b1eb8dd85c1e2c38c75395f5938a8abc52793cbb6e6f5acd656"
        "e7f8b2f686781e54ad23574fc74317ac255497f45e899c070dc91ae9bc5d12ca4ac235"
        "c1e8e748c761484145f95de6172ac116c98887d1c8a52167bfbb0ae13acc5f32b88419"
        "a0bca67ca16add6d583315bf62b764ceee26ef864078eab06ca6d3a865ce6aa48721fb"
        "7f53227e907520240d73f44a798bc4c8a62a824a03dc0e64bb2e56cb8e06b5134b55e3"
        "2b1116091a1b7620a801938a4d3943a7aee29afec7b79a579e1c62f1eb83bc05ec1c10"
        "082a21d34ebd4efc301ed8007e5fc21fb37a30ede6b7e5b0b36e754ec410e675f51f75"
        "67333d6f0745f3ef03b83c4b5caafb48e724314ae5c88985d5f51792a4c41e025dd1eb"
        "fe3b7f5ea68198851e668badf8297bdceda05ef66c819f060cd2f9342247b5ca8638d4"
        "c117b8477805b23e92edbf7a99517c620c27cc7f28512de6fa164a9608df89b71b4712"
        "3f6cff8f768f880385a13915e67c847f3005ebb9e6b234865b34e421199e1d6ae5de46"
        "f5fcf875b4bd728f7f17eaf05234a0bbcac6eb340076d6aeb5cf6e2c8cdfee68f9150b"
        "6c51b2b54d89049032ea59ca9e94fea7b9ab9f2600df3fb6ac8893efa96264cdf27873"
        "7fae49040ebe3f9eb80ae8463a764159e3b240d0b337c3877376eaab1e5824abb899d9"
        "6944430dafe19c5fc949bc09473df68ed2b7d5113bd95a295da9443922e8b86e29edb0"
        "da79fb6526a8e7a50d194823a0d2ff23499c3c81e7ae77cbd1a5dac4a04b93a26b9fb8"
        "a816a4d98b15dad7ba59fdb82bef1fbe8fc4e1ddfa0ab2b52423857baef18db48af6ca"
        "623d63b0d2e167bc784688ec7cbca9136ff3011c1b0929ff1ddce8007c48a0245a479c"
        "9bb5300fe89c589a1b235c2367f0bc1fa54961b140b9873db64dfa6ca12318f688cac8"
        "483d792457e6e3284a2ed099a5abbc59f0cb0362d1987f4e2153c218a0c80f5e146868"
        "15f5fcf40c5b29dbdbc14dc1e0d2ae4a73b3105daf8f579c5d4b9e654e1c82e52b9a1f"
        "8a9722345a64fcaae298e23c17ba9cbb2f8156556d20fdd5880664d13d5dc2d3a1dbe2"
        "b96618e0c63dc7773882ffeb636913a188acaa13f96bd8bb901295dc56bb3ba40f1933"
        "fcaaaf02c9d4c78660ad94e44876c50cacd4cd4600f1f349c44c9ab00d9c2f90d37bb6"
        "5059c1cc5ac808dac705f5cd8e2f961be8f209ff3833be084c305300cb9f4478edeea7"
        "3e2d57ae88daeaf2e64f61c8bd6212ed1d488016fbaa8240544050eec49f998446d57c"
        "5f8adcbd290c18e5135a942313c206744b714526dadf7a51b25452909bed52c7abd4c8"
        "f401faa86f9e6a9227b4e9a58157d95dc50dddd281973a0f2cf4c483ac93067f98b8be"
        "1771f7fc9298cbe02377255f416db23066ff173325954ebc40522efdb570a0268cadfe"
        "d3dba6f1121c1395d36fbe6da08deddbb2a9bf58a97de41a2645b9ee9ce9e03b09494e"
        "9fd799666aa9cfec102aa74360b05e68f5c8b12f4f34a8fcd69ef2795224bc7e852f56"
        "c4db6d4ec58684f059b0d198cce69d2efe4efb1939869f1d0b571326c448dcfa05fad8"
        "82021b9f63fd9d55088cc93a8d091f4ad7548439c94a7513caa9e8034e0428c856fbdf"
        "1f19d1da523dafdeb6e666449593f1b4fa4104ee6df058f519f6b3ce0ae7988c64c700"
        "a33d0c2e21339ff32e2c3f1d0eefe13f9308985b81ce02e2990506ef6b2b3406350010"
        "e3c2a2a2c69effb4982e194df99187f333f849c3aecf1bb27fd9eaf7dd52dea837ad99"
        "280432384e79dd023135d4bf0cf98a0f9dc5e3c7a656f32a6047aa73374f7092b21637"
        "669676837ee5486b96c2f90a6d46c2d6cd58223078cce70bcb5ce2db96e672941c06b4"
        "60e333d69fc336061644d5f57aefa28c0a842047bf7e20714facc8822df6e30b1dd99f"
        "6255bd0bc7b1828477f7101e7c2af9803275fc08ec22cba5b1b7a5126e7ed9fc6f43cc"
        "bc6cbb1cc9c81360d19624bdf802085b9f90a9323fc884f46f6698e29ea6895f6c03cd"
        "3826c74ea8953da759208c97b48c9e73b3f478a01dd18f6bcb0374a35eef77941ee6c3"
        "3ddab5d7b2e13292b4e8ab3de8d31e7916f414ee64df6071b2e7cd335805bb6efef488"
        "1f60b0382a7c51f8137c3e0f2e4f8a84aed99ed2bf854729990dc608f8361be16ee17c"
        "086deb8e30670fd7c66cded882e4ac32357e1e794afd020beb7ef78812f161084bd4ab"
        "243e06bc932d30052d771558f7e335134f5696c6bcc05fd8be23e7de4809db0f7490da"
        "30e0cffab40eb4d67b4ef260516bd9a27bd052052f4d174bf878c4a5809acfd1bfff87"
        "277b2300d9d9da0881b1290cf788cda17a8afe0f8375cdc2cdf53d76322c31d00a1de7"
        "dac2259ca3babe926481a64668ecf5ba571e79f2402f45dd65afc9ad03f2547a6a0371"
        "dca5f9cb1088810194e986f2491bd9b3f288adf603fcbf60b3fd1c210519178b39cb61"
        "250f8b4627b494d107c1ee111ad1680e4f0167b31083db15dad426411012b201611305"
        "b16531040041f51717aaa4c0a4d35d2f28b95097e550d8e938aafeb733234a8b158c51"
        "9d4a5c35fd6b359ebac44554e3238b53bf64c5c1d25a341f59338661532bca8acf59c0"
        "16487f532dbe002eea9fb952865590c8a5fd78da3ba3d4004aee0866d3a093b827fc16"
        "2c2870e88478784d7a5f1df3833f3a2fc43e9758d9be0fa0e01b3307f0d8ffffffffff"
        "ff7219faf117caee2f2478d00768dae6bcacafbdebc6d9778dac54bdfe9bf3d106fd60"
        "1cc3c265cc8d2be865dc96ba92c4ad96917d88b87b2999443f98a546ad85f0c8af957f"
        "0703984c76e52f638f18cf71195c78f8cb21bfebc2ead90eff009f4e8b17eed014167e"
        "49e4789503c99ce360ca4502d24ad9cdac16f8cf6b615b82d1ce2142d6d2fe78513317"
        "bec6ad4121fee4429a0c8626fcc862b5b34925ef05c139ae480bcdb5293b3b16ce1168"
        "f2b3f6b2486a323720365fc29dce3db750f52efba1c5e745617e0abd685cbc874a5ad2"
        "9530426747dff2df741554818d43cf984920a521fd9d8c2e844c64aacd023a50f747ce"
        "5022a4ef3ea85c0e5a4b81a44cb925dcccc107fbc60e836012c5288e331d5fee16e657"
        "9d03d1830d6cf63e70374624aec029d872257f9b897fba9f9153b551fe59789af4678e"
        "94ce71078a2fe6130752a25c8b59abbe3828c6f3824515a634eed36eba9eef2696cef0"
        "d8c596c954b88142f5b27020481f4dbd14caf998b260f3b421a9f8df5187b70484bf86"
        "55888ce8c366b6bbc0ebd321c3d153ffc8df9da2aa8ebcea42db688ac9b0e7856f5908"
        "162f2c23143e8b292c889c5d3f03758d649d2409987f49df298f16e44c376013aeddf7"
        "dc9da6e04ad9bd6c6110eb4b39131c48f5b632c85ccfc5b54229def907f4109d1fc9e0"
        "185800b2c6d9186d3c86e9798f9067aaa86e526638a7c024ec321ef1950b075c0d57ac"
        "2f918c408b6e688bf7377b149e46cbcb93e5c2d6f8f399987b3ae13c501388ce30f984"
        "1ca62f1020221cf799e7fad719c1449985c8f6aa7ab3669737778cdb1525ad763de352"
        "ade4009eb8b4bc58a3e73330174a8256186ae48988d1841ab39550a93e6d0b1357b012"
        "985deee730e635649636a0b6458463b97c13b6eb458bd75f3562e3ee951a5d7c4769fd"
        "cc5a4609dc99535fd7ce995910cbf065a257919668cac05ea3283f06bb87eb29190539"
        "fdd9425df373c40219ca6ad7c2b4062f66929a9d9559c0f08ac52b39e34895fc8ba84b"
        "fb3d0f180276ac641d44252ec3236ccb6bb206db5ad475baff1e44b771ed3dff0812d6"
        "2a040c43b351d744dd7fd9b52b06c4b1023520d603799709b4294edcc21d785c4b9a7d"
        "591171a7644241ac78bc1fa38c9152194ee34c9b4bf0168bfc4abfefa848a21b8ac1b3"
        "5d8b062a26c9681ccfdd11e02c4b5dc820a8aa6ae10ee9176deeb512deade969198205"
        "2c611ff5db879197d33938700b29e086a2c0422a4b07d6c59d55d5e6bafa044db7dddc"
        "b5cad46289e409922f64b4d1eb8133b83c695ee404a264c9f186ab367501e9404e5a23"
        "f21474656bebd96ae3ba0a70179ebcd174363da323c51bd97625401ea758110262abc9"
        "642da7bbd5993a784faab276e30c1aaac9480d4e492a556e19e0c3d08d3b1f70fcdbe4"
        "48a2a3cf4f159a655a150d8b898687be46bf5d632b9c13e36cd0b3ebf9f7915fead471"
        "8f1299285c9a4df362b7028347bf222b3641f366be48648001b1c48b1785f3a93306ca"
        "a46c3669ea0d822e1a0a4b8805ab162dfbd372e6c428f43463752bd4f7d6c68aacc1d2"
        "64b35737725aa13e232661d961eceb4e04ccac77ede13324bf4bb20e19cad231ff61cd"
        "1ec45a1d494be8b74601cc90ba066cf0bd6c0e07399d44a721757d4e92806fcb22802b"
        "2c08c327249016f4d432d10a11e74140311779827443e98fb996721fc63932b1c8a423"
        "2475d4debf2fcfec145519ef7a0881efe846fa92eff8034809fa846fc1784a8bbb9c6c"
        "94619538fc150ac5efa1fb630d23af061bc2e87b75fea51c748c9ce19003a42a00cbfb"
        "9ec746913a8cc5db1c065104d04e30d93d62963308eecb1cc27fd98e95ceeaf05b8d39"
        "747863ead1924beadb4404ba9911af00889d81361e2183bf4d3f1872aa229ab1afbbd5"
        "6d4e6858694d1e5f7aebc6a73e4cbeddc3ee638e7ae69e30a7b4ac67b424b775612a79"
        "86b2e5493688f07fbcb25d86b2e74192d714b03fa898524348ee21e313adea3b33f94a"
        "876d6bf41af3312fbabe3d5682041757c82219f501f55e8f8a9a99606b3f52b226e3dc"
        "b85a02bcb1898739ef05807988084cb7aab91d5ed8ea000438c84b79556674adf77794"
        "186bb255028cca2df1ba8be34d48c79cb2c5b5e800a54155fbc7f29babad51cdc55ebe"
        "e2a96e0918edcf382a04f5ed2be8d4d334d9b755fd2a6aa4cc2520dd3bead1087379e9"
        "37bcecef6f90c3c7b975bcf90dc1a169e52748bbcfb0675b51c13f6d803ef5bc8b229d"
        "9fd135c292c12b8958d3854708661b33f6272897c1167c9c571c6e1a79c84316ee7fa0"
        "da7a6b0caf789f0ddd71a65977a288f53ad7ad7a56dabcb012a84bf5365cd615f40974"
        "3ba0f02d307e5dae63967ca956d54d4d67939200dfe79769b7e960aa7548c1aae02c04"
        "1e8109171fa1eb9a418eb0e8dd4a2278b13b902019457b5740bd4bacecba131f6844fe"
        "239bf0eff5bf412d300d8f14c902d644b2ca908bdfd5766a9845c1a79c8ebaf9378cd4"
        "784b805dd57aa7da23671432d0004ee87e47e7f5cd3a7a25f0c548e80146b03e9d7498"
        "d56557f8b0dec208e3b7680cdac1ab569f751de460c2cf698995508397c5369ba90f30"
        "fc8ee7430db15260f5a1a7cc7e7b1ed004a4decdf5aead619638ad9f83c890f600541e"
        "332422531709f2585bdac8edce66348772e2d694ef409041931f62f44ed48609b10dce"
        "fc89b8817ed886067ed111b5915d4da37c2298223ec7629c6b24e49004bf3858b39478"
        "67ecf1b3c615125dbd5d3ebd8e3b26eccfb9f3b3b9b650387241942302ee561ad7d70e"
        "12b93baa249f1e21e6f758ec3096df7aaad04ae2c167e4c23d73b7a135567b5e82d098"
        "e7ebf815c1f83ca26525af4658565c3b615e12e4c408616b534f5a6a4ae9f19b4c1b66"
        "f51c4184c57a5cd44837400fc598e26d837303b9eb567e193c39968b9effc0cd0f1524"
        "94b4631c9940ffe116b7aa6363a3a61dff01594edabb96dace270578ee4e50f4122fa5"
        "2eeccd7eaeb61461c72f90d1230a54f424b090f4334bc4fed186c0e51ba61170663451"
        "e1646c24a6c4bbc4842b095b22e5a07b2a772986d4a2cd70c5459a4d36dfa45463cd96"
        "85c083651d7f142223c2edde6fd8bd19fe7acdaf35d2a0dfcaaa89f732bea38f8f26d3"
        "75263e1c51f52843e30ea61f2ba466846b62867621d8696b8acb6d5e5d7af0c6b6af9b"
        "347d459df83af0c4a5ffc9910403c7313047488c1bae233c3df0155c47d96d5111e06d"
        "48978c8dd0e6746ccc1017598ef5b8834a8f25d2269d65bc6e2fe43ef238aca22db015"
        "5c5eb2217b317a671fe633d88239a08b7e8f1ec059774a94886a34f3ad96c81e6ae716"
        "b138d702b6334d071aecb68f1be4209a78180dd5b284e011bcdf861b06ddcbe3739d1c"
        "e2beb935859edd55f2cd31f4c7b2fa72b83154a51c20f1cca42f606591ce98d41ae9a6"
        "ee60b4af55ab62daceed5b38e0b76b5b0614864aecfd65981014e9a3cc9e2b2d20f51e"
        "52b059dc831fe138094c6c487b481afb593f7e39c18046c1905bea6ac30b0e106e9e8e"
        "3583cd3a43f7f9dc1babda14e5c769393d9f1b6f25a6f078f7fa990f8d89692beb153d"
        "23a43f8eec9bb48831a4991c8640112e9bea834dfb5f6c314130702549a7b22135c67c"
        "b7c268cfae291be70419f0650508b94f79bd9a4a234b0181ede018db317b04be719889"
        "d99512d645ae22910108a0df5d6ce508a8af9777d5c3c14d518e53b79d037849733504"
        "e041a297855e2d743a7070d42387b5308e244fd993c948a3f282f93461e21429833c00"
        "32042d3829cac055de3f17426590177c79c0813cfa4fe60ca720d54627532b07becfb9"
        "63ee1a552a1d906e7b7d61a1a712d3fb3e6fc02509961a2f32337ba986005718902ab0"
        "79978a639a52ea8daf5ee2be23349b3aee71693e142d34f183590c493cb75aa2434068"
        "d2f3812234bdb120bf1ccb6850fa1155fa216110235e9ec6f1350442b729fd1facf365"
        "a8df5cea4b44054408c4ab405a35dc3c3ac6a3a2b42d7fa3df14c0164a22c8f2af1acc"
        "dd613e86ef00db21d6acbe1c85061e5f45530e4c84c49f4c14527ee1f1dab5e6672c74"
        "9ddf2e1749acb9c51e941358e91cb842d6a01198d90739afd4eb9b9e3c13f492adb70d"
        "a52035fa94025b2d4287ec6a9907ba3ccaa60d23044ddbe72bd392511d0ffe77cd7ec5"
        "10114cef3c1958d2c3dd7a735d829e4bf3ed140fb27ab9a685fbf23fbce0fdff333764"
        "29245ea43c8682fe65ad8559891a47d6f2bb4a6054a1df87e118ad4e040062c17c16c6"
        "0a80ad6c85a08c5e329958277ddaa01d112f2cd0bcc47a7e7e1e7d7ff6d52a59416aa4"
        "f79c714f33953347f95e54f57a4dd67e62f69ab4677f0f0349cbc122a28cf960044fd0"
        "0a888c646a422cc1b8beeed0c9961e2504b0608c212a37fd0dfafc44cfac78aab81e0f"
        "8cf761e7b605b9253d7d01526ec5e4959bae753b1d1a57b462ca4c808fa919ce77c61e"
        "0c4753aa85a4fc2575f5df013d50e8eb6ef50cb31b0ba364517f55add2947849dbbd88"
        "64e9be433362a84c9da433868625a022cf74d703fc55b6726d8523d202cc75acbc5a23"
        "942b856dc881377e4b32603b3666bc017689f98afe312329b11ce750455fe2d8b5fa37"
        "3b9878d77c894a33b417b64d79429e57c8a7ef9d4cd24ecf1c99447f7b8a53e328b01f"
        "640b143581ba247c0729c5a5ddf145edd2240e97e6da10d2cfaae1615d927dcb21b613"
        "139f341e6a3bb562400743c846e75a654012416964fcd0b5ed6603373066785d51122d"
        "1d301ac3974c825a5a61fdfdc1c9b183e778355f54e96333a845a602a1ea673c10db64"
        "54dfb28ced40f3d53bbe9d088ad04202f15572bd007de3bf409f9277331773f726bee6"
        "9d701ac4a7d25e3f148917aba7287e90c0b4b554367deb34c6703e4e8f7d68014567df"
        "3da8578fcf282e798ec59fb6cfc80866cd233112a6ebb6125b3b1d36627e0fb6da0577"
        "08805d4c05f87ee249907448464867041379ff940dd4d3088d90e3a258a4453516fe37"
        "81d6d966cafab063db5c4fad9f4d221a683e8aeec275fa2a31a7f7b94d1c5ac411e52f"
        "c3e44123fc7faeba32f852ea2f311d0799404e091109bc07592ce6c40f0eac30d8df26"
        "b8b4977dfefac3424f954a08bf2c2d60b0c914a947dd2dd14b2349cb4407a075b6c149"
        "1e5034bad843c9061cb9499c80f44d6e5bb76a7da03bf2324f3e0cab6145291f751a64"
        "3c902ec05c2a68af7b8ddccc5438a70d137fe6a88e0472e72872161f630a5172529eaf"
        "b968250ed634fde0e2711ecf3e0a59e67553b552ee827e592f3c4a05eb6275b9d61f00"
        "110aa669ebd37ce19269a8934bbebdd2d7f09388c887607bffa8803ea2dd590d24dc80"
        "2b37a10f36bef3c2dd2242f34ab46cfd2d61a512bcfdeb77ff53118c03f93347c3e0bb"
        "7c48d64c75f97478e69ea32773aa70faae87b5c934ba4dfded3decd8aeb17a5456b074"
        "7670868166743da9a8612a7748c3d305f2f2cbe2c38431f579fda1784c1c85492a6e02"
        "565cbce177f3edce95ea61c9254b7c7c11703d1ab41b66098eb0d26e221a485fd35648"
        "323cb0d682bc6ef484c332ba72b1a28435e8c944678b8b50f4496a84fe1c4d87909963"
        "d57302f8c836e756654f4133943875996dd783057618b1589c191b2de55f9fb01bdfe8"
        "937b7caa3211da7df1cf3a1a25fbc0cc3b391b29fd4f1b5184803760d6eb3eda10b271"
        "a6b9edfe90a2f5092ed859b90895871aedf7d5953fd9c1cc7e06e239b524aaf4965b29"
        "5cef8f012fcb5a72090b7f0d7682a7a68891a3d45b99e8d00cc5fd3d362133e445c2c4"
        "d806d572cc5aa127d52d6d86c56649c2c0c10dedf41977a08fd71a554dbeed56fd2191"
        "570ee3dda16aa54c1abe0620bebb62e8ff3d3ee0d457d5e0f7a237b720991c95818dac"
        "d98a0af441b6dae447f49d7b304ea9b21c3d58a7a8257edd62ad4f02bab9b89dbe54c1"
        "f2aa61afd6aa742e85bd003ea1a9872dfda478165de12e9f2ed5f2b1ab3e5269cc9c4f"
        "3ae1eba926e3cadf54a7a5c10df64685c32253bc7620a9a83c4d121147e79d93cdd7a7"
        "c1465a471543912677cf7f145c7efe1c05473e308011d44f5d077c7221b12cf2450870"
        "5dd7548be1fb279f38f00293133e283673eb4464e69325db0c61a517705c565a8e8095"
        "bd3f8d986ec33760bde83a13073ab9228d9eab2dd39b835c9b8ae1735489e69381a9f1"
        "7348b086facc9f4595311df69fab253203bb3a62403cf1537485ad21e70939c0a030f2"
        "c9aa5edf572c0f8f7543df2d8fcdc2be65754da85fad1b7ea055b4e387d30769a85ffd"
        "ae78d21ce68ffc3f4f3cb40eb7b9bed9b81a197cf16b0d4f46e4f08f26c1c3136e0530"
        "2f3c24a984d42994380aa534db243453c1afc6b42a2cb590b3787258d7b845e03523aa"
        "6a77da7575517898faa61a8850ce22401110d495587478a8acfcf650210d51e880b6c5"
        "b05f242fa354fbb9fe114f3f811112eb26f71d14b3d3841a53973d064279d538a2724a"
        "a0feeb5c3e121ff55023ad0e0d586c94e83af3e2afe78b282c2f7252725c96d36d7d6c"
        "18d1ee8b99448b2c2c3898cf4afa26d02f8ccfe30b5fb8363c0f40ea3da72d0820c381"
        "8ae9824e96808b6a4136bff00fbe0d532527995d71d5751928394eca144c98f5cde70a"
        "44a525cd03df873906fba4ea08063b23176b55c86d1d7a4e5e1196f855e5fac868cee7"
        "4918297562ab98d5eef11902adfe7c2e9ec4e3b8dc911d76ac199700e362bc2c26dbc1"
        "b53febdfc5b804012f65b3e60acbc071c545980e403dba893f1ba45d991292e8860ada"
        "448fbd885f331ac54943aab1e387c6e13453a2c372b4addc613710661b64a5890064cb"
        "55230d89fbf5d1d7336f84cf859b6d4633c193a1e439bad6ee4db85d6eac1f67233508"
        "2ac81702af43101afcbbb0b07f8a0e7de4f1953e00ce53e2a67343c263393f20e6909e"
        "af8c0776b86f7f3a36cef15e4a2cd2f58d3ae3de1eb6f92fb5ba4193095278cca673f4"
        "838926902fb1f9f4134e2b695db8a68dc090831e6d5eff5db41f760f71b08e738f7bdd"
        "aef24c5a268622ec095c07e86bba75208314b9f9b08911248a5b2543b4427e47c7a406"
        "bdc002be6fc9333286d6eb1b64b29c87fa48e61314ff2a102f1a0c9f93969f2f5b11e5"
        "8b26b46e37fb125e044e653398f09e56341b8df20ef59e2dcb828dc5bbe7827b82ea48"
        "ed9932da4008c71f3c9a03b38e2fe11af20999c9f679c0c725fa016b1f2eecdd4a4e93"
        "d9156187bf278f6512cd0773cbc286e90ee808d748045c7cecc681647116b91699f71b"
        "5040758fb2125301425a743b0baebd3b4d05c7da366b71c536b5bf7f167fb66e7f9077"
        "e053694a213e7e6ca722e963da499658d120227dc4fffa885f5d6d23a6a482d6d7a571"
        "0b010fbf8d9d8ddb2effa52e4ee2e6dece00e186ac678dcccf7445bf8050ac59dc3367"
        "9a9deca7ed89e825e7cc0ad9020fbe9e7d15312a08d478a05f5f8d2576c82f07921142"
        "95cf9bf132053f9ddf98e6699fddc8b6e9067a2659c9e29261796c2e71d326fa7a70f4"
        "ab7d0baeec8243d01592e0a11f901e0b04ef916b954505582c7c38b8fd26a46989b42b"
        "74a2048bd97819a680dbfab4de25a5a8816f42f6c828245e85dfc7d26ddbf9285d2c37"
        "217d2bd449a657148d2f79a42e865891f4512f15708b596be0e08b7ab9afbcd922a427"
        "0d894e47b6a40f22c55a49399fe8110dba828f085391933bd8d9cdf26a0d8c86dff6f1"
        "692307863b60a917a408e2eb34029b826e11697d4a65a06433d47a1c0dae3483d866c9"
        "8bca2ef16b71f69a2e0ef6b1fd55f4d053e0be01e0487e29f66f690c62dc76d4546e7c"
        "d4d39aa9a5b118a6e2514f9788851bd238c78276d641d5f4541920a92ed53e79ee3e60"
        "5c7f2f22d084d9be77c9d3907859a8c2697d8020bc2a1b7d1861f19e7fd42694dca2a9"
        "327c886c79293005d2d62700beb76729e44bcaa2022eae50d276cc0c9ef50dbb3d2c28"
        "2ca648dd19474090c1ebb6d38166a85a6b0f566c1e718a42f005388e30018069080a2d"
        "36e968ba6a6b6e9522158e39a43b73a38058e0cff066884da2902498c73132ff118550"
        "a059281997735c5432f64ab9fdf9c6e45defc2c8ee70752a32f8a22f264a33113cf2a1"
        "8aecc403587fdeb3c92c6af82488073d79025c7617f2221ca5670db1b70b91c932dad9"
        "5e75a092f01084a3170ea696c51c7578db30ff090c0010849ab2ea5441ccb4e23709b0"
        "e19f36c4984c0feeef219c77b2982aca2e3cd8737fb96334695b5b1749b4b78f52aa3e"
        "fe27473beda030bc25ba93149ddfe45b843a893615c46508e126a50707a7f0a5cd0115"
        "be476a83a6e864820fa1644569c1dcbc15e825215257b0c95815dfdc5dbc106fd41fff"
        "5db076f2ee282e87dcc440631e09ad0f1cbd9b27d90b0ace1bc7a93627561b29fe96f1"
        "bc690be28cbaed49beca1bd6f4d1eb48cc8131d45631828b5711eaa69e2385afe44006"
        "c476a70f9e722daf2270dca3a8bc241b37851608940bd4bd4c73b51236d6490c65de4c"
        "e856267af897fbfedb5b7e65b60a8096463c3d61d40eaaa54262e536230f9b212e5d37"
        "f619e401c830f529be2215fc66f7f9e80fab692271bcdeb00e3886db7e5092252e467b"
        "f8080c98a7642760bad31550a74f0efce93f27caf57433970a204c65c2ff9eba9748ac"
        "9eb2b67f6156d92d88d132a98e817470c35b2f344e7dadd9a8413c5d36366cb8026f7f"
        "534de9fecb5f0f5d8006b318b6c888ca3665086454a6c693c0fdd5d05059dca462e5ef"
        "466352d0a0c7d09660239450270624fb815bd507eb18f252829d7517caebc23004d5ed"
        "c44747eacb4226c419c10768cf571d90c1bf13967e71c30c06d04ccfcdcb3c1315c4de"
        "d250ebb3bc5e391f6350938c5a8e314141e417dd4aafddd5ddd6258721c84eaeaed6ed"
        "81c8731a1e8cb57a7fcf3d0511e22818fe4b879e9171e8465db90a983ee8550ae30333"
        "b73938586faea4b614b3dfc990e889d6cb07cc316b9aad9e5bfc4ddf12cff7cb40083f"
        "ca1ae377fd988471593d34bc24af51faea96ed3f2cc496df795281e062093482a15cc8"
        "7e386f9f91fe50ce8c94fee284cca78a0e274b8f7325b8a8b1d1bc06ab9670e47d8358"
        "acafe6df3dcb1b7a84077fc6760e9aa62de4a09b280ffc943d4ac0bd4af79d40300025"
        "e7c913fc89926760ee4ffb9933e28f4d0e5c05e8189d047f43eddd1d55c750432b2d63"
        "3454156ce824729ee64d37bfd7d4e52cc7082f571b4c9caeaf2f8c0238ec296facd3ca"
        "77114844160700fa8d5595aef37f5d260bcbd2d850f580c45a4acda2ad865733a187c7"
        "e3b1ac3c8cb493cae4db0b09864f1ec50dc8bc76de146f7932d3b0a1bb4d11402c5888"
        "5881b1b02fe0dcd7110934ed215ba86aa473a26d4eb9ef56b98c5b9bee57ca9929652e"
        "743aa088061803a307b33d04af89e7deeed3b4dafc3ffe35491fa7dba31ac5cdc5514f"
        "5a6cb6a5ef89a5d2407ef2730673d8db0b0d7414db75a08339ecbb1e70d6901e3fb24f"
        "31d44d55abd4d3fa388e69f6007ede703cd21316637b9cf2868d9ebd3bfad8cf0710dc"
        "0c0ea8286be332002786d7c0b98111ec59839fb341648a8f1d1d96762a94fd428bfd0e"
        "b5803032a4e25b959b0347b731ed649e951ba67e4f4e1050a4432c0ec51d04635f6d4d"
        "bcaef3780f75a9a0e05c9b03bfd7d223f7733d8bd0eeb1b5e6a36b5d6994c893f29544"
        "da8ca8039d0d3d03014fb613ca62983f6668f4891d118bf73fb1f341450dc36ea4c8d3"
        "2583c9220e19212f9b38fab8916da17f0c9fded4d7c1273089d3b9cdd6657a931caf67"
        "daaaf224cb20205bfed5448a507c2163bce187dc2ac7fe63b25c1943f93d356e4e40e6"
        "7e8db7a5fcb71931212fb1863c76fcf402ab4e731ca1f30f09c1f719ec8f810b291654"
        "641f17e0048ab201208f2604f5c4ed4e3760707482a52f3940d54cd1dcb2eb16d62a01"
        "163e207a2087c5be2aeacf30d12fa5c195a3759e87db02aa3d267eabc0df176a50160b"
        "960a0abac78983aab5a696f5b4ac2d911aaf95e9f27c067a9936a7d58448fdb064d1b9"
        "c4cb843cf91048a84dd7e106180c8ffda5ef4306d9431d32ae1f712b0847c5946ba248"
        "71ea381939956c3f1f06ef78543d8cbe98e04a9fd57503c773d4de0b918c28d2215726"
        "03d677faa2ab509f176c3a0445b6707cb9407a2123350f2996bc10a4b0e1455683d314"
        "7e9a6e980543bbcc16181a099d84233b408c839e621201cff3640572b30b33663044f6"
        "c26b18222351910463b235be1a1e1226b3a9eb21e0398b4443d9e5b07c35e83dbea9b6"
        "07585461996ee72e6da8b4ae37dc8f47a46721c6f7ba9de2de0b168d3848b0e8df7055"
        "2af2355f664c45a244649bcbcb379b54edf615a1c642c10a3e6fd99dc81060b9bea5f6"
        "6011ab8f1f16a10cf3ada0f392f1fe81f1a5c7159caff9e5b682911aa986130210f365"
        "4ea2befe8adb0a3385a5de30813a241ed76351f7f8e28b4f3b652321e1ff32810f26a5"
        "ccb227f18c201b3071fc64a05eda5b13745f67c3b1dbcd4188e21dad47f3a6e55f2cef"
        "212c",
        ToHex(captured_data));
  }
  EXPECT_EQ("", orchard::VerifyZCashTransactionForTesting(captured_data, {}));
}

// https://3xpl.com/zcash/transaction/2295048f00c2264cc068b85a6695c4b89cdd06f1e686c69c990cecaf74db0937
TEST_P(ZCashWalletServiceTxBuilderTest, MAYBE_UnshieldFunds) {
  // Creating authorized orchard bundle may take a time
  base::test::ScopedRunLoopTimeout specific_timeout(FROM_HERE,
                                                    base::Minutes(1));
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"}}},
      },
      {}  // disabled features
  );

  ON_CALL(zcash_rpc(), GetLightdInfo(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLightdInfoCallback callback) {
        auto response = zcash::mojom::LightdInfo::New("37a5165b");
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
      .WillByDefault([&](OrchardPool pool,
                         const mojom::AccountIdPtr& account_id,
                         const OrchardAddrRawPart& internal_addr) {
        OrchardSyncState::SpendableNotesBundle spendable_notes_bundle;
        {
          OrchardNote note;
          base::span(note.addr).copy_from(*PrefixedHexStringToBytes(
              "0x037f9054dc0deb4c01dfd4b6c47aec0d2b57f9260b6d35f70f2cccbeb39b0d"
              "ab9b253cfaa51f12fd428a83"));
          note.block_id = 3011828u;
          base::span(note.nullifier)
              .copy_from(*PrefixedHexStringToBytes(
                  "0x91a6a8efd7d2521c718e26f23c73a1ea601d704be18d49295bc4decb51"
                  "e4093d"));
          note.amount = 5000u;
          note.note_version = 0;
          note.orchard_commitment_tree_position = 49149412u;
          base::span(note.rho).copy_from(
              *PrefixedHexStringToBytes("0x6b5284a86b7aaabe97f97f053663ff92fe"
                                        "34eb9364f0a8633d06c95372abc73a"));
          base::span(note.seed).copy_from(
              *PrefixedHexStringToBytes("0x3ad7d24582e4d5ad21d5dfffc727c0adf9"
                                        "6a62822bf7a53a2be78c6cbfe5681d"));
          spendable_notes_bundle.spendable_notes.push_back(std::move(note));
        }
        {
          OrchardNote note;
          base::span(note.addr).copy_from(*PrefixedHexStringToBytes(
              "0xe188aa79805343f5edf9fe0fb247f1811aebc31d50787bdeb5b5c978579d03"
              "affbaf35e6751e74d05abfba"));
          note.block_id = 3373001u;
          base::span(note.nullifier)
              .copy_from(*PrefixedHexStringToBytes(
                  "0x2077e07a39f7c7d46bde478f7ace002be596b3ab2be9178dcc07636df0"
                  "461d0c"));
          note.amount = 100000u;
          note.note_version = 0;
          note.orchard_commitment_tree_position = 50094972u;
          base::span(note.rho).copy_from(
              *PrefixedHexStringToBytes("0xb8462634013463dbdb60a4531f6547baa1"
                                        "de7dbde99cc669a165812748d1a218"));
          base::span(note.seed).copy_from(
              *PrefixedHexStringToBytes("0x20280f000000000021280f000000000022"
                                        "280f000000000023280f0000000000"));
          spendable_notes_bundle.spendable_notes.push_back(std::move(note));
        }
        spendable_notes_bundle.anchor_block_id = 3446634u;
        return spendable_notes_bundle;
      });
  ON_CALL(mock_orchard_sync_state(), CalculateWitnessForCheckpoint(_, _, _, _))
      .WillByDefault([&](OrchardPool pool,
                         const mojom::AccountIdPtr& account_id,
                         const std::vector<OrchardInput>& notes,
                         uint32_t checkpoint_position) {
        std::vector<OrchardInput> notes_with_witness = notes;
        {
          OrchardNoteWitness witness;
          AppendMerklePath(witness,
                           "0x3fdf35e01cf8b4d8af3bcd"
                           "fbbc223f4282f573d38450910df90841f7f6a3281d");
          AppendMerklePath(witness,
                           "0xd84e1f1ab06c76b9af41e8"
                           "de6b516cd4b015e78d29b01af241e1941a44ea7d00");
          AppendMerklePath(witness,
                           "0xb1c4a3ca826e6538520f01"
                           "a4f48d8e59555273ec661c5386f000eabdefce332a");
          AppendMerklePath(witness,
                           "0x1165edf78780c70369a682"
                           "025035240622f35a942b35f7319235ed3ac535293d");
          AppendMerklePath(witness,
                           "0xbed3aaebdd6981b130d1e1"
                           "90fc50d6d99db5e88b990931bfdeb692997e127e32");
          AppendMerklePath(witness,
                           "0x4712811b685d505503f141"
                           "3d22a51564c9fa403bff63bbda5b79438a92a48402");
          AppendMerklePath(witness,
                           "0x3365ebe17c786368a6097b"
                           "2a6c0dcb137ead609096a959fdaf1a315fb93caa03");
          AppendMerklePath(witness,
                           "0xd0869d5c129e05f1ed7e22"
                           "57a0ed32f63e6e2a005a5813ff5f5e3cfd54278737");
          AppendMerklePath(witness,
                           "0xcb761c3feb97fe19b40f38"
                           "51099fa22b3d5a17f33d787348bda688c592db4b34");
          AppendMerklePath(witness,
                           "0x5a0aec2da13f41a5f1a345"
                           "49e5398eb8b769d67e721751fb18c780ffeba91321");
          AppendMerklePath(witness,
                           "0x8355eae66213e50fdb48c4"
                           "4c823397caca4c8c8007ab61c688393ff7bde1a528");
          AppendMerklePath(witness,
                           "0x8fbbb93b5cbc41abb339c9"
                           "9e5f86bd6ae431de20c669116df85cfab28490cd34");
          AppendMerklePath(witness,
                           "0xb71849308f20312a246eb4"
                           "056c132c7847151470210cd119a461ffc08ff94b09");
          AppendMerklePath(witness,
                           "0x7a7bd62cf54ed2ed18d1b0"
                           "e56f209a169a9b047b425c7e5038c22bdc82dcf017");
          AppendMerklePath(witness,
                           "0x63275c8cf2223bdb4aa14b"
                           "1c86d140c5e30db04bee30abd21c94d08524850126");
          AppendMerklePath(witness,
                           "0x965f70049519600185d1a3"
                           "ba0c418edc1da0bb2d978da1e3ceec93b8851af419");
          AppendMerklePath(witness,
                           "0x4c093ed9408ece3d125981"
                           "e3d091e9c811ba0472a15ed8a14eca311642d7ec31");
          AppendMerklePath(witness,
                           "0xeba4580410c682affa045e"
                           "43c5c34a2e6a1a20b01f9ffdcc8d330b66d2595830");
          AppendMerklePath(witness,
                           "0x2d113bc8f6a4f41b3963cf"
                           "a0717176c2d31ce7bfae4d250a1fff5e061dd9d325");
          AppendMerklePath(witness,
                           "0x60040850b766b126a2b484"
                           "3fcdfdffa5d5cab3f53bc860a3bef68958b5f06617");
          AppendMerklePath(witness,
                           "0x834a5795c6edb0de014c19"
                           "92743622c75f352afeef725033653cc70138ffed18");
          AppendMerklePath(witness,
                           "0xcc2dcaa338b312112db04b"
                           "435a706d63244dd435238f0aa1e9e1598d35470810");
          AppendMerklePath(witness,
                           "0x2dcc4273c8a0ed2337ecf7"
                           "879380a07e7d427c7f9d82e538002bd1442978402c");
          AppendMerklePath(witness,
                           "0xdaf63debf5b40df902dae9"
                           "8dadc029f281474d190cddecef1b10653248a23415");
          AppendMerklePath(witness,
                           "0xf76156ca12fa931d9e93d6"
                           "8d62432db9b94afc41e5c554e1e2fc222299aa5211");
          AppendMerklePath(witness,
                           "0xe2bca6a8d987d668defba8"
                           "9dc082196a922634ed88e065c669e526bb8815ee1b");
          AppendMerklePath(witness,
                           "0xe8ae2ad91d463bab75ee94"
                           "1d33cc5817b613c63cda943a4c07f600591b088a25");
          AppendMerklePath(witness,
                           "0xd53fdee371cef596766823"
                           "f4a518a583b1158243afe89700f0da76da46d0060f");
          AppendMerklePath(witness,
                           "0x15d2444cefe7914c9a61e8"
                           "29c730eceb216288fee825f6b3b6298f6f6b6bd62e");
          AppendMerklePath(witness,
                           "0x4c57a617a0aa10ea7a83aa"
                           "6b6b0ed685b6a3d9e5b8fd14f56cdc18021b12253f");
          AppendMerklePath(witness,
                           "0x3fd4915c19bd831a7920be"
                           "55d969b2ac23359e2559da77de2373f06ca014ba27");
          AppendMerklePath(witness,
                           "0x87d063cd07ee4944222b77"
                           "62840eb94c688bec743fa8bdf7715c8fe29f104c2a");
          witness.position = 49149412u;
          notes_with_witness[0].witness = std::move(witness);
        }
        {
          OrchardNoteWitness witness;
          AppendMerklePath(witness,
                           "0xa6a2e8235659439f28607d"
                           "c597920d5f2168d5ad1ff079b90db2b5ea7f4a492b");
          AppendMerklePath(witness,
                           "0x35de8591ae4d7f39cff9a9"
                           "e1fced7244a94e51453fc31cc425e117ea96954104");
          AppendMerklePath(witness,
                           "0x0734b899442f7fe0a2f3d1"
                           "834869e5bd2ac719a129c876b8381377d0f80a7b14");
          AppendMerklePath(witness,
                           "0x93cdfc5e4a42bd53f6c205"
                           "1860d36f39d4f3943c40ba7e4e695a0e65deefd418");
          AppendMerklePath(witness,
                           "0xb94b7ab374fd0461baba22"
                           "a7c49b0bd18314fd3073fa8a0b3ae217dd28a25a21");
          AppendMerklePath(witness,
                           "0x5587d607319bbf2388ac35"
                           "eddd98af13820396c17a50aaccf0ef763d22887809");
          AppendMerklePath(witness,
                           "0xc453011e5614deafc7b095"
                           "d15e94aef3e05284831c55a779eff25e3f5a2e131e");
          AppendMerklePath(witness,
                           "0xe9aa7fc99c1cf338b68a17"
                           "043fba2cf6819ac9a078284d254d2597457dab9638");
          AppendMerklePath(witness,
                           "0x408b7b113f634fc7368011"
                           "2bc61b8028985cd65434fc8a98aef4a65c8279260f");
          AppendMerklePath(witness,
                           "0x7c2fc71855d67cd7f78731"
                           "5d10666f63f6ed924507bb56474e1ade9153c19c01");
          AppendMerklePath(witness,
                           "0x1804cb54cb43587a47db4d"
                           "277642cd9aafc81719678de0afac9354ef9b25fd15");
          AppendMerklePath(witness,
                           "0x6168d1be3f5764813e09cf"
                           "16500a1f6749dfd50e292e381bd8ac2408bc763211");
          AppendMerklePath(witness,
                           "0x7c0fcb30f7ca409b3bea0f"
                           "b82fbd7dfe0fdaaaef7bfdc8d1828bd9d39b94db0d");
          AppendMerklePath(witness,
                           "0xbccfea84e6372bc58fee70"
                           "24a266768c077cb432a7137bc71f8a6a21f13ded26");
          AppendMerklePath(witness,
                           "0xd16ce2138bce884c090076"
                           "75df57a32eeec505e5ba468ce19769ddbe554bc41d");
          AppendMerklePath(witness,
                           "0x7ab52d2df61b6a336dda3c"
                           "1b41bf51b2f3590579040d690e678d0cbbe931440f");
          AppendMerklePath(witness,
                           "0xa1e9566bd694ac7b4a82b1"
                           "69597f761a5095c4914e86828ddc8054e026a1593a");
          AppendMerklePath(witness,
                           "0xdbb7779a4beda752a3a525"
                           "89a1bb22170df4d0db86de8bc99adaa3850ea01006");
          AppendMerklePath(witness,
                           "0x50fc4bd01275d506ffc3b8"
                           "391dc5dc9cf837cacfb2a3412d7907cda594d8633b");
          AppendMerklePath(witness,
                           "0x2829e8aacdf1501baaeb5c"
                           "b6e189d4e7182228e3d4b9acf54713595241e97f21");
          AppendMerklePath(witness,
                           "0x7c8ece2b2ab2355d809b58"
                           "809b21c7a5e95cfc693cd689387f7533ec8749261e");
          AppendMerklePath(witness,
                           "0xcc2dcaa338b312112db04b"
                           "435a706d63244dd435238f0aa1e9e1598d35470810");
          AppendMerklePath(witness,
                           "0x2dcc4273c8a0ed2337ecf7"
                           "879380a07e7d427c7f9d82e538002bd1442978402c");
          AppendMerklePath(witness,
                           "0xdaf63debf5b40df902dae9"
                           "8dadc029f281474d190cddecef1b10653248a23415");
          AppendMerklePath(witness,
                           "0xf76156ca12fa931d9e93d6"
                           "8d62432db9b94afc41e5c554e1e2fc222299aa5211");
          AppendMerklePath(witness,
                           "0xe2bca6a8d987d668defba8"
                           "9dc082196a922634ed88e065c669e526bb8815ee1b");
          AppendMerklePath(witness,
                           "0xe8ae2ad91d463bab75ee94"
                           "1d33cc5817b613c63cda943a4c07f600591b088a25");
          AppendMerklePath(witness,
                           "0xd53fdee371cef596766823"
                           "f4a518a583b1158243afe89700f0da76da46d0060f");
          AppendMerklePath(witness,
                           "0x15d2444cefe7914c9a61e8"
                           "29c730eceb216288fee825f6b3b6298f6f6b6bd62e");
          AppendMerklePath(witness,
                           "0x4c57a617a0aa10ea7a83aa"
                           "6b6b0ed685b6a3d9e5b8fd14f56cdc18021b12253f");
          AppendMerklePath(witness,
                           "0x3fd4915c19bd831a7920be"
                           "55d969b2ac23359e2559da77de2373f06ca014ba27");
          AppendMerklePath(witness,
                           "0x87d063cd07ee4944222b77"
                           "62840eb94c688bec743fa8bdf7715c8fe29f104c2a");
          witness.position = 50094972u;
          notes_with_witness[1].witness = std::move(witness);
        }
        return base::ok(notes_with_witness);
      });
  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kLuxuryReformMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  OrchardBundleManager::OverrideRandomSeedForTesting(kUnshieldFundsRandomSeed);
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id = account->account_id.Clone();
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLatestBlockCallback callback) {
        auto response = zcash::mojom::BlockID::New(
            3446639u,
            *PrefixedHexStringToBytes("0x00000000006f3ecd55d028513d2e8438520"
                                      "afba943b9b08c7a2f1a8d60a09b5f"));
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        auto tree_state = zcash::mojom::TreeState::New(
            "main" /* network */, 3446634u /* height */,
            "00000000006f3ecd55d028513d2e8438520afba943b9b08c7a2f1a8d60a09b"
            "5f" /* hash */,
            0u /* time */, "" /* sapling tree */,
            "01402e998bd87610213bf252de2486f2b1fee9bc0abadcb874c5bcb1a288f2"
            "b20d001f016013236dab911d31fca5e1b8e3f91978a9a961d2a3bceb9e6df3"
            "c2012acc521b0149f1a3b1f33ee8f31b0af63b05e9c9d2872ee18f6420e7b6"
            "d95e1c98ebc3b82d0001910d11f215f2bbed7d8ab93745c1fb4936d98c3a27"
            "b707b4623856517e22df3e01af345e1420ea4164e1482c45131e27d9971934"
            "5e9a979b65a9365e9c6d07fa2001bb016db508b4d735447b6d3e8b657d8529"
            "e2304cf15091346bb569672f8bce1101b57679e11e026ff0c52d93d7bb2a12"
            "911c323d6acc1b357f1b4facd14fd8bc1401559356c3cd59408f21a491aba9"
            "6293feffbd04a392e894fe4d4a0abf7812080d0146928a2747437d53dadfc3"
            "60f9a1aa7efee8999ddb7f4f433925a23b2fb5eb3c0001e66fa600f841db69"
            "98165796315a885f31668979ba7335170af2e0481ffda4180164935f5a70dc"
            "cda0ed0963b96e1e2eae4c401545df04a3784e572e47f95b50030000018f37"
            "179e8204e48fed138154f5ac888a307467595feea345556d3e3ee7cd6e2d00"
            "00000000000000013f3ddc746e57791a2cf8900143b86b9ff7b82454626f0b"
            "a633404f9305b6c32701e2bca6a8d987d668defba89dc082196a922634ed88"
            "e065c669e526bb8815ee1b000000000000" /* orchard tree */,
            "" /* ironwood tree */);
        std::move(callback).Run(std::move(tree_state));
      });

  base::test::TestFuture<base::expected<ZCashTransaction, std::string>>
      create_transaction_future;
  zcash_wallet_service_->CreateOrchardToTransparentTransaction(
      account_id.Clone(), "t1dYrsWYsYMMMfm85AkRcvpPw8ieiTGCpab", 10000u,
      create_transaction_future.GetCallback());
  auto created_tx_result = create_transaction_future.Take();
  ASSERT_TRUE(created_tx_result.has_value()) << created_tx_result.error();
  ZCashTransaction created_transaction = std::move(*created_tx_result);

  std::vector<uint8_t> captured_data;
  EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _))
      .WillOnce([&](const std::string& chain_id, base::span<const uint8_t> data,
                    ZCashRpc::SendTransactionCallback callback) {
        captured_data = std::vector<uint8_t>(data.begin(), data.end());
        zcash::mojom::SendResponsePtr response =
            zcash::mojom::SendResponse::New();
        response->error_code = 0;
        std::move(callback).Run(std::move(response));
      });

  base::test::TestFuture<std::string, ZCashTransaction, std::string>
      sign_future;

  zcash_wallet_service_->SignAndPostTransaction(account_id.Clone(),
                                                std::move(created_transaction),
                                                sign_future.GetCallback());
  ASSERT_TRUE(sign_future.Wait());

  // 2295048f00c2264cc068b85a6695c4b89cdd06f1e686c69c990cecaf74db0937
  if (UseRustTxBuilder()) {
    EXPECT_EQ(ToHex(captured_data), kUnshieldFundsRustRawTx);
  } else {
    EXPECT_EQ(
        "0x0600008098b684d85b16a5376f97340083973400000110270000000000001976a914"
        "d7d70569db3474c588f952a198562a7c24affeaf88ac0000033a29dff3b71465077203"
        "123479d80e4dce9bc4c56ee6904c3c333797be5d9c8b2077e07a39f7c7d46bde478f7a"
        "ce002be596b3ab2be9178dcc07636df0461d0c2afe2689f44189dafc0844b746e802cc"
        "0cd74e4cf672ed6818f02fb7cf75e935d9398dd189dd4458c1386ffcb1ad084245c3e7"
        "921cd38768d81fa53679cb4d0eb3bfe98bcd2480a9b554d1815209d7c491affbd3cefe"
        "39c58e0f41f589db6baaa7da000000000000a8da000000000000a9da000000000000aa"
        "da000000000000abda000000000000acda000000000000adda000000000000aeda0000"
        "00000000afda000000000000b0da000000000000b1da000000000000b2da0000000000"
        "00b3da000000000000b4da000000000000b5da000000000000b6da000000000000b7da"
        "000000000000b8da000000000000b9da000000000000bada000000000000bbda000000"
        "000000bcda000000000000bdda000000000000beda000000000000bfda000000000000"
        "c0da000000000000c1da000000000000c2da000000000000c3da000000000000c4da00"
        "0000000000c5da000000000000c6da000000000000c7da000000000000c8da00000000"
        "0000c9da000000000000cada000000000000cbda000000000000ccda000000000000cd"
        "da000000000000ceda000000000000cfda000000000000d0da000000000000d1da0000"
        "00000000d2da000000000000d3da000000000000d4da000000000000d5da0000000000"
        "00d6da000000000000d7da000000000000d8da000000000000d9da000000000000dada"
        "000000000000dbda000000000000dcda000000000000ddda000000000000deda000000"
        "000000dfda000000000000e0da000000000000e1da000000000000e2da000000000000"
        "e3da000000000000e4da000000000000e5da000000000000e6da000000000000e7da00"
        "0000000000e8da000000000000e9da000000000000eada000000000000ebda00000000"
        "0000ecda000000000000edda000000000000eeda000000000000efda000033af46e75f"
        "d7af3399b7543b7791fc359a7ecd62dab49213619504fee93f7e7955a5264d960c3737"
        "224a9ad9a1adbd7b6568de0ae71b4e833fd95c7f379a536511723240c7cfaf8c444867"
        "d9b4bd932f300548230a500d687e8c1605d23ae5f367faffe8bc3691b8ba929b5327bd"
        "318f91a6a8efd7d2521c718e26f23c73a1ea601d704be18d49295bc4decb51e4093da0"
        "1cc530c777c64aa22bc8aa96d186f825ffb4e2779a6307421c8e43cec75b26b7a45f3a"
        "02c8a2c29cc8fb45635d9554c06dc2d8eebdefa3c96dfb7a7c47a705e1c5898b9a036d"
        "0ed6a54376ed4a3436f3746c4ac12b48c6a54a03096c5e9e33f49658ba741cc1d5d62b"
        "26454d83a2ceb2c97994f37a0249a4be1cbac7adc3f1dc93210b59998270bc874d7c7d"
        "c8b8027acff989fb7671ade3f375dc05f1781af329fc97aa607795502d101988ff1902"
        "922163e48dc3f2e3352dbffaaf3090d010b2b604b973d81d146194face895a28f71a93"
        "b5e4c30ea0e59bcff6ea96a9a13f83134f9cca096c14d895bfb635b54cdcd507d5add4"
        "586065be34f75534f122b3f00624fc4926cc12004b45e5423ec7aa7e0c53e68c0a1149"
        "e922ee3c1342709c96c17ba8efd0ba5bc047b64628c14e1054ddd4294dbb7fbe12e467"
        "af5edc072923f7d465b8f6f8a9af2a74c1bfd8c5fd897b2c6021fe118f2a66a8c624fd"
        "34d2ec639aa07cf33db378f0933ada55aad5125cdc16d7650469e0591a0081a683c7d6"
        "ceab8f1fb5b59c3b4bcf1343a1bc6d86d44faa7cc7a10fa9d0a36e565b073b619bfc00"
        "e5906403328a65f6b0091b74175fd4d655526591ffcb6e6cf7739f4da3dd755ab49948"
        "4f173500bbc7a08acbfc90ebbfa720e53f43d74ed0ef49282159e1cc1b23ee11fa6cdb"
        "9e0312d862703aa0443e63fdcfcd7c1cfeeec5fea152b5617749e9b9c2592f23bdd9d3"
        "9a5d22144d67741c2dafa69dd9f2b3ac91d88e028a7b0101d457275b1a636072471354"
        "3a245e54cfe97de88b49c02267bea3e8746eeedbeb3fbdc317d1585781f4eb38c506e5"
        "0d0fd47ecc464c118ffebdae22b7818039997410f63271c5d2d309ea61c3a30c72b83f"
        "8b49ca91ac9ff3285b7e2df8bc93deb016279273a6d91c8edb973e16b0bf86ca861a92"
        "34bd69b53819cd9b4f82b096f9d87dc4d6f0eb21b5f2a5b6b3011afdfbc49d8ba8f096"
        "5e51540a94ac24004b3195809a1d0ea1557d1df0373ef80abfd9190b723c0384dce8f0"
        "48f7c0ee1f5e44e012e11004ff5e3a127433ee5815ebd66db306e0ac8b55e7d01eda3c"
        "743b871cfefa9fb49f26ba92f1cb49289b77d24b59daed34f3ecfda1f5360ecb8d1927"
        "f135bb20809ad050127d30410c087882b7d7adcb37833b03364c1805c542e4f94d53df"
        "b6371baa114e886c62aead0ce128a43ddcbd8f7df5ceba70e4dde0a4fd572aa43abccd"
        "291ffa07e840d13dc43cab83a92ebbabef1e97d81b9105777edb95424d2f7b8f42116d"
        "87958bbdaac3ae257b268d679cf82d246e17eb5ca7b6c5a6cf89bed56ddef4c526eed2"
        "b47078fa313bc0b2155796080cc0d1af60878d0f0f865938ea60eec7a171f6d28c323f"
        "8934e38178b7f3247bf724c1b9bd572bd221560f08f90e47836410ccb2d6277ad16995"
        "c0cc91ec35d63ddc2f2b7003b48f70842571e9288faf57bce233944b52f328275d9c24"
        "073290f2ed8316c8a600b0f98a989de86861aeb75addb429007a1bd43c045f4b42bc90"
        "a15e5ef1c61e41571f6beaab848b14182582d1dbf0224d9ce2ec4eafba98a30bf478db"
        "eae48b88b5226478fec8fc06164af14bee892fc7c4d1153331adf85bb816b2c35d61c3"
        "474ae68da53c89921704c7b5b05bcfca9efc2ae8c7990f1ad45f7fda178aaa54e65f62"
        "75d16bfbb05139e1a6e90f938ea3f5a378faa4f07a99511f29e4450072085d35543db8"
        "9ab04f6b797b32ea1a7dd4c62f0e6125f20ca2f227b4ef7cbc87278787fa2203419b3c"
        "698bed518487e9e10a68b3edb652598301640e59433b1939676302811f6589239dd057"
        "e4e077ff2b7e578bc1b7898b11df417be6941fa6b1e8a2d7a502c11796d6a4799e6eb5"
        "f6a84d6231196ffacf130eea40c8db093e46b6a336cb2311c658a8203ccb1900419482"
        "34eb0d400ee387bca8dbe9de4ae57c10afe99bfe3215454b5e6dd7ad0c27b71437edda"
        "b1c1a74ad1d6b00f781c949072352afe5ead78b27fd07eb12f5e9d99c7c99371c1e831"
        "230159de0a16854580241f9b23c70b39f93751948659ebbff07ed2daa669b07f59e241"
        "9e10527b27242761a9458ca8a0399a84fee724d3c1015bab772e5d2f284e122df6b6a8"
        "4507ebace6685f29ea7a3d87b2e52078c059cea8b6417b066d85146e4e9334b66061a5"
        "f8a69e6dbce86dd2e36c70cd718f4283e3712882615c23daeeaae44e8b75d0acf48c04"
        "033075000000000000722a7a4378d3240dc294d2ec9a3347472820e070eaa62bcf21e3"
        "97a016c83b2dfd40258e276eba551a67e22079d04a67ce7b9696013a5f44a0ee237899"
        "fe746ab3202068eeddbafa39212593d78846350b05ab235419acb7137aa16c7e414781"
        "bde9b44dfbef99c4ba9dbb96fa4af8bc5b66ceeb4b9cb24ab341989dab4b25662a350f"
        "ec17be7420ce38054001c55cf41d19f7e9402104050bfdf8bd4b7c1f661ce32a221dab"
        "5501678501d53baa82e0a0fa6f05c6a30c85f2a84aa28d9b1d63fcc10e894af9831b31"
        "85ea9e3c500c81be97373fc10f44cfe3246ae888d2dad8a7f38d8085438d7ac8ef32df"
        "073719544b4020f70a506dbf9c916cb3502c3a3077eabc884f1054a473d996595a5e9f"
        "ddf28745665c9119cb842eecdc1231b1735d359607f183eff6608862965e00f275d55b"
        "7fc33220cf3cd06743bcf4596e593273bceb4f27db981f62a15c3f25649c2a7a018de9"
        "9f506c251564981209f7d5512d9b1d0b8b2918688403b3d8153632880af164c7a05c2f"
        "b363471ae8d467b503138d0f6b5ea230737fdda9d77000bb63f691a25ae9de28b1bcb8"
        "1ac7fa77c3a27e936284d7161bcc00aebe026ac578be353695f15445bfb5e90d758af1"
        "02743b9d10bac91449c9890863c6d20214e3a4aaeea6c81e092389795417c68da5b798"
        "5fa3a0ec34cb7371126d80e02887df51a7ac047b534a8ac59173f768ebeaa727be067a"
        "6351aa562c08c2ec22d9d8dbf8d2494b59722775a11b5c084df581b48ef7ba72bd5970"
        "e86635281d239a18f4326176ef32a283ac6711a13c51f192baee139c3244a905d6d145"
        "c7c4447fd44bf599831d6f39f7210e19baadf28b9f8baceea81b07073809f65734713c"
        "2653446aaec546e46b8799496350882b3d41044ad7268169a639d572fcf14660a9fa5a"
        "767a04ad8e99bbee3213a08aef6b83b3835e1d26731e4ae0be3d1da8c274a635317d44"
        "d344db736f9fe2eee7ba2ffe6624760c60b166c1e6e8343d9048c862c417f8fab0355e"
        "e2b6dc0ec6808a5ac78c61ad3fc6199cf57894328fa1ab0e093e7a2ade12bb265cd438"
        "28ba7b517df7716858224e02437aeb303031cd7a5d816dded5392d4d351dcaaca56700"
        "f49cf625d14819c5f32804cd31c31953e94e3455c696499243a83cf10b1152fc982e59"
        "9b5d5b980952574f3f33d15e7967491b950ddf99691330eabfaa52c4da032d96f20bab"
        "0a945e4100381a8fd54f5bd06f026dfb12b3c44e52458f7156da80162a50a2ba3391e2"
        "2f950fea377cb9f794f232d70da17cd669a54691412e720a09b2d2be2996d10b4a291f"
        "c41c702c636ff86e530573ffd293ded61687207fd6065b12bb9131a9195e7c00da72d1"
        "c54f38725fa305c6e1685d4245e9c3b1a6fea09b6fa9f431154028a33c3e87ce85b987"
        "615eae16d585f57e0dd61775ea9f11cf144615628422547ef085c8e6ea97115785e49e"
        "c34483128232f1cad10b00e29ce96d44e49ca82bfdcc4bf57e0bfc147ac513f4504bb0"
        "0861947c931e9e04c36de1302ce51ab653cea7407c145e52b716ebe8bde84dd96bab2c"
        "93757537d921f4177df2b9386e5aa5eb45348e243ca388448e1996b7f0a3f4c16a81df"
        "8ef816229caf006c8126a900855705493ee41b88cedfa47f150a71ebac04a335725c3b"
        "7a678e54db895947011f2b733a652cbc69de758464207e02f1e14bad4002c25135b8fa"
        "265c253daf3acdb22e6e730557fd64707894df6564839d106e75b07ef75cafaf9eb91a"
        "3c46b3fe58ce68b5536db0c2c977a13ca9e5dc299879e95c94799e7945af533b73545f"
        "1e6914481eda9bb3847655a100959cd2e005242ebdc4646e0c1b880001fb0dd2f0596c"
        "279b76c4a3e7f83f16c69ed764876e9db645b0ba182bf6b8a9b4ab8bd1d4d06475271f"
        "d3f6ad63f906c4ad3a53efdeb15ac63c3132a3d3e32929d39d836760b538c27b9b549d"
        "bbc949b8ff5edeb13e29d17e9a603806409a01bb7030d7c30409492e554f81c350a267"
        "16c69f69a0f3b6b7cc83f1b298c4b37c15f8bf0551bd486863f0efc583d8b8ae234219"
        "7a9212e11968c1227029e33f3b21391dd3f10a11d1a49085e6df5422aad625d22f487f"
        "6e6ca73283b8b075e6542a56e048f9cf7ad98463b29429a992c2e37b23e3bee7c88b0d"
        "97b94b2f4967ed0f35af10606021406af4cc4187772ae4542ea5a8f3c805c206ea1b65"
        "59cf5e5db53cbdadb3d1ee6fe2226c400f1581f18fc08bda03992c9774f5bc7883d29f"
        "668c91a48683de753811073344d67eb2d7509721269bc46f5c9241f9b137695faaaa37"
        "1a42781091422b7c4853bf996de216011a504c4e647722b5c095ddfb0d4095c9a4fd5d"
        "eb719529d518a9f8851f3312604dcb296e43809c5304c8bc6215dfa52beb408e1aaf0c"
        "df4b9b12156a81b64ba4bfea7186afb450381737613d2da62b73288b0cb318a92d94c4"
        "b6335dafe8b548f3342049a0732d7cc2bc0bc9fcf50bcd6c1a90e11429296934b28ddf"
        "d8f28beb8f6519b6021a8fb683e7741ab644222e6df52c828bc3d53dde79f094b2f284"
        "a22ec905fcb0c7aad5524a440e6ce21a2498524f4982566c30a16c833227d7b2916f19"
        "581cd62e28fe69c17a750725829249e0173a70b35791780fa3ef867e44ebc0beb995ba"
        "cf47ff43b24dacccc6a990f8f9901f5c8c90e09b47eb8dd93c5ff0ffc73f3a0d164f8f"
        "b6aa7f611f563bd36b835c258c7b6dd0c0b4757cd35efc0af0e0a8e30f2f807c9f48b5"
        "9849a1b3551aebbe0e5d23a81227a821fb8fbc7810d0a34add66e885bd1b150ba1c54e"
        "b2dbb6e39b578368e31871055554d5d9acf0f9c4a9ca043ea6375a4f3b9690c282088b"
        "d18b8c7e44d978a1d543a0f3d080688e992697c4f2cfc035d58fc261d097d235373ca2"
        "dd663f61e179c45037063834d57df65f4fd440e4df9d6672fe3d1abd965109f0af5654"
        "60099d84a33ddee9e05e718f4bf43fe59fccc98961877434585819123971200f2b6f30"
        "dc7214397ea0533f1ae7bb1993d1bb3d1fa152f8927999e26b8b9b85ed353060a0ba75"
        "3de54e86f2500167d09683a63b6e5c5db5acae26ca16900860750ce45c6afb4100285f"
        "3b4784db57983b0e8f71c959f10a8635fb185f2ad08488b27cfb83f017c62fb74e10c1"
        "442b0c8a21ac6789df2a743dbc7f24902cd5a361440db304f4d000a37279b26c075e46"
        "b412d71c9f27bce1ac52b9f017c4c27f0bf38702b4464a8fae9b58583465d8e35f9c06"
        "2ccbefbd8488556d563856fa66b817e22a02456723750cf76a18fe654332701b7b7ab9"
        "ec84ac9f15741785b4399e84791cc2a75198bda8209d5fd2d555725b14f875ef741103"
        "03660f2a58ea89289490b8a43296cd85ed1dc12c87e791832f666b7e9d16b61f8afea5"
        "62ea1f82be1eac6dc62a53a748cfaa48e07e8d10761c0a4c3207e45e11620c67d6f38b"
        "735f9ebc3788068823eb1f09572cc0c7392e4bbca7666d453b1ae0070ddd4d63f49061"
        "0a70cd8865570724d8ee2ac0102837b7b2641484f177150c8bb5040489c8adaee183b3"
        "6ab92a92cac1f876725fb08bb6d0e61a96a24a1c88d7c7e778759b67cb84c7a1d3b13d"
        "41faed4050a0ec2bb0f803158af469cf396b585343a6cd34f1fe1a681431fa42493de4"
        "57b0382f2553d06868b0d8dd391e4fa2cc5cfba77aff79d3c3d3775feeaf754aa174a6"
        "02441d35fb25d5bbb0df1d60d8b5e88daa0fced0c99cba51f80d6022a9e207b08bee1c"
        "6bd20c3400154221b31bbf1ade451b21e9e7b226787ccf11dc047dbbe389fd50d2562d"
        "34146ebe30c4a86a45553d91ad42637d78cff7440912a5976b36d0005dd1ebfeb347f4"
        "553191c30ae6c21f5a60cb61bf6418e690c9d5665207b5d1f3ff73ba70a4d6a3df0ec5"
        "3f0649c955140c7bff623c46bfa6b5f81d2509339acd9d832e49ad279c601157635dbe"
        "271b288ad7fdf517bf65f9954ebdfeb3a7e7347e507721b1cdae0b09d096317e3e1347"
        "67eb860e7231f90f82d280775e2042f962a34d29b335113218293e4b702517cde01453"
        "b4398d26c0339d20d2121f3ba7ab2863aea5b227fd2b642c50e2e3ec333f489cc591dd"
        "77ae32b7fba878756c98d1af7597677089e525f825849951c51ff336d924d2731ebe37"
        "6c3a2a663dbeff4420d656fef987e533163e04ac2b66d31ccb74fb030b4f4000b8f593"
        "c78fd219089ef6c2c9b36dd93a9b55ab9a4b3dcc404e1c547d5838e8281dc40d9337ff"
        "448bd5d40e6d50a72b38de116fc7ab9edb9e6ba3de88f94bdb84c7e90335d7cff5ea33"
        "e3d82358b90f2118f47b27e6acf9c146c4e5faba851d0c17b79919c1af0e8ddf2734d3"
        "927ad40834485b5583f35dc2859d8f408bf871960699142ed7113ba064567e50c36bdd"
        "1a0ff17f712c70dd73b3c590e7907334fd46f23e98d3cf7beca7dcb7e3c23a9034d4f4"
        "5ee62e5d35e97c979a8fde88b48e10c80313a5c84c624f6487d9845f703eeb4fb185a7"
        "dcadf857136aedea4c101fd9161be4292c019af985637c27c99d3375d90855d92df06c"
        "a85d23dca2485b2fc1609e50110d7ead55b7bbbad5b4cd3c944f6fcbfa10df860dcc62"
        "ba36158e73584edcda6ebcb74c612fb51eafa10d0e03a77ff1c5c894a23c4b3876afc7"
        "cad841ec2960350238d31cd47810a371f202a8253ee84152e1f64c00c8c0fa25a01845"
        "e9c033443409af315e49d1b8a7d303ad1425051869909b5f9b2a55e0a071554e860072"
        "90d84e9f52fa2b5d73ee260f825da03c184e45b793b28244ca39fc045b0c158f59c913"
        "4f3d1ddf089dfca8006d6847e3c32d5ef4739f2c071127ba8f86d93f0fb7eb474c810a"
        "6c52a8ce2923cd58c8da63f0a5cfbc67fb3e9dac42baad15a70c4b3f1e32d88b7486b2"
        "5a9e251d1f141982b4a5da6f8c328916db41170058799fdf4efe02b4a4c4e46a38ca2f"
        "2ec8c4eaeb484e59712d80f840fa1fdfdd5a72731a88ed904daea2c8f47e322c5a8bb3"
        "602915919ea7e58e466d84f43e8c6c08b517b76f74ff94e58a3c7fd12f21e38903a785"
        "5d9a00b1e6b9db802adf8e2366427562024944fccc59e79b2226fc4aefff83b83b4f07"
        "1b76c6310c0d439d2b3ab4fa738baaf6a054d51929ca02cd7049f03dbafcfeccd8e5ad"
        "52cd2cace32fb28923ce65c893dccb575c4fef02bfb360ecc724b429bbf8b8260bf011"
        "604b1296e21b642b5baa837b5c23144c39a2670e85612a44e2e9e0f51d8a50aeda60f8"
        "d63c3e9146190af0a14524181a34f361af7b10dc81d3f6e83f0962671e2ff6ae4757f7"
        "ee734bc84b0d308e3c7f3b7d85f99d9f24f4cc30998bb73d30801a90b1cc0290c119c1"
        "9bced8378207df014cc7b9603e505762433c44ef23c98c3a18409f38f433fea234bcf6"
        "5a778d8d39161d0d0790a82d8022ee4d7d411bee544edbbfe7c511e5a4a9d6ea3db215"
        "d3021851de4199f9e51a033a99b242c939a6a29629e909824a367bc3314bd0654c24e8"
        "786daf223c75d7920abda93b14f470f9bf9fc5d60f41f8d4db95391d21352aa1503961"
        "10179170e5c253a31ae741ddf6ac2960e594843986dc1f715cf4f536dbd67ec2593325"
        "1e26a426f66dc44c46d99d7b25692b1b032334202ef57f9b2d66d7f28633c5352bb333"
        "f128ed89baa75c7bba96f739eec148be56d2936cfa3a2903fd3516cc0f1add385b8b05"
        "f8f23cac5365ef87525d42172b7256d2054730d41991760213d8fb00bfd80ead903f49"
        "c60e21fe375c637539e3148cb059930a89caa2596b120e56eeacdadb6386dd034fd028"
        "28547201c62ebf0f07797a9d2768fe923b669c6281a0ad4a2b3d3082f99ad3b4121c85"
        "c7845e16f79d17d8da25114b08837b4978ffdbc1b5f4d7f88415ff1d815c2231d379c2"
        "75471d3b98653abf6da9f34b236fe250988e0779e6d4b4e026baea8199f061c3d8d5bf"
        "34a2121519e391ea5ba93bd9314872063a42c4644df2aff08220aed4938fcf8dfeba86"
        "330d886a65df75d0ee200f0a881c166658cb61bdc40015af963c32de2a4b1fba289cb2"
        "1a896362c397beb224732998597d38c746338bfdf0d068b8b160ce81650f3ee926d597"
        "9c2a076e163dd86759001033c7bda41e9948cd4a0a5f589323110b1610142cbf21df55"
        "af75be4a05cd46c5c5e9cbc4afdf721ba7882e2eb185222fc0866ca2099a1ae1be13a2"
        "d6db2b1f299e31bb626930806ba18065882a701a35869f62d25085cff2e654e96b8898"
        "838b76bba80ce15696c49088a6c270daf30376ef33f9aa29954cb83523e361299d74ab"
        "67a854e23991b9700dbe3da57469325738c6faa8c66b815116ff761b2c09541e137838"
        "e9c6508fdf7eb0e90bcb300d1982dc15328b24f3663ecf12a6e8591145aa2be92c7c02"
        "f5962d8110444f6a109c7bd85bf6fc0106b9c334216c4ec206b92d7fd5e3915af42305"
        "bc978f89942a0e1d025c203d351fa5dc258b44b1355480a40d564c1065a4b8d39ae641"
        "d1be16e9bfb5da75d61dd2690a32fc41649b05d52c7589572657bc1aaa36ecd01e0f07"
        "b364158ecafc0ba1289af46559697d5e49ac3b6cd5740ee1e66bcdb8ef83670c183335"
        "f62e530a439b25e69f76d0902788ff5236907dba5fd2d109124da5870615ff05c10eec"
        "98ef787542700170cab0cb64a6b276b0cffac9a7f6aba60df51e63d16c4925c320d134"
        "de8ce59e840480f4813c62a2f5565a2dabf0cc5401cf3d2b25bbb6f4ef99949cddc866"
        "6a4f9197f8812dc4bf7b2442d9d50f2ec0702c1eddbb1e69f3975001e995d0e5436ebf"
        "49180c4933a1a6146f26d757809e197b0ad9681a33a27190532f3d292c9f407c496ee7"
        "31fe575bc7bcfa020d70331d1906913b16e356c8dc5ff96c5e92c215296cd04c0f7455"
        "4c62981f2dea598144bc0b6e23d91a4d644a001a7bf5e1e9b892493d619773ec99169b"
        "eea3a99acd65e418b76163b5ca305bfd7cba6d7299a74d115fd09be99d7cbcaed6297f"
        "f5eb6cc2036cd64c26206aa624d5a048c2031c5b51a8cfd7c4cb41f9c9b2cc51b74249"
        "590b645acea9ae81230229b14d05de6daa34aa4efafb58370b26136bce598cea281752"
        "ac63b59c19031cef07500081cd6fd2e3c88f8cb003504c13d160555478fd183663efa0"
        "0b670c95d79ed510eb99eeca413e74796a906a6863c4c1e7ec8ebe1a464b3f07cb59c9"
        "27506decf80b43e312fc098afb8cf9dc47869aa088588a3603f8e21ba24be47fad7cbf"
        "1eda66656c62a8979baacfc3b4ad247a764edff9f61f653ae955fd299cf0a63de43a3f"
        "4ad289149427e55232057c372dcc8be31e922103c23aa8068ed4f0089017c17819744a"
        "ce92e5214c2f715f2bc4e9fa6d6d813bd3548a109c8564aa8f62dfcaddfad06ac0a258"
        "a105a266202beff9d32480892990f71a5b58cf8ebd1a461a0c523cd2ce303cd91e5b5e"
        "ef924aa1b28dca3db82fcee5034d529aea9c885cefb3e6da9e84f1a14117917fc8bb7b"
        "c8e77cbbb3c9188790a392505f736ab510abeeb78be886aae754f8f8abb1053575b7b1"
        "db0e4010640a02d6a7fef692c0e09ca72fc33c892cfaca9611cd56fa3e5fb216ca9a78"
        "05f392655891a528c27e87693d3429de70efc2089e624a0c82851f9e5e8664ee012a0d"
        "fc0a8e0bb82cd4e32ed9c628e8b72c6dcf85c5692b6723f978911ee2cb2f5f7c7c683c"
        "5c8b3a37e39e54b8fa26a8d1961823789138d6a3f35e25161be31d04c7e11dfed4e0d9"
        "e7c8c08ffff88edde22d8757401b1b852a0a8ce3dcba8c3e3f5cb84ff109b824e430cb"
        "2186cec8eabd6c1b24f540df62e2db7c265e33a31cff7c4a425cab5dcdfd1f81cd85e5"
        "d935185878d6cd62550b75a7849386917e0cf01f433c21317764addc646b9f12592a58"
        "7848d8340e7f0ec1074fd154771f0ab921f9f7189d61a19a96ce4908389493a297355d"
        "f4064bdbdff99af22a67271e8d646cb127834492c71d5913e3e2a4cfc08696d9b2ef69"
        "41bd28b56d0c88793ae81bbafe8bd15c3e1091019f355b1f12cee8042897329e21ff8f"
        "c9f479a3b412f7b17cae1a42ec3959226575b2ff25989ae67630490c621bcce88a2e78"
        "950d221add374029372612d16548345652189e660c4c8dd55c9d0733738f582bb6341c"
        "a6647e471dab0d267e3b80d43c162f81574361b07c1f0362625df3e07be82031625ad6"
        "1188d709f05fa31ebee064a1afa5911ff6b6ad0911764b6fccf8d35e30c142d191eda0"
        "1a928fab270a717271b2dd281eeeb1d1e5a1f926073e1eb82915840bf05f3339de2788"
        "91733b89388ab63137939fd1287d4b44da1ffc5ea81504737d01cc060de01cfed6559f"
        "746ff245fb0e1a0cabb631212649728055f9b03ada368af95acc0dcd07d27c934e34ba"
        "c652a1b49796bca6801c2c4658d4e0231892df795081c18fb6f4019b4ad4cdb077d702"
        "804e97d251ab36ef9524ac82741130ddf9758ca78226b742601f56aaccd6d66d9c2f62"
        "47cf27c24af6ffb0533514b3dc8f762c89ce38b3c04c9d3f9b31ec4890c1172a9f57de"
        "b3b1d9867746c015a6e64e9f699c0aa5716553ce1207a9f95ea136b0616abbd3e793f4"
        "d6b12aaa223cdc7bc83ee93664720cb7aad3cbf900eb3c0e365b7977e6b912fefa5c8e"
        "c83d94f2292e24fdbae5e4f7797d5981c57997c7818645559dacb065d54a14ac883973"
        "a1f7dc8de140d262c42687f661e374c9a5797f969ae6a99f4e9585c1ec850a967ae3a7"
        "168c063710d986e9710565c84d4259ca775fc7dc26da004ac7b35c2817670fd7e2a4cd"
        "e5176bc7468d57a773874207345c27b74733887d003c51b438dc1d69602652c8040c2c"
        "8556bf16571b8108ccc16d5bbdb41ed385b6ea0e211ada5974f4cae6739c1d08a37cd3"
        "4b5733829951178d444f990b7825db1481ff248daa3f0e8c900695f48358d7a3a8cc71"
        "f2b04c6a766a07b1176485d3d73f8b311c3a8292c02a344a4bedfed3c163ee93fe1cdb"
        "d1dc90d0975d176f88c5ebfa02d7e1dcd175a5d0f75ffea647c29944e1fd0cae17087e"
        "bafa62e876e6072a5912680d77131aa040e736dd1f965ab8c3783c4c1c9ddf8867c474"
        "167c41a736941e9594893e94728b97221afc1866db89d8d7585f759dd42252767d6bd1"
        "af60933bc766edecf8981202eda0d3405eda63fbee68b654dd614f64cec8fb9e8d6267"
        "39aab1412ab3103b986eeb90f388af0455e94f824c4209029604b988e5936ce13a83ea"
        "94c4a005bf6f21beecd581fcb9ad741c5ea0db68b190d2f9ec68942c4405abd638b6ca"
        "4a86b80606ad8c5bdc4fd218a347863cfc72099c92b0548f2a60031f8484edf5ca934c"
        "1e12ce6515d5532f6f4d897aaf75369386080af06d663c1e0da44882f058f8abf6572f"
        "a49da0a3b6600b4683046af183ef9126c3a11479158bdbccc3a0e93912d8655b9e2782"
        "672e10ea2cce41f4032ec65caa96fec7c0240fdfa173f546ade2add99420fc302d1f9d"
        "5c2f5482a075616dbaf6ddd98a89365c6341f583818b057b8b7a5503d742887cb35f39"
        "50de8f8b8989a725ef11e50ceaefccce2c73589e1f6b4819807721c78ee973d6460a72"
        "8d23a2def57023390dc18be84cf77e20ce96fa13ff221327edd7ca4b0ad455c4160d0f"
        "0c4997f6fd2120614ff66b89c0edf1a6c96b5332fa1bd099133d420edd0440dd0bbbdb"
        "98222004c4d0d58bfde7a7c0847c82dbf7f4d9acfb09e77d29086392aeac98c740102b"
        "f3db3bbdd2bb600e2c3d46200d5eea342a4cef9a99ee4378c9af467e4e6d7514b076d0"
        "d4478490286a8a466f702feb6373d9d8f43afd37fbbb7f39b24959d62aab7ece3bfdaa"
        "0b9b621745183670dcafe74c231703994342a2afc9ee394e1f28ccbda24aff3be2448b"
        "287110700d284cc1b20433867a3fa49834541ac7e8013ee8b13a4affd770fe61b10953"
        "238e4cf3fa9e7efd662eb08bd4fb1234c33f3e1beb40cedfc4915670e9cb53837005b2"
        "5d557337ea6bebd8f464a8d4ebbd7d2735db2f9f9bbbc58cc939519066fd6517bfa3fc"
        "d5ebc693b31e4584b38e6cf13500e9031dbe21303c0363f72a9fa11a9684eaa98a534c"
        "ddd9329e544f41211be437d9132ff8b41ec97061225d9c7c1b31b3f38c98b22e73966c"
        "a3cd6639fbc57113f01665ae2bad3cc394d5e08deae795c3184091fa0068dbf4e749e7"
        "6d48c0842a771fab1c295e3db9976dec7e695c9f78ce12617322d2a825e6ad162a2e4a"
        "992a49016bdd271047bd34bfb75017b247113edef6a01845e96d11194e58ed34030ee0"
        "aca4462eba7eb02d58731b4f0f0135db396a2b7727fc6bf43e9724a479b5245533c142"
        "d6677de86e014157d327b507f63684a52b1f73ac7460d0701407cf2619b46f1b8f5c11"
        "64b94cb93f0feef1f953a629df1b7b826cf38d5851f4b4a6396b897ec43a9f0711718f"
        "b7ea3f7248069247c1fdd4d36be6f3fff4e35ae8e70d5a932bfeea0041b30e944d6fe1"
        "64bb38996f1d5c13c33ff1cd670ba6799bf10a68d9ba6cb68aec85d557d3e0aaefa565"
        "59ae4758a1a0acde3763242812f52c01159225df42f6365d87cd0dd9ade108bf188150"
        "a1d487b96fbde4689c09e6e51bce9098d38a842a40da52f383db6a5f3f59eebf472d62"
        "1e5bfbc7d34e2cf9300ef8933a4f56e5ac8f488a8d9a6e15b8581bb221e8d856afa827"
        "37fd387f8a440fc09f49ab34c5922d16e75c9f684939b284e8c7d32a7e5fa210ef0211"
        "6699992234401f5b18bfdf4ec16df31cb9c2abdb1003a680ddfdc0937c19db62f1a2c3"
        "33dcbf8ec8bfb0c470cd5b15c9d3b6f103f00c89c2e98c884e8bfcba403d05e10f4626"
        "27acbae6019bf433de261111ffb36147de8e21148ddeafef934ef9df0708c18c17c206"
        "6fcfcdee358b3a3e5cad676b3cf7aab97d9ca22bef1eba72484903e0d7fa950574b10d"
        "97547b50c44fd0fdb2a6551c372cb7106c6815bdb3e92e38b0952f4b58d94cebf049ce"
        "14162cd5ae30ffe74fbbe61067f9f7ed3d3511d61a3a5280b69275c8cec038a77c513b"
        "f0fb74808cec2151c76a484b39d3006cc50fd4e09ca93358edbc4e9b34a88c23f6f467"
        "fd40601d88f7387059f38625b1eb1b5a55e52fc22ad8f2b8b642644a9a763808d95a86"
        "83ca326e93c00a1454104606cc682ba793483aca7548d4d23ecfa6675ed82318c4d1b3"
        "2bf65e154aa671f31872c80570fcae0c807e509764bc2e7949c265f41d9e74880b0f39"
        "6aa3d1c5121c8d91a349ed5f704478683a9961951dc6b02c09413699f39e57a7d62b58"
        "4724074a7f69b2f4c51d96852d4d2db89096426452f48997c68108c638520d49c25c19"
        "9d329a9f470796177baf79880fa02d490ea7e9f341d4370bb1cfa1850b6cdf36c24ae4"
        "51f4815ffbfbd881e4a5464c54c5282b3aef9b0aec0bd1d32a7c328038a97e0c25834d"
        "d9e861fcee210fbf4279362f246d6bed16dd1a1ef5838b989732af45fd175a67d4dd80"
        "2e9b4c6b375e7a58fafd60ffb949d1b97e34874065a126a2538bcc4f6d02d3abf4a7ff"
        "bcab5e6c44d9772419433739078cd8326d56d12407aba9d7170549ae8a2e28c8ad7901"
        "3c7e0bdfc9d1d4b0cef2b7fca498ccdf12b3a5828818ea30c64642c6537c639970de77"
        "9936f142cb1606ad3faeac7fd52c07a356bda0dc5a0b251cf9e1f29495de0b9c089bbf"
        "5fc08a4d97b565dd3a8d021612b7cc65e908023692936c2c2e867b39e618ce7b8000a2"
        "546b3829e4714221350562d27b27fc542d743220f172256dbcaf2d54b54a94a6fb0e27"
        "724e0bdf3a48d6b064ee51450fc88a48cd4368a8e292647cec5b562d7c82fb4e9e2fa4"
        "c6017b8d437b0543990abd47e141a526f951975341379459ced29278ac7fdb691a3199"
        "45ab5c52b509fcf64ac6a5546cf8cbabeb27534ad9518a6d7b040c236e1131ebb353bb"
        "4f46e175417f781ca918ecaf6dfc8886433e4c5adf5b75492ead0e3ab09846c6ec5df4"
        "b0bbb6c08a2ec715415ebb80e191f44b3daa99081d0c88cf15f5b1733649ab674a64b4"
        "caa07e452a9fc79846a3708f28cee4a196885f68ff3dbb9a752401773a10bacbd827ae"
        "11f2b447245535325c1712b62dee2af4ff9714a2c29ab34568fb86df59e23657ebc07b"
        "354aa91cb6e3b6ffd9965b3e9375ae3155d79e36e67c529efddd47129997a54bde7a3f"
        "1e6215d0e139a03cd5f6da7816b500e82f18d4b2aaf52b3808fd22aa31e54552ef8f3b"
        "1b94a5b9cb26cf02310ab8e0c262e4d6f0d7c9cebcaeaca65afa88a6c9586363b99a41"
        "2384b34736de311ebb47c59567cd81f5624aff478d8ddbc353a0ed4c4b138c52e2fdd3"
        "a66a7638da62e87a24a6d0b022290256774f112ffd6ccd349d577b41913973fccb3a59"
        "07ebe97a3deaa3ced4a6da4fc1895e8c4f2c4ac29bf017455ebb42ff6d98872b11e64d"
        "11d2c269a9a54e456aeb50b13790b1bd404d881d88af1f6a49d258825d116ed6c9fb3d"
        "f9a20aa2e65617b35c7d11324cd1098fa61fbaff112c013526ea2d80f76c5931857f29"
        "aa1a4ff0f528fcb4ca561ad0c893ce6da763edec3aff7d22507c2ee3f969dd81547b02"
        "1d100d60097dd7aecb8a2e06652c04eab2ab6b26950c8d41bc90ec4f0bfa5e616b1215"
        "e16a0f6209a3f0fc2cb90158c3767d968c3193ff525b55b241bdde82f64e8801185333"
        "65b621e52d4299261caf7479f132b8d5861944b5a78cb1af07ec4cb5015e0d9ad0b654"
        "029cb9b41677b8fb9ef0419e4c28842f5260da53d7a7c2506470ad95e3c10ac80c1d6e"
        "d9c056fa4cbe45bb81282b40d4d1ad038ae34bd0fe457453be93023e72e249dea024de"
        "e0e705844d3cbf1b358620c2c2a695be2d2c5c127221efe190c3fb7d876fdac89a3797"
        "15b10b6d141a1aeffe0f2fd6a9672bf76e888eeb42d79acfc75e4c09b57e58f5f2d1a9"
        "8fe6a01436fbf1485a6f6da048cc00c3bdf3a8d46d7379d0f74a7f1d499e4e1962e413"
        "6a2969a8ad71532f6c6c2c2bf5ab13942950ba13e0c2e31e5e186241a017ab7475a53a"
        "2acf975a2cc2c29ac39e26d29d9853cdf866f1c646837b4bcc0e1c1126296665979dbf"
        "d3838f9a1cacf90f6f2ef0cb440e4932a06026a1a53d8e2fe442b78574edbae67e85d5"
        "7c172b3847fb3d43ff75211006a6e1b6075abeadf902e6ab413ce962db700c85ecd261"
        "c2b02b14087deccf79c6003de54a03a4b1e8e654ed8b4ff8022ea50cb533c21e4c8278"
        "65e451e74924e32dc796a39f30add10cdc2371f636cc8ada757d3962c91670b97df134"
        "75b26159ccb3ddab3ea103066f9109b5474212ba27e979327d5882916fdce47a38e849"
        "ffff0a3577a387ab44814a5797904ff59bdc7a0274a6ff393999d7044f6d71e27fbf9d"
        "93cda739b67ab0c49714d3222e16010bd4de932883da9fc25f89b0b0ca74e80f7ea0e2"
        "8ba00fee154926c965fea6fb28a75bc7b852d5a03dc1ccbbef44a33ab8cdff61a53688"
        "49b664416ca404127be52976397aa645b91e73a437158b71640322b01b4f14c5e0a5ee"
        "4798d55b33e606ce4fab07a01b7bde1f43e4fd37445b4fe7c76f1b032d6bf3144955f6"
        "bbfe301d170ff14d7f162663b7c2f887033bd1c5c13dcc3431651cda3dd5f86b539b28"
        "0ea9875e37bea625fb88dea4adca28a0a89164d4f2978b788e8e293636956a6b5fa453"
        "487996efe5c631f4b8f63d84812b65442ed612adbc1e3352e3a60e129fb738be2f0427"
        "b245403fbf9960e6477a8a829c61661f185f0460138d27f3d2180304f3f7a9f5bc26e8"
        "e4ff9d0e0907faff5fb36f4611421689cd990df18abbd37f88b251e0aadbd99b2496b7"
        "31432ae420a5a0be9c9b7b4bd73024903aa3a0744fed6812d99785289dfd28d0902417"
        "7819caca98160d5f41d1309f99586baa1753b28bad002fa092eada06840899bc2dfda4"
        "bb1f6296dc4f4949df505f3952605c9a5320ec9162611d48f585fb0580b9a8882ad213"
        "0700",
        ToHex(captured_data));
  }
  EXPECT_EQ("", orchard::VerifyZCashTransactionForTesting(captured_data, {}));
}
// https://3xpl.com/zcash/transaction/ef274e8345c128c7cdaf58353c72ca2edde51facbb26880d43f187787789d2ec
TEST_P(ZCashWalletServiceTxBuilderTest, MAYBE_IronwoodUnshieldFunds) {
  // Creating authorized orchard bundle may take a time
  base::test::ScopedRunLoopTimeout specific_timeout(FROM_HERE,
                                                    base::Minutes(1));
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {{features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}}},
      },
      {}  // disabled features
  );

  ON_CALL(zcash_rpc(), GetLightdInfo(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLightdInfoCallback callback) {
        auto response = zcash::mojom::LightdInfo::New("37a5165b");
        std::move(callback).Run(std::move(response));
      });

  ON_CALL(mock_orchard_sync_state(), GetSpendableNotes(_, _, _))
      .WillByDefault([&](OrchardPool pool,
                         const mojom::AccountIdPtr& account_id,
                         const OrchardAddrRawPart& internal_addr) {
        OrchardSyncState::SpendableNotesBundle spendable_notes_bundle;
        if (pool != OrchardPool::kIronwood) {
          return spendable_notes_bundle;
        }
        {
          OrchardNote note;
          base::span(note.addr).copy_from(*PrefixedHexStringToBytes(
              "0xddde44ca4124798b61a4cb19f74d516a3560eac8fdcbfbdae4b8f34e8f90ab"
              "7c2a414cd0f7ce7ed81d751a"));
          note.block_id = 3444263u;
          base::span(note.nullifier)
              .copy_from(*PrefixedHexStringToBytes(
                  "0x7c490677d8d38db902f773e01b913a40cb37d22447e5e0e18dbc4c6f30"
                  "151105"));
          note.amount = 10000u;
          note.note_version = 0;
          note.orchard_commitment_tree_position = 46912u;
          base::span(note.rho).copy_from(
              *PrefixedHexStringToBytes("0x17570f17db3fc509c8d59d4ad7d9e5054307"
                                        "a51929c18a40bf62078da242ac1b"));
          base::span(note.seed).copy_from(
              *PrefixedHexStringToBytes("0x86fb0238d4ad5959e0d82d67475181fd9e96"
                                        "f600b9c3711a5fa1d2b9c4b18553"));
          spendable_notes_bundle.spendable_notes.push_back(std::move(note));
        }
        {
          OrchardNote note;
          base::span(note.addr).copy_from(*PrefixedHexStringToBytes(
              "0xddde44ca4124798b61a4cb19f74d516a3560eac8fdcbfbdae4b8f34e8f90ab"
              "7c2a414cd0f7ce7ed81d751a"));
          note.block_id = 3445014u;
          base::span(note.nullifier)
              .copy_from(*PrefixedHexStringToBytes(
                  "0xfd3c324c58dba1c668bfd299af81d8eb8c82489437089b3239b3a7cde0"
                  "fbc002"));
          note.amount = 10000u;
          note.note_version = 0;
          note.orchard_commitment_tree_position = 48943u;
          base::span(note.rho).copy_from(
              *PrefixedHexStringToBytes("0x17ca7d23fb14a42cb4dd997bbaef4a90c18c"
                                        "ba9069d32d1b1694f55cdf34c23a"));
          base::span(note.seed).copy_from(
              *PrefixedHexStringToBytes("0xbf7e270026e4fc7b8c2b3018431cbf264206"
                                        "72f474d32630812e16a6f0f15847"));
          spendable_notes_bundle.spendable_notes.push_back(std::move(note));
        }
        {
          OrchardNote note;
          base::span(note.addr).copy_from(*PrefixedHexStringToBytes(
              "0xddde44ca4124798b61a4cb19f74d516a3560eac8fdcbfbdae4b8f34e8f90ab"
              "7c2a414cd0f7ce7ed81d751a"));
          note.block_id = 3445082u;
          base::span(note.nullifier)
              .copy_from(*PrefixedHexStringToBytes(
                  "0x4ba1a9f99635e10ce12edea69ae002c72119a0fef6db745ba1ac4770f9"
                  "4bfc3d"));
          note.amount = 10000u;
          note.note_version = 0;
          note.orchard_commitment_tree_position = 49227u;
          base::span(note.rho).copy_from(
              *PrefixedHexStringToBytes("0x04461f5af41d6ab88567f08d91a277cfe04a"
                                        "d1f6e0ee9b62101103935c30a937"));
          base::span(note.seed).copy_from(
              *PrefixedHexStringToBytes("0x1fc7e79a82273acf020a43757abed4a326ce"
                                        "4e3f3bdd68ad327d701e2b261a60"));
          spendable_notes_bundle.spendable_notes.push_back(std::move(note));
        }
        spendable_notes_bundle.anchor_block_id = 3460449u;
        return spendable_notes_bundle;
      });
  ON_CALL(mock_orchard_sync_state(), CalculateWitnessForCheckpoint(_, _, _, _))
      .WillByDefault([&](OrchardPool pool,
                         const mojom::AccountIdPtr& account_id,
                         const std::vector<OrchardInput>& notes,
                         uint32_t checkpoint_position) {
        EXPECT_EQ(pool, OrchardPool::kIronwood);
        EXPECT_EQ(checkpoint_position, 3460449u);
        EXPECT_EQ(notes.size(), 3u);
        std::vector<OrchardInput> notes_with_witness = notes;
        {
          OrchardNoteWitness witness;
          AppendMerklePath(witness,
                           "0x62ddc0ce228672ddb8e26e41edde34b274d8de24080dd9228"
                           "f7e59d6969ed23c");
          AppendMerklePath(witness,
                           "0xb496227997972e0ac1c7a6b372684781434d1c3aaf628a911"
                           "1eb78f10003af05");
          AppendMerklePath(witness,
                           "0x5bc6466a65c6a1f4e93b974ac8ba645744ac0b56ba8e35221"
                           "0acf3d17ad2ae27");
          AppendMerklePath(witness,
                           "0x28520652bb70892bb2d8b9a88200ae124de9bbb5b1a11b886"
                           "ee6b879d8b30c22");
          AppendMerklePath(witness,
                           "0x615238957d44ea08174163765ee497f96fd1f70dd84cd147d"
                           "3e0d28882838935");
          AppendMerklePath(witness,
                           "0x7a4f42527c3f3c449463c04c379c03306cd4219ce348b2b2a"
                           "9216891a1e9d526");
          AppendMerklePath(witness,
                           "0x69aef82fba16d6b1b9c35468eb5da761b1bb939b24af27162"
                           "973d532fa871d2e");
          AppendMerklePath(witness,
                           "0x574d55bf40086c08c5cae1716d63e56cb9adab944c24f9488"
                           "614cdcb5218fa08");
          AppendMerklePath(witness,
                           "0x46a4005e8b61caaeca9fca5a69a40cbd42f26e4737a22b3cd"
                           "ba997243526612b");
          AppendMerklePath(witness,
                           "0xbe39e7fef640dc7db98099f286a2bb8c2ea797f78304ca516"
                           "53f3c84311c9f17");
          AppendMerklePath(witness,
                           "0xcefe2e12d427f2febf4b6d9633a7f37d2976201486aa54c6a"
                           "60545b42624d70e");
          AppendMerklePath(witness,
                           "0x278db37eb6f451f7789807b13f3ec850c7ee3fe5acc53b9ac"
                           "74af8fda4482e1a");
          AppendMerklePath(witness,
                           "0x7d4226db55a77cca1b9c74390963e173f4a91956b59885de4"
                           "0b257aa6afdc519");
          AppendMerklePath(witness,
                           "0x1a9818bdc2d64509089714bbd2ef7b103d857a6fff04b7732"
                           "6ac815fa89c6032");
          AppendMerklePath(witness,
                           "0x0f6d79de62a9f24a7ca9d5b6f5c3b4b0afda2ddc57b233165"
                           "311de2b64382f23");
          AppendMerklePath(witness,
                           "0xcb19b53836b2b5c0040cc1199d04d92a0630da204e8017ae5"
                           "79c4dbf2f90be1f");
          AppendMerklePath(witness,
                           "0xa935012def03eac1c4310193c463a2fc691650893d0d4c614"
                           "74c57912ecbc139");
          AppendMerklePath(witness,
                           "0xbd9dc0681918a3f3f9cd1f9e06aa1ad68927da63acc13b92a"
                           "2578b2738a6d331");
          AppendMerklePath(witness,
                           "0xca2ced953b7fb95e3ba986333da9e69cd355223c929731094"
                           "b6c2174c7638d2e");
          AppendMerklePath(witness,
                           "0x55354b96b56f9e45aae1e0094d71ee248dabf668117778bdc"
                           "3c19ca5331a4e1a");
          AppendMerklePath(witness,
                           "0x7097b04c2aa045a0deffcaca41c5ac92e694466578f5909e7"
                           "2bb78d33310f705");
          AppendMerklePath(witness,
                           "0xe81d6821ff813bd410867a3f22e8e5cb7ac5599a610af5c35"
                           "4eb392877362e01");
          AppendMerklePath(witness,
                           "0x157de8567f7c4996b8c4fdc94938fd808c3b2a5ccb79d1a63"
                           "858adaa9a6dd824");
          AppendMerklePath(witness,
                           "0xfe1fce51cd6120c12c124695c4f98b275918fceae6eb20987"
                           "3ed73fe73775d0b");
          AppendMerklePath(witness,
                           "0x1f91982912012669f74d0cfa1030ff37b152324e5b8346b33"
                           "35a0aaeb63a0a2d");
          AppendMerklePath(witness,
                           "0x5dec15f52af17da3931396183cbbbfbea7ed950714540aec0"
                           "6c645c754975522");
          AppendMerklePath(witness,
                           "0xe8ae2ad91d463bab75ee941d33cc5817b613c63cda943a4c0"
                           "7f600591b088a25");
          AppendMerklePath(witness,
                           "0xd53fdee371cef596766823f4a518a583b1158243afe89700f"
                           "0da76da46d0060f");
          AppendMerklePath(witness,
                           "0x15d2444cefe7914c9a61e829c730eceb216288fee825f6b3b"
                           "6298f6f6b6bd62e");
          AppendMerklePath(witness,
                           "0x4c57a617a0aa10ea7a83aa6b6b0ed685b6a3d9e5b8fd14f56"
                           "cdc18021b12253f");
          AppendMerklePath(witness,
                           "0x3fd4915c19bd831a7920be55d969b2ac23359e2559da77de2"
                           "373f06ca014ba27");
          AppendMerklePath(witness,
                           "0x87d063cd07ee4944222b7762840eb94c688bec743fa8bdf77"
                           "15c8fe29f104c2a");
          witness.position = 46912u;
          notes_with_witness[0].witness = std::move(witness);
        }
        {
          OrchardNoteWitness witness;
          AppendMerklePath(witness,
                           "0xa3ed270e58055274c59481f6c1f516959ce36303e87f5aeb1"
                           "dfc1b4a403fb61f");
          AppendMerklePath(witness,
                           "0x9dc77fdd2a8ba3352b1b94df0d12586a6c57921ebb2e4dfd9"
                           "b80fac46d28ad09");
          AppendMerklePath(witness,
                           "0xa07f0bab55bb984b46e1414fed774d5a8f47310d1cd5fd200"
                           "9ceeff07a162d12");
          AppendMerklePath(witness,
                           "0x59c400dd0e8ab5491d51e0071137966aadbdf3cf9df93bc16"
                           "bf6caca0fec7822");
          AppendMerklePath(witness,
                           "0xc92d33b84ed83dce95136ea335b6f6976770b2476955e1ed0"
                           "7434ecaec609b00");
          AppendMerklePath(witness,
                           "0xd0d9316535424b5c963e4688adf4916e0b82ab21fdfe09446"
                           "ba60050cc2eb92c");
          AppendMerklePath(witness,
                           "0x713fe64812e53d033387e806e2ded3a4b7e508aee0e0b0d93"
                           "55759c39a5ea511");
          AppendMerklePath(witness,
                           "0x8b2f38755b3c63bd58e40eedd2fc3af8d7717073a3ae74e45"
                           "9330579b2b4c635");
          AppendMerklePath(witness,
                           "0xcf9322996705018ec0e6acf90e92c25e1f67b8df4628cec30"
                           "5e2b507062f392a");
          AppendMerklePath(witness,
                           "0x14f5bdfccf532f03125fce64805b814db52209a775b1802de"
                           "95ea91a5338781a");
          AppendMerklePath(witness,
                           "0x944298431f1f2564b0a254b4252b4b11dc80cb1a49f2ef507"
                           "9f9475647877435");
          AppendMerklePath(witness,
                           "0x839a6982c6908049c0b0d328cf523318da9abd65436ed59f2"
                           "b7ef50c93e13704");
          AppendMerklePath(witness,
                           "0x7d4226db55a77cca1b9c74390963e173f4a91956b59885de4"
                           "0b257aa6afdc519");
          AppendMerklePath(witness,
                           "0x1a9818bdc2d64509089714bbd2ef7b103d857a6fff04b7732"
                           "6ac815fa89c6032");
          AppendMerklePath(witness,
                           "0x0f6d79de62a9f24a7ca9d5b6f5c3b4b0afda2ddc57b233165"
                           "311de2b64382f23");
          AppendMerklePath(witness,
                           "0xcb19b53836b2b5c0040cc1199d04d92a0630da204e8017ae5"
                           "79c4dbf2f90be1f");
          AppendMerklePath(witness,
                           "0xa935012def03eac1c4310193c463a2fc691650893d0d4c614"
                           "74c57912ecbc139");
          AppendMerklePath(witness,
                           "0xbd9dc0681918a3f3f9cd1f9e06aa1ad68927da63acc13b92a"
                           "2578b2738a6d331");
          AppendMerklePath(witness,
                           "0xca2ced953b7fb95e3ba986333da9e69cd355223c929731094"
                           "b6c2174c7638d2e");
          AppendMerklePath(witness,
                           "0x55354b96b56f9e45aae1e0094d71ee248dabf668117778bdc"
                           "3c19ca5331a4e1a");
          AppendMerklePath(witness,
                           "0x7097b04c2aa045a0deffcaca41c5ac92e694466578f5909e7"
                           "2bb78d33310f705");
          AppendMerklePath(witness,
                           "0xe81d6821ff813bd410867a3f22e8e5cb7ac5599a610af5c35"
                           "4eb392877362e01");
          AppendMerklePath(witness,
                           "0x157de8567f7c4996b8c4fdc94938fd808c3b2a5ccb79d1a63"
                           "858adaa9a6dd824");
          AppendMerklePath(witness,
                           "0xfe1fce51cd6120c12c124695c4f98b275918fceae6eb20987"
                           "3ed73fe73775d0b");
          AppendMerklePath(witness,
                           "0x1f91982912012669f74d0cfa1030ff37b152324e5b8346b33"
                           "35a0aaeb63a0a2d");
          AppendMerklePath(witness,
                           "0x5dec15f52af17da3931396183cbbbfbea7ed950714540aec0"
                           "6c645c754975522");
          AppendMerklePath(witness,
                           "0xe8ae2ad91d463bab75ee941d33cc5817b613c63cda943a4c0"
                           "7f600591b088a25");
          AppendMerklePath(witness,
                           "0xd53fdee371cef596766823f4a518a583b1158243afe89700f"
                           "0da76da46d0060f");
          AppendMerklePath(witness,
                           "0x15d2444cefe7914c9a61e829c730eceb216288fee825f6b3b"
                           "6298f6f6b6bd62e");
          AppendMerklePath(witness,
                           "0x4c57a617a0aa10ea7a83aa6b6b0ed685b6a3d9e5b8fd14f56"
                           "cdc18021b12253f");
          AppendMerklePath(witness,
                           "0x3fd4915c19bd831a7920be55d969b2ac23359e2559da77de2"
                           "373f06ca014ba27");
          AppendMerklePath(witness,
                           "0x87d063cd07ee4944222b7762840eb94c688bec743fa8bdf77"
                           "15c8fe29f104c2a");
          witness.position = 48943u;
          notes_with_witness[1].witness = std::move(witness);
        }
        {
          OrchardNoteWitness witness;
          AppendMerklePath(witness,
                           "0x4e056ccfd32fd695d1cd5e31fd193f8c9050aa3f293aac584"
                           "97af0da34222734");
          AppendMerklePath(witness,
                           "0xd99e84bb47a1ed8232e67fccffeba5922de10a4ccc537231f"
                           "d707d1fa0ab4910");
          AppendMerklePath(witness,
                           "0xd2055a97b4cd1f1a563f2422853852973223f39ce5b3d210c"
                           "8386c3c7c424c30");
          AppendMerklePath(witness,
                           "0xb63920628bf03a406c900e9e89332c37d5e25d4b062f248db"
                           "eaa481f7f83b238");
          AppendMerklePath(witness,
                           "0xd5649c09101661283d5917e459ca81b21f3ba8972204a8369"
                           "9bbb04b45615413");
          AppendMerklePath(witness,
                           "0xb2fe1da933ee43130fc5a1463dceaa5fa1443947690ce8eae"
                           "981042c4b4be902");
          AppendMerklePath(witness,
                           "0x9d0614db7c30a4c5b3ddb162b154c9612c7a987a3892d1e85"
                           "ab9452ca8e92b36");
          AppendMerklePath(witness,
                           "0xc1c93ae8d1071662aafbef64dc70d7dd6cf385173da3c5cdd"
                           "253daeb4cfa6f00");
          AppendMerklePath(witness,
                           "0xf0d021378db1528895096a9132be122962329c3cd9a93b79e"
                           "56e75e8ea635706");
          AppendMerklePath(witness,
                           "0x0b0320c4d42bd421516794c77ff1cbb979073a783d042c870"
                           "e5fad4269070d17");
          AppendMerklePath(witness,
                           "0x95388016f4761b159ececa581126604b134b2a10127101c05"
                           "2f56c7caecdb136");
          AppendMerklePath(witness,
                           "0xfd900e2cadce8cdb147e455745f8cca26f4d3967a934417b9"
                           "07628985395b310");
          AppendMerklePath(witness,
                           "0xf25062a245fb486517a33d657adf44e4e4af5919fc2f92281"
                           "ce5ad10a9a48e0e");
          AppendMerklePath(witness,
                           "0x467579eeb24d2a6c85a6aed03bca2d999944468b5d059cff3"
                           "8eeb99f2322b018");
          AppendMerklePath(witness,
                           "0x82acb44126c3b7af886af143aa01cb339bacff8de4e10dc13"
                           "e5b94399c45842c");
          AppendMerklePath(witness,
                           "0xcb19b53836b2b5c0040cc1199d04d92a0630da204e8017ae5"
                           "79c4dbf2f90be1f");
          AppendMerklePath(witness,
                           "0xa935012def03eac1c4310193c463a2fc691650893d0d4c614"
                           "74c57912ecbc139");
          AppendMerklePath(witness,
                           "0xbd9dc0681918a3f3f9cd1f9e06aa1ad68927da63acc13b92a"
                           "2578b2738a6d331");
          AppendMerklePath(witness,
                           "0xca2ced953b7fb95e3ba986333da9e69cd355223c929731094"
                           "b6c2174c7638d2e");
          AppendMerklePath(witness,
                           "0x55354b96b56f9e45aae1e0094d71ee248dabf668117778bdc"
                           "3c19ca5331a4e1a");
          AppendMerklePath(witness,
                           "0x7097b04c2aa045a0deffcaca41c5ac92e694466578f5909e7"
                           "2bb78d33310f705");
          AppendMerklePath(witness,
                           "0xe81d6821ff813bd410867a3f22e8e5cb7ac5599a610af5c35"
                           "4eb392877362e01");
          AppendMerklePath(witness,
                           "0x157de8567f7c4996b8c4fdc94938fd808c3b2a5ccb79d1a63"
                           "858adaa9a6dd824");
          AppendMerklePath(witness,
                           "0xfe1fce51cd6120c12c124695c4f98b275918fceae6eb20987"
                           "3ed73fe73775d0b");
          AppendMerklePath(witness,
                           "0x1f91982912012669f74d0cfa1030ff37b152324e5b8346b33"
                           "35a0aaeb63a0a2d");
          AppendMerklePath(witness,
                           "0x5dec15f52af17da3931396183cbbbfbea7ed950714540aec0"
                           "6c645c754975522");
          AppendMerklePath(witness,
                           "0xe8ae2ad91d463bab75ee941d33cc5817b613c63cda943a4c0"
                           "7f600591b088a25");
          AppendMerklePath(witness,
                           "0xd53fdee371cef596766823f4a518a583b1158243afe89700f"
                           "0da76da46d0060f");
          AppendMerklePath(witness,
                           "0x15d2444cefe7914c9a61e829c730eceb216288fee825f6b3b"
                           "6298f6f6b6bd62e");
          AppendMerklePath(witness,
                           "0x4c57a617a0aa10ea7a83aa6b6b0ed685b6a3d9e5b8fd14f56"
                           "cdc18021b12253f");
          AppendMerklePath(witness,
                           "0x3fd4915c19bd831a7920be55d969b2ac23359e2559da77de2"
                           "373f06ca014ba27");
          AppendMerklePath(witness,
                           "0x87d063cd07ee4944222b7762840eb94c688bec743fa8bdf77"
                           "15c8fe29f104c2a");
          witness.position = 49227u;
          notes_with_witness[2].witness = std::move(witness);
        }
        return base::ok(notes_with_witness);
      });
  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kLuxuryReformMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  // Ironwood bundle creation happens during signing; pin the RNG seed from
  // ironwood_to_transparent_4.txt so the signed tx matches the captured test
  // vector.
  OrchardBundleManager::OverrideRandomSeedForTesting(
      kIronwoodToTransparentRandomSeed);
  auto account =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id = account->account_id.Clone();
  ON_CALL(zcash_rpc(), GetLatestBlock(_, _))
      .WillByDefault([&](const std::string& chain_id,
                         ZCashRpc::GetLatestBlockCallback callback) {
        auto response = zcash::mojom::BlockID::New(
            3460453u,
            *PrefixedHexStringToBytes(
                "0xa8939162de5c56cb17bfdefce1069f8283cf338c0f2dc7388f135b000000"
                "0000"));
        std::move(callback).Run(std::move(response));
      });
  ON_CALL(zcash_rpc(), GetTreeState(_, _, _))
      .WillByDefault([&](const std::string& chain_id,
                         zcash::mojom::BlockIDPtr block_id,
                         ZCashRpc::GetTreeStateCallback callback) {
        EXPECT_EQ(block_id->height, 3460449u);
        auto tree_state = zcash::mojom::TreeState::New(
            "main" /* network */, 3460449u /* height */,
            "00000000005710f79da8760b38b81abb7c94d41de5fa71738c976002d70c5204"
            /* hash */,
            1787682851u /* time */,
            "01ec2ff50501d52ec827a63f8d56ff4d47742641307a8139adef59a1486000aa13"
            "001f01e23b810e77be2bf8d9bda1243130dd99b538f45713626165351fa9ccc88e"
            "4b4701a9f641d2c7f5527c93efeda2afcf5f78a0d0744bc9323260fe8ca7400a91"
            "cd14019d465372d4c5ed79991c476663a4ad5a6d5a100de356f7e2d9706c602e38"
            "aa1d01458695819928e22034aa59e13a246da3c72085edec9a0a3e9a5036bd2813"
            "48300001429cb689a47f27d2bc7454e2a75e2e0f6c7ef04d72cffc72427e78caed"
            "63cf6b0157d2d07564559b0c88e3763bfd3b2bc2eca8a8d61eeeb839239e7bb01b"
            "69104a01e51346b2597bef3c69f5c29eb947726536a5a9ad684985b6edc2f18a80"
            "eae4720001d5ec124db8a1d299a90e423001be38fb902ddb59bc48f7a514da8566"
            "afdcec3700000103d1187b8d91f9b17135eaf11ea773ac8f2226a7037227c9c245"
            "46d63776c65101ab65114517839c9df32720a9f91f5be6604f91ffd2193b3a9d16"
            "c4ed2a81df73000000000190eb9e2bc82b8b980aaa63ba44db65328553ba840c38"
            "c5011a465efd8b233b2200013e2598f743726006b8de42476ed56a55a75629a7b8"
            "2e430c4e7c101a69e9b02a011619f99023a69bb647eab2d2aa1a73c3673c74bb03"
            "3c3c4930eacda19e6fd93b0000000160272b134ca494b602137d89e528c751c06d"
            "3ef4a87a45f33af343c15060cc1e0000000000" /* sapling tree */,
            "01fa6a2e17cb9c2f93bccf0aeb31325d49cc8ac42a5e87e926c99616ed8ab1e72a"
            "001f000110622464857a93c4c75cd7795793963a7690ef09205d18cdffb17d7fe3"
            "839d2c0001a3080e45876dd02d2c4b0ebc2c53da030b854aac30e3197c61e66916"
            "ab96773f000001d26bedd1fd38a4a554d9896797c80afcef642a72d7074ec9f02b"
            "ef1922251307011d0a4b9a7e04928a41da79c21b12e5bfa161ade2da508ddf8383"
            "4b7679d5ab3501e0fd716b416fbb05c114dc046ec81d65c4577a2ecb55082fe0ed"
            "8d7dd74ce52a01542ea7b4b846faaef2f0eb855b974ab9c904fef26bb18bf5a2e5"
            "d8858d924e3600018b0cdc0969c2c2070ca79277185757e8094801a44fc3fa33c0"
            "eca6373bdeed24013dda000e1a152209563e47d7dedd8ece9caf5f808a9b0bd841"
            "709ad46eccc81501e0828ebbc5dcb2be8011aa76b77c3b7e4a630c587f42fb350b"
            "0b4f570344f3270001cb129832ff83e5ab567f159e7d0c58a04c11074a9d29d2f2"
            "1b908fd11dddc41800000000000000013f3ddc746e57791a2cf8900143b86b9ff7"
            "b82454626f0ba633404f9305b6c32701e2bca6a8d987d668defba89dc082196a92"
            "2634ed88e065c669e526bb8815ee1b000000000000" /* orchard tree */,
            "0199a2e70e5d7c0b9101f9201ee5649f0b0f5005a73a4551fd84f420035dfde007"
            "010dfa1b8fff7b537278a32ba9aecab365748611af076f6103b65d447bc577b825"
            "1f000000010bbd5afc1147241e6f533f60796450c82f2a9985e56d41c00416ecac"
            "51059b16017ec4d8bc91061f3184dedd2e6ac652de46c61743b5e9635202292ca7"
            "3a334b0300000001b1b53cc49c78037e0a80b96e740e2861593be984e06fdbed77"
            "fa06b3defca40c01993aaacef46c4c0b5aeab79b7567728f4267752b184a959873"
            "40e024fd98500e01b84fdb5b5c21852b8bf828622344a836da0e7b8d98d63c297b"
            "be713394da343001aa72d28a1e3fde14a1639af23bd8cd97700d826c5ab8c4ab9c"
            "be2024245ab015000001f1294ce1ba5cd0625efe133008fbb34b61f8fee5fd47e8"
            "4ea1e3aa6faf72d039018e1e8c93493395a08a8d30ba349a6c858ca13c4bb34b4f"
            "214f99afe7e420452f00000000000000000000000000"
            "0000" /* ironwood tree */);
        std::move(callback).Run(std::move(tree_state));
      });
  base::test::TestFuture<base::expected<ZCashTransaction, std::string>>
      create_transaction_future;
  zcash_wallet_service_->CreateIronwoodToTransparentTransaction(
      account_id.Clone(), "t1WkX2Vgd1hQ7DoB7xG7rhyBkhCqwratj1W", 10000u,
      create_transaction_future.GetCallback());
  auto created_tx_result = create_transaction_future.Take();
  ASSERT_TRUE(created_tx_result.has_value()) << created_tx_result.error();
  ZCashTransaction created_transaction = std::move(*created_tx_result);
  std::vector<uint8_t> captured_data;
  EXPECT_CALL(zcash_rpc(), SendTransaction(_, _, _))
      .WillOnce([&](const std::string& chain_id, base::span<const uint8_t> data,
                    ZCashRpc::SendTransactionCallback callback) {
        captured_data = std::vector<uint8_t>(data.begin(), data.end());
        zcash::mojom::SendResponsePtr response =
            zcash::mojom::SendResponse::New();
        response->error_code = 0;
        std::move(callback).Run(std::move(response));
      });
  base::test::TestFuture<std::string, ZCashTransaction, std::string>
      sign_future;
  zcash_wallet_service_->SignAndPostTransaction(account_id.Clone(),
                                                std::move(created_transaction),
                                                sign_future.GetCallback());
  ASSERT_TRUE(sign_future.Wait());
  if (UseRustTxBuilder()) {
    EXPECT_EQ(ToHex(captured_data), kIronwoodUnshieldFundsRustRawTx);
  } else {
    EXPECT_EQ(
        "0x0600008098b684d85b16a53765cd340079cd3400000110270000000000001976a914"
        "8d4290fce2327f5ea7b430c5dc5c23a7ba9b2df288ac0000000398114588db2e0aeeba"
        "2185b22fd6ac68e3776a6fc612ed464cc23e5e3d8616137c490677d8d38db902f773e0"
        "1b913a40cb37d22447e5e0e18dbc4c6f30151105e69172b9c59f3fe97ea548ae2b81a3"
        "07bb6b3f2d1505b7366826b8aafa10971bd4c3400439715ae31fd9a000da97a9736ef8"
        "f2f23b078432ad805fcdf2d8881d648a66a2e4e442ad4e0ff82764add0e971f40a0b87"
        "a2a6ec4a1e79918ab1ecba1cfadf9baba42639a86818ccb8bae8ff0d64d3d6efd128e2"
        "ca3d0d724a91e9e34ad11789d6027cfe0782a56fdf99c5c74f94f9c75b8a0868dae0cd"
        "711d608e96e2bc7f52cb6b8d6ef11503e4a67f08a88f60fa85a1a48bf9ae3855aae66e"
        "8cfb59e464dcfab9fa038006afd2c09178e6bf23ec9ed9ed599411750ae7992dad90bb"
        "425f855c5eedb0bdce67a1c7b7d4062916a454917b88b33a796da5a8650865931ad234"
        "72b865a45a9ce7e352f6951da42fadcdfe64a394fa52d5c0c8f86d279344691f3064a3"
        "abde5a7c7906af06d433c58c60c387f347d24fea22d865630265a83fc9bd3299673ab5"
        "f1a4facf19643f47c187c69cfed6a64ad4c05cedd2beebf254018ea64174317052cf6f"
        "ba46b6a8db00e3bbc3c6c9464726fb2118bec83d43afb60081a5c6e8856fb1fb6dd9c5"
        "18043fd85e01f039caf4583ab768ad1fc0a27514034d538e64236c63b9fc99804fb6f7"
        "0fea77dbb21f1a7c1ae8dbf731880c5c8fd9944270b220e39bb0f928e27e3421ae0375"
        "ac1172250c80d0c3e25f4e4e9b3b6dff31183fb369c25be6b96db09940f325b1fa1ca0"
        "e3a6965927cf5c13a559915f5ba5e132f7803eb3c19c6b88166c1eb8989a088579501d"
        "97d7e8db64036f9c0cb8dc106f4fb72901235764aafb2bc27dbcc1874e41ecab08026d"
        "565e858f54497273ec180291c70c9bd7a2eb81540931089256cf107ff15141cbb669a7"
        "67699e88637e363b4c024c8a495de1ec365182a0a5d0490fe94037bd0094d17098f002"
        "cb6cf5fdc777c23bc0b4c271876d4b882f4ec034ab7ec5fbc9b5070c2a6b8329eb46d1"
        "c03fb8c3e157ca1adb2452782d9af9a02329f4dfa1c905f3f23751f04857efcf2397b3"
        "b2e546df848cdc6e3190021a930b76424063021435897c80333e0e7a97f77eab14569d"
        "66fd108b51a3eb130f1bdf71519847607cae8b406d0dc641d2dd6241781898cfba1696"
        "1f9c314ba1a9f99635e10ce12edea69ae002c72119a0fef6db745ba1ac4770f94bfc3d"
        "31a016f11b00f834c9a0408c6d4ee8e09bccc60307f539751eb23bd0531d61832793a0"
        "df0c2455de816bb29157a35272c381fd5f6572b4b7d4829cc0a6f7232a7d2ff316b8f3"
        "527416048ecd1a88862d5e1e17ac66028dcbca260cc142fa4a99a1096d3f791a1506d9"
        "632acc2e55aa361317667529ffc4db43abd1d9451a1fadfb5e21d9e7831986fe6a6a54"
        "32d7b5857438a920651dbd239280ea95d28eb4ada6ae537b2e83f6cd37036fed0ae3d0"
        "0eb2ba6317f2c99f71dfa9262103cf8843672c599af229f18a750bba10efcd07ec65bb"
        "8adb959a56ea6fcc5a5ffe2ede38c0b4a3528a94e1b2bc9f36795f17b18045198080d3"
        "ec9af79c3df9d90759b45f7997a72f5ce04622f69d3d2546fbb52f79b36d319c2aa782"
        "7e63a9c8b3dfe0bb93b3258610b7c55063ff2b66d63447f6c7c2680d9655e5f6632cb4"
        "03177bdc56dac9dd1243dd91c7f393f2696ca10071500d392a877e322de5cf112db670"
        "4ed325b699646732c31aef3167b6c66834325db3c02fe0be652a65934a2dccc32885ca"
        "635d8b9874ecd3097fa530923bcdc699c714113981e8a35b77eb8f13a243f48557c240"
        "f8edbee451ded71ba95500b0236abb3535aaa6b3bca5b66e34c6930aa2b76030dd80f4"
        "303add73fcb14eacbd3fd479d508294d3f8914513e877da37cddcc4d66be0883b1eac3"
        "1f3ecca50906f9633fe1833ff9f5e8ccc0f99aeb09eee581f404885c986132c197eaca"
        "a0c0cee5318d7b74e09fcd088fac8f6fed3ebe84d48e61c53361e9ad973a3d6bd4f957"
        "425966777fca44b10f96b649a62f000a5e7a75079bd9541d04d78a44dd667401667983"
        "87ed5c73c112863a3169c2e7f0d48062e19f169c1c30b27ed9e108c6456e82a9171aba"
        "311c293076ba0fc17156e3afd6b47c8d7374da56c5ada738d5a44e934dfc89e5e19efc"
        "544a7d9d5f298d06cc67d00b8faca6c0c4d05fb55a908d2cd225231120162b21769177"
        "ab1198c3744e8696e8248c1a3f854a85fb2f96823fd020db27f3a88a864c8f8bae9b3a"
        "79a1af4fe54eec473ad75e46787f10f534ce0d802b9b2f565b4b1db76a14875e57a499"
        "ee3af9dc0c075c4ac94b73c298b7dbe0b98bfd3c324c58dba1c668bfd299af81d8eb8c"
        "82489437089b3239b3a7cde0fbc002fcaaf5b239174e052d5b90d14199054a34cc36e0"
        "618d6199b1164a15c2340884d0d321ce9d71e01f4ace6559670a53de88f44210656152"
        "be89cdc69c59af1f13a56ae4444d76b2bba17abbf679789f2df2a24b4f88536c107c1d"
        "3b69d22d55918ab17101427883ffcbce839c243ddea0af4337f8c5f8f7173fc53bee48"
        "92f7d63e22cb1d495953dafb32f2b58be24c5c5d1b6d239cbfb07936bae7054892d399"
        "9f5eec2472c548d80a78be02314de11f681f91364e19787c6663992bfd8ea8cd5f5acf"
        "dcdab2964a0d31ab121c64a6130d3517ff66ca4569d6f96b769a4eefaab1fd69f378d3"
        "c5ba51b6658bcafa24c10c00b07e587a55bbc71908327f18105c2f13fbabda82c7cd2e"
        "2bb335942d66ed2b9456cdd9d42f0b4e218e0cea13563d6b55d7eb4cf2b6d272098b1e"
        "a826c0c28595a3aa514ff4782203f62bc822f8466c7a0d30d18cf2e9c3b7aaabc5caff"
        "e715859ebf8a42a5f741420a7b53e5dea4f7967d0e9ed0832db2d94d3d0ae7b62588ef"
        "02e7ae0c31b0ef1de253c88b6572671e3dd6ab06d59565e841f6dbbc6dc1190a58e6ab"
        "98257d1f57025b239e0e3de3225f130d3cad7dff64f089325c2bbaa9762dada26068db"
        "b3cbe181af1e9a3b95268265f9cb2f9fd9179fec98e5ca7c6254f4f7d6c2f8724b64ff"
        "9c6650d69c73fd03395b3e1278ecc37fca3864481c787ecac7f621b01b8c933f4b172e"
        "d567c866894af773762a0b23a03ce11e19a216a77bc152b2754ed56ed1f533b3c8dc45"
        "886c4f0188a41bad73c2959d52e0153c010d2e3c9d9264d976c00bd84ce64b2e3e55ac"
        "95803a8936b72c3088480a6773ad3b332cb9cba208dfe4c885b802156684860be3da23"
        "b5a1d727f3cb9f2ee2dea3e08446bd7c475de7243103e957dff673f7ac8d8f47b7754f"
        "baaa8942c848d2b9b41e28bf771ee90ae59c27dc9b34afa05ca1068083ba86b5e43745"
        "8f5550e0f4f5f2acfc460c1ae6cf86a3e38bc9ea4b3324a443dc7fd58f263bfc2c4552"
        "765da38708a15ffb7265b8e9102d8e6ca0d94269cb7afce557570661e400ae9453142d"
        "080730750000000000000367741c06d83b773b21007398d04c9bae572de5a770b32988"
        "5765360aebe02afd4025d45b24473df24b457e6aff4c9ccacf2a631604651433c77b5b"
        "1489e8f86a968dfdb8f067b619d9b4ed8fbbb6009e3c9edea1ed84345d9178f09a7604"
        "abc3c6a16a7c4b8d9f28776d6e232887ca540802caea3b8b3406903bf7a2ec15412999"
        "aba35e70b79bd565be683d4831463dc8014a239ab58d30b60d6466d2d095321b8cdfaa"
        "c48c6877fcb65f0d6e0ea16a1b91caaf643ba4cf0b808813993252f4e7abf43f0db851"
        "6a3a68626b3c3e3318bfd80b9c36e7e3f7f46f695655c5ae831595264994df75ebc7e3"
        "8a780d3b0330108476330427e8bce47639d58f2f4e4cf08c0d54f5a9b31d00257a78da"
        "178fc0f1cd1872be6fe1ae3418195dc9872af49099db4b91f8562c5279392cd1b03a0c"
        "85f0018f2efe5c91701495abddc709b0f6a738a1b4f43fd2fc56d176df96707c0cd06a"
        "4ee05fd9b6e10f354294da43764224d3ae34cebbeec3ebb8b8ebb3af21de60cb6a75da"
        "f04311b81fbb12c5656034158833364aaeb101326fe0d4f5adc29b4b9d300e0fe9d734"
        "d761cb872c9349f79f74787028aa4b84a14a1fd263bf95ec8dd802fe0976fd99c39114"
        "b214582cdb129d14c1a0758d6a5d03642fe99ee11a1155a40e97095402af84666b2080"
        "249a8fe00fc0a183f9df54f657343b1995ead70edc0637564b88817b4232704c707a97"
        "02076f7833efa13024fa393eec6448fe0ea1fc88e033641a2089302570b87fae686732"
        "fdef3670cbd9e03ca1745d52d69129a7562d9e1372cae085cdbd36b69e12c13629b28a"
        "e4f14af403619c3f2eb8f107c3d62fbd5e1e72b3dfe4ebc58622674154d0a3a7516f75"
        "0b631fe52c991d84599ae339e96b6a6adffbabafcdea28ce1e5875587af513ad25c521"
        "4855e95e43b5f07580f594a8a6a6fe81cc0d05198277adffc9af8da62cb2f081e576c2"
        "6263f9149ef4c83631718d886b406f9e25a60c978bb58139a006f6a52ecac1891b2390"
        "df9cf9a7b3db983f4443a527de1c8432d625ca90c7fc4c2b08fb95ccf0e07b2ed9b446"
        "415bf006d5047de7d9e488d350c88a1e17cc3b34671a116ed44d6fbab18c5ad76c149c"
        "41541b3309a87783f5d18cad1b629667d794a1b25b72ed3895f2447370dfdbb3c4a321"
        "cbe739649c62f5e3e1f6edfcb043523f874c755ad6d09b32b924593290354593f4dc69"
        "adba26b906c1c9e6e9ab7965dc5772c41bf92a014ed23e18a857b7242c71c0b39fa041"
        "0ca503cfbad085f258b3722843280f0a1ae2c448cf34e94c25c70ad748f30bd48acd82"
        "6bae623035fa83f3f90a0c59c0d00c106f8b0e0c2477455a355c62115e98769c2416b0"
        "af8ba9f4413c200891a825c1fc3134d368587933e977e0d33765c868f18c50da7c23cc"
        "7427657fab0b945ade86b502aac9f9779dc8b92c1518890f9c20e3aacb4988fffe07cd"
        "39cb62e686e128332a62bb8235303e03f00a2b12cfde33f300ca00a4cf309810e587a2"
        "d2a0933fa9096e7d2d44f8f7fe6da6b5bf78f6d702520dec6ad21691a4b56ff39015c8"
        "7a74e119722f1ab3aa4f8b85a43ccf09f6b8c30ed121a2256119c5255119528dd19b8d"
        "de676333cf394d9ba59568e1130dd81e6ce1e0c302e75ca3d958e94d0717ee0c3a5b87"
        "c7dd282eaabd3635e78e118038212f5c5220663ef106d500b9f1e605c7fb79191e8830"
        "189c670dc71a29f5aae8de0ca3ddc34d0f8eb485ee4c94928d25b24050e55d3a74afad"
        "835d3566abe54353261e904137c2f187d4475516ca7028ba59ce93a99b43b2402c40e5"
        "a105b26add74a5e286febcd123ca4749fb98fa788df3a05bdd23759f1a0ec321392ea1"
        "ad3419a7398f694ff7922cda8eb08a332e4f1b8f57f0be5d450e00fddf873ea17a622b"
        "07d98a3bba27838e9722a723234eee11b515d1c21b7c74972b01cec79038212e79bdab"
        "4e4ab364aa28e53fc41c98d7634176916d1250123edc5d2e156c90d4079085b21601fb"
        "adb5996618875786c50f3224566c9bbb2d3c815446541d4e40f4668bd0e4be42012596"
        "9741934605fb3266c77529b88f0aa4d91a0885dcfe0f3f7f62df9ad71ca46bdd32a334"
        "89bff01893fb2f68ecf82fa3a8fad7a18a002f1d13feb7eb611ebc24154fbd49d6f5cf"
        "40bbcbf5b67fc61a91c6a285d9a016ec05593d7336d7f2bc5daf25c042cadae6988baf"
        "c10dfe5c2400df50fc8bf9c8e248f71791d2ca921f76adccf4e76af732774159907e63"
        "f838856bbb65d501dd40d93080cbe4977e78e013679215e7d108b49c61e6d33d2a17be"
        "82b1f51939be1dc6fc9456976845d3e30733627a520baaab35edf18414506cadc365c8"
        "2f5ee6a58627293e92fbb83e47c3ec4f70a8b4d38701fe4f8343c481a4d29031364055"
        "f19ea95dc6fe37f92c46a3a73b8d23a5515ce4b512e29ab4841c3c1c06bc2f94ed6c7a"
        "742a04934814c7e8662c0985f44abd7db2de26ad60033adf9977f2051db2b1f5fe9fbc"
        "a65bd894bee64b762fb6751dbf18f68234aa0a3d98619bab252bf6445ea9157b13eba0"
        "43b561c9e5bf6451ecb0101f94d386de8f661868c962a3ed11f6a744b9c8cdece58354"
        "cfaf53873d6a962b1307437650be6c6954a51e17b0729fdf249d2cbaf99a384f81dd26"
        "576770c1d02a76473b48bd6be2e0cd50b132d8fbc2967bd4077344cffbc53752d721b3"
        "723b547aec33862c1d504c7ecde7bc37ffbe771b6b507db931e725bb66a27edf6d99ab"
        "fe7200cf8bdb58b69dd3a3e110442f7b57eeb9f91003d3f3c32731f2bcf669b45272d6"
        "8fa129a831c282de92090030e1d4c76fd43c627a0221f874655e2bcc85b0e4a86e28ff"
        "499ba68419cbd0d5ae541c7bf8aa708ee4add83257a31c1e4408ee44a155b25f5ef87e"
        "15070985b7985b1bd42157fad1cfb607d2f01fe4ac0ed6821550b182acb703178b1c66"
        "49577924f23c12585db3d7999395f03eeb9b565a93678bba3a1c63c556b2894c545776"
        "8dd5113d70f0461ca66ba6304d8eb273f696ec6b83a6b52bea5aaeef08a426f6b73cc8"
        "9e5d5929edf5554b999a8a9c81c9bb757cd3bca057daa6aa7eeb32bf986602f0957976"
        "88061c68d241c03b1d094844c4e4e81a5281efa293d39129390327255b360abdf2b3a2"
        "3493310c52fd2f42f6d4b94f02d4a0569c90ea3c8c49fafe3c26eb308a345d5d90f108"
        "0db20b2900704faa96936f5986154a7eb1422dbe90f79c327f2af2fb54106a28ac9946"
        "fd968cc22cd93876a5dbea31ba87266bc07773fe7d5685220dcffedbbd27593565ea76"
        "cfc769338f119c9e26433e5e60b95d48a54cbde97bf05b32f6975fef2f2f2e1ca4e2bf"
        "8a8826cdb7ca9d6cfefae0b2a257e8bb2185cc6901ac37211f6c2adc810f7a5c36da68"
        "5ce6473e1de56d3b8181cb54c2dbd67469f7a1fd65edb69beab89388440e8f83db0892"
        "49da8c5bca305b01f932d382cc560e88a91021409606425110fb0d9c977cf51cf79b04"
        "85c6c206e5086e618aa96184f56b8f13eae0d74e00fb533fdd5b29d0be0ff85b64a1df"
        "bbd18ed044ea66fb57a56cfa887b52f609970518138ccaf55b41620bb5c405c601cf4d"
        "5c39b280fc1bd7e57d7af86aae0e1a02291bfbc1836f05e9fd8d0ea11182344106d0aa"
        "157d4c60e5717cf93ef99bb5be8a28ee05c6fcb1fe2a87197d116071b02d29dcd24120"
        "71510b0755bb97b2e4f45a29e9c459925901c63bbd76a85ad217a6925a70e36ef81fc6"
        "692f5ec6361e2c3b14a61106584ba0149a3742420b91d11f3dee1b11f234b301438e5b"
        "12debae54e077110cad7d63ecae3d0609f5c46322b5c9e4d506794309b0dc7636de0d2"
        "6023341b9320bd76ba405e172cb1da6a0f38fd40b0a8ab48562708c61eea45a9d84706"
        "85d359fc6d17a1c9f7da2b5978d0756ea55c80adf2d23592cb21240d7c675a0ca6e72c"
        "1f1e7b227bb7094c0cb5e4d9306fec0ca001326091e2d8b7ede33d9337c2365712dbd7"
        "0074c660a7fafa5c95ea9ed84c44cfc0369de7e9800a23125d286445aaf2b3e5873526"
        "edfa22c802964976355856161d0b699cdffddb4dcb063a04b08b664de3a541d76d409d"
        "836fdb150d2d5b291099964c1f1003e17920723d40f4811cb7bfe813ad6b84e1bea1cf"
        "2bec03ebf821d8d2556b78fd8da7a43503bc00ed6feeb19c7bcc380da26eae1c0b0dae"
        "5315f6e6178f6278220d13eff431c69c433948f5f009c908917c820eac34069ebc91c4"
        "e7a5a052421d0262acdd069563c689197d05422087f7d9239346c1fadc3e3070cf54e0"
        "2c733576c695391dd435a472dbc46e8367c2aefb633314ab0ba80c07e38789cfb8c1fc"
        "8f69112b3dcf4fa20211a23c5ee7026a09c33f3e693ef48f515faeaff174da4eac6af8"
        "d525e89e64df7d79d09e5c1db5c766dbd420dafe89c3eec24fda43c71d78493ff6192a"
        "7206e72eb0c4050aa3cf7fb095e0a0a2acf8ffada1cc7ea8cf2b50215b0336a7fcef25"
        "dacc3c904b0be0f501916ad51181633cdc05232a2a41d9f74c0f6d3bc41b5693e70052"
        "4c83c49109bf079fbb964757b36a86d8c0a8599c1223bbe73eebb1f555ab87b4380fd0"
        "7eb04bec83d5c74cb5fa11c5838f82fa04a016301c000cc097b7968e42828021ce63cc"
        "05fdac45cd21ee46f61e07750c928ba62ab42724f6cbdaa894b199aaac89e2162162ad"
        "9a0e7bb67c00c07048c3ce8e14075723f9bfa3181c0d99b8b7459338b12070683ad1d9"
        "7aa2a3c422f39deea2356ea624b093a258f4c9d8f5f9841879868f4dc1d7b15d669eaf"
        "364069bb39a2a429231a9327b9d57598466c943501712097676c34b53680917f6e9799"
        "29072ba0db2605d3437b22e0af74e6be1bc2c6f5d60cc9945f157eddbb57a4de9a9d82"
        "d955040d8d9d283da3d1878739ecff66e52867c8e9a17035a1d9ed464291e66a97ac07"
        "28f676e72dc673655f61cb89c9d05c8c75a0bae2640b7e0edfad9d2d27d834323226f4"
        "8b45dc3ce2c163ae42113d608d67714b55d11352084448e40d648cc12403b3eba82a5a"
        "7cba3d0a0824e5dccfd2812fcd64603fcb1d5aaecbbe4166fcc11ee0cc2d5eb93906c5"
        "c3e865088b802ff3277589b9f2d68f997f912caffb00040b1ee8b266f9c04f52275d76"
        "d673e72b0e4d21f26dba5bc78831ba1154e6820e3a76e2632e630235dfae1ffbb8b0db"
        "00822d164fb3f52b8dd632a481ce5896d70ae2fb9cd34adf75202f40239051d9584c38"
        "2d334debfe41eb3d3b86e460c43d244a596bf595d8a59c66de84c2be2c2005debda721"
        "9725bad89400343ea39ead2e8a9fe8f0df17c1cf182bbf3c05ae561ed7007f57ae1450"
        "6aefbf8a0fc59e823529c5eace4c77492742cb650c3e835133b0c6ae1e05f1a485aaf7"
        "1176a9fc0c3d73c8928cbc15ab138ef4e120fda005852256599cb6acd8fd51d4c75b41"
        "719c1ce8c1c022e97d17b04843927f7a4d4e21ce493931a168a1185b7a2e57de7a6e24"
        "3847d6f425322cfab0c6649ba642bda0696ef6e60a0e0646b0393112e4d38f3d3402ba"
        "a702b7b8740877c3d9eca585f8bb1b963322c967ef1e175606b538b413f275a500b7ac"
        "9205ef7dfc8a655fb677e009489d2131529c8b03ed1c459b921f3eb41a8b80a25ceba6"
        "1362b67e106c86d41a913decb3ce324846e6fdcc503b2d5a13b983074dea4325e39f6f"
        "48bd6eb7027f9868dd9df5a11d0b7af9383da529d3a152bfd21f2c1c50cc7ff7b45250"
        "6f665336729df6c477af4b69e7c7c23020aef42eebfb0eefa0311c386f25b2a4e49e4f"
        "5c7398f809129048f8b70d536a23eb93eaebf2c9a06d18d94d6e862db78175def2f2cd"
        "c4eee491a162d3a69cad3f5a7075305d557427c5fd2de086477fbf84c57fbd6dd7ea31"
        "bedff78129ba7a2c5258acb075143ffd481886c257a62cade3c73644f11155b4323dc4"
        "307e49723b2f3a129f2c48d5462e58433f54465a843266f1bb11bfde34d9c37a059753"
        "d2265ff9374d5428d28e62079d5cf7e9e40e677ab26a63bcb7a33ed87b8ea9371522a6"
        "0734a27b93df294e0a3a015dec7d106b71b50a5b88e064101351dec5da782f13be28a3"
        "5c7f48f0e0db8dafc16e841e614cd795434bef5f06cd860f90a0a627326d36ad87384d"
        "db530b7442e7cdc362bf6f344bcc8073f1b9503469df23ff391b38c3da09f80cf96ff1"
        "ac589204d19a164cd0b153efc73f5cbe9cee58ae7f1ebfd7f459a77eaaadc542b34891"
        "29a6ef68d00662284d9aca17a0a5bdda5ddd2cb1e8b4a78c83fc0739e759e36f2ef6dc"
        "59984ccadbed679a49fa15d30287f716f481cc12c1db3c9177738d57007535be38ff19"
        "7b29890f260ac9e051e34787304f113f419eb0e20638a78915df1b8351ac73428de70c"
        "6f86cbe11ab82a2e613447d13f564c963ed8b8088d9ae0714feb3c63a6cd81ea824b8b"
        "1931a1750ee13090a6106253e22670b28e32adb09c8beec4048f97a36e32c02123f0bc"
        "1367e936d36c9bde39702ad7d6cd202b3890f0e71431b48fbaaccccabe1da76d5791f5"
        "0852d088aae30e4821fe63c7406fc6931be29205ad3e035a2dc4823912c06e5c011acc"
        "253904c5d5535edaf78eb59117114e2f96e41e3c29dc5f84f0d232615316850ea1a44e"
        "64a4b011a4b2ef9a41bd34d36c252fc342996ea0af8b5cb5a5af31fbf974f6d1cdd32a"
        "c6a7abdb226d9f26acde6f90e7b76001bbf46748656cfa1c2ec3b8fa2b8f097152c863"
        "c5067d670bd8e85a0a82247b32890a684fd14bb73b48b1453f5995c52afcdd6d9c9776"
        "82604fce344718436827e35e3609a4f39e15d50099121e6569f7dc23bf520d5afd9984"
        "ed1e71031507ea37b2245994b51629bb1784eef81ef9fd0c038571dc79cfcb7436cbc2"
        "254c268229255a578ea6ac35a2f89c4eb0ecd12d0515c18e089e43aeb672f7fb66a7a0"
        "ef659a73d452aa1130ce7cd267d53b64493f2040e583bcdc710dc68c56a957f610aea8"
        "dfa6ea0ab713e51218e6c32fe645147b3a686751eeddf1b054535718542b814dd50f88"
        "97d51d0f2c5d983725310849a16951e965e20dea19e28931ac04ab5bb327847c5e0509"
        "f938307a8771853e3d30559390f2748464d4ffa8c319304b0946610d8e311d289b48e2"
        "52d39165ad0664468376537defaf210ee04917cb3fa67c2913244aac1db4fb4d12214b"
        "fd660414baeeec78dbca659377c35baba2364694e655ae64d017f0ee18395f8987509f"
        "0bb530acb01d543438f4842de32cd69e415eca5116cc2acf01d5aa14043c0a68b770f7"
        "6d2b4ad715e4794704c0ce59ac2f7d7db47314229be63fe6ee1296b229fb93c4fa1dd3"
        "4c3b61952083f594bf1e66b071c6322b1a5cd3181af54b1c02f69532646eb73a451caa"
        "86bcf68ef53b1cc18423270f6e3b35890b53cd752ed7ee84804b1e85986e7ad4b01288"
        "e7f2926d9ccfe0b192811e5905f68baa231ae965ee8cd8ad2d1b22a3ce628c1d271cba"
        "9bc057c154968237632de885e0cb3fb63fd7c1db6efe5b42aa20900e8ed499de760145"
        "aed87dbc3741eb8b375a8c8d8e6c75f0c357cc1e7b8166222718e36463ca9e66aa0081"
        "53185544c5dc974836a63e20168f7403e70f868ec0f7f6993fd2f8557f55842fa6042b"
        "bf2ed76817b3a3299d1e37989af11698b9a8b90d17b0681c02a657fb2da126d8c6e95d"
        "2943b1e26920f4749cd511e9b82a7b334c6a0dcb19b27ec4517f702e361cda7ae1e597"
        "de9cb500d4f66dcb76ca35e50f22f104aa7fdf414cb11ad939560a425e7e7a44ba5578"
        "8b1150a6cf7a48a57dad4652898f0b30ae299c07ae22cc5324a8e24615f82719fd133f"
        "e961c78eacffc1a84512c439b7858335c5381d71c3a52d19823fdd097cb0efed0e6195"
        "32c4227fffecf54e6d0c41fc3552441fca8f0513547c740594e2e0103550224ad2c51c"
        "2d1012bca7ef7b9c1ed4ab5239b08175092109f33e8a67450d4cd2caec5389be96c0a6"
        "ab5d7497211a80b47d21722ce8fa173ff0e9599b26b9ed1383b16ef517daf3ead85ec1"
        "796011218162014db6784132f5e680a4b0f287fef99b96e6f3677284970cda3866a2f6"
        "64b5301cf6d5a6485f8fe2010fb27adf329bb936684f7756470a20769d003d39a9054d"
        "16afae2fe64a904f49c0671368a417d82c2a2737094f329cda453d9e092d61e910789a"
        "7beffb5fcce4da127d420fe0c9ea07702b28cc718d7ec2fc9a68af3f4c06aa99e794e7"
        "58fc70c61cb9df04e80a58421d2e5f0917e407b8ee91a95a2daa2749c9494c1d40fdec"
        "9693689d722c263902f03a53fd650d0affe3d012508b773ea5268b357de59c2684b996"
        "761e854e1818dc01414e357862914a7bb72380cc17c7c731259c6b26481b96ff3ad2bd"
        "d6c4ceb06b79c40799545e45b01835379c0dbccff6062761958fa61f44b7fd98fc660f"
        "b5d9712890122b681aba64347f6830c0ad6d4f22a2f13f9363ecc94068478d71d2d7d6"
        "877cd5c6fdde3d73463c3b1de1cfe451b3d8d79adbafe3765561ebe6c751326771b88c"
        "ac434d711259548825a1503e038efe3a39af01b9188d680752827733f2c6d679142dc7"
        "98dc11efb021ea178f909e0172686f12a7ecffad24ca6f7878389d06a40cbd1081e016"
        "8adb27193e685afa9773c45ceb7871aa7d9b4e99ffd3e842fc11e639f1a5c77c293f30"
        "17d3ea26e0278f4dc28dbae881b98374c8b5e5e018f3b8ff0ada9857e50cd434d89ae9"
        "9ee82db4b619727fa83afe16869267f5fab17b6486cf196c9f97c60f35960b37bff7e1"
        "664505e70aed7eb7ad09e177bfa7cb53895129a0a6fe22f13b08256c7c1e022f4f1271"
        "1bfdb942be8653d9ae801220ed03776b20492aa285273b1d3c746b9546ac65295dde19"
        "23727677bafe58585373ca00d25dfb827d185434cc7034d721a4151474ecdbdf7864f3"
        "b2646a1c07f8ff6c05fab565b5fb3b242102f8bf641b9c951fcdb2b9cb012a74e36ff8"
        "fd4629c4047aaca2d8814e8cc1336b3cd5a448907654348b099f7dd6df855926e206a9"
        "c175117d8539e91af0042cee6c43dde2ae116ea00f7f63fff8854450f9409977cfbdbe"
        "a2f42c40d8e15f04aee5962614a526a43b70926e8971d9f6e9bdd06f52e6b8c7816ae5"
        "349098b20fc9aef6f1d8c8c7ae808253938d1585e31ecd8c955ccd37b0a74e9b2aca42"
        "cf0fd0022ba57eec834efbdc74da20039efd5859eaaabae9df613a4cc327668a270fba"
        "14cdab0832385e56ada294baa062237002cf0eda57c792a81f58b5bad9de232236f46b"
        "17e261c90b78317cc34afdc3a522d7c8d91d35f13b431fdfcbd9fe3de87cdf42268453"
        "2b2b03573053f044604638570c1ca435e46b41d9e057cc1f0f4d73f8edd86ed6c51977"
        "b21f64f6fbc5a4438d044946b5a2e082886afe043711e887811617feb0eb3cad046ddb"
        "7425b38c0e0cb0460226cc84a1986edd13d930c793601f6c2c8bb36be6c01472f9e9aa"
        "6c8eccdaaed5359f99dcff3b599eee2ac02acc9fe931a40174ec94c3338a081fc6207d"
        "f84dacc010f5f80486c5aac00c76d9d3b17392a951289f1d4b166a614abe4a246490ef"
        "0fbf21516a4fa331c41efa20277e0da17c7675fa4fc76aec7c20d53824bd851f8ba6e0"
        "ffd1edfb5ccf2f5502d0f9a4d49aed30fe47c04bd549cdcba7eb2f4371de21baf85102"
        "1e04050be1f225a2150751722f925ef396ca2b9df565d5a3f0614a8f6e1de31c47acdd"
        "26539768beadd30fe5195d1fb7962201ccd79d578bbfd12d6c62e000620e9be5376668"
        "768aa1e12cb2ccb8adbb5bf5a54a62283acfad56fc4e0cf53acde8c3eb30d8df427254"
        "ffa7b017f4bddb5b82b851cd687e10b9c70e5e0079e6a0c91b5019fd135a1d18156503"
        "dfaf6ba2f24f6e2f860a426b6088227e7bbf057a71529713a3001b2c4639d4045818c2"
        "76dc7761b3365367155a837099dbfc18161243f40e2e74e4df1c3cffff85a79924dde2"
        "5fb197b75658336907f2ebbcd5254783e713c6ea68911ae2e5d30417d7cabb9fee9d25"
        "f9b8345dd43f62e7ae12c46869e318da686c01058a4eb9332166b6daa412daa493533b"
        "c51f5f3a71f9ec58368c9b3e58bbd88e95071c6bfe493f45cdb5bfaf0af82112365da6"
        "35e43d79591e31941e5500ad97c5c826b4bd942f7f53386121eac8d9043236576eb317"
        "41c322004616de2153789043029769113e3abfd239dec78064af886c6ba59b3998a1b2"
        "b5ef1c78a789ab951ef06d795eb8f826790123449ab27f16dc7357b3c365e4a516b43f"
        "ea389bb7cd2f33efc2fb75d997e91f53f99730fc02340e4a2cd21dbb6e67983b04bc28"
        "71d89954b391135a09883b52d42006d9a944df0017c8f34b8593d4ff00695a43c2a060"
        "bd811ccfc8f842b0e63a18abef949c6cb0c2848b78b92d44762b443812a63342993d98"
        "12b9bf459d10de15fc6d42e7d8f035ed9c19a9c72b2e2dfbc1e848114963b93a3f779b"
        "565b356c2465a1dd73aa891bab759bda9858592685855e8bfb2d15801ae6ecc4e8a639"
        "f1411154af0400a2ee468884576f69a2042a302d31230f6464976fc9b396c2c1077f56"
        "272a14435918119931bb7982fc1ca1111c46bdd7ad01d667459571e3440e882a871059"
        "99d8d747c921b1ceec572aebffd1fc0b90041d5f4314171921da7cd9e22ebf2dadd61d"
        "d707f05f57d03a15e1e5884d204f09c2ab9add2f30ebeeedb740d5758503361d912cca"
        "ddc049121ff30e27d235b2fb5a727fa0939c2d6f175b7a2ebcb8c14c60fd43f437faab"
        "d139dd8c69f5cb830438a019edb8d651322f620c4bb0687fe225aab0f10748e7a339aa"
        "69e81e882504a575eafad8218f96141b1dbd93afd92476d2522a4fcd62363b4e641a4d"
        "cc55f11d5838173c4f2735ec17807a77d70f112f42403297a24b933f6353dab08b7b9d"
        "01dac5b24db4369eccec08991bd66f510f143a0ded25946f387ff4d4c620a2c9edacbd"
        "89641c2085496e2b54b5292216b98041a0bd18559330f43fbb4650c77b56902f39dcfb"
        "cbd195343d68ab8ec12d12434f5e4669814d015a8667ddb20e24a8d3ab134ad7c702cd"
        "915aef2ddff58c7cd206640aa55fd90979e52fdef2aa1de0a142d89f2af2bca0e228f6"
        "3ee91a5c9173d4baf0f5e6d83c171376114248bed5f78dbfa3bcfed6021010caacd592"
        "51c39b36aac260a5ba05f29ce9a1d5f301a70ffb432dff1a017e271615e494d95e50b3"
        "3fcd8fdc6e8e02e204c6610678f07a30ccacf35a81c8ead1a968df89e0585aab2042bd"
        "69cd283a28f548e49c2e441a95187b535cb9a297a04b2eb8de0b9e16a6b8597fb9764a"
        "0c3e5fc709d06d2d3cbdce90190c126db217f94f57fafabb4e39f6ade0de1f0531bb58"
        "7024a06d7a0df48f010460e400206214dbe5b465f2f6dc056c8e60620a391621d335ab"
        "5eea67bb6ef746ba370ec4bc53e30b8cb74d229a2440233b68b614bb8e682b5d570557"
        "19de186fc975b5d632251189bda99bbb24c4116ae31c5b065c522c88196d90a9c2f584"
        "8597774499c6aa9bf6d2a6a7cde8a5439aa6bd442102d2f94958c5c602cbd5d8f36d62"
        "09fea5b5a0c4188841a85dc8c8a794c2351f72ab610d4d6e5206336b34ad728b2a5845"
        "8628c605f397440d08b1a24d104404778f1ccddd5d57599820aa18f9f2bb697ff70dff"
        "63a0c5638bbe11105b57a917065e11d1228e4ddf947ece3931daee52c72d8b81acd76f"
        "eb70becc83cd5fdd2b45c001e8b22d9d8f15501c68f5b1a852d69246c026218ab3e48a"
        "4e71527fb40443517aaf66519e832bc7010a4e0f41185b01acf903f147910cbf97bb1b"
        "d5ce1486c1f0c4877996765697b3576a426dcfdb10603fcaf5aad1f647d006f5f9ee0d"
        "9175b554c483bbfdd638aedb4f02acce9b76ae3fbd6e751b61179f273788bd33b4c8f9"
        "a134aedbb9871df62b224c1617340eec05ba9193de923c11b3db1ae811cb76ca853280"
        "7b4c0b8760db123040db81b554afef2383cc98be5c9aa3121805fc4a0d9e2047197242"
        "744682e6f64fd9c35ad429429a4fc2c9b6c1d4fc9397003d066b6f47bc684b9e3b6c8d"
        "1ea0e3a22e37d4c60e85d43cfd487f46f2185f02bde2110455ea8273e912020f03398d"
        "a358d1984379450a75a49f46b71d59ea2c68dccc541d3eae6925455bf5599c32b5af6b"
        "f87098dc158e5615003e8f3dee157e2d1cc6f4fc067179045050532cae483d05fb113b"
        "3090ae85b9be508e40689398931f0e2e26847088031205397ddaf8b4db1da55b857ccb"
        "228f543a8656560b85206fb696c1678c93f28e65d85c7511835b6bb5999a4a705a5565"
        "1d6c0eed22832c3e27c2790041e094dd95aa7640115a3c465c199dec76a3307d09651e"
        "ea00e3adc73bc4e0b29c801425ef55d3c02fad9a7ca7f6bdd7e7231d3d5be885f60518"
        "5deafdac27f5b7953cc71e23f76afe12549bffec40393f385521c1192f2d363762b079"
        "12bd1dfc0b471e6aaac4460420e3455bada37749625b3c5bb5b8882f403d0b0efe81d8"
        "60046110401cf8898d960164279a6872dc88931c0fbfc916381f6cb2c1362c8e337753"
        "d638ac0ec9f57035d8d64e7d65ba981e6e3eaa9464bd0e129ff84c0e8cea86db341f24"
        "395c97eb7207911130e559401f6675e25d810c20c8b45d3e6fc39d49d309fe3f00d4dc"
        "43650f73f0d0c48e9e4004faa667329d852ee6294c2d4266462de64ad7fcb3ed2f8501"
        "0ad4415056e4447060a3782f997f01df6763362f5c2b10f328d3b524a6dd59652199c6"
        "15af2f214a8742585b0ec557e0cd005bc123b67ff2134b58e9e4cd6d2ae8fa4075d632"
        "3e4dfce11299b5304e7ecce7c21736500795fe5315cb52c75b3e932060c1dac1dec104"
        "46205b124f3c3daf27eb66fbd4adaa82d92f7e37543f5d2798d11c5e335f933db113cb"
        "910991f1001abbad334a0189836a6a95005fa0c39acf802e69502d4e7718c98a05d38f"
        "889f88419aa6ed1e3647b1aa1a782f11f475c4de41ef939d77a2668dcdbaac397e73eb"
        "ec6f924b14075e345e662fa24da6e1e1e31084ddd7bb00f83808bb6ef2b4370a3dcbf7"
        "c09f0f40d36ea2a22e8f1b6d1cf223fb26dd6ec9cd418b90211f0dd33e910c7d22c8bd"
        "b1a475d77de8c041cd949fe5f9a0376e25062ffe2123f56bd42537ede48009fb808a7e"
        "b64b2aa3cf36d9576f589ab391b2f7c0df3dc4b67e846ae13217755db3e7692709500e"
        "9a4eefdd7f47e794774e2c0a51333d35c4fdf6cea42370e6a5840f39bfa228d6407446"
        "fe35a9ef53588b4e85925e3de40c51e1fd8472b78b9d5df07d481a11eae4b25e6b6400"
        "03bb9f2883cb13cf074a32ae686bb40c4e625e554d20ae1cf23977d75cf56709073f19"
        "289305cd2c831e7ccfca42fe52a90095a4781ca999a4c7fd58ba8cc7fcde1cd80f7083"
        "72fca6009cf84bfb1d88e27c6f298541140a8f4815fa0f06ffe8d4952592543545d638"
        "f312ff341198d8130fbee3955b73bc68d81caf00c3c71da988c045517a0ef6a94e3952"
        "d3262db33b2600a36953fbd1a90ae6d4496b21c7539fe3d76e7d14791349b0e895e536"
        "9eb102d3897949f1f323b69afc235ff104346e20ef8bd2fb9c23924187e1d4312ba2dd"
        "04a4174cd73d3372eee6c365e18752072ecc6e9e2f33801c6f9b342aee68b4cfbee921"
        "84894da7dcd2b37118da3de003c1a79b99215e1d77a461173aebe1dee374b09b556fea"
        "5491a526c388f5aa3d9b621bd9434c628b51e261084ebb42b6cb097b2c9721db208132"
        "ad499e8a5b956a3ab92bf6667e11a57e9f1a2dfa09d9fd9deed9b692431c28787bdf8e"
        "e381f603a93eaa55d32d99ffe0ae0c32717bd2308fa86b4986915ba7787c2b1ba270e9"
        "32322b4c81fccd36707ab420dc05c255987810625ef13af559c7590144a84fa8a846d3"
        "817d5d3281c527da257fc956eeb929d0d714964dbc35990419618d41fec40ed57bd8d7"
        "5a05",
        ToHex(captured_data));
  }
  EXPECT_EQ("", orchard::VerifyZCashTransactionForTesting(captured_data, {}));
}

TEST_F(ZCashWalletServiceUnitTest, ShieldSync) {
  // Ironwood is pinned off here: with it on, StartShieldSync first rewinds the
  // sync state and completes asynchronously, which
  // StartShieldSync_IronwoodMigration_RewindsWhenNeeded covers instead.
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "true"},
       {"zcash_ironwood_enabled", "false"}});

  keyring_service()->Reset();
  keyring_service()->RestoreWallet(kGateJuniorMnemonic, kTestWalletPassword,
                                   false, base::DoNothing());
  GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);

  keyring_service()->SetZCashAccountBirthday(
      account_id(), mojom::ZCashAccountShieldBirthday::New(100u, "hash"));

  auto account_1 =
      GetAccountUtils().EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  auto account_id_1 = account_1->account_id.Clone();

  {
    base::test::TestFuture<bool, const std::optional<std::string>&> future;
    zcash_wallet_service_->IsSyncInProgress(
        account_id(),
        future.GetCallback<bool, const std::optional<std::string>&>());
    EXPECT_FALSE(future.Get<0>());
    EXPECT_EQ(std::nullopt, future.Get<1>());
  }

  {
    base::MockCallback<ZCashWalletService::StartShieldSyncCallback> callback;
    zcash_wallet_service_->StartShieldSync(account_id(), 0, callback.Get());
  }

  {
    base::test::TestFuture<bool, const std::optional<std::string>&> future;
    zcash_wallet_service_->IsSyncInProgress(
        account_id(),
        future.GetCallback<bool, const std::optional<std::string>&>());
    EXPECT_TRUE(future.Get<0>());
    EXPECT_EQ(std::nullopt, future.Get<1>());
  }

  {
    base::MockCallback<ZCashWalletService::StopShieldSyncCallback> callback;
    zcash_wallet_service_->StopShieldSync(account_id(), callback.Get());
  }

  {
    base::test::TestFuture<bool, const std::optional<std::string>&> future;
    zcash_wallet_service_->IsSyncInProgress(
        account_id(),
        future.GetCallback<bool, const std::optional<std::string>&>());
    EXPECT_FALSE(future.Get<0>());
    EXPECT_EQ(std::nullopt, future.Get<1>());
  }
}

TEST_F(ZCashWalletServiceUnitTest, ShieldSync_FeatureDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"}});

  {
    base::test::TestFuture<bool, const std::optional<std::string>&> future;
    zcash_wallet_service_->IsSyncInProgress(
        account_id(),
        future.GetCallback<bool, const std::optional<std::string>&>());
    EXPECT_FALSE(future.Get<0>());
    EXPECT_NE(std::nullopt, future.Get<1>());
  }

  {
    base::MockCallback<ZCashWalletService::StopShieldSyncCallback> callback;
    EXPECT_CALL(callback, Run(testing::Ne(std::nullopt)));
    zcash_wallet_service_->StopShieldSync(account_id(), callback.Get());
  }

  {
    base::MockCallback<ZCashWalletService::StopShieldSyncCallback> callback;
    EXPECT_CALL(callback, Run(testing::Ne(std::nullopt)));
    zcash_wallet_service_->StartShieldSync(account_id(), 0, callback.Get());
  }
}

#endif

TEST_F(ZCashWalletServiceUnitTest,
       OnCompleteTransactionTaskDone_InvalidTransaction) {
  // Create an invalid transaction where inputs != outputs + fee
  ZCashTransaction invalid_tx;
  invalid_tx.init_v5_part();
  invalid_tx.set_fee(5000u);

  // Add transparent input
  auto& input = invalid_tx.transparent_part().inputs.emplace_back();
  input.utxo_value = 10000u;

  // Add transparent output that makes the transaction invalid
  // 10000 (input) != 6000 (output) + 5000 (fee) = 11000
  auto& output = invalid_tx.transparent_part().outputs.emplace_back();
  output.amount = 6000u;

  // Create a task and add it to the complete_transaction_tasks_ set
  auto [task_it, inserted] =
      zcash_wallet_service_->complete_transaction_tasks_v5_.insert(
          std::make_unique<ZCashCompleteTransactionTaskV5>(
              zcash_wallet_service_->CreatePassKeyForTesting(),
              *zcash_wallet_service_,
              zcash_wallet_service_->CreateActionContext(account_id()),
              *keyring_service(), invalid_tx));
  ASSERT_TRUE(inserted);
  auto* task_ptr = task_it->get();

  // Create a dummy callback
  base::MockCallback<ZCashWalletService::SignAndPostTransactionCallback>
      callback;

  // Create a dummy result
  base::expected<ZCashTransaction, std::string> result =
      base::ok(ZCashTransaction());

  // EXPECT_DEATH should trigger because ValidateAmounts will fail
  // and the CHECK will abort
  EXPECT_DEATH_IF_SUPPORTED(
      zcash_wallet_service_->OnCompleteTransactionTaskV5Done(
          task_ptr, account_id(), invalid_tx, callback.Get(), result),
      "");
}

TEST_F(ZCashWalletServiceUnitTest,
       OnCompleteTransactionTaskDone_InvalidResultTransaction) {
  ZCashTransaction valid_tx;
  valid_tx.init_v5_part();
  {
    valid_tx.set_fee(5000u);
    auto& input = valid_tx.transparent_part().inputs.emplace_back();
    input.utxo_value = 10000u;
    auto& output = valid_tx.transparent_part().outputs.emplace_back();
    output.amount = 5000u;
  }
  EXPECT_TRUE(valid_tx.ValidateAmounts());

  // Create a task and add it to the complete_transaction_tasks_ set
  auto [task_it, inserted] =
      zcash_wallet_service_->complete_transaction_tasks_v5_.insert(
          std::make_unique<ZCashCompleteTransactionTaskV5>(
              zcash_wallet_service_->CreatePassKeyForTesting(),
              *zcash_wallet_service_,
              zcash_wallet_service_->CreateActionContext(account_id()),
              *keyring_service(), valid_tx));
  ASSERT_TRUE(inserted);
  auto* task_ptr = task_it->get();

  // Create a dummy callback
  base::MockCallback<ZCashWalletService::SignAndPostTransactionCallback>
      callback;

  ZCashTransaction result_invalid_tx = valid_tx;
  result_invalid_tx.set_fee(1000u);
  EXPECT_FALSE(result_invalid_tx.ValidateAmounts());

  base::expected<ZCashTransaction, std::string> result =
      base::ok(result_invalid_tx);

  // EXPECT_DEATH should trigger because ValidateAmounts will fail for the
  // result_invalid_tx and the CHECK will abort
  EXPECT_DEATH_IF_SUPPORTED(
      zcash_wallet_service_->OnCompleteTransactionTaskV5Done(
          task_ptr, account_id(), result_invalid_tx, callback.Get(), result),
      "");
}

}  // namespace brave_wallet
