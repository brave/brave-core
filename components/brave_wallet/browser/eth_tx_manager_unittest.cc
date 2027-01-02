/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/eth_tx_manager.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/files/scoped_temp_dir.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/test/values_test_util.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/brave_wallet_constants.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/eip1559_transaction.h"
#include "brave/components/brave_wallet/browser/eth_data_builder.h"
#include "brave/components/brave_wallet/browser/eth_data_parser.h"
#include "brave/components/brave_wallet/browser/eth_nonce_tracker.h"
#include "brave/components/brave_wallet/browser/eth_transaction.h"
#include "brave/components/brave_wallet/browser/eth_tx_meta.h"
#include "brave/components/brave_wallet/browser/eth_tx_state_manager.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/json_rpc_service_test_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/network_manager.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/tx_service.h"
#include "brave/components/brave_wallet/browser/tx_storage.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "components/grit/brave_components_strings.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "components/value_store/value_store_frontend.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/origin.h"

using base::test::ParseJson;
using base::test::ParseJsonDict;

namespace brave_wallet {

namespace {

void AddUnapprovedTransactionSuccessCallback(bool* callback_called,
                                             std::string* tx_meta_id,
                                             bool success,
                                             const std::string& id,
                                             const std::string& error_message) {
  EXPECT_TRUE(success);
  EXPECT_FALSE(id.empty());
  EXPECT_TRUE(error_message.empty());
  *callback_called = true;
  *tx_meta_id = id;
}

void AddUnapprovedTransactionFailureCallback(bool* callback_called,
                                             bool success,
                                             const std::string& id,
                                             const std::string& error_message) {
  EXPECT_FALSE(success);
  EXPECT_TRUE(id.empty());
  EXPECT_FALSE(error_message.empty());
  *callback_called = true;
}

void VerifyERC721TransferFromData(bool expected_success,
                                  mojom::TransactionType expected_type,
                                  bool success,
                                  const std::vector<uint8_t>& data) {
  ASSERT_EQ(expected_success, success);

  // Verify tx type.
  if (success) {
    auto tx_info = GetTransactionInfoFromData(mojom::kMainnetChainId, "", data);
    ASSERT_NE(tx_info, std::nullopt);
    EXPECT_EQ(expected_type, std::get<0>(*tx_info));
  }
}

}  // namespace

class TestTxServiceObserver : public brave_wallet::mojom::TxServiceObserver {
 public:
  TestTxServiceObserver(
      const std::string& expected_nonce,
      const std::string& expected_gas_price,
      const std::string& expected_gas_limit,
      const std::string& expected_max_priority_fee_per_gas = "",
      const std::string& expected_max_fee_per_gas = "",
      const std::vector<uint8_t>& expected_data = std::vector<uint8_t>(),
      mojom::TransactionStatus expected_status =
          mojom::TransactionStatus::Unapproved)
      : expected_nonce_(expected_nonce),
        expected_gas_price_(expected_gas_price),
        expected_gas_limit_(expected_gas_limit),
        expected_max_priority_fee_per_gas_(expected_max_priority_fee_per_gas),
        expected_max_fee_per_gas_(expected_max_fee_per_gas),
        expected_status_(expected_status),
        expected_data_(expected_data) {}

  void OnNewUnapprovedTx(mojom::TransactionInfoPtr tx) override {}

  void OnUnapprovedTxUpdated(mojom::TransactionInfoPtr tx) override {
    ASSERT_TRUE(tx->tx_data_union->is_eth_tx_data_1559());
    EXPECT_EQ(tx->tx_data_union->get_eth_tx_data_1559()->base_data->nonce,
              base::ToLowerASCII(expected_nonce_));
    EXPECT_EQ(tx->tx_data_union->get_eth_tx_data_1559()->base_data->gas_price,
              base::ToLowerASCII(expected_gas_price_));
    EXPECT_EQ(tx->tx_data_union->get_eth_tx_data_1559()->base_data->gas_limit,
              base::ToLowerASCII(expected_gas_limit_));
    EXPECT_EQ(
        tx->tx_data_union->get_eth_tx_data_1559()->max_priority_fee_per_gas,
        base::ToLowerASCII(expected_max_priority_fee_per_gas_));
    EXPECT_EQ(tx->tx_data_union->get_eth_tx_data_1559()->max_fee_per_gas,
              base::ToLowerASCII(expected_max_fee_per_gas_));
    EXPECT_EQ(tx->tx_data_union->get_eth_tx_data_1559()->base_data->data,
              expected_data_);
    tx_updated_ = true;
  }

  void OnTransactionStatusChanged(mojom::TransactionInfoPtr tx) override {
    tx_status_changed_ = true;
    statuses_.push_back(tx->tx_status);
    if (check_each_status_) {
      EXPECT_EQ(tx->tx_status, expected_status_);
    }
  }

  void OnTxServiceReset() override {}

  bool TxUpdated() { return tx_updated_; }
  bool TxStatusChanged() { return tx_status_changed_; }
  // For flows that notify more than one status; compare statuses() instead of
  // checking each notification against the single expected status.
  void DisableEachStatusCheck() { check_each_status_ = false; }
  const std::vector<mojom::TransactionStatus>& statuses() const {
    return statuses_;
  }
  void Reset() {
    tx_status_changed_ = false;
    tx_updated_ = false;
  }
  mojo::PendingRemote<brave_wallet::mojom::TxServiceObserver> GetReceiver() {
    return observer_receiver_.BindNewPipeAndPassRemote();
  }
  void SetExpectedNonce(const std::string& nonce) { expected_nonce_ = nonce; }

 private:
  std::string expected_nonce_;
  std::string expected_gas_price_;
  std::string expected_gas_limit_;
  std::string expected_max_priority_fee_per_gas_;
  std::string expected_max_fee_per_gas_;
  mojom::TransactionStatus expected_status_;
  bool tx_updated_ = false;
  bool tx_status_changed_ = false;
  bool check_each_status_ = true;
  std::vector<mojom::TransactionStatus> statuses_;
  std::vector<uint8_t> expected_data_;
  mojo::Receiver<brave_wallet::mojom::TxServiceObserver> observer_receiver_{
      this};
};

class EthTxManagerUnitTest : public testing::Test {
 public:
  EthTxManagerUnitTest()
      : task_environment_(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  void SetUp() override {
    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [&](const network::ResourceRequest& request) {
          url_loader_factory_.ClearResponses();
          std::string_view request_string = GetRpcRequestBody(request);
          base::DictValue request_value = ParseJsonDict(request_string);
          std::string* method = request_value.FindString("method");
          if (!method) {
            RejectUnexpectedRpcRequest(url_loader_factory_, request);
            return;
          }

          if (*method == "eth_estimateGas") {
            url_loader_factory_.AddResponse(
                request.url.spec(),
                "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":"
                "\"0x00000000000009604\"}");
          } else if (*method == "eth_gasPrice") {
            url_loader_factory_.AddResponse(
                request.url.spec(),
                "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":"
                "\"0x17fcf18321\"}");
          } else if (*method == "eth_getTransactionCount") {
            url_loader_factory_.AddResponse(
                request.url.spec(),
                "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":"
                "\"0x1\"}");
          } else if (*method == "eth_feeHistory") {
            url_loader_factory_.AddResponse(
                request.url.spec(),
                // baseFeePerGas's last value (pending block's baseFee) is
                // calculated in a way so that it would be 48gwei for max fee.
                // i.e. step back from 48gwei by subtracting 2gwei and then
                // dividing by 1.125.
                // Rewards are 1gwei, 2gwei, and 3gwei to match
                // GetMojomGasEstimation
                R"(
                {
                  "jsonrpc":"2.0",
                  "id":1,
                  "result": {
                    "baseFeePerGas": [
                      "0x24beaded75",
                      "0x80D839776"
                    ],
                    "gasUsedRatio": [
                      0.9054214892490816
                    ],
                    "oldestBlock": "0xd6b1b0",
                    "reward": [
                      [
                        "0x3B9ACA00",
                        "0x77359400",
                        "0xB2D05E00"
                      ]
                    ]
                  }
                })");
          } else {
            RejectUnexpectedRpcRequest(url_loader_factory_, request);
          }
        }));

    RegisterProfilePrefs(profile_prefs_.registry());
    RegisterLocalStatePrefs(local_state_.registry());
    RegisterProfilePrefsForMigration(profile_prefs_.registry());
    network_manager_ = std::make_unique<NetworkManager>(&profile_prefs_);
    json_rpc_service_ = std::make_unique<JsonRpcService>(
        url_loader_factory_.GetSafeWeakWrapper(), network_manager_.get(),
        &profile_prefs_, nullptr);
    keyring_service_ = std::make_unique<KeyringService>(
        json_rpc_service_.get(), &profile_prefs_, &local_state_);
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    auto tx_storage = CreateTxStorageForTest(temp_dir_.GetPath());
    tx_storage_ptr_ = tx_storage.get();
    tx_service_ = std::make_unique<TxService>(
        json_rpc_service_.get(), nullptr, nullptr, nullptr, nullptr,
        *keyring_service_, GetPrefs(), std::move(tx_storage),
        base::BindRepeating([](bool* granted, const url::Origin&,
                               const mojom::AccountIdPtr&) { return *granted; },
                            base::Unretained(&permission_granted_)));

    GetAccountUtils().CreateWallet(kMnemonicAbandonAbandon,
                                   kTestWalletPassword);

    ASSERT_TRUE(base::HexStringToBytes(
        "095ea7b3000000000000000000000000BFb30a082f650C2A15D0632f0e87bE4F8e6446"
        "0f0000000000000000000000000000000000000000000000003fffffffffffffff",
        &data_));
  }

  void TearDown() override { tx_storage_ptr_ = nullptr; }

  AccountUtils GetAccountUtils() {
    return AccountUtils(keyring_service_.get());
  }

  mojom::AccountIdPtr from() { return EthAccount(0); }

  mojom::AccountIdPtr EthAccount(size_t index) {
    return GetAccountUtils().EnsureEthAccount(index)->account_id->Clone();
  }

  url::Origin GetOrigin() const {
    return url::Origin::Create(GURL("https://brave.com"));
  }

  EthTxManager* eth_tx_manager() { return tx_service_->GetEthTxManager(); }

  PrefService* GetPrefs() { return &profile_prefs_; }

  void SetInterceptor(const std::string& content) {
    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [&, content](const network::ResourceRequest& request) {
          url_loader_factory_.ClearResponses();
          url_loader_factory_.AddResponse(request.url.spec(), content);
        }));
  }

  void SetErrorInterceptor() {
    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [&](const network::ResourceRequest& request) {
          url_loader_factory_.ClearResponses();
          url_loader_factory_.AddResponse(request.url.spec(), "",
                                          net::HTTP_REQUEST_TIMEOUT);
        }));
  }

  void DoSpeedupOrCancelTransactionSuccess(const std::string& chain_id,
                                           const std::string& nonce,
                                           const std::string& gas_price,
                                           const std::vector<uint8_t>& data,
                                           const std::string& orig_meta_id,
                                           mojom::TransactionStatus status,
                                           bool cancel,
                                           std::string* tx_meta_id) {
    auto tx_data =
        mojom::TxData::New(chain_id, nonce, gas_price, "0x0974",
                           "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                           "0x016345785d8a0000", data);
    auto tx = EthTransaction::FromTxData(tx_data, false);
    ASSERT_TRUE(tx);

    EthTxMeta meta(from(), std::make_unique<EthTransaction>(*tx));
    meta.set_id(orig_meta_id);
    meta.set_chain_id(chain_id);
    meta.set_status(status);
    ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));

    bool callback_called = false;
    eth_tx_manager()->SpeedupOrCancelTransaction(
        orig_meta_id, cancel,
        base::BindOnce(&AddUnapprovedTransactionSuccessCallback,
                       &callback_called, tx_meta_id));
    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  }

  void DoSpeedupOrCancel1559TransactionSuccess(
      const std::string& chain_id,
      const std::string& nonce,
      const std::vector<uint8_t>& data,
      const std::string& max_priority_fee_per_gas,
      const std::string& max_fee_per_gas,
      const std::string& orig_meta_id,
      mojom::TransactionStatus status,
      bool cancel,
      std::string* tx_meta_id) {
    auto tx_data1559 = mojom::TxData1559::New(
        mojom::TxData::New(chain_id, nonce, "", "0x0974",
                           "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                           "0x016345785d8a0000", data),
        max_priority_fee_per_gas, max_fee_per_gas);

    auto tx1559 = Eip1559Transaction::FromTxData(tx_data1559, false);
    ASSERT_TRUE(tx1559);

    EthTxMeta meta(from(), std::make_unique<Eip1559Transaction>(*tx1559));
    meta.set_id(orig_meta_id);
    meta.set_chain_id(chain_id);
    meta.set_status(status);
    ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));

    bool callback_called = false;
    eth_tx_manager()->SpeedupOrCancelTransaction(
        orig_meta_id, cancel,
        base::BindOnce(&AddUnapprovedTransactionSuccessCallback,
                       &callback_called, tx_meta_id));
    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  }

  void DoSpeedupOrCancelTransactionFailure(const std::string& chain_id,
                                           const std::string& orig_meta_id,
                                           bool cancel) {
    bool callback_called = false;
    eth_tx_manager()->SpeedupOrCancelTransaction(
        orig_meta_id, false,
        base::BindOnce(&AddUnapprovedTransactionFailureCallback,
                       &callback_called));
    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  }

  void AddUnapprovedEvmTransaction(
      mojom::NewEvmTransactionParamsPtr params,
      EthTxManager::AddUnapprovedEvmTransactionCallback callback) {
    eth_tx_manager()->AddUnapprovedEvmTransaction(std::move(params),
                                                  std::move(callback));
  }

  void AddUnapprovedEvmDappTransaction(
      mojom::TxDataPtr tx_data,
      const mojom::AccountIdPtr& from,
      EthTxManager::AddUnapprovedEvmTransactionCallback callback) {
    eth_tx_manager()->AddUnapprovedEvmDappTransaction(
        std::move(tx_data), from.Clone(), GetOrigin(), false,
        std::move(callback));
  }

  void AddUnapprovedEvmDappTransaction(
      mojom::TxData1559Ptr tx_data,
      const mojom::AccountIdPtr& from,
      EthTxManager::AddUnapprovedEvmTransactionCallback callback) {
    eth_tx_manager()->AddUnapprovedEvmDappTransaction(
        std::move(tx_data), from.Clone(), GetOrigin(), false,
        std::move(callback));
  }

  // Adds a dApp transaction with no nonce, so that ApproveTransaction() has to
  // make an eth_getTransactionCount request and the test gets control back
  // while that request is still in flight.
  std::string AddUnapprovedDappTxWithoutNonce() {
    auto tx_data =
        mojom::TxData::New("0x1", "" /* nonce */, "0x09184e72a000", "0x0974",
                           "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                           "0x016345785d8a0000", data_);

    base::test::TestFuture<bool, const std::string&, const std::string&>
        add_tx_future;
    eth_tx_manager()->AddUnapprovedEvmDappTransaction(
        std::move(tx_data), from(), GetOrigin(), false,
        add_tx_future.GetCallback());
    auto [added, tx_meta_id, add_error] = add_tx_future.Take();
    EXPECT_TRUE(added);
    return tx_meta_id;
  }

  void AddSubmittedDappTx(const std::string& orig_meta_id,
                          const std::string& nonce) {
    auto tx_data = mojom::TxData::New(
        mojom::kMainnetChainId, nonce, "0x2540BE4000" /* 160 gwei */, "0x0974",
        "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x016345785d8a0000",
        data_);
    auto tx = EthTransaction::FromTxData(tx_data, false);
    ASSERT_TRUE(tx);

    EthTxMeta meta(from(), std::make_unique<EthTransaction>(*tx));
    meta.set_id(orig_meta_id);
    meta.set_chain_id(mojom::kMainnetChainId);
    meta.set_status(mojom::TransactionStatus::Submitted);
    meta.set_dapp_origin(GetOrigin());
    ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));
  }

  std::string DoSpeedupOrCancel(const std::string& orig_meta_id, bool cancel) {
    std::string tx_meta_id;
    bool callback_called = false;
    eth_tx_manager()->SpeedupOrCancelTransaction(
        orig_meta_id, cancel,
        base::BindOnce(&AddUnapprovedTransactionSuccessCallback,
                       &callback_called, &tx_meta_id));
    EXPECT_TRUE(base::test::RunUntil([&] { return callback_called; }));
    return tx_meta_id;
  }

  void TestMakeERC1155TransferFromDataTxType(
      const std::string& from,
      const std::string& to,
      const std::string& token_id,
      const std::string& value,
      const std::string& contract_address,
      bool expected_success,
      mojom::TransactionType expected_type) {
    base::test::TestFuture<bool, const std::vector<uint8_t>&> future;
    eth_tx_manager()->MakeERC1155TransferFromData(
        from, to, token_id, value, contract_address, future.GetCallback());

    const auto& [success, data] = future.Get();
    EXPECT_EQ(expected_success, success);
    if (success) {
      mojom::TransactionType tx_type;
      std::vector<std::string> tx_params;
      std::vector<std::string> tx_args;
      mojom::SwapInfoPtr swap_info;

      auto tx_info =
          GetTransactionInfoFromData(mojom::kMainnetChainId, "", data);
      ASSERT_NE(tx_info, std::nullopt);
      std::tie(tx_type, tx_params, tx_args, swap_info) = std::move(*tx_info);

      EXPECT_EQ(expected_type, tx_type);
      ASSERT_EQ(tx_args.size(), 5u);
      ASSERT_EQ(tx_params.size(), 5u);
      EXPECT_EQ(tx_args[0], from);
      EXPECT_EQ(tx_args[1], to);
      EXPECT_EQ(tx_args[2], token_id);
      EXPECT_EQ(tx_args[3], value);
      EXPECT_EQ(tx_args[4], "0x");  // empty bytes data
      EXPECT_EQ(tx_params[0], "address");
      EXPECT_EQ(tx_params[1], "address");
      EXPECT_EQ(tx_params[2], "uint256");
      EXPECT_EQ(tx_params[3], "uint256");
      EXPECT_EQ(tx_params[4], "bytes");
      EXPECT_FALSE(swap_info);
    }
  }

 protected:
  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir temp_dir_;
  sync_preferences::TestingPrefServiceSyncable profile_prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;
  network::TestURLLoaderFactory url_loader_factory_;
  std::unique_ptr<NetworkManager> network_manager_;
  std::unique_ptr<JsonRpcService> json_rpc_service_;
  std::unique_ptr<KeyringService> keyring_service_;
  bool permission_granted_ = true;
  std::unique_ptr<TxService> tx_service_;
  raw_ptr<TxStorage> tx_storage_ptr_ = nullptr;
  std::vector<uint8_t> data_;
};

TEST_F(EthTxManagerUnitTest, AddUnapprovedTransactionWithGasPriceAndGasLimit) {
  std::string gas_price = "0x09184e72a000";
  std::string gas_limit = "0x0974";
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", gas_price, gas_limit,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_price_value;
  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256(gas_price, &gas_price_value));
  EXPECT_TRUE(HexValueToUint256(gas_limit, &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_price(), gas_price_value);
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);
}

TEST_F(EthTxManagerUnitTest, AddUnapprovedEvmTransaction) {
  json_rpc_service_->SetGasPriceForTesting("0x123");
  // Known Eip1559 chain.
  {
    auto params = mojom::NewEvmTransactionParams::New(
        mojom::kMainnetChainId, from(),
        "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x016345785d8a0000",
        "0x0974", data_, nullptr);
    EXPECT_TRUE(network_manager_->IsEip1559Chain(params->chain_id));

    bool callback_called = false;
    std::string tx_meta_id;
    AddUnapprovedEvmTransaction(
        std::move(params),
        base::BindOnce(&AddUnapprovedTransactionSuccessCallback,
                       &callback_called, &tx_meta_id));

    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
    auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
    ASSERT_TRUE(tx_meta);

    EXPECT_FALSE(tx_meta->dapp_origin());
    EXPECT_EQ(tx_meta->tx()->type(), EthTransactionType::kEip1559);
  }

  // Known non-Eip1559 chain.
  {
    auto params = mojom::NewEvmTransactionParams::New(
        mojom::kBnbSmartChainMainnetChainId, from(),
        "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x016345785d8a0000",
        "0x0974", data_, nullptr);
    EXPECT_FALSE(network_manager_->IsEip1559Chain(params->chain_id));

    bool callback_called = false;
    std::string tx_meta_id;
    AddUnapprovedEvmTransaction(
        std::move(params),
        base::BindOnce(&AddUnapprovedTransactionSuccessCallback,
                       &callback_called, &tx_meta_id));

    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
    auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
    ASSERT_TRUE(tx_meta);

    EXPECT_FALSE(tx_meta->dapp_origin());
    EXPECT_EQ(tx_meta->tx()->type(), EthTransactionType::kLegacy);
  }

  // Yet not known state of Eip1559 for custom chain.
  {
    auto params = mojom::NewEvmTransactionParams::New(
        "0x1234", from(), "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
        "0x016345785d8a0000", "0x0974", data_, nullptr);
    EXPECT_FALSE(network_manager_->IsEip1559Chain(params->chain_id));

    bool callback_called = false;
    std::string tx_meta_id;
    AddUnapprovedEvmTransaction(
        std::move(params),
        base::BindOnce(&AddUnapprovedTransactionSuccessCallback,
                       &callback_called, &tx_meta_id));

    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
    auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
    ASSERT_TRUE(tx_meta);

    EXPECT_FALSE(tx_meta->dapp_origin());
    EXPECT_EQ(tx_meta->tx()->type(), EthTransactionType::kLegacy);
  }
}

TEST_F(EthTxManagerUnitTest, WalletOrigin) {
  auto tx_data =
      mojom::TxData::New(mojom::kMainnetChainId, "0x06", "0x09184e72a000",
                         "0x0974", "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmTransaction(
      mojom::NewEvmTransactionParams::New(
          "0x1", from(), "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
          "0x016345785d8a0000", "0x0974", data_, nullptr),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  EXPECT_FALSE(tx_meta->dapp_origin());
}

TEST_F(EthTxManagerUnitTest, SomeSiteOrigin) {
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", "0x09184e72a000", "0x0974",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  bool callback_called = false;
  std::string tx_meta_id;

  eth_tx_manager()->AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      url::Origin::Create(GURL("https://some.site.com")), false,
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  EXPECT_EQ(tx_meta->dapp_origin(),
            url::Origin::Create(GURL("https://some.site.com")));
}

TEST_F(EthTxManagerUnitTest, RestrictedFromAddress) {
  const auto from_account = from();
  BlockchainRegistry::ScopedRestrictedAddressesForTesting scoped_restricted(
      {base::ToLowerASCII(from_account->address)});

  // AddUnapprovedEvmTransaction should fail.
  {
    base::test::TestFuture<bool, const std::string&, const std::string&>
        unapproved_future;

    tx_service_->AddUnapprovedEvmTransaction(
        mojom::NewEvmTransactionParams::New(
            mojom::kMainnetChainId, from(),
            "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x0", "0x0974",
            std::vector<uint8_t>(), nullptr),
        unapproved_future.GetCallback());

    const auto& [success, tx_meta_id, error] = unapproved_future.Take();

    EXPECT_FALSE(success);
    EXPECT_TRUE(tx_meta_id.empty());
    EXPECT_EQ(error, WalletInternalErrorMessage());
  }

  // AddUnapprovedEvmDappTransaction (TxData) should fail.
  {
    base::test::TestFuture<bool, const std::string&, const std::string&>
        unapproved_future;

    tx_service_->AddUnapprovedEvmDappTransaction(
        mojom::TxData::New("0x1", "0x06", "0x09184e72a000", "0x0974",
                           "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x0",
                           std::vector<uint8_t>()),
        from(), GetOrigin(), false, unapproved_future.GetCallback());

    const auto& [success, tx_meta_id, error] = unapproved_future.Take();
    EXPECT_FALSE(success);
    EXPECT_TRUE(tx_meta_id.empty());
    EXPECT_EQ(error, WalletInternalErrorMessage());
  }

  // AddUnapprovedEvmDappTransaction (TxData1559) should fail.
  {
    base::test::TestFuture<bool, const std::string&, const std::string&>
        unapproved_future;

    tx_service_->AddUnapprovedEvmDappTransaction(
        mojom::TxData1559::New(
            mojom::TxData::New("0x1", "", "", "0x0974",
                               "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                               "0x0", std::vector<uint8_t>()),
            "0x1", "0x1"),
        from(), GetOrigin(), false, unapproved_future.GetCallback());

    const auto& [success, tx_meta_id, error] = unapproved_future.Take();
    EXPECT_FALSE(success);
    EXPECT_TRUE(tx_meta_id.empty());
    EXPECT_EQ(error, WalletInternalErrorMessage());
  }
}

TEST_F(EthTxManagerUnitTest, RestrictedRecipientInCalldata) {
  struct TestData {
    std::string label;
    std::vector<uint8_t> tx;
    std::string encoded_tx;
  };

  constexpr char kRestricted[] = "0xbfb30a082f650c2a15d0632f0e87be4f8e64460a";
  constexpr char kAllowed[] = "0xbfb30a082f650c2a15d0632f0e87be4f8e64460f";
  // What the dApp asks us to call: never the party being paid.
  constexpr char kTokenContract[] =
      "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c";

  // Every call flavor that names a counterparty in the calldata, whether it is
  // paid directly or authorized as a spender/operator.
  auto calldata_paying = [kAllowed](const std::string& recipient) {
    std::vector<TestData> test_data(6);

    test_data[0].label = "erc20::Transfer";
    EXPECT_TRUE(erc20::Transfer(recipient, 10, &test_data[0].encoded_tx));
    EXPECT_TRUE(
        PrefixedHexStringToBytes(test_data[0].encoded_tx, &test_data[0].tx));

    test_data[1].label = "erc20::Approve";
    EXPECT_TRUE(erc20::Approve(recipient, 10, &test_data[1].encoded_tx));
    EXPECT_TRUE(
        PrefixedHexStringToBytes(test_data[1].encoded_tx, &test_data[1].tx));

    test_data[2].label = "erc721::TransferFromOrSafeTransferFrom";
    EXPECT_TRUE(erc721::TransferFromOrSafeTransferFrom(
        false, kAllowed, recipient, 10, &test_data[2].encoded_tx));
    EXPECT_TRUE(
        PrefixedHexStringToBytes(test_data[2].encoded_tx, &test_data[2].tx));

    test_data[3].label = "erc721::TransferFromOrSafeTransferFrom";
    EXPECT_TRUE(erc721::TransferFromOrSafeTransferFrom(
        true, kAllowed, recipient, 10, &test_data[3].encoded_tx));
    EXPECT_TRUE(
        PrefixedHexStringToBytes(test_data[3].encoded_tx, &test_data[3].tx));

    test_data[4].label = "erc1155::SafeTransferFrom";
    EXPECT_TRUE(erc1155::SafeTransferFrom(kAllowed, recipient, 10, 1,
                                          &test_data[4].encoded_tx));
    EXPECT_TRUE(
        PrefixedHexStringToBytes(test_data[4].encoded_tx, &test_data[4].tx));

    // There is no setApprovalForAll data builder, so encode the call here:
    // selector + address operator + bool approved.
    test_data[5].label = "erc721::SetApprovalForAll";
    test_data[5].encoded_tx = base::StrCat(
        {"0xa22cb465", "000000000000000000000000",
         std::string_view(recipient).substr(2),
         "0000000000000000000000000000000000000000000000000000000000000001"});
    EXPECT_TRUE(
        PrefixedHexStringToBytes(test_data[5].encoded_tx, &test_data[5].tx));

    return test_data;
  };

  BlockchainRegistry::ScopedRestrictedAddressesForTesting scoped_restricted(
      {kRestricted});

  for (const auto& [label, data, encoded_data] : calldata_paying(kRestricted)) {
    base::test::TestFuture<bool, const std::string&, const std::string&>
        unapproved_future;

    AddUnapprovedEvmDappTransaction(
        mojom::TxData::New(mojom::kMainnetChainId, "0x06", "0x09184e72a000",
                           "0x0974", kTokenContract, "0x0", data),
        from(), unapproved_future.GetCallback());

    const auto& [success, tx_meta_id, error] = unapproved_future.Take();
    EXPECT_FALSE(success) << label;
    EXPECT_TRUE(tx_meta_id.empty());
    EXPECT_EQ(error, WalletInternalErrorMessage());
  }

  // The same calls to an address that is not on the list still go through.
  for (const auto& [label, data, encoded_data] : calldata_paying(kAllowed)) {
    base::test::TestFuture<bool, const std::string&, const std::string&>
        unapproved_future;

    AddUnapprovedEvmDappTransaction(
        mojom::TxData::New(mojom::kMainnetChainId, "0x06", "0x09184e72a000",
                           "0x0974", kTokenContract, "0x0", data),
        from(), unapproved_future.GetCallback());

    const auto& [success, tx_meta_id, error] = unapproved_future.Take();
    EXPECT_TRUE(success) << label;
    EXPECT_FALSE(tx_meta_id.empty());
    EXPECT_TRUE(error.empty());
  }

  // A transaction stored before the address was listed cannot be retried onto
  // it either.
  {
    std::string hex_data;
    ASSERT_TRUE(erc20::Transfer(kRestricted, 10, &hex_data));
    std::vector<uint8_t> data;
    ASSERT_TRUE(PrefixedHexStringToBytes(hex_data, &data));

    auto tx = EthTransaction::FromTxData(
        mojom::TxData::New(mojom::kMainnetChainId, "0x07", "0x17fcf18322",
                           "0x0974", kTokenContract, "0x0", data),
        false);
    ASSERT_TRUE(tx);

    EthTxMeta meta(from(), std::make_unique<EthTransaction>(*tx));
    meta.set_id("001");
    meta.set_chain_id(mojom::kMainnetChainId);
    meta.set_status(mojom::TransactionStatus::Error);
    ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));

    base::test::TestFuture<bool, const std::string&, const std::string&>
        retry_future;
    eth_tx_manager()->RetryTransaction("001", retry_future.GetCallback());

    const auto& [success, tx_meta_id, error] = retry_future.Take();
    EXPECT_FALSE(success);
    EXPECT_TRUE(tx_meta_id.empty());
    EXPECT_EQ(error, WalletInternalErrorMessage());
  }
}

TEST_F(EthTxManagerUnitTest, AddUnapprovedTransactionWithoutGasLimit) {
  std::string gas_price = "0x09184e72a000";
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", gas_price, "" /* gas_limit */,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      tx_data.Clone(), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_price_value;
  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256(gas_price, &gas_price_value));
  // Gas limit should be filled by requesting eth_estimateGas.
  EXPECT_TRUE(HexValueToUint256("0x9604", &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_price(), gas_price_value);
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);

  // Check gas limit for estimation errors of different tx data types
  std::map<std::string, uint256_t> data_to_default_gas = {
      {"", kDefaultSendEthGasLimit},
      {"0xa9059cbb000000000000000000000000BFb30a082f650C2A15D0632f0e87bE4F8e644"
       "60f0000000000000000000000000000000000000000000000000de0b6b3a7640000",
       kDefaultERC20TransferGasLimit},
      {"0x095ea7b3000000000000000000000000BFb30a082f650C2A15D0632f0e87bE4F8e644"
       "60f0000000000000000000000000000000000000000000000000de0b6b3a7640000",
       kDefaultERC20ApproveGasLimit},
      {"0x23b872dd000000000000000000000000BFb30a082f650C2A15D0632f0e87bE4F8e644"
       "60f000000000000000000000000BFb30a082f650C2A15D0632f0e87bE4F8e64460a0000"
       "00000000000000000000000000000000000000000000000000000000000f",
       kDefaultERC721TransferGasLimit},
      {"0x42842e0e000000000000000000000000BFb30a082f650C2A15D0632f0e87bE4F8e644"
       "60f000000000000000000000000BFb30a082f650C2A15D0632f0e87bE4F8e64460a0000"
       "00000000000000000000000000000000000000000000000000000000000f",
       kDefaultERC721TransferGasLimit},
      {"0x70a082310000000000000000000000004e02f254184E904300e0775E4b8eeCB1",
       0}};
  for (const auto& kv : data_to_default_gas) {
    std::vector<uint8_t> data_decoded;
    if (kv.first.length() >= 2) {
      EXPECT_TRUE(PrefixedHexStringToBytes(kv.first, &data_decoded));
    }

    tx_data = mojom::TxData::New("0x1", "0x06", gas_price, "" /* gas_limit */,
                                 "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                                 "0x016345785d8a0000", data_decoded);

    SetErrorInterceptor();
    callback_called = false;
    AddUnapprovedEvmDappTransaction(
        std::move(tx_data), from(),
        base::BindOnce(&AddUnapprovedTransactionSuccessCallback,
                       &callback_called, &tx_meta_id));
    ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
    tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
    ASSERT_TRUE(tx_meta);
    EXPECT_TRUE(HexValueToUint256(gas_price, &gas_price_value));
    EXPECT_TRUE(
        HexValueToUint256(Uint256ValueToHex(kv.second), &gas_limit_value));
    EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);
  }
}

TEST_F(EthTxManagerUnitTest, AddUnapprovedTransactionWithoutGasPrice) {
  std::string gas_limit = "0x0974";
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", "" /* gas_price */, gas_limit,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      tx_data.Clone(), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_price_value;
  uint256_t gas_limit_value;
  // Gas price should be filled by requesting eth_gasPrice.
  EXPECT_TRUE(HexValueToUint256("0x17fcf18321", &gas_price_value));
  EXPECT_TRUE(HexValueToUint256(gas_limit, &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_price(), gas_price_value);
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);

  SetErrorInterceptor();
  callback_called = false;
  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionFailureCallback,
                     &callback_called));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
}

TEST_F(EthTxManagerUnitTest,
       AddUnapprovedTransactionWithoutGasPriceAndGasLimit) {
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", "" /* gas_price */, "" /* gas_limit */,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      tx_data.Clone(), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_price_value;
  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256("0x17fcf18321", &gas_price_value));
  EXPECT_TRUE(HexValueToUint256("0x9604", &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_price(), gas_price_value);
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);

  SetErrorInterceptor();
  callback_called = false;
  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionFailureCallback,
                     &callback_called));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
}

TEST_F(EthTxManagerUnitTest,
       AddUnapprovedTransactionWithoutGasPriceAndGasLimitForEthSend) {
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", "" /* gas_price*/, "" /* gas_limit */,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", std::vector<uint8_t>());
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_price_value;
  EXPECT_TRUE(HexValueToUint256("0x17fcf18321", &gas_price_value));
  EXPECT_EQ(tx_meta->tx()->gas_price(), gas_price_value);

  // Gas limit obtained by querying eth_estimateGas.
  EXPECT_EQ(tx_meta->tx()->gas_limit(), 38404ULL);
}

TEST_F(EthTxManagerUnitTest, SetGasPriceAndLimitForUnapprovedTransaction) {
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", "" /* gas_price*/, "" /* gas_limit */,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", std::vector<uint8_t>());
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_price_value;
  EXPECT_TRUE(HexValueToUint256("0x17fcf18321", &gas_price_value));
  EXPECT_EQ(tx_meta->tx()->gas_price(), gas_price_value);

  // Gas limit obtained by querying eth_estimateGas.
  EXPECT_EQ(tx_meta->tx()->gas_limit(), 38404ULL);

  // Fail if transaction is not found.
  callback_called = false;
  eth_tx_manager()->SetGasPriceAndLimitForUnapprovedTransaction(
      "not_exist", "0x1", Uint256ValueToHex(kDefaultSendEthGasLimit),
      base::BindLambdaForTesting([&](bool success) {
        EXPECT_FALSE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  // Fail if passing an empty gas price.
  callback_called = false;
  eth_tx_manager()->SetGasPriceAndLimitForUnapprovedTransaction(
      tx_meta_id, "", Uint256ValueToHex(kDefaultSendEthGasLimit),
      base::BindLambdaForTesting([&](bool success) {
        EXPECT_FALSE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  // Fail if passing an empty gas limit.
  callback_called = false;
  eth_tx_manager()->SetGasPriceAndLimitForUnapprovedTransaction(
      tx_meta_id, "0x1", "", base::BindLambdaForTesting([&](bool success) {
        EXPECT_FALSE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  const std::string update_gas_price_hex_string = "0x20000000000";
  const std::string update_gas_limit_hex_string = "0xFDE8";

  uint256_t update_gas_price;
  EXPECT_TRUE(
      HexValueToUint256(update_gas_price_hex_string, &update_gas_price));
  uint256_t update_gas_limit;
  EXPECT_TRUE(
      HexValueToUint256(update_gas_limit_hex_string, &update_gas_limit));

  TestTxServiceObserver observer("0x6", update_gas_price_hex_string,
                                 update_gas_limit_hex_string);
  tx_service_->AddObserver(observer.GetReceiver());

  callback_called = false;
  eth_tx_manager()->SetGasPriceAndLimitForUnapprovedTransaction(
      tx_meta_id, update_gas_price_hex_string, update_gas_limit_hex_string,
      base::BindLambdaForTesting([&](bool success) {
        EXPECT_TRUE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  ASSERT_TRUE(base::test::RunUntil([&] { return observer.TxUpdated(); }));

  // Get the updated TX.
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->tx()->gas_price(), update_gas_price);
  EXPECT_EQ(tx_meta->tx()->gas_limit(), update_gas_limit);
}

TEST_F(EthTxManagerUnitTest, SetDataForUnapprovedTransaction) {
  std::vector<uint8_t> initial_data{0U, 1U};
  auto tx_data = mojom::TxData::New(
      "0x1", "0x06", "0x11" /* gas_price*/, "0x22" /* gas_limit */,
      "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x016345785d8a0000",
      initial_data);
  bool callback_called = false;
  std::string tx_meta_id;
  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  EXPECT_EQ(tx_meta->tx()->data(), initial_data);

  // Invalid tx_meta id should fail
  std::vector<uint8_t> new_data1;
  {
    base::test::TestFuture<bool> future;
    eth_tx_manager()->SetDataForUnapprovedTransaction("", new_data1,
                                                      future.GetCallback());
    EXPECT_FALSE(future.Get());
  }

  std::vector<uint8_t> new_data2{1U, 3U, 3U, 7U};
  TestTxServiceObserver observer("0x6", "0x11", "0x22", "", "", new_data2);
  tx_service_->AddObserver(observer.GetReceiver());

  // Change the data
  {
    base::test::TestFuture<bool> future;
    eth_tx_manager()->SetDataForUnapprovedTransaction(tx_meta_id, new_data2,
                                                      future.GetCallback());
    EXPECT_TRUE(future.Get());
  }

  ASSERT_TRUE(base::test::RunUntil([&] { return observer.TxUpdated(); }));

  // Get the updated TX.
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->tx()->data(), new_data2);
}

TEST_F(EthTxManagerUnitTest, SetNonceForUnapprovedTransaction) {
  auto tx_data = mojom::TxData::New(
      "0x1", "0x06", "0x11" /* gas_price*/, "0x22" /* gas_limit */,
      "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x016345785d8a0000",
      std::vector<uint8_t>());
  bool callback_called = false;
  std::string tx_meta_id;
  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  EXPECT_EQ(tx_meta->tx()->nonce(), 6ULL);

  // Invalid tx_meta id should fail
  {
    base::test::TestFuture<bool> future;
    eth_tx_manager()->SetNonceForUnapprovedTransaction("", "0x02",
                                                       future.GetCallback());
    EXPECT_FALSE(future.Get());
  }
  EXPECT_EQ(tx_meta->tx()->nonce(), 6ULL);

  // Invalid nonce value should fail
  {
    base::test::TestFuture<bool> future;
    eth_tx_manager()->SetNonceForUnapprovedTransaction(
        tx_meta_id, "invalid nonce", future.GetCallback());
    EXPECT_FALSE(future.Get());
  }
  EXPECT_EQ(tx_meta->tx()->nonce(), 6ULL);

  TestTxServiceObserver observer("0x3", "0x11", "0x22");
  tx_service_->AddObserver(observer.GetReceiver());

  // Change the nonce
  {
    base::test::TestFuture<bool> future;
    eth_tx_manager()->SetNonceForUnapprovedTransaction(tx_meta_id, "0x3",
                                                       future.GetCallback());
    EXPECT_TRUE(future.Get());
  }

  ASSERT_TRUE(base::test::RunUntil([&] { return observer.TxUpdated(); }));

  // Get the updated TX.
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->tx()->nonce(), 3ULL);

  // Change the nonce back to blank
  observer.SetExpectedNonce("");
  observer.Reset();
  {
    base::test::TestFuture<bool> future;
    eth_tx_manager()->SetNonceForUnapprovedTransaction(tx_meta_id, "",
                                                       future.GetCallback());
    EXPECT_TRUE(future.Get());
  }

  ASSERT_TRUE(base::test::RunUntil([&] { return observer.TxUpdated(); }));

  // Get the updated TX.
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->tx()->nonce(), std::nullopt);
}

TEST_F(EthTxManagerUnitTest, ValidateTxData) {
  auto valid_tx_data =
      mojom::TxData::New("0x1", "0x06", "0x09184e72a000", "0x0974",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", std::vector<uint8_t>({1, 2, 3}));

  std::string error_message;
  EXPECT_TRUE(EthTxManager::ValidateTxData(valid_tx_data, &error_message));

  // Make sure if params are specified that they are valid hex strings
  auto test_tx_data = valid_tx_data->Clone();
  test_tx_data->chain_id = "";
  EXPECT_FALSE(EthTxManager::ValidateTxData(test_tx_data, &error_message));

  test_tx_data = valid_tx_data->Clone();
  test_tx_data->chain_id = "not hex";
  EXPECT_FALSE(EthTxManager::ValidateTxData(test_tx_data, &error_message));

  test_tx_data = valid_tx_data->Clone();
  test_tx_data->nonce = "hello";
  EXPECT_FALSE(EthTxManager::ValidateTxData(test_tx_data, &error_message));

  test_tx_data = valid_tx_data->Clone();
  test_tx_data->gas_price = "hello";
  EXPECT_FALSE(EthTxManager::ValidateTxData(test_tx_data, &error_message));

  test_tx_data = valid_tx_data->Clone();
  test_tx_data->gas_limit = "hello";
  EXPECT_FALSE(EthTxManager::ValidateTxData(test_tx_data, &error_message));

  test_tx_data = valid_tx_data->Clone();
  test_tx_data->to = "hello";
  EXPECT_FALSE(EthTxManager::ValidateTxData(test_tx_data, &error_message));

  test_tx_data = valid_tx_data->Clone();
  test_tx_data->value = "hello";
  EXPECT_FALSE(EthTxManager::ValidateTxData(test_tx_data, &error_message));

  // to must not only be a valid hex string but also an address
  test_tx_data = valid_tx_data->Clone();
  test_tx_data->to = "0xbe";
  EXPECT_FALSE(EthTxManager::ValidateTxData(test_tx_data, &error_message));

  // To can't be missing if Data is missing
  test_tx_data = valid_tx_data->Clone();
  test_tx_data->to = "";
  test_tx_data->data = {};
  EXPECT_FALSE(EthTxManager::ValidateTxData(test_tx_data, &error_message));
}

TEST_F(EthTxManagerUnitTest, ValidateTxData1559) {
  std::string error_message;
  EXPECT_TRUE(EthTxManager::ValidateTxData1559(
      mojom::TxData1559::New(
          mojom::TxData::New("0x4", "0x00", "", "0x00",
                             "0x0101010101010101010101010101010101010101",
                             "0x00", std::vector<uint8_t>()),
          "0x0", "0x1"),
      &error_message));

  // Can't specify both gas price and max fee per gas
  EXPECT_FALSE(EthTxManager::ValidateTxData1559(
      mojom::TxData1559::New(
          mojom::TxData::New("0x4", "0x00", "0x1", "0x00",
                             "0x0101010101010101010101010101010101010101",
                             "0x00", std::vector<uint8_t>()),
          "0x0", "0x1"),
      &error_message));
}

TEST_F(EthTxManagerUnitTest, ProcessEthHardwareSignature) {
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", "" /* gas_price */, "" /* gas_limit */,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      tx_data.Clone(), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));
  TestTxServiceObserver observer("0x6", "", "", "", "", std::vector<uint8_t>(),
                                 mojom::TransactionStatus::Approved);
  // Processing a hardware signature notifies Approved and then Submitted.
  observer.DisableEachStatusCheck();
  tx_service_->AddObserver(observer.GetReceiver());
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  // Set an interceptor and just fake a common response for
  // eth_getTransactionCount and eth_sendRawTransaction
  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  base::test::TestFuture<bool, mojom::ProviderError, const std::string&>
      sign_future;
  eth_tx_manager()->ProcessEthHardwareSignature(
      tx_meta_id,
      mojom::EthereumSignatureVRS::New(
          *PrefixedHexStringToBytes("0x00"),
          *PrefixedHexStringToBytes("0x93b9121e82df014428924df439ff044f89c205dd"
                                    "76a194f8b11f50d2eade744e"),
          *PrefixedHexStringToBytes("0x7aa705c9144742836b7fbbd0745c57f67b60df7b"
                                    "8d1790fe59f91ed8d2bfc11d")),
      sign_future.GetCallback());
  const auto& [success, error_out, error_message_out] = sign_future.Get();
  EXPECT_TRUE(success);
  EXPECT_EQ(error_out, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message_out.empty());
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->status(), mojom::TransactionStatus::Submitted);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return observer.statuses().size() >= 2u; }));
  EXPECT_EQ(observer.statuses(), (std::vector<mojom::TransactionStatus>{
                                     mojom::TransactionStatus::Approved,
                                     mojom::TransactionStatus::Submitted}));
}

// Regression test: a hardware signature that arrives after the user has
// already rejected the transaction must not resurrect and broadcast it.
TEST_F(EthTxManagerUnitTest, ProcessEthHardwareSignatureAfterRejected) {
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", "" /* gas_price */, "" /* gas_limit */,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      tx_data.Clone(), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  // User rejects the transaction while the hardware device is still
  // producing a signature for it (e.g. "Cancel" was clicked, but the device
  // itself later approves the stale request).
  base::test::TestFuture<bool> reject_future;
  eth_tx_manager()->RejectTransaction(tx_meta_id, reject_future.GetCallback());
  EXPECT_TRUE(reject_future.Get());
  auto rejected_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(rejected_meta);
  EXPECT_EQ(rejected_meta->status(), mojom::TransactionStatus::Rejected);

  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  // The late-arriving hardware signature must be rejected and must not
  // publish/broadcast the transaction or move it off Rejected.
  base::test::TestFuture<bool, mojom::ProviderError, const std::string&>
      sign_future;
  eth_tx_manager()->ProcessEthHardwareSignature(
      tx_meta_id,
      mojom::EthereumSignatureVRS::New(
          *PrefixedHexStringToBytes("0x00"),
          *PrefixedHexStringToBytes("0x93b9121e82df014428924df439ff044f89c205dd"
                                    "76a194f8b11f50d2eade744e"),
          *PrefixedHexStringToBytes("0x7aa705c9144742836b7fbbd0745c57f67b60df7b"
                                    "8d1790fe59f91ed8d2bfc11d")),
      sign_future.GetCallback());
  const auto& [success, error_out, error_message_out] = sign_future.Get();
  EXPECT_FALSE(success);
  EXPECT_EQ(error_out, mojom::ProviderError::kResourceNotFound);
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->status(), mojom::TransactionStatus::Rejected);
}

TEST_F(EthTxManagerUnitTest, ProcessEthHardwareSignatureFail) {
  auto tx_data = mojom::TxData::New(
      mojom::kMainnetChainId, "0x06", "" /* gas_price */, "" /* gas_limit */,
      "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x016345785d8a0000",
      data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      tx_data.Clone(), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));
  TestTxServiceObserver observer("0x6", "", "", "", "", std::vector<uint8_t>(),
                                 mojom::TransactionStatus::Error);
  tx_service_->AddObserver(observer.GetReceiver());
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  callback_called = false;
  eth_tx_manager()->ProcessEthHardwareSignature(
      tx_meta_id,
      mojom::EthereumSignatureVRS::New(
          *PrefixedHexStringToBytes("0x00"),
          *PrefixedHexStringToBytes(
              "0x9ff044f89c205dd76a194f8b11f50d2eade744e"),
          std::vector<uint8_t>()),
      base::BindLambdaForTesting([&](bool success,
                                     mojom::ProviderError error_out,
                                     const std::string& error_message_out) {
        EXPECT_FALSE(success);
        EXPECT_EQ(error_out, mojom::ProviderError::kInternalError);
        EXPECT_EQ(error_message_out,
                  l10n_util::GetStringUTF8(
                      IDS_BRAVE_WALLET_HARDWARE_PROCESS_TRANSACTION_ERROR));
        auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
        ASSERT_TRUE(tx_meta);
        EXPECT_EQ(tx_meta->status(), mojom::TransactionStatus::Error);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  ASSERT_TRUE(base::test::RunUntil([&] { return observer.TxStatusChanged(); }));
  observer.Reset();
  callback_called = false;
  eth_tx_manager()->ProcessEthHardwareSignature(
      "-1",
      mojom::EthereumSignatureVRS::New(
          *PrefixedHexStringToBytes("0x00"),
          *PrefixedHexStringToBytes(
              "0x9ff044f89c205dd76a194f8b11f50d2eade744e"),
          std::vector<uint8_t>()),
      base::BindLambdaForTesting([&](bool success,
                                     mojom::ProviderError error_out,
                                     const std::string& error_message_out) {
        EXPECT_FALSE(success);
        EXPECT_EQ(error_out, mojom::ProviderError::kResourceNotFound);
        EXPECT_EQ(
            error_message_out,
            l10n_util::GetStringUTF8(IDS_BRAVE_WALLET_TRANSACTION_NOT_FOUND));
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  ASSERT_FALSE(observer.TxStatusChanged());
}

TEST_F(EthTxManagerUnitTest, GetNonceForHardwareTransaction) {
  auto tx_data = mojom::TxData::New(
      mojom::kMainnetChainId, "", "" /* gas_price */, "" /* gas_limit */,
      "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x016345785d8a0000",
      data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      tx_data.Clone(), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  TestTxServiceObserver observer("", "", "", "", "", std::vector<uint8_t>(),
                                 mojom::TransactionStatus::Unapproved);
  tx_service_->AddObserver(observer.GetReceiver());
  callback_called = false;
  eth_tx_manager()->GetNonceForHardwareTransaction(
      tx_meta_id,
      base::BindLambdaForTesting([&](const std::optional<std::string>& nonce) {
        ASSERT_TRUE(nonce);
        EXPECT_FALSE(nonce->empty());
        auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
        ASSERT_TRUE(tx_meta);
        EXPECT_EQ(tx_meta->status(), mojom::TransactionStatus::Unapproved);
        ASSERT_TRUE(tx_meta->tx()->nonce().has_value());
        EXPECT_EQ(Uint256ValueToHex(tx_meta->tx()->nonce().value()), nonce);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  callback_called = false;
  eth_tx_manager()->GetEthTransactionMessageToSign(
      tx_meta_id,
      base::BindLambdaForTesting(
          [&](const std::optional<std::string>& hex_message) {
            ASSERT_TRUE(hex_message);
            EXPECT_EQ(
                *hex_message,
                "f871018517fcf1832182960494be862ad9abfe6f22bcb087716c7d89a260"
                "51f74c88016345785d8a0000b844095ea7b3000000000000000000000000bf"
                "b30a082f650c2a15d0632f0e87be4f8e64460f000000000000000000000000"
                "0000000000000000000000003fffffffffffffff018080");
            callback_called = true;
          }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  ASSERT_TRUE(base::test::RunUntil([&] { return observer.TxStatusChanged(); }));
}

TEST_F(EthTxManagerUnitTest, GetNonceForHardwareTransaction1559) {
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x4", "0x00", "", "0x01",
                         "0x0101010101010101010101010101010101010101", "0x00",
                         std::vector<uint8_t>()),
      "0x1", "0x1");

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      tx_data.Clone(), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  TestTxServiceObserver observer("0x0", "", "", "", "", std::vector<uint8_t>(),
                                 mojom::TransactionStatus::Unapproved);
  tx_service_->AddObserver(observer.GetReceiver());
  callback_called = false;
  eth_tx_manager()->GetNonceForHardwareTransaction(
      tx_meta_id,
      base::BindLambdaForTesting([&](const std::optional<std::string>& nonce) {
        ASSERT_TRUE(nonce);
        EXPECT_FALSE(nonce->empty());
        auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
        ASSERT_TRUE(tx_meta);
        EXPECT_EQ(tx_meta->status(), mojom::TransactionStatus::Unapproved);
        ASSERT_TRUE(tx_meta->tx()->nonce().has_value());
        EXPECT_EQ(Uint256ValueToHex(tx_meta->tx()->nonce().value()), nonce);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  callback_called = false;
  eth_tx_manager()->GetEthTransactionMessageToSign(
      tx_meta_id,
      base::BindLambdaForTesting([&](const std::optional<std::string>&
                                         hex_message) {
        ASSERT_TRUE(hex_message);
        EXPECT_EQ(
            *hex_message,
            "02dd04800101019401010101010101010101010101010101010101018080c0");
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  ASSERT_TRUE(base::test::RunUntil([&] { return observer.TxStatusChanged(); }));
}

TEST_F(EthTxManagerUnitTest, GetNonceForHardwareTransactionFail) {
  bool callback_called = false;
  TestTxServiceObserver observer("0x1", "", "");
  tx_service_->AddObserver(observer.GetReceiver());
  eth_tx_manager()->GetNonceForHardwareTransaction(
      std::string(),
      base::BindLambdaForTesting([&](const std::optional<std::string>& nonce) {
        EXPECT_FALSE(nonce);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  callback_called = false;
  eth_tx_manager()->GetEthTransactionMessageToSign(
      std::string(), base::BindLambdaForTesting(
                         [&](const std::optional<std::string>& hex_message) {
                           ASSERT_FALSE(hex_message);
                           callback_called = true;
                         }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  ASSERT_FALSE(observer.TxStatusChanged());
}

TEST_F(EthTxManagerUnitTest, AddUnapproved1559TransactionWithGasFeeAndLimit) {
  const std::string gas_limit = "0x0974";

  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x04", "0x1", "", gas_limit,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_),
      "0x77359400" /* 2 Gwei */, "0xb2d05e000" /* 48 Gwei */);

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256(gas_limit, &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), uint256_t(2) * uint256_t(1e9));
  EXPECT_EQ(tx1559->max_fee_per_gas(), uint256_t(48) * uint256_t(1e9));
}

TEST_F(EthTxManagerUnitTest, AddUnapproved1559TransactionWithoutGasLimit) {
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", "",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_),
      "0x77359400" /* 2 Gwei */, "0xb2d05e000" /* 48 Gwei */);

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256("0x9604", &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), uint256_t(2) * uint256_t(1e9));
  EXPECT_EQ(tx1559->max_fee_per_gas(), uint256_t(48) * uint256_t(1e9));
}

TEST_F(EthTxManagerUnitTest, AddUnapproved1559TransactionWithoutGasFee) {
  const std::string gas_limit = "0x0974";
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", gas_limit,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_),
      "", "");

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256(gas_limit, &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), uint256_t(2) * uint256_t(1e9));
  EXPECT_EQ(tx1559->max_fee_per_gas(), uint256_t(48) * uint256_t(1e9));
}

TEST_F(EthTxManagerUnitTest,
       AddUnapproved1559TransactionWithoutGasFeeAndLimit) {
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", "",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_),
      "", "");

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256("0x9604", &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), uint256_t(2) * uint256_t(1e9));
  EXPECT_EQ(tx1559->max_fee_per_gas(), uint256_t(48) * uint256_t(1e9));
}

TEST_F(EthTxManagerUnitTest,
       AddUnapproved1559TransactionFeeHistoryNotFoundWithGasLimit) {
  url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
      [this](const network::ResourceRequest& request) {
        url_loader_factory_.ClearResponses();
        auto header_value = request.headers.GetHeader("X-Eth-Method");
        if (header_value == "eth_getBlockByNumber") {
          url_loader_factory_.AddResponse(request.url.spec(), R"(
            {
              "jsonrpc": "2.0",
              "result": {
                "baseFeePerGas": "0x64"
              },
              "id": 1
            })");
        } else if (header_value == "eth_feeHistory") {
          url_loader_factory_.AddResponse(request.url.spec(), R"(
            {
              "jsonrpc": "2.0",
              "error": {
                "code": -32601,
                "message": "Method not found"
              },
              "id": 1
            }
          )");
        } else {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
        }
      }));

  const std::string gas_limit = "0x974";
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", gas_limit,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_),
      "", "");

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  EXPECT_EQ(Uint256ValueToHex(tx_meta->tx()->gas_limit()), gas_limit);
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), 0ULL);
  EXPECT_EQ(tx1559->max_fee_per_gas(), 133ULL);  // 0x64 x 1.33
}

TEST_F(EthTxManagerUnitTest,
       AddUnapproved1559TransactionFeeHistoryNotFoundWithoutGasLimit) {
  url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
      [this](const network::ResourceRequest& request) {
        url_loader_factory_.ClearResponses();
        auto header_value = request.headers.GetHeader("X-Eth-Method");
        if (header_value == "eth_getBlockByNumber") {
          url_loader_factory_.AddResponse(request.url.spec(), R"(
            {
              "jsonrpc": "2.0",
              "result": {
                "baseFeePerGas": "0x64"
              },
              "id": 1
            })");
        } else if (header_value == "eth_feeHistory") {
          url_loader_factory_.AddResponse(request.url.spec(), R"(
            {
              "jsonrpc": "2.0",
              "error": {
                "code": -32601,
                "message": "Method not found"
              },
              "id": 1
            }
          )");
        } else if (header_value == "eth_estimateGas") {
          url_loader_factory_.AddResponse(request.url.spec(), R"(
            {
              "jsonrpc": "2.0",
              "result": "0x00000000000009604",
              "id": 1
            })");
        } else {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
        }
      }));

  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", "",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_),
      "", "");

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  EXPECT_EQ(Uint256ValueToHex(tx_meta->tx()->gas_limit()), "0x9604");
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), 0ULL);
  EXPECT_EQ(tx1559->max_fee_per_gas(), 133ULL);  // 0x64 x 1.33
}

TEST_F(EthTxManagerUnitTest, AddUnapproved1559TransactionFeeHistoryFailed) {
  url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
      [this](const network::ResourceRequest& request) {
        url_loader_factory_.ClearResponses();
        auto header_value = request.headers.GetHeader("X-Eth-Method");
        if (header_value == "eth_feeHistory") {
          url_loader_factory_.AddResponse(request.url.spec(), R"(
            {
              "jsonrpc": "2.0",
              "error": {
                "code": -32600,
                "message": "Invalid request"
              },
              "id": 1
            }
          )");
        } else {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
        }
      }));

  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", "0x9604",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_),
      "", "");

  bool callback_called = false;
  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionFailureCallback,
                     &callback_called));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
}

TEST_F(EthTxManagerUnitTest,
       AddUnapproved1559TransactionWithoutGasFeeAndLimitForEthSend) {
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", "",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", std::vector<uint8_t>()),
      "", "");

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  // Gas limit obtained by querying eth_estimateGas.
  EXPECT_EQ(tx_meta->tx()->gas_limit(), 38404ULL);

  // Gas fee should be filled by gas oracle.
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), uint256_t(2) * uint256_t(1e9));
  EXPECT_EQ(tx1559->max_fee_per_gas(), uint256_t(48) * uint256_t(1e9));
}

TEST_F(EthTxManagerUnitTest,
       AddUnapproved1559TransactionWithGasFeeAndLimitForEthSend) {
  const std::string gas_limit = "0x0974";
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", gas_limit,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", std::vector<uint8_t>()),
      "0x77359400" /* 2 Gwei */, "0xb2d05e000" /* 48 Gwei */);

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256(gas_limit, &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), uint256_t(2) * uint256_t(1e9));
  EXPECT_EQ(tx1559->max_fee_per_gas(), uint256_t(48) * uint256_t(1e9));
}

TEST_F(EthTxManagerUnitTest,
       AddUnapproved1559TransactionWithoutGasLimitForEthSend) {
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", "",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", std::vector<uint8_t>()),
      "0x77359400" /* 2 Gwei */, "0xb2d05e000" /* 48 Gwei */);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  // Gas limit obtained by querying eth_estimateGas.
  EXPECT_EQ(tx_meta->tx()->gas_limit(), 38404ULL);

  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), uint256_t(2) * uint256_t(1e9));
  EXPECT_EQ(tx1559->max_fee_per_gas(), uint256_t(48) * uint256_t(1e9));
}

TEST_F(EthTxManagerUnitTest,
       AddUnapproved1559TransactionWithoutGasFeeForEthSend) {
  const std::string gas_limit = "0x0974";
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", gas_limit,
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", std::vector<uint8_t>()),
      "", "");

  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256(gas_limit, &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);

  // Gas fee and estimation should be filled by gas oracle.
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), uint256_t(2) * uint256_t(1e9));
  EXPECT_EQ(tx1559->max_fee_per_gas(), uint256_t(48) * uint256_t(1e9));
}

TEST_F(EthTxManagerUnitTest, SetGasFeeAndLimitForUnapprovedTransaction) {
  auto tx_data = mojom::TxData1559::New(
      mojom::TxData::New("0x1", "0x1", "", "",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_),
      "", "");
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  // Gas limit should be filled by requesting eth_estimateGas.
  uint256_t gas_limit_value;
  EXPECT_TRUE(HexValueToUint256("0x9604", &gas_limit_value));
  EXPECT_EQ(tx_meta->tx()->gas_limit(), gas_limit_value);

  // Gas fee and estimation should be filled by gas oracle.
  auto* tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(), uint256_t(2) * uint256_t(1e9));
  EXPECT_EQ(tx1559->max_fee_per_gas(), uint256_t(48) * uint256_t(1e9));

  // Fail if transaction is not found.
  callback_called = false;
  eth_tx_manager()->SetGasFeeAndLimitForUnapprovedTransaction(
      "not_exist", "0x1", "0x2", "0x3",
      base::BindLambdaForTesting([&](bool success) {
        EXPECT_FALSE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  // Fail if passing an empty gas limit.
  callback_called = false;
  eth_tx_manager()->SetGasFeeAndLimitForUnapprovedTransaction(
      tx_meta_id, "0x1", "0x2", "",
      base::BindLambdaForTesting([&](bool success) {
        EXPECT_FALSE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  // Fail if passing an empty max_priority_fee_per_gas.
  callback_called = false;
  eth_tx_manager()->SetGasFeeAndLimitForUnapprovedTransaction(
      tx_meta_id, "", "0x2", "0x3",
      base::BindLambdaForTesting([&](bool success) {
        EXPECT_FALSE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  // Fail if passing an empty max_fee_per_gas.
  callback_called = false;
  eth_tx_manager()->SetGasFeeAndLimitForUnapprovedTransaction(
      tx_meta_id, "0x1", "", "0x3",
      base::BindLambdaForTesting([&](bool success) {
        EXPECT_FALSE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  const std::string update_max_priority_fee_per_gas_hex_string = "0x3344";
  const std::string update_max_fee_per_gas_hex_string = "0x5566";
  const std::string update_gas_limit_hex_string = "0xFDE8";

  uint256_t update_max_priority_fee_per_gas;
  EXPECT_TRUE(HexValueToUint256(update_max_priority_fee_per_gas_hex_string,
                                &update_max_priority_fee_per_gas));
  uint256_t update_max_fee_per_gas;
  EXPECT_TRUE(HexValueToUint256(update_max_fee_per_gas_hex_string,
                                &update_max_fee_per_gas));
  uint256_t update_gas_limit;
  EXPECT_TRUE(
      HexValueToUint256(update_gas_limit_hex_string, &update_gas_limit));

  TestTxServiceObserver observer("0x1", "0x0", update_gas_limit_hex_string,
                                 update_max_priority_fee_per_gas_hex_string,
                                 update_max_fee_per_gas_hex_string, data_);
  tx_service_->AddObserver(observer.GetReceiver());

  callback_called = false;
  eth_tx_manager()->SetGasFeeAndLimitForUnapprovedTransaction(
      tx_meta_id, update_max_priority_fee_per_gas_hex_string,
      update_max_fee_per_gas_hex_string, update_gas_limit_hex_string,
      base::BindLambdaForTesting([&](bool success) {
        EXPECT_TRUE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  ASSERT_TRUE(base::test::RunUntil([&] { return observer.TxUpdated(); }));

  // Get the updated TX.
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->tx()->gas_limit(), update_gas_limit);
  tx1559 = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559->max_priority_fee_per_gas(),
            update_max_priority_fee_per_gas);
  EXPECT_EQ(tx1559->max_fee_per_gas(), update_max_fee_per_gas);
}

TEST_F(EthTxManagerUnitTest,
       SetGasFeeAndLimitForUnapprovedTransactionRejectNotEip1559) {
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", "0x09184e72a000", "0x0974",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  bool callback_called = false;
  std::string tx_meta_id;

  AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(),
      base::BindOnce(&AddUnapprovedTransactionSuccessCallback, &callback_called,
                     &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  callback_called = false;
  eth_tx_manager()->SetGasFeeAndLimitForUnapprovedTransaction(
      tx_meta_id, "0x3344", "0x5566", "0xFED8",
      base::BindLambdaForTesting([&](bool success) {
        EXPECT_FALSE(success);
        callback_called = true;
      }));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
}

TEST_F(EthTxManagerUnitTest, TestSubmittedToConfirmed) {
  EthTxMeta meta(EthAccount(0), std::make_unique<EthTransaction>());
  meta.set_id("001");
  meta.set_chain_id(mojom::kPolygonMainnetChainId);
  meta.set_status(mojom::TransactionStatus::Submitted);
  ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));
  meta.set_id("002");
  meta.set_chain_id(mojom::kMainnetChainId);
  meta.set_from(EthAccount(1));
  meta.tx()->set_nonce(uint256_t(4));
  meta.set_status(mojom::TransactionStatus::Submitted);
  ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));

  // Receipt requests sent by UpdatePendingTransactions() are intentionally left
  // unanswered so nothing is confirmed before the block tracker fires.
  url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
      [this](const network::ResourceRequest& request) {
        auto header_value = request.headers.GetHeader("X-Eth-Method");
        if (header_value != "eth_getTransactionReceipt") {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
        }
      }));

  eth_tx_manager()->UpdatePendingTransactions(std::nullopt);

  url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
      [this](const network::ResourceRequest& request) {
        url_loader_factory_.ClearResponses();
        auto header_value = request.headers.GetHeader("X-Eth-Method");
        if (header_value == "eth_blockNumber") {
          url_loader_factory_.AddResponse(request.url.spec(), R"(
            {
              "jsonrpc":"2.0",
              "result":"0x65a8db",
              "id":1
            })");
        } else if (header_value == "eth_getTransactionReceipt") {
          url_loader_factory_.AddResponse(request.url.spec(), R"(
            {
              "jsonrpc": "2.0",
              "id":1,
              "result": {
                "transactionHash": "0xb903239f8543d04b5dc1ba6579132b143087c68db1b2168786408fcbce568238",
                "transactionIndex":  "0x1",
                "blockNumber": "0xb",
                "blockHash": "0xc6ef2fc5426d6ad6fd9e2a26abeab0aa2411b7ab17f30a99d3cb96aed1d1055b",
                "cumulativeGasUsed": "0x33bc",
                "gasUsed": "0x4dc",
                "contractAddress": "0xb60e8dd61c5d32be8058bb8eb970870f07233155",
                "logs": [],
                "logsBloom": "0x00...0",
                "status": "0x1"
              }
            })");
        } else {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
        }
      }));

  // Nothing is triggered after 10s
  task_environment_.FastForwardBy(
      base::Seconds(kBlockTrackerDefaultTimeInSeconds - 1));
  auto tx_meta1 = eth_tx_manager()->GetTxForTesting("001");
  ASSERT_TRUE(tx_meta1);
  EXPECT_EQ(mojom::TransactionStatus::Submitted, tx_meta1->status());
  auto tx_meta2 = eth_tx_manager()->GetTxForTesting("002");
  ASSERT_TRUE(tx_meta2);
  EXPECT_EQ(mojom::TransactionStatus::Submitted, tx_meta2->status());

  task_environment_.FastForwardBy(base::Seconds(2));
  tx_meta1 = eth_tx_manager()->GetTxForTesting("001");
  ASSERT_TRUE(tx_meta1);
  EXPECT_EQ(mojom::TransactionStatus::Confirmed, tx_meta1->status());
  tx_meta2 = eth_tx_manager()->GetTxForTesting("002");
  ASSERT_TRUE(tx_meta2);
  EXPECT_EQ(mojom::TransactionStatus::Confirmed, tx_meta2->status());

  // If the keyring is locked, nothing should update
  meta.set_id("001");
  meta.set_chain_id(mojom::kPolygonMainnetChainId);
  meta.set_from(EthAccount(0));
  meta.set_status(mojom::TransactionStatus::Submitted);
  ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));
  meta.set_id("002");
  meta.set_chain_id(mojom::kMainnetChainId);
  meta.set_from(EthAccount(1));
  meta.tx()->set_nonce(uint256_t(4));
  meta.set_status(mojom::TransactionStatus::Submitted);
  ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));
  keyring_service_->Lock();
  task_environment_.FastForwardBy(
      base::Seconds(kBlockTrackerDefaultTimeInSeconds + 1));
  tx_meta1 = eth_tx_manager()->GetTxForTesting("001");
  ASSERT_TRUE(tx_meta1);
  EXPECT_EQ(mojom::TransactionStatus::Submitted, tx_meta1->status());
  tx_meta2 = eth_tx_manager()->GetTxForTesting("002");
  ASSERT_TRUE(tx_meta2);
  EXPECT_EQ(mojom::TransactionStatus::Submitted, tx_meta2->status());
}

TEST_F(EthTxManagerUnitTest, SpeedupTransaction) {
  // Speedup EthSend with gas price + 10% < eth_getGasPrice should use
  // eth_getGasPrice for EthSend.
  //
  //    gas price       => 0xa (10 wei)
  //    gas price + 10% => 0xb (11 wei)
  //    eth_getGasPrice => 0x17fcf18321 (103 Gwei)
  std::string orig_meta_id = "001";
  std::string tx_meta_id;
  DoSpeedupOrCancelTransactionSuccess(
      mojom::kMainnetChainId, "0x05", "0xa", std::vector<uint8_t>(),
      orig_meta_id, mojom::TransactionStatus::Submitted, false, &tx_meta_id);

  auto expected_tx_meta = eth_tx_manager()->GetTxForTesting(orig_meta_id);
  ASSERT_TRUE(expected_tx_meta);
  expected_tx_meta->tx()->set_gas_price(103027933985ULL);  // 0x17fcf18321
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(*expected_tx_meta->tx(), *tx_meta->tx());

  // Speedup with gas price + 10% < eth_getGasPrice, new gas_price should be
  // from eth_getGasPrice
  //
  //    gas price       => 0xa (10 wei)
  //    gas price + 10% => 0xb (11 wei)
  //    eth_getGasPrice => 0x17fcf18321 (103 Gwei)
  orig_meta_id = "002";
  DoSpeedupOrCancelTransactionSuccess(
      mojom::kMainnetChainId, "0x06", "0xa", data_, orig_meta_id,
      mojom::TransactionStatus::Submitted, false, &tx_meta_id);

  expected_tx_meta = eth_tx_manager()->GetTxForTesting(orig_meta_id);
  ASSERT_TRUE(expected_tx_meta);
  expected_tx_meta->tx()->set_gas_price(103027933985ULL);  // 0x17fcf18321
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(*expected_tx_meta->tx(), *tx_meta->tx());

  // Speedup with original gas price + 10% > eth_getGasPrice should use
  // original gas price + 10% as the new gas price.
  //
  //    gas price       => 0x174876e800 (100 Gwei)
  //    gas price + 10% => 0x199c82cc00 (110 Gwei)
  //    eth_getGasPrice => 0x17fcf18321 (103 Gwei)
  orig_meta_id = "003";
  DoSpeedupOrCancelTransactionSuccess(
      mojom::kMainnetChainId, "0x07", "0x174876e800", data_, orig_meta_id,
      mojom::TransactionStatus::Submitted, false, &tx_meta_id);

  expected_tx_meta = eth_tx_manager()->GetTxForTesting(orig_meta_id);
  ASSERT_TRUE(expected_tx_meta);
  expected_tx_meta->tx()->set_gas_price(110000000000ULL);  // 0x174876e800 * 1.1
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(*expected_tx_meta->tx(), *tx_meta->tx());

  // Non-exist transaction should fail.
  DoSpeedupOrCancelTransactionFailure(mojom::kMainnetChainId, "123", false);

  // Unapproved transaction should fail.
  DoSpeedupOrCancelTransactionFailure(mojom::kMainnetChainId, tx_meta_id,
                                      false);

  SetErrorInterceptor();
  DoSpeedupOrCancelTransactionFailure(mojom::kMainnetChainId, orig_meta_id,
                                      false);
}

TEST_F(EthTxManagerUnitTest, Speedup1559Transaction) {
  // Speedup with original gas fees + 10% > avg gas fees should use
  // original gas fees + 10%.
  std::string orig_meta_id = "001";
  std::string tx_meta_id;
  DoSpeedupOrCancel1559TransactionSuccess(
      mojom::kMainnetChainId, "0x05", data_, "0x77359400" /* 2 Gwei */,
      "0xb2d05e000" /* 48 Gwei */, orig_meta_id,
      mojom::TransactionStatus::Submitted, false, &tx_meta_id);

  auto expected_tx_meta = eth_tx_manager()->GetTxForTesting(orig_meta_id);
  ASSERT_TRUE(expected_tx_meta);
  auto* expected_tx1559_ptr =
      static_cast<Eip1559Transaction*>(expected_tx_meta->tx());
  expected_tx1559_ptr->set_max_priority_fee_per_gas(
      2200000000ULL);                                        // 2 * 1.1 gwei
  expected_tx1559_ptr->set_max_fee_per_gas(52800000000ULL);  // 48 * 1.1 gwei
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  auto* tx1559_ptr = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(*expected_tx1559_ptr, *tx1559_ptr);

  // Speedup with original gas fees + 10% < avg gas fees should use avg
  // gas fees (2 gwei for priority fee and 48 gwei for max fee).
  orig_meta_id = "002";
  DoSpeedupOrCancel1559TransactionSuccess(
      mojom::kMainnetChainId, "0x06", data_, "0x7735940" /* 0.125 Gwei */,
      "0xb2d05e00" /* 3 Gwei */, orig_meta_id,
      mojom::TransactionStatus::Submitted, false, &tx_meta_id);

  expected_tx_meta = eth_tx_manager()->GetTxForTesting(orig_meta_id);
  ASSERT_TRUE(expected_tx_meta);
  expected_tx1559_ptr =
      static_cast<Eip1559Transaction*>(expected_tx_meta->tx());
  expected_tx1559_ptr->set_max_priority_fee_per_gas(2000000000ULL);  // 2 Gwei
  expected_tx1559_ptr->set_max_fee_per_gas(48000000000ULL);          // 48 Gwei
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  tx1559_ptr = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(*expected_tx1559_ptr, *tx1559_ptr);

  // Non-exist transaction should fail.
  DoSpeedupOrCancelTransactionFailure(mojom::kMainnetChainId, "123", false);

  // Unapproved transaction should fail.
  DoSpeedupOrCancelTransactionFailure(mojom::kMainnetChainId, tx_meta_id,
                                      false);

  SetErrorInterceptor();
  DoSpeedupOrCancelTransactionFailure(mojom::kMainnetChainId, orig_meta_id,
                                      false);
}

TEST_F(EthTxManagerUnitTest, CancelTransaction) {
  // Cancel with original gas price + 10% > eth_getGasPrice should use
  // original gas price + 10% as the new gas price.
  //
  //    gas price       => 0x2540BE4000 (160 Gwei)
  //    gas price + 10% => 0x28fa6ae000 (176 Gwei)
  //    eth_getGasPrice => 0x17fcf18321 (103 Gwei)
  std::string orig_meta_id = "001";
  std::string tx_meta_id;
  DoSpeedupOrCancelTransactionSuccess(
      mojom::kMainnetChainId, "0x06", "0x2540BE4000" /* 160 gwei */, data_,
      orig_meta_id, mojom::TransactionStatus::Submitted, true, &tx_meta_id);

  auto orig_tx_meta = eth_tx_manager()->GetTxForTesting(orig_meta_id);
  ASSERT_TRUE(orig_tx_meta);
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->tx()->nonce(), orig_tx_meta->tx()->nonce());
  ASSERT_TRUE(tx_meta->tx()->nonce().has_value());
  EXPECT_EQ(Uint256ValueToHex(tx_meta->tx()->nonce().value()), "0x6");
  EXPECT_EQ(tx_meta->tx()->gas_price(), 176000000000ULL);  // 160*1.1 gwei
  EXPECT_EQ(tx_meta->tx()->GetToChecksumAddress(),
            orig_tx_meta->from()->address);
  EXPECT_EQ(tx_meta->tx()->value(), 0u);
  EXPECT_TRUE(tx_meta->tx()->data().empty());

  // Cancel with original gas price + 10% < eth_getGasPrice should use
  // eth_getGasPrice as the new gas price.
  //
  //    gas price       => 0xa (10 wei)
  //    gas price + 10% => 0xb (11 wei)
  //    eth_getGasPrice => 0x17fcf18321 (103 Gwei)
  orig_meta_id = "002";
  DoSpeedupOrCancelTransactionSuccess(
      mojom::kMainnetChainId, "0x07", "0x1", data_, orig_meta_id,
      mojom::TransactionStatus::Submitted, true, &tx_meta_id);

  orig_tx_meta = eth_tx_manager()->GetTxForTesting(orig_meta_id);
  ASSERT_TRUE(orig_tx_meta);
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->tx()->nonce(), orig_tx_meta->tx()->nonce());
  ASSERT_TRUE(tx_meta->tx()->nonce().has_value());
  EXPECT_EQ(Uint256ValueToHex(tx_meta->tx()->nonce().value()), "0x7");
  EXPECT_EQ(tx_meta->tx()->gas_price(), 0x17fcf18321ULL);  // 0x17fcf18321
  EXPECT_EQ(tx_meta->tx()->GetToChecksumAddress(),
            orig_tx_meta->from()->address);
  EXPECT_EQ(tx_meta->tx()->value(), 0u);
  EXPECT_TRUE(tx_meta->tx()->data().empty());

  // EIP1559
  // Cancel with original gas fees + 10% > avg gas fees should use
  // original gas fees + 10%.
  orig_meta_id = "004";
  DoSpeedupOrCancel1559TransactionSuccess(
      mojom::kMainnetChainId, "0x08", data_, "0x77359400" /* 2 Gwei */,
      "0xb2d05e000" /* 48 Gwei */, orig_meta_id,
      mojom::TransactionStatus::Submitted, true, &tx_meta_id);

  orig_tx_meta = eth_tx_manager()->GetTxForTesting(orig_meta_id);
  ASSERT_TRUE(orig_tx_meta);
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  auto* orig_tx1559_ptr = static_cast<Eip1559Transaction*>(orig_tx_meta->tx());
  auto* tx1559_ptr = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(tx1559_ptr->nonce(), orig_tx1559_ptr->nonce());
  ASSERT_TRUE(tx1559_ptr->nonce().has_value());
  EXPECT_EQ(Uint256ValueToHex(tx1559_ptr->nonce().value()), "0x8");
  EXPECT_EQ(tx1559_ptr->max_priority_fee_per_gas(),
            2200000000ULL);                                  // 2*1.1 gwei
  EXPECT_EQ(tx1559_ptr->max_fee_per_gas(), 52800000000ULL);  // 48*1.1 gwei
  EXPECT_EQ(tx_meta->tx()->GetToChecksumAddress(),
            orig_tx_meta->from()->address);
  EXPECT_EQ(tx_meta->tx()->value(), 0u);
  EXPECT_TRUE(tx_meta->tx()->data().empty());

  // Non-exist transaction should fail.
  DoSpeedupOrCancelTransactionFailure(mojom::kMainnetChainId, "123", true);

  // Unapproved transaction should fail.
  DoSpeedupOrCancelTransactionFailure(mojom::kMainnetChainId, tx_meta_id, true);

  SetErrorInterceptor();
  DoSpeedupOrCancelTransactionFailure(mojom::kMainnetChainId, orig_meta_id,
                                      true);
}

TEST_F(EthTxManagerUnitTest, RetryTransaction) {
  auto tx_data =
      mojom::TxData::New(mojom::kMainnetChainId, "0x07", "0x17fcf18322",
                         "0x0974", "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);
  auto tx = EthTransaction::FromTxData(tx_data, false);
  ASSERT_TRUE(tx);

  EthTxMeta meta(from(), std::make_unique<EthTransaction>(*tx));
  meta.set_id("001");
  meta.set_chain_id(mojom::kMainnetChainId);
  meta.set_status(mojom::TransactionStatus::Error);
  ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));

  bool callback_called = false;
  std::string tx_meta_id;

  eth_tx_manager()->RetryTransaction(
      "001", base::BindOnce(&AddUnapprovedTransactionSuccessCallback,
                            &callback_called, &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(*tx_meta->tx(), tx.value());

  // EIP1559
  callback_called = false;
  auto tx_data1559 = mojom::TxData1559::New(
      mojom::TxData::New("0x539", "0x08", "", "0x0974",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_),
      "0x77359400" /* 2 Gwei */, "0xb2d05e000" /* 48 Gwei */);

  auto tx1559 = Eip1559Transaction::FromTxData(tx_data1559, false);
  ASSERT_TRUE(tx1559);

  meta.set_id("002");
  meta.set_chain_id("0x539");
  meta.set_status(mojom::TransactionStatus::Error);
  meta.set_tx(std::make_unique<Eip1559Transaction>(*tx1559));
  ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));

  eth_tx_manager()->RetryTransaction(
      "002", base::BindOnce(&AddUnapprovedTransactionSuccessCallback,
                            &callback_called, &tx_meta_id));

  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
  tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  auto* tx1559_ptr = static_cast<Eip1559Transaction*>(tx_meta->tx());
  EXPECT_EQ(*tx1559_ptr, tx1559.value());

  // Non-exist transaction should fail.
  callback_called = false;
  eth_tx_manager()->RetryTransaction(
      "123", base::BindOnce(&AddUnapprovedTransactionFailureCallback,
                            &callback_called));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  // Retry unapproved transaction should fail.
  callback_called = false;
  eth_tx_manager()->RetryTransaction(
      tx_meta_id, base::BindOnce(&AddUnapprovedTransactionFailureCallback,
                                 &callback_called));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));
}

TEST_F(EthTxManagerUnitTest, MakeERC721TransferFromDataTxType) {
  const std::string contract_safe_transfer_from =
      "0x0d8775f648430679a709e98d2b0cb6250d2887ef";
  const std::string contract_transfer_from =
      "0x0d8775f648430679a709e98d2b0cb6250d2887ee";

  url_loader_factory_.SetInterceptor(
      base::BindLambdaForTesting([&](const network::ResourceRequest& request) {
        std::string_view request_string = GetRpcRequestBody(request);
        if (request_string.find(contract_safe_transfer_from) !=
            std::string::npos) {
          url_loader_factory_.AddResponse(
              request.url.spec(),
              "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":"
              "\"0x0000000000000000000000000000000000000000000000000000000000"
              "000001\"}");
        } else if (request_string.find(contract_transfer_from) !=
                   std::string::npos) {
          url_loader_factory_.AddResponse(
              request.url.spec(),
              "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":"
              "\"0x0000000000000000000000000000000000000000000000000000000000"
              "000000\"}");
        } else {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
        }
      }));

  {
    base::test::TestFuture<bool, const std::vector<uint8_t>&> future;
    eth_tx_manager()->MakeERC721TransferFromData(
        "0xBFb30a082f650C2A15D0632f0e87bE4F8e64460f",
        "0xBFb30a082f650C2A15D0632f0e87bE4F8e64460a", "0xf",
        contract_safe_transfer_from, future.GetCallback());
    const auto& [success, data] = future.Get();
    VerifyERC721TransferFromData(
        true, mojom::TransactionType::ERC721SafeTransferFrom, success, data);
  }

  {
    base::test::TestFuture<bool, const std::vector<uint8_t>&> future;
    eth_tx_manager()->MakeERC721TransferFromData(
        "0xBFb30a082f650C2A15D0632f0e87bE4F8e64460f",
        "0xBFb30a082f650C2A15D0632f0e87bE4F8e64460a", "0xf",
        contract_transfer_from, future.GetCallback());
    const auto& [success, data] = future.Get();
    VerifyERC721TransferFromData(
        true, mojom::TransactionType::ERC721TransferFrom, success, data);
  }

  // Invalid token ID should fail.
  {
    base::test::TestFuture<bool, const std::vector<uint8_t>&> future;
    eth_tx_manager()->MakeERC721TransferFromData(
        "0xBFb30a082f650C2A15D0632f0e87bE4F8e64460f",
        "0xBFb30a082f650C2A15D0632f0e87bE4F8e64460a", "1",
        contract_transfer_from, future.GetCallback());
    const auto& [success, data] = future.Get();
    VerifyERC721TransferFromData(false, mojom::TransactionType::Other, success,
                                 data);
  }

  // Address on the restricted list should fail.
  BlockchainRegistry::ScopedRestrictedAddressesForTesting
      scoped_erc721_restricted({"0xbfb30a082f650c2a15d0632f0e87be4f8e64460a"});
  {
    base::test::TestFuture<bool, const std::vector<uint8_t>&> future;
    eth_tx_manager()->MakeERC721TransferFromData(
        "0xBFb30a082f650C2A15D0632f0e87bE4F8e64460f",
        "0xbfb30a082f650c2a15d0632f0e87be4f8e64460a", "0xf",
        contract_safe_transfer_from, future.GetCallback());
    const auto& [success, data] = future.Get();
    VerifyERC721TransferFromData(false, mojom::TransactionType::Other, success,
                                 data);
  }
}

TEST_F(EthTxManagerUnitTest, MakeERC1155TransferFromData) {
  // Invalid if to_address is on restricted list
  {
    BlockchainRegistry::ScopedRestrictedAddressesForTesting
        scoped_erc1155_restricted(
            {"0xbfb30a082f650c2a15d0632f0e87be4f8e64460a"});
    TestMakeERC1155TransferFromDataTxType(
        "0xbfb30a082f650c2a15d0632f0e87be4f8e64460f", "", "0xf", "0x1",
        "0x0d8775f648430679a709e98d2b0cb6250d2887ef", false,
        mojom::TransactionType::Other);
  }

  // Valid
  TestMakeERC1155TransferFromDataTxType(
      "0xbfb30a082f650c2a15d0632f0e87be4f8e64460f",
      "0xbfb30a082f650c2a15d0632f0e87be4f8e64460a", "0xf", "0x1",
      "0x0d8775f648430679a709e98d2b0cb6250d2887ef", true,
      mojom::TransactionType::ERC1155SafeTransferFrom);

  // Invalid from
  TestMakeERC1155TransferFromDataTxType(
      "", "0xbfb30a082f650c2a15d0632f0e87be4f8e64460a", "0xf", "0x1",
      "0x0d8775f648430679a709e98d2b0cb6250d2887ef", false,
      mojom::TransactionType::Other);

  // Invalid to
  TestMakeERC1155TransferFromDataTxType(
      "0xbfb30a082f650c2a15d0632f0e87be4f8e64460f", "", "0xf", "0x1",
      "0x0d8775f648430679a709e98d2b0cb6250d2887ef", false,
      mojom::TransactionType::Other);

  // Invalid token_id
  TestMakeERC1155TransferFromDataTxType(
      "0xbfb30a082f650c2a15d0632f0e87be4f8e64460f",
      "0xbfb30a082f650c2a15d0632f0e87be4f8e64460a", "1", "0x1",
      "0x0d8775f648430679a709e98d2b0cb6250d2887ef", false,
      mojom::TransactionType::Other);

  // Invalid value
  TestMakeERC1155TransferFromDataTxType(
      "0xbfb30a082f650c2a15d0632f0e87be4f8e64460f",
      "0xbfb30a082f650c2a15d0632f0e87be4f8e64460a", "1", "0x1",
      "0x0d8775f648430679a709e98d2b0cb6250d2887ef", false,
      mojom::TransactionType::Other);

  // Invalid contract_address
  TestMakeERC1155TransferFromDataTxType(
      "0xbfb30a082f650c2a15d0632f0e87be4f8e64460f",
      "0xbfb30a082f650c2a15d0632f0e87be4f8e64460a", "1", "0x1", "", false,
      mojom::TransactionType::Other);
}

TEST_F(EthTxManagerUnitTest, Reset) {
  eth_tx_manager()->pending_chain_ids_.emplace(mojom::kMainnetChainId);
  eth_tx_manager()->block_tracker().Start(mojom::kMainnetChainId,
                                          base::Seconds(10));
  EXPECT_TRUE(
      eth_tx_manager()->block_tracker().IsRunning(mojom::kMainnetChainId));
  EthTxMeta meta(from(), std::make_unique<EthTransaction>());
  meta.set_id("001");
  meta.set_chain_id(mojom::kMainnetChainId);
  meta.set_status(mojom::TransactionStatus::Unapproved);
  auto tx_data =
      mojom::TxData::New(mojom::kMainnetChainId, "0x1", "0x1", "0x0974",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", std::vector<uint8_t>());
  auto tx = EthTransaction::FromTxData(tx_data, false);
  meta.set_tx(std::make_unique<EthTransaction>(*tx));
  ASSERT_TRUE(eth_tx_manager()->tx_state_manager().AddOrUpdateTx(meta));
  EXPECT_EQ(tx_storage_ptr_->GetTxs().size(), 1u);

  tx_service_->Reset();

  EXPECT_TRUE(eth_tx_manager()->pending_chain_ids().empty());
  EXPECT_FALSE(
      eth_tx_manager()->block_tracker().IsRunning(mojom::kMainnetChainId));
  // cache should be empty
  EXPECT_TRUE(tx_storage_ptr_->GetTxs().empty());
  // db should be empty
  base::test::TestFuture<std::optional<base::Value>> get_future;
  tx_storage_ptr_->store_->Get("transactions", get_future.GetCallback());
  EXPECT_FALSE(get_future.Take().has_value());
}

TEST_F(EthTxManagerUnitTest, AddUnapprovedTransactionWithSwapInfo) {
  // Create a transaction with swap_info
  auto swap_info = mojom::SwapInfo::New();
  swap_info->source_coin = mojom::CoinType::ETH;
  swap_info->source_chain_id = mojom::kMainnetChainId;
  swap_info->source_token_address = "ETH";
  swap_info->source_amount = "1000000000000000000";  // 1 ETH
  swap_info->destination_coin = mojom::CoinType::ETH;
  swap_info->destination_chain_id = mojom::kMainnetChainId;
  swap_info->destination_token_address =
      "0x6B175474E89094C44Da98b954EedeAC495271d0F";              // DAI
  swap_info->destination_amount = "1800000000000000000000";      // 1800 DAI
  swap_info->destination_amount_min = "1750000000000000000000";  // 1750 DAI min
  swap_info->recipient = "";
  swap_info->provider = mojom::SwapProvider::kZeroEx;

  auto params = mojom::NewEvmTransactionParams::New();
  params->chain_id = mojom::kMainnetChainId;
  params->from = from();
  params->to = "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c";
  params->value = "0x016345785d8a0000";
  params->data = std::vector<uint8_t>({0x00, 0x01, 0x02});
  params->swap_info = swap_info.Clone();

  base::test::TestFuture<bool, const std::string&, const std::string&>
      add_tx_future;
  eth_tx_manager()->AddUnapprovedEvmTransaction(std::move(params),
                                                add_tx_future.GetCallback());

  auto [success, tx_meta_id, error_message] = add_tx_future.Take();
  ASSERT_FALSE(tx_meta_id.empty());

  // Verify swap_info was stored correctly
  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  ASSERT_TRUE(tx_meta->swap_info());
  EXPECT_EQ(tx_meta->swap_info(), swap_info);
}

TEST_F(EthTxManagerUnitTest, GetSignedTransaction) {
  auto params = mojom::NewEvmTransactionParams::New();
  params->chain_id = mojom::kMainnetChainId;
  params->from = from();
  params->to = "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c";
  params->value = "0x016345785d8a0000";
  params->data = std::vector<uint8_t>({0x00, 0x01, 0x02});

  base::test::TestFuture<bool, const std::string&, const std::string&>
      add_tx_future;
  eth_tx_manager()->AddUnapprovedEvmTransaction(std::move(params),
                                                add_tx_future.GetCallback());

  auto [success, tx_meta_id, error_message] = add_tx_future.Take();
  ASSERT_FALSE(tx_meta_id.empty());

  EXPECT_EQ(eth_tx_manager()->GetSignedTransaction(tx_meta_id), std::nullopt);

  // Set an interceptor and just fake a common response for
  // eth_getTransactionCount and eth_sendRawTransaction
  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  base::test::TestFuture<bool, mojom::ProviderErrorUnionPtr, const std::string&>
      approve_tx_future;
  eth_tx_manager()->ApproveTransaction(tx_meta_id,
                                       approve_tx_future.GetCallback());

  EXPECT_TRUE(approve_tx_future.Wait());

  EXPECT_EQ(eth_tx_manager()->GetSignedTransaction(tx_meta_id),
            "0x02f87601808477359400850b2d05e00082960494be862ad9abfe6f22bcb08771"
            "6c7d89a26051f74c88016345785d8a000083000102c080a0353cfbd58e495f3f39"
            "32e9f39c21358ea1bddf6bc873b2c56ec18d21ba19226da016f887fee07e5fa871"
            "591135699691adda8d2df99383a4a16172eca36421077a");
}

TEST_F(EthTxManagerUnitTest,
       RejectUnapprovedTransactionsWithoutPermission_RejectsPendingTx) {
  auto tx_data =
      mojom::TxData::New("0x1", "0x06", "0x09184e72a000", "0x0974",
                         "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                         "0x016345785d8a0000", data_);

  base::test::TestFuture<bool, const std::string&, const std::string&>
      add_tx_future;
  eth_tx_manager()->AddUnapprovedEvmDappTransaction(
      std::move(tx_data), from(), GetOrigin(), false,
      add_tx_future.GetCallback());
  auto [added, tx_meta_id, add_error] = add_tx_future.Take();
  ASSERT_FALSE(tx_meta_id.empty());

  ASSERT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Unapproved);

  permission_granted_ = false;

  tx_service_->RejectUnapprovedTransactionsWithoutPermission();

  EXPECT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Rejected);
}

TEST_F(EthTxManagerUnitTest,
       ApproveTransaction_PermissionRevokedDuringNonceFetch) {
  // Simulate a dapp having its permission revoked, which causes transactions
  // without a approval to be explicitly rejected.

  std::string tx_meta_id = AddUnapprovedDappTxWithoutNonce();
  ASSERT_FALSE(tx_meta_id.empty());

  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  base::test::TestFuture<bool, mojom::ProviderErrorUnionPtr, const std::string&>
      approve_future;
  eth_tx_manager()->ApproveTransaction(tx_meta_id,
                                       approve_future.GetCallback());

  // Synthetic rejection of dapp origin permissions. Should be passively set
  // when RejectUnapprovedTransactionsWithoutPermission() runs, but we use a
  // mock here instead of instantiating a real OriginPermissionChecker.
  // This is normally run by BraveWalletService::OnContentSettingChanged().
  permission_granted_ = false;
  tx_service_->RejectUnapprovedTransactionsWithoutPermission();
  ASSERT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Rejected);

  auto [approved, error, error_message] = approve_future.Take();
  EXPECT_FALSE(approved);

  EXPECT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Rejected);
  EXPECT_EQ(eth_tx_manager()->GetSignedTransaction(tx_meta_id), std::nullopt);
}

TEST_F(EthTxManagerUnitTest,
       ApproveTransaction_PermissionRevokedWithoutSweepStillRejects) {
  // Revoke dapp permission and test that we explicitly reject the transaction,
  // even before the RejectUnapprovedTransactionsWithoutPermission() is hit due
  // to the BraveWalletService::OnContentSettingChanged().

  std::string tx_meta_id = AddUnapprovedDappTxWithoutNonce();
  ASSERT_FALSE(tx_meta_id.empty());

  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  base::test::TestFuture<bool, mojom::ProviderErrorUnionPtr, const std::string&>
      approve_future;
  eth_tx_manager()->ApproveTransaction(tx_meta_id,
                                       approve_future.GetCallback());

  permission_granted_ = false;
  ASSERT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Unapproved);

  auto [approved, error, error_message] = approve_future.Take();
  EXPECT_FALSE(approved);

  EXPECT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Rejected);
  EXPECT_EQ(eth_tx_manager()->GetSignedTransaction(tx_meta_id), std::nullopt);
}

TEST_F(EthTxManagerUnitTest, ApproveTransaction_RejectedDuringNonceFetch) {
  // Simulate the user rejecting a transaction in the panel.

  std::string tx_meta_id = AddUnapprovedDappTxWithoutNonce();
  ASSERT_FALSE(tx_meta_id.empty());

  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  base::test::TestFuture<bool, mojom::ProviderErrorUnionPtr, const std::string&>
      approve_future;
  eth_tx_manager()->ApproveTransaction(tx_meta_id,
                                       approve_future.GetCallback());

  base::test::TestFuture<bool> reject_future;
  eth_tx_manager()->RejectTransaction(tx_meta_id, reject_future.GetCallback());
  ASSERT_TRUE(reject_future.Get());

  auto [approved, error, error_message] = approve_future.Take();
  EXPECT_FALSE(approved);

  EXPECT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Rejected);
  EXPECT_EQ(eth_tx_manager()->GetSignedTransaction(tx_meta_id), std::nullopt);
}

TEST_F(EthTxManagerUnitTest,
       ApproveTransaction_WalletOriginatedIgnoresDappPermission) {
  // Prove that wallet-initiated transactions are not subject to origin
  // permission checks.

  auto params = mojom::NewEvmTransactionParams::New();
  params->chain_id = mojom::kMainnetChainId;
  params->from = from();
  params->to = "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c";
  params->value = "0x016345785d8a0000";
  params->data = std::vector<uint8_t>({0x00, 0x01, 0x02});

  base::test::TestFuture<bool, const std::string&, const std::string&>
      add_tx_future;
  eth_tx_manager()->AddUnapprovedEvmTransaction(std::move(params),
                                                add_tx_future.GetCallback());
  auto [added, tx_meta_id, add_error] = add_tx_future.Take();
  ASSERT_FALSE(tx_meta_id.empty());

  permission_granted_ = false;

  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  base::test::TestFuture<bool, mojom::ProviderErrorUnionPtr, const std::string&>
      approve_future;
  eth_tx_manager()->ApproveTransaction(tx_meta_id,
                                       approve_future.GetCallback());

  auto [approved, error, error_message] = approve_future.Take();
  EXPECT_TRUE(approved);
  EXPECT_NE(eth_tx_manager()->GetSignedTransaction(tx_meta_id), std::nullopt);
}

TEST_F(EthTxManagerUnitTest,
       GetNonceForHardwareTransaction_RejectedDuringNonceFetch) {
  // Prove that rejecting a transaction in the middle of a nonce fetch for a
  // hardware transaction doesn't override the previous reject.

  std::string tx_meta_id = AddUnapprovedDappTxWithoutNonce();
  ASSERT_FALSE(tx_meta_id.empty());

  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  base::test::TestFuture<const std::optional<std::string>&> nonce_future;
  eth_tx_manager()->GetNonceForHardwareTransaction(tx_meta_id,
                                                   nonce_future.GetCallback());

  base::test::TestFuture<bool> reject_future;
  eth_tx_manager()->RejectTransaction(tx_meta_id, reject_future.GetCallback());
  ASSERT_TRUE(reject_future.Get());

  EXPECT_FALSE(nonce_future.Get().has_value());

  EXPECT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Rejected);
  ASSERT_TRUE(eth_tx_manager()->GetTxForTesting(tx_meta_id));
  EXPECT_FALSE(
      eth_tx_manager()->GetTxForTesting(tx_meta_id)->tx()->nonce().has_value());
}

TEST_F(EthTxManagerUnitTest, CancelTransaction_AllowedAfterDappDisconnect) {
  // Test the edge case where we submit a transaction through a dapp and then
  // disconnect the site, revoking its permissions. The transaction is still in
  // its submitted state and a user should always be able to cancel it.

  AddSubmittedDappTx("001", "0x06");

  // Simulates revocation of the site.
  permission_granted_ = false;

  std::string tx_meta_id = DoSpeedupOrCancel("001", true);
  ASSERT_FALSE(tx_meta_id.empty());
  ASSERT_NE(tx_meta_id, "001");

  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);

  // The cancel transaction no longer carries the dapp origin so that it gets
  // excluded by our origin checking.
  EXPECT_FALSE(tx_meta->dapp_origin().has_value());

  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  base::test::TestFuture<bool, mojom::ProviderErrorUnionPtr, const std::string&>
      approve_future;
  eth_tx_manager()->ApproveTransaction(tx_meta_id,
                                       approve_future.GetCallback());
  auto [approved, error, error_message] = approve_future.Take();
  EXPECT_TRUE(approved);

  EXPECT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Submitted);
  EXPECT_TRUE(eth_tx_manager()->GetSignedTransaction(tx_meta_id).has_value());
}

TEST_F(EthTxManagerUnitTest, SpeedupTransaction_BlockedAfterDappDisconnect) {
  // Prove that if a user submits a transaction through dapp and then we revoke
  // the permission for that site that attempting to speed it up still fails
  // origin permission checking.

  AddSubmittedDappTx("001", "0x06");

  // Simulates revocation of the site.
  permission_granted_ = false;

  std::string tx_meta_id = DoSpeedupOrCancel("001", false);
  ASSERT_FALSE(tx_meta_id.empty());

  auto tx_meta = eth_tx_manager()->GetTxForTesting(tx_meta_id);
  ASSERT_TRUE(tx_meta);
  EXPECT_EQ(tx_meta->dapp_origin(), GetOrigin());

  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  base::test::TestFuture<bool, mojom::ProviderErrorUnionPtr, const std::string&>
      approve_future;
  eth_tx_manager()->ApproveTransaction(tx_meta_id,
                                       approve_future.GetCallback());
  auto [approved, error, error_message] = approve_future.Take();
  EXPECT_FALSE(approved);

  EXPECT_EQ(eth_tx_manager()->GetTransactionInfo(tx_meta_id)->tx_status,
            mojom::TransactionStatus::Rejected);
  EXPECT_EQ(eth_tx_manager()->GetSignedTransaction(tx_meta_id), std::nullopt);
}

}  //  namespace brave_wallet
