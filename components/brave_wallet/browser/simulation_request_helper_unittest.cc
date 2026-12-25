/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/simulation_request_helper.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/strings/strcat.h"
#include "base/test/gtest_util.h"
#include "base/test/values_test_util.h"
#include "brave/components/brave_wallet/browser/eip1559_transaction.h"
#include "brave/components/brave_wallet/browser/eth_transaction.h"
#include "brave/components/brave_wallet/browser/eth_tx_meta.h"
#include "brave/components/brave_wallet/browser/solana_transaction.h"
#include "brave/components/brave_wallet/browser/solana_tx_meta.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/origin.h"

namespace brave_wallet {

namespace {

constexpr char kEthFromAddress[] = "0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4";
constexpr char kSolFromAddress[] =
    "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8";

mojom::TransactionInfoPtr GetCannedScanEVMTransactionParams(
    bool eip1559,
    bool is_eth_send,
    bool is_deploy_contract,
    std::optional<std::string> origin) {
  auto base_tx_data = mojom::TxData::New(
      "0x3", "0x09", "0x4a817c800", "0x5208",
      is_deploy_contract ? "0x" : "0x3535353535353535353535353535353535353535",
      "0xde0b6b3a7640000",
      is_eth_send ? std::vector<uint8_t>() : std::vector<uint8_t>(1, 10u));

  auto tx = eip1559
                ? std::make_unique<Eip1559Transaction>(
                      *Eip1559Transaction::FromTxData(mojom::TxData1559::New(
                          std::move(base_tx_data), "0x1E", "0x32")))
                : std::make_unique<EthTransaction>(
                      *EthTransaction::FromTxData(std::move(base_tx_data)));

  auto eth_account =
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived,
                    "0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4");
  EthTxMeta meta(eth_account, std::move(tx));

  if (origin) {
    meta.set_dapp_origin(url::Origin::Create(GURL(*origin)));
  }

  return meta.ToTransactionInfo();
}

mojom::TransactionInfoPtr GetCannedScanSolanaTransactionParams(
    std::optional<std::string> origin) {
  std::string from_account = "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8";
  auto sol_account =
      MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                    mojom::AccountKind::kDerived, from_account);
  std::string to_account = "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV";
  std::string recent_blockhash = "9sHcv6xwn9YkB8nxTUGKDwPwNnmqVp5oAXxU8Fdkm4J6";
  uint64_t last_valid_block_height = 3090;
  const std::vector<uint8_t> data = {2, 0, 0, 0, 128, 150, 152, 0, 0, 0, 0, 0};

  SolanaInstruction instruction(
      // Program ID
      mojom::kSolanaSystemProgramId,
      // Accounts
      {SolanaAccountMeta(from_account, std::nullopt, true, true),
       SolanaAccountMeta(to_account, std::nullopt, false, true)},
      data);

  auto msg = SolanaMessage::CreateLegacyMessage(
      recent_blockhash, last_valid_block_height, from_account,
      std::vector<SolanaInstruction>({instruction}));
  auto tx = std::make_unique<SolanaTransaction>(std::move(*msg));
  tx->set_to_wallet_address(to_account);
  tx->set_lamports(10000000u);
  tx->set_tx_type(mojom::TransactionType::SolanaSystemTransfer);

  SolanaTxMeta meta(sol_account, std::move(tx));
  SolanaSignatureStatus status(82, 10, "", "confirmed");
  meta.set_signature_status(status);

  meta.set_id("meta_id");
  meta.set_status(mojom::TransactionStatus::Confirmed);
  base::Time::Exploded x{1981, 3, 0, 1, 2};
  base::Time confirmed_time = meta.confirmed_time();
  EXPECT_TRUE(base::Time::FromUTCExploded(x, &confirmed_time));
  meta.set_confirmed_time(confirmed_time);
  meta.set_submitted_time(confirmed_time - base::Seconds(3));
  meta.set_created_time(confirmed_time - base::Minutes(1));
  meta.set_tx_hash(
      "5VERv8NMvzbJMEkV8xnrLkEaWRtSz9CosKDYjCJjBRnbJLgp8uirBgmQpjKhoR4tjF3ZpRzr"
      "FmBV6UjKdiSZkQUW");

  if (origin) {
    meta.set_dapp_origin(url::Origin::Create(GURL(*origin)));
  }

  return meta.ToTransactionInfo();
}

mojom::SignSolTransactionsRequestPtr MakeSolanaSignAllTransactionsRequest(
    const mojom::TransactionInfoPtr& tx_info) {
  auto request = mojom::SignSolTransactionsRequest::New();
  request->dapp_origin_info = tx_info->dapp_origin_info.Clone();
  request->id = 1;
  request->from_account_id = tx_info->from_account_id->Clone();

  auto& solana_tx_data = tx_info->tx_data_union->get_solana_tx_data();
  request->tx_datas.push_back(solana_tx_data.Clone());

  auto tx = SolanaTransaction::FromSolanaTxData(std::move(solana_tx_data));
  if (auto serialized_message_pair = tx->GetSerializedMessage()) {
    request->raw_messages.push_back(serialized_message_pair->first);
  }

  return request;
}

}  // namespace

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsEVMType0DefaultOrigin) {
  // OK: Params for legacy (type-0) EVM native asset transfer is encoded
  // correctly.
  auto tx_info =
      GetCannedScanEVMTransactionParams(false, true, false, std::nullopt);
  auto params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  std::string expected_params(R"(
    {
      "metadata":{
        "origin":"https://brave.com"
      },
      "txObjects":[
        {
          "data":"0x",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":"0x3535353535353535353535353535353535353535",
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )");
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));

  // OK: Params for legacy (type-0) EVM contract interaction is encoded
  // properly.
  tx_info =
      GetCannedScanEVMTransactionParams(false, false, false, std::nullopt);
  params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  expected_params = R"(
    {
      "metadata":{
        "origin":"https://brave.com"
      },
      "txObjects":[
        {
          "data":"0x0a",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":"0x3535353535353535353535353535353535353535",
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )";
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsEVMType2DefaultOrigin) {
  // OK: Params for EIP-1559 (type-2) EVM ETH transfer is encoded correctly.
  auto tx_info =
      GetCannedScanEVMTransactionParams(true, true, false, std::nullopt);
  auto params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  std::string expected_params(R"(
    {
      "metadata":{
        "origin":"https://brave.com"
      },
      "txObjects":[
        {
          "data":"0x",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":"0x3535353535353535353535353535353535353535",
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )");
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));

  // OK: Params for EIP-1559 (type-2) EVM contract interaction is encoded
  // correctly.
  tx_info = GetCannedScanEVMTransactionParams(true, false, false, std::nullopt);
  params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  expected_params = R"(
    {
      "metadata":{
        "origin":"https://brave.com"
      },
      "txObjects":[
        {
          "data":"0x0a",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":"0x3535353535353535353535353535353535353535",
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )";
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsEVMType0CustomOrigin) {
  // OK: Custom origin for ETH transfer is encoded in params metadata
  // correctly.
  auto tx_info = GetCannedScanEVMTransactionParams(false, true, false,
                                                   "https://example.com");
  auto params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  std::string expected_params(R"(
    {
      "metadata":{
        "origin":"https://example.com"
      },
      "txObjects":[
        {
          "data":"0x",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":"0x3535353535353535353535353535353535353535",
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )");
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));

  // OK: Custom origin for contract interaction is encoded in params metadata
  // correctly.
  tx_info = GetCannedScanEVMTransactionParams(false, false, false,
                                              "https://example.com");
  params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  expected_params = R"(
    {
      "metadata":{
        "origin":"https://example.com"
      },
      "txObjects":[
        {
          "data":"0x0a",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":"0x3535353535353535353535353535353535353535",
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )";
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsEVMType2CustomOrigin) {
  // OK: Custom origin for ETH transfer is encoded in params metadata
  // correctly.
  auto tx_info = GetCannedScanEVMTransactionParams(true, true, false,
                                                   "https://example.com");
  auto params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  std::string expected_params(R"(
    {
      "metadata":{
        "origin":"https://example.com"
      },
      "txObjects":[
        {
          "data":"0x",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":"0x3535353535353535353535353535353535353535",
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )");
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));

  // OK: Custom origin for contract interaction is encoded in params metadata
  // correctly.
  tx_info = GetCannedScanEVMTransactionParams(true, false, false,
                                              "https://example.com");
  params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  expected_params = R"(
    {
      "metadata":{
        "origin":"https://example.com"
      },
      "txObjects":[
        {
          "data":"0x0a",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":"0x3535353535353535353535353535353535353535",
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )";
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsEVMInvalidTxData) {
  auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
  auto params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);

  // KO: Invalid tx data is not encoded.
  EXPECT_FALSE(params);
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsEVMDeployContract) {
  // OK: Params for legacy (type-0) EVM contract deployment transaction is
  // encoded correctly.
  auto tx_info =
      GetCannedScanEVMTransactionParams(false, false, true, std::nullopt);
  auto params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  std::string expected_params(R"(
    {
      "metadata":{
        "origin":"https://brave.com"
      },
      "txObjects":[
        {
          "data":"0x0a",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":null,
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )");
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));

  // OK: Params for EIP-1559 (type-2) EVM contract deployment transaction is
  // encoded correctly.
  tx_info = GetCannedScanEVMTransactionParams(true, false, true, std::nullopt);
  params = evm::EncodeScanTransactionParams(*tx_info, kEthFromAddress);
  expected_params = R"(
    {
      "metadata":{
        "origin":"https://brave.com"
      },
      "txObjects":[
        {
          "data":"0x0a",
          "from":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
          "to":null,
          "value":"0xde0b6b3a7640000"
        }
      ],
      "userAccount":"0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4"
    }
  )";
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsSolanaTransactionInfoDefaultOrigin) {
  auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
  auto params = solana::EncodeScanTransactionParams(*tx_info, kSolFromAddress);

  std::string expected_params(R"(
    {
      "metadata":{
        "origin":"https://brave.com"
      },
      "transactions":[
        "AQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAEDoTNZW3PS2dRMn6vIKJadRsVHGCzRbI8EOvvXPsmsn8X/4OT1Xu4XhM4oUvnby2eebttd+Y+Gz6yzTEMGqaSVJgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAg79TyWzB3v+wQ4jR2yoGqfCJjrmpBhFXewYqN6JAeFsBAgIAAQwCAAAAgJaYAAAAAAA="
      ],
      "userAccount":"BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"
    }
  )");

  // OK: Params for Solana TransactionInfo is encoded correctly.
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsSolanaTransactionInfoCustomOrigin) {
  auto tx_info = GetCannedScanSolanaTransactionParams("https://example.com");
  auto params = solana::EncodeScanTransactionParams(*tx_info, kSolFromAddress);

  std::string expected_params(R"(
    {
      "metadata":{
        "origin":"https://example.com"
      },
      "transactions":[
        "AQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAEDoTNZW3PS2dRMn6vIKJadRsVHGCzRbI8EOvvXPsmsn8X/4OT1Xu4XhM4oUvnby2eebttd+Y+Gz6yzTEMGqaSVJgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAg79TyWzB3v+wQ4jR2yoGqfCJjrmpBhFXewYqN6JAeFsBAgIAAQwCAAAAgJaYAAAAAAA="
      ],
      "userAccount":"BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"
    }
  )");

  // OK: Params for Solana TransactionInfo is encoded correctly.
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsSolanaSignAllTransactionsRequestDefaultOrigin) {
  auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);

  auto parsed = MakeSolanaSignAllTransactionsRequest(tx_info);
  auto params = solana::EncodeScanTransactionParams(*parsed, kSolFromAddress);

  std::string expected_params(R"(
    {
      "metadata":{
        "origin":"https://brave.com"
      },
      "transactions":[
        "AQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAEDoTNZW3PS2dRMn6vIKJadRsVHGCzRbI8EOvvXPsmsn8X/4OT1Xu4XhM4oUvnby2eebttd+Y+Gz6yzTEMGqaSVJgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAg79TyWzB3v+wQ4jR2yoGqfCJjrmpBhFXewYqN6JAeFsBAgIAAQwCAAAAgJaYAAAAAAA="
      ],
      "userAccount":"BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"
    }
  )");

  // OK: Params for Solana TransactionInfo is encoded correctly.
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsSolanaSignAllTransactionsRequestCustomOrigin) {
  auto tx_info = GetCannedScanSolanaTransactionParams("https://example.com");

  auto parsed = MakeSolanaSignAllTransactionsRequest(tx_info);
  auto params = solana::EncodeScanTransactionParams(*parsed, kSolFromAddress);

  std::string expected_params(R"(
    {
      "metadata":{
        "origin":"https://example.com"
      },
      "transactions":[
        "AQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAEDoTNZW3PS2dRMn6vIKJadRsVHGCzRbI8EOvvXPsmsn8X/4OT1Xu4XhM4oUvnby2eebttd+Y+Gz6yzTEMGqaSVJgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAg79TyWzB3v+wQ4jR2yoGqfCJjrmpBhFXewYqN6JAeFsBAgIAAQwCAAAAgJaYAAAAAAA="
      ],
      "userAccount":"BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"
    }
  )");

  // OK: Params for Solana TransactionInfo is encoded correctly.
  ASSERT_TRUE(params);
  EXPECT_THAT(*params, base::test::IsJson(expected_params));
}

TEST(SimulationRequestHelperUnitTest,
     EncodeScanTransactionParamsSolanaInvalidTxData) {
  auto tx_info =
      GetCannedScanEVMTransactionParams(false, true, false, std::nullopt);
  auto params = solana::EncodeScanTransactionParams(*tx_info, kSolFromAddress);

  // KO: Invalid tx data is not encoded.
  EXPECT_FALSE(params);
}

TEST(SimulationRequestHelperUnitTest, HasEmptyRecentBlockhashSolana) {
  {
    auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
    EXPECT_FALSE(solana::HasEmptyRecentBlockhash(*tx_info));
  }

  {
    auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
    tx_info->tx_data_union->get_solana_tx_data()->recent_blockhash = "";
    EXPECT_TRUE(solana::HasEmptyRecentBlockhash(*tx_info));
  }

  {
    auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
    auto parsed_all = MakeSolanaSignAllTransactionsRequest(tx_info);
    EXPECT_FALSE(solana::HasEmptyRecentBlockhash(*parsed_all));
  }

  {
    auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
    tx_info->tx_data_union->get_solana_tx_data()->recent_blockhash = "";
    auto parsed_all = MakeSolanaSignAllTransactionsRequest(tx_info);
    EXPECT_TRUE(solana::HasEmptyRecentBlockhash(*parsed_all));
  }
}

TEST(SimulationRequestHelperDeathTest,
     HasEmptyRecentBlockhashSolanaNonSolanaTx) {
  auto tx_info =
      GetCannedScanEVMTransactionParams(false, true, false, std::nullopt);
  EXPECT_CHECK_DEATH(solana::HasEmptyRecentBlockhash(*tx_info));
}

TEST(SimulationRequestHelperUnitTest, PopulateRecentBlockhashSolana) {
  {
    // Recent blockhash is populated if the value in SolanaTxData is empty.
    auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
    tx_info->tx_data_union->get_solana_tx_data()->recent_blockhash = "";
    solana::PopulateRecentBlockhash(
        *tx_info, "5XTGS1cRXen7tvnhzNAhTLAeyLTi32TzoQpLW6oJPDPA");
    EXPECT_EQ(tx_info->tx_data_union->get_solana_tx_data()->recent_blockhash,
              "5XTGS1cRXen7tvnhzNAhTLAeyLTi32TzoQpLW6oJPDPA");
  }

  {
    // Recent blockhash is NOT populated if the value in SolanaTxData is not
    // empty.
    auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
    solana::PopulateRecentBlockhash(
        *tx_info, "5XTGS1cRXen7tvnhzNAhTLAeyLTi32TzoQpLW6oJPDPA");
    EXPECT_EQ(tx_info->tx_data_union->get_solana_tx_data()->recent_blockhash,
              "9sHcv6xwn9YkB8nxTUGKDwPwNnmqVp5oAXxU8Fdkm4J6");
  }

  {
    // Recent blockhash is populated if the value in SolanaTxData is empty.
    auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
    tx_info->tx_data_union->get_solana_tx_data()->recent_blockhash = "";
    auto parsed_all = MakeSolanaSignAllTransactionsRequest(tx_info);
    solana::PopulateRecentBlockhash(
        *parsed_all, "5XTGS1cRXen7tvnhzNAhTLAeyLTi32TzoQpLW6oJPDPA");
    EXPECT_EQ(parsed_all->tx_datas[0]->recent_blockhash,
              "5XTGS1cRXen7tvnhzNAhTLAeyLTi32TzoQpLW6oJPDPA");
  }

  {
    // Recent blockhash is NOT populated if the value in SolanaTxData is not
    // empty.
    auto tx_info = GetCannedScanSolanaTransactionParams(std::nullopt);
    auto parsed_all = MakeSolanaSignAllTransactionsRequest(tx_info);
    solana::PopulateRecentBlockhash(
        *parsed_all, "5XTGS1cRXen7tvnhzNAhTLAeyLTi32TzoQpLW6oJPDPA");
    EXPECT_EQ(parsed_all->tx_datas[0]->recent_blockhash,
              "9sHcv6xwn9YkB8nxTUGKDwPwNnmqVp5oAXxU8Fdkm4J6");
  }
}

TEST(SimulationRequestHelperUnitTest, EncodeSimulateV1Call) {
  for (bool eip1559 : {false, true}) {
    SCOPED_TRACE(eip1559);

    auto call = evm::EncodeSimulateV1Call(*GetCannedScanEVMTransactionParams(
        eip1559, false, false, std::nullopt));
    ASSERT_TRUE(call);
    EXPECT_EQ(*call, base::test::ParseJsonDict(R"({
      "from": "0xa92D461a9a988A7f11ec285d39783A637Fdd6ba4",
      "to": "0x3535353535353535353535353535353535353535",
      "value": "0xde0b6b3a7640000",
      "data": "0x0a",
      "gas": "0x5208"
    })"));

    // Plain sends have no data.
    call = evm::EncodeSimulateV1Call(
        *GetCannedScanEVMTransactionParams(eip1559, true, false, std::nullopt));
    ASSERT_TRUE(call);
    EXPECT_FALSE(call->contains("data"));

    // Contract deployments have no recipient.
    call = evm::EncodeSimulateV1Call(
        *GetCannedScanEVMTransactionParams(eip1559, false, true, std::nullopt));
    ASSERT_TRUE(call);
    EXPECT_FALSE(call->contains("to"));
    EXPECT_EQ(call->FindStr("data"), "0x0a");
  }

  EXPECT_FALSE(evm::EncodeSimulateV1Call(
      *GetCannedScanSolanaTransactionParams(std::nullopt)));
}

TEST(SimulationRequestHelperUnitTest, EncodeSimulateV1ProbedBlock) {
  constexpr char kAccount[] = "0xd8da6bf26964af9d7eed9e03e53415d37aa96045";
  constexpr char kAccountWord[] =
      "000000000000000000000000d8da6bf26964af9d7eed9e03e53415d37aa96045";
  constexpr char kRouter[] = "0x7a250d5630b4cf539739df2c5dacb4c659f2488d";
  constexpr char kRouterWord[] =
      "0000000000000000000000007a250d5630b4cf539739df2c5dacb4c659f2488d";
  constexpr char kToken[] = "0xa0b86991c6218b36c1d19d4a2e9eb0ce3606eb48";
  constexpr char kNft[] = "0xbc4ca0eda7647a8ab7c2061c2e118a18a936f13d";
  constexpr char kMultiToken[] = "0x76be3b62873462d2142405439777e971754e8e77";
  constexpr char kProbeContract[] =
      "0x00000000000000000000000000000000005714c0";
  const auto tx_call = base::test::ParseJsonDict(R"({
      "from": "0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
      "to": "0x7a250d5630b4cf539739df2c5dacb4c659f2488d"
    })");
  auto block = evm::EncodeSimulateV1ProbedBlock(
      tx_call.Clone(),
      {{mojom::EvmSimulationAssetKind::kErc20, kToken},
       {mojom::EvmSimulationAssetKind::kErc20, kToken, 0, kRouter},
       {mojom::EvmSimulationAssetKind::kErc721, kNft, 0x2a},
       {mojom::EvmSimulationAssetKind::kErc1155, kMultiToken, 0x1}},
      kAccount);
  ASSERT_TRUE(block);

  // The block places the probe contract.
  const auto* overrides = block->FindDict("stateOverrides");
  ASSERT_TRUE(overrides);
  ASSERT_EQ(overrides->size(), 1u);
  const auto* code = overrides->FindDict(kProbeContract);
  ASSERT_TRUE(code);
  const auto bytecode = code->FindStr("code");
  ASSERT_TRUE(bytecode);
  EXPECT_TRUE(bytecode->starts_with("0x60003560601c"));

  // Each probe calls it with the target followed by the call: balanceOf,
  // allowance, ownerOf and ERC-1155 balanceOf. They run before and after the
  // transaction.
  auto probe = [&](std::initializer_list<std::string_view> data) {
    return base::DictValue()
        .Set("from", "0x0000000000000000000000000000000000000000")
        .Set("to", kProbeContract)
        .Set("data", base::StrCat(data))
        .Set("gas", "0x186a0");
  };
  base::ListValue probes;
  probes.Append(probe({kToken, "70a08231", kAccountWord}));
  probes.Append(probe({kToken, "dd62ed3e", kAccountWord, kRouterWord}));
  probes.Append(probe(
      {kNft, "6352211e",
       "000000000000000000000000000000000000000000000000000000000000002a"}));
  probes.Append(probe(
      {kMultiToken, "00fdd58e", kAccountWord,
       "0000000000000000000000000000000000000000000000000000000000000001"}));
  auto expected = probes.Clone();
  expected.Append(tx_call.Clone());
  for (auto& item : probes) {
    expected.Append(std::move(item));
  }
  const auto* calls = block->FindList("calls");
  ASSERT_TRUE(calls);
  EXPECT_EQ(*calls, expected);

  EXPECT_FALSE(evm::EncodeSimulateV1ProbedBlock(
      tx_call.Clone(), {{mojom::EvmSimulationAssetKind::kErc20, kToken}},
      "not an address"));
  EXPECT_FALSE(evm::EncodeSimulateV1ProbedBlock(
      tx_call.Clone(), {{mojom::EvmSimulationAssetKind::kErc20, "0x1"}},
      kAccount));
  EXPECT_FALSE(evm::EncodeSimulateV1ProbedBlock(
      tx_call.Clone(), {{mojom::EvmSimulationAssetKind::kNative, ""}},
      kAccount));
}

}  // namespace brave_wallet
