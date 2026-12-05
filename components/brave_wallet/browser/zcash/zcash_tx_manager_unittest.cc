/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/zcash/zcash_tx_manager.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/containers/to_vector.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/internal/orchard_sync_state.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/network_manager.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/tx_service.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_rpc.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_wallet_service.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "components/grit/brave_components_strings.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/origin.h"

namespace brave_wallet {

namespace {

// Mainnet unified address and the transparent receiver it wraps.
// https://github.com/zcash/librustzcash/blob/zcash_address-0.3.1/components/zcash_address/src/kind/unified/address/test_vectors.rs#L472
constexpr char kUnifiedAddress[] =
    "u1n9znrl4zyuvds24rcapzglzapqdlax4r8rgkvek0y0xlzfjfvn7zexelrafkchea24w0"
    "30cr9jqsel7t8lvveaq7m7w4z0khmrlzc6748w9ldlccy02scd5xngtcv2yy4ctnyu9zn5m";
// P2PKH receiver of kUnifiedAddress.
constexpr char kTransparentAddress[] = "t1T7xnqdGvZnrWmJTNuDynUtaaxKhypPtEo";

constexpr char kFakeChainHeightError[] = "Test chain height unavailable";

std::string InvalidUnifiedAddressError() {
  return l10n_util::GetStringUTF8(
      IDS_BRAVE_WALLET_ZCASH_INVALID_UNIFIED_ADDRESS);
}

class FailingChainHeightRpc : public ZCashRpc {
 public:
  FailingChainHeightRpc() : ZCashRpc(nullptr, nullptr) {}

  void GetLatestBlock(const std::string& chain_id,
                      GetLatestBlockCallback callback) override {
    EXPECT_EQ(chain_id, mojom::kZCashTestnet);
    std::move(callback).Run(
        base::unexpected(std::string(kFakeChainHeightError)));
  }
};

class ZCashRecipientTestBase : public testing::Test {
 protected:
  void SetUpWallet(mojom::KeyringId keyring_id,
                   std::unique_ptr<ZCashRpc> rpc = nullptr) {
    RegisterProfilePrefs(prefs_.registry());
    RegisterProfilePrefsForMigration(prefs_.registry());
    RegisterLocalStatePrefs(local_state_.registry());
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());

    network_manager_ = std::make_unique<NetworkManager>(&prefs_);
    json_rpc_service_ = std::make_unique<JsonRpcService>(
        url_loader_factory_.GetSafeWeakWrapper(), network_manager_.get(),
        &prefs_, &local_state_);
    keyring_service_ = std::make_unique<KeyringService>(json_rpc_service_.get(),
                                                        &prefs_, &local_state_);

    AccountUtils account_utils(keyring_service_.get());
    account_utils.CreateWallet(kMnemonicDivideCruise, kTestWalletPassword);
    auto account = account_utils.EnsureAccount(keyring_id, 0);
    ASSERT_TRUE(account);
    account_id_ = account->account_id.Clone();

    if (!rpc) {
      rpc = std::make_unique<ZCashRpc>(
          network_manager_.get(), url_loader_factory_.GetSafeWeakWrapper());
    }
    zcash_wallet_service_ =
        std::make_unique<ZCashWalletService>(*keyring_service_, std::move(rpc));
    zcash_wallet_service_->SetupSyncState(
        OrchardSyncState::CreateSyncStateSequence(),
        OrchardSyncState::CreateSyncState(temp_dir_.GetPath()));
    tx_service_ = std::make_unique<TxService>(
        json_rpc_service_.get(), nullptr, zcash_wallet_service_.get(), nullptr,
        nullptr, *keyring_service_, &prefs_,
        CreateTxStorageForTest(temp_dir_.GetPath()),
        base::BindRepeating([](const url::Origin&, const mojom::AccountIdPtr&) {
          return true;
        }));
  }

  base::test::ScopedFeatureList feature_list_;
  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir temp_dir_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;
  network::TestURLLoaderFactory url_loader_factory_;
  std::unique_ptr<NetworkManager> network_manager_;
  std::unique_ptr<JsonRpcService> json_rpc_service_;
  std::unique_ptr<KeyringService> keyring_service_;
  mojom::AccountIdPtr account_id_;
  std::unique_ptr<ZCashWalletService> zcash_wallet_service_;
  std::unique_ptr<TxService> tx_service_;
};

class TxServiceZCashUnitTest : public ZCashRecipientTestBase {
 public:
  void SetUp() override {
    feature_list_.InitAndEnableFeature(features::kBraveWalletZCashFeature);
    SetUpWallet(mojom::KeyringId::kZCashMainnet);
  }

 protected:
  void ExpectRejectedRecipient(std::string_view address,
                               std::string_view expected_error = {}) {
    SCOPED_TRACE(address);
    const auto requests_before = url_loader_factory_.total_requests();
    base::test::TestFuture<bool, const std::string&, const std::string&> result;
    tx_service_->AddUnapprovedZCashTransaction(
        mojom::NewZCashTransactionParams::New(
            mojom::kZCashMainnet, account_id_.Clone(), std::string(address),
            1000u, /*sending_max_amount=*/false, /*memo=*/std::nullopt,
            mojom::ZCashTokenType::kTransparent, /*swap_info=*/nullptr),
        result.GetCallback());

    const auto& [success, tx_meta_id, error] = result.Get();
    EXPECT_FALSE(success);
    EXPECT_TRUE(tx_meta_id.empty());
    EXPECT_EQ(error, expected_error);

    base::test::TestFuture<std::vector<mojom::TransactionInfoPtr>> transactions;
    tx_service_->GetAllTransactionInfo(
        mojom::CoinType::ZEC, /*chain_id=*/std::nullopt, /*from=*/nullptr,
        transactions.GetCallback());
    EXPECT_TRUE(transactions.Get().empty());
    EXPECT_EQ(url_loader_factory_.total_requests(), requests_before);
  }
};

TEST_F(TxServiceZCashUnitTest, RejectMalformedTransparentRecipient) {
  ExpectRejectedRecipient("");

  std::string bad_checksum = kTransparentAddress;
  bad_checksum.back() = 'R';
  ExpectRejectedRecipient(bad_checksum);
}

TEST_F(TxServiceZCashUnitTest, RejectMalformedUnifiedRecipient) {
  ExpectRejectedRecipient("u1xx", InvalidUnifiedAddressError());
  ExpectRejectedRecipient("U1XX", InvalidUnifiedAddressError());

  std::string bad_checksum = kUnifiedAddress;
  bad_checksum.back() = 'q';
  ExpectRejectedRecipient(bad_checksum, InvalidUnifiedAddressError());

  std::string mixed_case = base::ToUpperASCII(kUnifiedAddress);
  mixed_case.front() = 'u';
  ExpectRejectedRecipient(mixed_case, InvalidUnifiedAddressError());
}

TEST_F(TxServiceZCashUnitTest, RejectUnifiedRecipientOnWrongNetwork) {
  const auto receivers =
      ParseZCashUnifiedAddress(kUnifiedAddress, /*is_testnet=*/false);
  ASSERT_TRUE(receivers.has_value());
  const auto testnet_address =
      GetMergedUnifiedAddress(*receivers, /*is_testnet=*/true);
  ASSERT_TRUE(testnet_address);
  ExpectRejectedRecipient(
      *testnet_address,
      l10n_util::GetStringUTF8(
          IDS_BRAVE_WALLET_ZCASH_INVALID_ADDRESS_NETWORK_MISMATCH));
}

TEST_F(TxServiceZCashUnitTest, RejectInvalidOrchardReceiver) {
  const auto address =
      GetOrchardUnifiedAddress(OrchardAddrRawPart{}, /*testnet=*/false);
  ASSERT_TRUE(address);
  ExpectRejectedRecipient(*address, InvalidUnifiedAddressError());
}

TEST_F(TxServiceZCashUnitTest, RejectUnifiedRecipientWithoutOrchard) {
  // This address has P2PKH and Sapling receivers.
  constexpr char kAddress[] =
      "u1lmy8anuylj33arxh3sx7ysq54tuw7zehsv6pdeeaqlrhkjhm3uvl9egqxqfd7hcsp3ms"
      "zp6jxxx0gsw0ldp5wyu95r4mfzlueh8h5xhrjqgz7xtxp3hvw45dn4gfrz5j54ryg6reyf0";
  ExpectRejectedRecipient(
      kAddress,
      l10n_util::GetStringUTF8(
          IDS_BRAVE_WALLET_ZCASH_INVALID_UNIFIED_ADDRESS_MISSING_ORCHARD_PART));
}

TEST_F(TxServiceZCashUnitTest, RejectNonCanonicalUnifiedReceiverOrder) {
  auto receivers =
      ParseZCashUnifiedAddress(kUnifiedAddress, /*is_testnet=*/false);
  ASSERT_TRUE(receivers.has_value());
  ASSERT_GE(receivers->size(), 2u);

  const auto duplicate_address =
      GetMergedUnifiedAddress({receivers->back(), receivers->back()},
                              /*is_testnet=*/false);
  ASSERT_TRUE(duplicate_address);
  std::ranges::reverse(*receivers);
  const auto out_of_order_address =
      GetMergedUnifiedAddress(*receivers, /*is_testnet=*/false);
  ASSERT_TRUE(out_of_order_address);

  // A malformed address must be rejected before the restricted-address check.
  BlockchainRegistry::ScopedRestrictedAddressesForTesting scoped_restricted(
      {*duplicate_address, *out_of_order_address});
  ExpectRejectedRecipient(*duplicate_address, InvalidUnifiedAddressError());
  ExpectRejectedRecipient(*out_of_order_address, InvalidUnifiedAddressError());
}

TEST_F(TxServiceZCashUnitTest, RejectUnsupportedUnifiedReceiverType) {
  // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L24
  constexpr char kAddress[] =
      "u1ln90fvpdtyjapnsqpa2xjsarmhu3k2qvdr6uc6upurnuvzh382jzmfyw40yu8avd2lj7"
      "arvq57n0qmryy0flp7tm0fw05h366587mzzwwrls85da6l2sr7tuazmv5s02avxaxrl4j7"
      "pau0u9xyp470y9hkca5m9g4735208w6957p82lxajzq4l2pqkam86y6jfx8cd8ecw2e05q"
      "nh0qq95dr09sgz9hqmflzac7hsxj47yvjd69ej06ewdg97wsu2x9wg3ahfh6s4nvk65elw"
      "cu5wl092ta38028p4lc2d6l7ea63s6uh4ek0ry9lg50acxuw2sdv02jh90tzh783d59gne"
      "u8ue3wqefjmtndyquwq9kkxaedhtqh2yyjew93ua38vp8uchug0q7kg7qvp4l65t9yqaz2"
      "w2p";

  const auto tx_type = zcash_wallet_service_->GetTransactionType(
      account_id_, mojom::ZCashTokenType::kTransparent, kAddress);
  ASSERT_FALSE(tx_type.has_value());
  EXPECT_EQ(tx_type.error(), mojom::ZCashAddressError::kInvalidRecipientType);
  ExpectRejectedRecipient(
      kAddress,
      l10n_util::GetStringUTF8(IDS_BRAVE_WALLET_ZCASH_INVALID_RECIPIENT_TYPE));
}

// kUnifiedAddress re-encoded with one receiver change each.
TEST_F(TxServiceZCashUnitTest, RejectModifiedUnifiedRecipients) {
  // Orchard, P2PKH.
  constexpr char kOutOfOrder[] =
      "u1exk33dqecpf06urjymt2nlzpp3mcx4n3td9d4cczmpp5rystm9edk4dh22d6pn4fyued"
      "mtvap4m4h29ly8u75n2p7f4m972w0wjzexuyqpt0rpu23pk7kh5qtjepeluxlcqjv58j74"
      "5";
  // P2PKH, Sapling (42 bytes), Orchard.
  constexpr char kShortSapling[] =
      "u12zncxvj7q0wqszlqlgfg7jf2jxcujlm5pxqlxqgd7pv9ajz5d9jshyh7zgtgzqa0rduw"
      "9tzvejehddq2juw0jj7fka6llh932ycqjnavymug605w25xzeqfr52uj5qmq2ex9dad8wn"
      "ha4jzfuuj4ngg2khp5sp2s5a0qp055pj32ndg6zg2v520dptnakr6ljccruxnqgywqculd"
      "ap";
  // P2PKH, Orchard, unknown typecode 0xFFFA.
  constexpr char kUnknownTypecode[] =
      "u1vn09wllq9xkkzxc8kxpf0qufk65rgtzjqd6exmypjtemz0duk6hzj5jlv0x42ek9q6nx"
      "g4dvp3jdmca3gue4y25dxwr0lx8a2cczlnuuknvsfmk9a62ztcdkhmn6tz0xcsl87dedaa"
      "2esw443yg3kh9g0srma5p9srf909pnxd23n83ljf0mfkxyx0wmyps6pn94a";

  ExpectRejectedRecipient(kOutOfOrder, InvalidUnifiedAddressError());
  ExpectRejectedRecipient(kShortSapling, InvalidUnifiedAddressError());
  ExpectRejectedRecipient(
      kUnknownTypecode,
      l10n_util::GetStringUTF8(IDS_BRAVE_WALLET_ZCASH_INVALID_RECIPIENT_TYPE));
}

TEST_F(TxServiceZCashUnitTest, RestrictedTransparentRecipient) {
  BlockchainRegistry::ScopedRestrictedAddressesForTesting scoped_restricted(
      {base::ToLowerASCII(kTransparentAddress)});
  ExpectRejectedRecipient(kTransparentAddress, WalletInternalErrorMessage());
}

TEST_F(TxServiceZCashUnitTest, RestrictedUnifiedRecipientTransparentPart) {
  // The check also applies to the transparent receiver inside a Unified
  // Address.
  ASSERT_EQ(ExtractTransparentPart(kUnifiedAddress, /*is_testnet=*/false),
            kTransparentAddress);
  BlockchainRegistry::ScopedRestrictedAddressesForTesting scoped_restricted(
      {base::ToLowerASCII(kTransparentAddress)});
  ExpectRejectedRecipient(kUnifiedAddress, WalletInternalErrorMessage());
  ExpectRejectedRecipient(base::ToUpperASCII(kUnifiedAddress),
                          WalletInternalErrorMessage());
}

}  // namespace

class ZCashTxManagerUnitTest : public ZCashRecipientTestBase {
 public:
  void SetUp() override {
    feature_list_.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{features::kZCashShieldedTransactionsEnabled.name, "false"}});
    SetUpWallet(mojom::KeyringId::kZCashTestnet,
                std::make_unique<FailingChainHeightRpc>());
  }

 protected:
  void ExpectRecipientValidation(base::span<const uint8_t> sapling,
                                 bool expect_valid) {
    std::vector<uint8_t> orchard;
    ASSERT_TRUE(base::HexStringToBytes(
        "cecbe5e689a453a3fe10ccf7617e6c1fb382819d7fc9200a1f42092ac84a3037"
        "8f8c1fb90dff71a6d5042d",
        &orchard));
    const auto address = GetMergedUnifiedAddress(
        {{ZCashAddrType::kP2PKH, std::vector<uint8_t>(20)},
         {ZCashAddrType::kSapling, base::ToVector(sapling)},
         {ZCashAddrType::kOrchard, std::move(orchard)}},
        /*is_testnet=*/true);
    ASSERT_TRUE(address);
    SCOPED_TRACE(*address);

    auto* tx_manager = tx_service_->GetZCashTxManager();
    ASSERT_TRUE(tx_manager);
    base::test::TestFuture<bool, const std::string&, const std::string&> result;
    tx_manager->AddUnapprovedZCashTransaction(
        mojom::NewZCashTransactionParams::New(
            mojom::kZCashTestnet, account_id_.Clone(), *address, 1000u,
            /*sending_max_amount=*/false, /*memo=*/std::nullopt,
            mojom::ZCashTokenType::kTransparent, /*swap_info=*/nullptr),
        result.GetCallback());

    // The fake RPC's error proves valid recipients reached construction.
    // Invalid recipients fail before that point; neither path saves a tx.
    const auto& [success, tx_meta_id, error] = result.Get();
    EXPECT_FALSE(success);
    EXPECT_TRUE(tx_meta_id.empty());
    EXPECT_EQ(error, expect_valid ? kFakeChainHeightError : "");
    EXPECT_TRUE(
        tx_manager->GetAllTransactionInfo(std::nullopt, std::nullopt).empty());
  }
};

TEST_F(ZCashTxManagerUnitTest, SaplingReceiverValidation) {
  // https://github.com/zcash/zcash-test-vectors/blob/b9f09e30590647bc3d6f80d7aa5b810d6882edd8/test-vectors/json/unified_address.json#L6
  std::vector<uint8_t> sapling;
  ASSERT_TRUE(base::HexStringToBytes(
      "9f6e0bf90a18fc0b9b83ae9f23ad4358648638482b5def8975635b66fd8a7083"
      "35f9235a3186ec0f033f84",
      &sapling));

  ExpectRecipientValidation(sapling, /*expect_valid=*/true);
  ExpectRecipientValidation(base::span(sapling).first<42>(),
                            /*expect_valid=*/false);
  auto long_receiver = sapling;
  long_receiver.push_back(0);
  ExpectRecipientValidation(long_receiver, /*expect_valid=*/false);
}

}  // namespace brave_wallet
