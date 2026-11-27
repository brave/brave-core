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
TEST_F(ZCashWalletServiceUnitTest, SignAndPostTransaction) {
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

  zcash_transaction.set_fee(2000u);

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
  EXPECT_EQ(sign_future.Get<0>(),
            "3bc513afc84befb9774f667eb4e63266a7229ab1fdb43476dd7c3a33d16b3101");
  EXPECT_EQ(sign_future.Get<2>(), "");
  ZCashTransaction signed_tx = sign_future.Get<1>();

  EXPECT_EQ(ToHex(signed_tx.transparent_part().inputs[0].script_sig),
            "0x47304402202fc68ead746e8e93bb661ac79e71e1d3d84fd0f2aac76a8cb"
            "4fa831a847787ff022028efe32152f282d7167c40d62b07aedad73a66c7"
            "a3548413f289e2aef3da96b30121028754aaa5d9198198ecf5fd1849cbf"
            "38a92ed707e2f181bd354c73a4a87854c67");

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
TEST_F(ZCashWalletServiceUnitTest, MAYBE_ShieldFunds) {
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
  EXPECT_EQ("",
            orchard::VerifyZCashTransactionForTesting(captured_data, prevouts));
}

// https://3xpl.com/zcash/transaction/b398228422beaf93113769d69005ce682cf9825baef999a87bbbb695e23a1400
TEST_F(ZCashWalletServiceUnitTest, MAYBE_ShieldAllFunds) {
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
  EXPECT_EQ("",
            orchard::VerifyZCashTransactionForTesting(captured_data, prevouts));
}

// https://3xpl.com/zcash/transaction/aeedf7db7e1e50b44cb73a658e57751a4142d7ec1c402fda2eb038e617de3987
TEST_F(ZCashWalletServiceUnitTest, MAYBE_SendShieldedFunds) {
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
  EXPECT_EQ(sign_future.Get<0>(),
            "aeedf7db7e1e50b44cb73a658e57751a4142d7ec1c402fda2eb038e617de3987");
  EXPECT_EQ(sign_future.Get<2>(), "");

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

// https://3xpl.com/zcash/transaction/51c140f2a42f5d163c9fae8ed68cd54055260b63334af9b384f6872f8acd4712
TEST_F(ZCashWalletServiceUnitTest, MAYBE_OrchardToIronwood) {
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
  EXPECT_EQ(sign_future.Get<0>(),
            "12a11ef57becd81aaa89ae34fd0bd1ce48e518a415823040eedb28d2c269bc93");
  EXPECT_EQ(sign_future.Get<2>(), "");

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
  EXPECT_EQ("", orchard::VerifyZCashTransactionForTesting(captured_data, {}));
}

// https://3xpl.com/zcash/transaction/2295048f00c2264cc068b85a6695c4b89cdd06f1e686c69c990cecaf74db0937
TEST_F(ZCashWalletServiceUnitTest, MAYBE_UnshieldFunds) {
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
  EXPECT_EQ("", orchard::VerifyZCashTransactionForTesting(captured_data, {}));
}
// https://3xpl.com/zcash/transaction/ef274e8345c128c7cdaf58353c72ca2edde51facbb26880d43f187787789d2ec
TEST_F(ZCashWalletServiceUnitTest, MAYBE_IronwoodUnshieldFunds) {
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
