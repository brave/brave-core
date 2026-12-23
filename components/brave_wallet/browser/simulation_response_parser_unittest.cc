/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/simulation_response_parser.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/strings/string_util.h"
#include "base/test/values_test_util.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/hash_utils.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

using base::test::ParseJson;

namespace brave_wallet {

// Example from https://docs.blowfish.xyz/reference/scan-transactions-evm
TEST(SimulationResponseParserUnitTest, ParseEvmSwapSynForUsdc) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "simulationResults":{
        "aggregated":{
          "expectedStateChanges":{
            "0x06924592cdf28acd3c1d23c37875c6c6a667bdf7":[
              {
                "humanReadableDiff":"Send 5523.75078 SYN",
                "rawInfo":{
                  "kind":"ERC20_TRANSFER",
                  "data":{
                    "amount":{
                      "before":"5523750784922050828352",
                      "after":"0"
                    },
                    "counterparty":{
                      "kind":"ACCOUNT",
                      "address":"0x4a86c01d67965f8cb3d0aaa2c655705e64097c31"
                    },
                    "asset":{
                      "address":"0x0f2d719407fdbeff09d87557abb7232601fd9f29",
                      "symbol":"SYN",
                      "name":"Synapse",
                      "decimals":"18",
                      "verified":true,
                      "lists":[
                        "COINGECKO",
                        "ONE_INCH",
                        "UNISWAP"
                      ],
                      "imageUrl":"https://syn.png",
                      "price":{
                        "source":"Coingecko",
                        "updatedAt":"1689251218",
                        "dollarValuePerToken":"0.645586"
                      }
                    }
                  }
                }
              },
              {
                "humanReadableDiff":"Receive 7975.46196 USDC",
                "rawInfo":{
                  "kind":"ERC20_TRANSFER",
                  "data":{
                    "amount":{
                      "before":"0",
                      "after":"7975461958"
                    },
                    "counterparty":{
                      "kind":"ACCOUNT",
                      "address":"0x397ff1542f962076d0bfe58ea045ffa2d347aca0"
                    },
                    "asset":{
                      "address":"0xa0b86991c6218b36c1d19d4a2e9eb0ce3606eb48",
                      "symbol":"USDC",
                      "name":"USDCoin",
                      "decimals":"6",
                      "verified":true,
                      "lists":[
                        "COINGECKO",
                        "ZERION",
                        "ONE_INCH",
                        "UNISWAP",
                        "MY_CRYPTO_API",
                        "KLEROS_TOKENS"
                      ],
                      "imageUrl":"https://usdc.png",
                      "price":{
                        "source":"Coingecko",
                        "updatedAt":"1689251215",
                        "dollarValuePerToken":"0.999694"
                      }
                    }
                  }
                }
              },
              {
                "humanReadableDiff":"Approve to transfer any amount of your SYN",
                "rawInfo":{
                  "kind":"ERC20_APPROVAL",
                  "data":{
                    "spender":{
                      "kind":"ACCOUNT",
                      "address":"0xd9e1ce17f2641f24ae83637ab66a2cca9c378b9f"
                    },
                    "amount":{
                      "before":"115792089237316195423570985008687907853269984665640564039457584007913129639935",
                      "after":"115792089237316195423570985008687907853269984665640564033933833222991078811583"
                    },
                    "owner":{
                      "kind":"ACCOUNT",
                      "address":"0x06924592cdf28acd3c1d23c37875c6c6a667bdf7"
                    },
                    "asset":{
                      "address":"0x0f2d719407fdbeff09d87557abb7232601fd9f29",
                      "symbol":"SYN",
                      "name":"Synapse",
                      "decimals":"18",
                      "verified":true,
                      "lists":[
                        "COINGECKO",
                        "ONE_INCH",
                        "UNISWAP"
                      ],
                      "imageUrl":"https://syn.png",
                      "price":{
                        "source":"Coingecko",
                        "updatedAt":"1689251218",
                        "dollarValuePerToken":"0.645586"
                      }
                    }
                  }
                }
              }
            ]
          },
          "error":null,
          "userAccount":"0x06924592cdf28acd3c1d23c37875c6c6a667bdf7"
        }
      }
    }
  )");
  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0x06924592cdf28acd3c1d23c37875c6c6a667bdf7");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action, mojom::BlowfishSuggestedAction::kNone);
  EXPECT_EQ(simulation_response->warnings.size(), 0u);
  EXPECT_FALSE(simulation_response->error);
  ASSERT_EQ(simulation_response->expected_state_changes.size(), 3u);

  const auto& state_change_0 =
      simulation_response->expected_state_changes.at(0);

  EXPECT_EQ(state_change_0->human_readable_diff, "Send 5523.75078 SYN");
  EXPECT_EQ(state_change_0->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kErc20Transfer);
  ASSERT_TRUE(state_change_0->raw_info->data->is_erc20_transfer_data());
  const auto& state_change_0_raw_info =
      state_change_0->raw_info->data->get_erc20_transfer_data();
  EXPECT_EQ(state_change_0_raw_info->amount->before, "5523750784922050828352");
  EXPECT_EQ(state_change_0_raw_info->amount->after, "0");
  ASSERT_TRUE(state_change_0_raw_info->counterparty);
  EXPECT_EQ(state_change_0_raw_info->counterparty->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_0_raw_info->counterparty->address,
            "0x4a86c01d67965f8cb3d0aaa2c655705e64097c31");
  ASSERT_TRUE(state_change_0_raw_info->asset);
  EXPECT_EQ(state_change_0_raw_info->asset->address,
            "0x0f2d719407fdbeff09d87557abb7232601fd9f29");
  EXPECT_EQ(state_change_0_raw_info->asset->symbol, "SYN");
  EXPECT_EQ(state_change_0_raw_info->asset->name, "Synapse");
  EXPECT_EQ(state_change_0_raw_info->asset->decimals, 18);
  EXPECT_TRUE(state_change_0_raw_info->asset->verified);
  ASSERT_EQ(state_change_0_raw_info->asset->lists.size(), 3u);
  EXPECT_EQ(state_change_0_raw_info->asset->lists.at(0), "COINGECKO");
  EXPECT_EQ(state_change_0_raw_info->asset->lists.at(1), "ONE_INCH");
  EXPECT_EQ(state_change_0_raw_info->asset->lists.at(2), "UNISWAP");
  EXPECT_EQ(state_change_0_raw_info->asset->image_url, "https://syn.png");
  EXPECT_EQ(state_change_0_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_0_raw_info->asset->price->last_updated_at,
            "1689251218");
  EXPECT_EQ(state_change_0_raw_info->asset->price->dollar_value_per_token,
            "0.645586");

  const auto& state_change_1 =
      simulation_response->expected_state_changes.at(1);
  EXPECT_EQ(state_change_1->human_readable_diff, "Receive 7975.46196 USDC");
  EXPECT_EQ(state_change_1->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kErc20Transfer);
  ASSERT_TRUE(state_change_1->raw_info->data->is_erc20_transfer_data());
  const auto& state_change_1_raw_info =
      state_change_1->raw_info->data->get_erc20_transfer_data();
  EXPECT_EQ(state_change_1_raw_info->amount->before, "0");
  EXPECT_EQ(state_change_1_raw_info->amount->after, "7975461958");
  ASSERT_TRUE(state_change_1_raw_info->counterparty);
  EXPECT_EQ(state_change_1_raw_info->counterparty->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_1_raw_info->counterparty->address,
            "0x397ff1542f962076d0bfe58ea045ffa2d347aca0");
  ASSERT_TRUE(state_change_1_raw_info->asset);
  EXPECT_EQ(state_change_1_raw_info->asset->address,
            "0xa0b86991c6218b36c1d19d4a2e9eb0ce3606eb48");
  EXPECT_EQ(state_change_1_raw_info->asset->symbol, "USDC");
  EXPECT_EQ(state_change_1_raw_info->asset->name, "USDCoin");
  EXPECT_EQ(state_change_1_raw_info->asset->decimals, 6);
  EXPECT_TRUE(state_change_1_raw_info->asset->verified);
  ASSERT_EQ(state_change_1_raw_info->asset->lists.size(), 6u);
  EXPECT_EQ(state_change_1_raw_info->asset->lists.at(0), "COINGECKO");
  EXPECT_EQ(state_change_1_raw_info->asset->lists.at(1), "ZERION");
  EXPECT_EQ(state_change_1_raw_info->asset->lists.at(2), "ONE_INCH");
  EXPECT_EQ(state_change_1_raw_info->asset->lists.at(3), "UNISWAP");
  EXPECT_EQ(state_change_1_raw_info->asset->lists.at(4), "MY_CRYPTO_API");
  EXPECT_EQ(state_change_1_raw_info->asset->lists.at(5), "KLEROS_TOKENS");
  EXPECT_EQ(state_change_1_raw_info->asset->image_url, "https://usdc.png");
  EXPECT_EQ(state_change_1_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_1_raw_info->asset->price->last_updated_at,
            "1689251215");
  EXPECT_EQ(state_change_1_raw_info->asset->price->dollar_value_per_token,
            "0.999694");

  const auto& state_change_2 =
      simulation_response->expected_state_changes.at(2);
  EXPECT_EQ(state_change_2->human_readable_diff,
            "Approve to transfer any amount of your SYN");
  EXPECT_EQ(state_change_2->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kErc20Approval);
  ASSERT_TRUE(state_change_2->raw_info->data->is_erc20_approval_data());
  const auto& state_change_2_raw_info =
      state_change_2->raw_info->data->get_erc20_approval_data();
  EXPECT_EQ(state_change_2_raw_info->amount->before,
            "115792089237316195423570985008687907853269984665640564039457584007"
            "913129639935");
  EXPECT_EQ(state_change_2_raw_info->amount->after,
            "115792089237316195423570985008687907853269984665640564033933833222"
            "991078811583");
  ASSERT_TRUE(state_change_2_raw_info->spender);
  EXPECT_EQ(state_change_2_raw_info->spender->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_2_raw_info->spender->address,
            "0xd9e1ce17f2641f24ae83637ab66a2cca9c378b9f");
  ASSERT_TRUE(state_change_2_raw_info->owner);
  EXPECT_EQ(state_change_2_raw_info->owner->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_2_raw_info->owner->address,
            "0x06924592cdf28acd3c1d23c37875c6c6a667bdf7");
  ASSERT_TRUE(state_change_2_raw_info->asset);
  EXPECT_EQ(state_change_2_raw_info->asset->address,
            "0x0f2d719407fdbeff09d87557abb7232601fd9f29");
  EXPECT_EQ(state_change_2_raw_info->asset->symbol, "SYN");
  EXPECT_EQ(state_change_2_raw_info->asset->name, "Synapse");
  EXPECT_EQ(state_change_2_raw_info->asset->decimals, 18);
  EXPECT_TRUE(state_change_2_raw_info->asset->verified);
  ASSERT_EQ(state_change_2_raw_info->asset->lists.size(), 3u);
  EXPECT_EQ(state_change_2_raw_info->asset->lists.at(0), "COINGECKO");
  EXPECT_EQ(state_change_2_raw_info->asset->lists.at(1), "ONE_INCH");
  EXPECT_EQ(state_change_2_raw_info->asset->lists.at(2), "UNISWAP");
  EXPECT_EQ(state_change_2_raw_info->asset->image_url, "https://syn.png");
  EXPECT_EQ(state_change_2_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_2_raw_info->asset->price->last_updated_at,
            "1689251218");
  EXPECT_EQ(state_change_2_raw_info->asset->price->dollar_value_per_token,
            "0.645586");
}

// Example from https://docs.blowfish.xyz/reference/scan-transactions-evm
TEST(SimulationResponseParserUnitTest, ParseEvmErc20ApprovalMalicious) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"BLOCK",
      "warnings":[
        {
          "kind":"KNOWN_MALICIOUS",
          "message":"We believe this transaction is malicious and unsafe to sign. Approving may lead to loss of funds.",
          "severity":"CRITICAL"
        }
      ],
      "simulationResults":{
        "aggregated":{
          "error":null,
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045":[
              {
                "humanReadableDiff":"Approve to transfer up to 1000 USDT",
                "rawInfo":{
                  "kind":"ERC20_APPROVAL",
                  "data":{
                    "amount":{
                      "after":"1000000000",
                      "before":"0"
                    },
                    "asset":{
                      "address":"0xdac17f958d2ee523a2206206994597c13d831ec7",
                      "name":"Tether USD",
                      "decimals":"6",
                      "lists":[
                        "COINGECKO",
                        "ZERION",
                        "ONE_INCH",
                        "UNISWAP",
                        "MY_CRYPTO_API",
                        "KLEROS_TOKENS"
                      ],
                      "symbol":"USDT",
                      "verified":true,
                      "imageUrl":"https://usdt.png",
                      "price":{
                        "source":"Coingecko",
                        "updatedAt":"1679331222",
                        "dollarValuePerToken":"0.99"
                      }
                    },
                    "owner":{
                      "address":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
                      "kind":"ACCOUNT"
                    },
                    "spender":{
                      "address":"0x1d5071048370df50839c8879cdf5144ace4b3b3b",
                      "kind":"ACCOUNT"
                    }
                  }
                }
              }
            ]
          },
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045"
        }
      }
    }
  )");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action,
            mojom::BlowfishSuggestedAction::kBlock);
  ASSERT_EQ(simulation_response->warnings.size(), 1u);
  EXPECT_EQ(simulation_response->warnings.at(0)->kind,
            mojom::BlowfishWarningKind::kKnownMalicious);
  EXPECT_EQ(simulation_response->warnings.at(0)->message,
            "We believe this transaction is malicious and unsafe to sign. "
            "Approving may lead to loss of funds.");
  EXPECT_EQ(simulation_response->warnings.at(0)->severity,
            mojom::BlowfishWarningSeverity::kCritical);
  EXPECT_FALSE(simulation_response->error);
  ASSERT_EQ(simulation_response->expected_state_changes.size(), 1u);

  const auto& state_change = simulation_response->expected_state_changes.at(0);
  EXPECT_EQ(state_change->human_readable_diff,
            "Approve to transfer up to 1000 USDT");
  EXPECT_EQ(state_change->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kErc20Approval);
  ASSERT_TRUE(state_change->raw_info->data->is_erc20_approval_data());
  const auto& state_change_raw_info =
      state_change->raw_info->data->get_erc20_approval_data();
  EXPECT_EQ(state_change_raw_info->amount->before, "0");
  EXPECT_EQ(state_change_raw_info->amount->after, "1000000000");
  ASSERT_TRUE(state_change_raw_info->spender);
  EXPECT_EQ(state_change_raw_info->spender->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_raw_info->spender->address,
            "0x1d5071048370df50839c8879cdf5144ace4b3b3b");
  ASSERT_TRUE(state_change_raw_info->owner);
  EXPECT_EQ(state_change_raw_info->owner->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_raw_info->owner->address,
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  ASSERT_TRUE(state_change_raw_info->asset);
  EXPECT_EQ(state_change_raw_info->asset->address,
            "0xdac17f958d2ee523a2206206994597c13d831ec7");
  EXPECT_EQ(state_change_raw_info->asset->symbol, "USDT");
  EXPECT_EQ(state_change_raw_info->asset->name, "Tether USD");
  EXPECT_EQ(state_change_raw_info->asset->decimals, 6);
  EXPECT_TRUE(state_change_raw_info->asset->verified);
  ASSERT_EQ(state_change_raw_info->asset->lists.size(), 6u);
  EXPECT_EQ(state_change_raw_info->asset->lists.at(0), "COINGECKO");
  EXPECT_EQ(state_change_raw_info->asset->lists.at(1), "ZERION");
  EXPECT_EQ(state_change_raw_info->asset->lists.at(2), "ONE_INCH");
  EXPECT_EQ(state_change_raw_info->asset->lists.at(3), "UNISWAP");
  EXPECT_EQ(state_change_raw_info->asset->lists.at(4), "MY_CRYPTO_API");
  EXPECT_EQ(state_change_raw_info->asset->lists.at(5), "KLEROS_TOKENS");
  EXPECT_EQ(state_change_raw_info->asset->image_url, "https://usdt.png");
  EXPECT_EQ(state_change_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_raw_info->asset->price->last_updated_at, "1679331222");
  EXPECT_EQ(state_change_raw_info->asset->price->dollar_value_per_token,
            "0.99");
}

// Example from https://docs.blowfish.xyz/reference/scan-transactions-evm
TEST(SimulationResponseParserUnitTest, ParseEvmBuyErc721NftWithEth) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "simulationResults":{
        "aggregated":{
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045":[
              {
                "humanReadableDiff":"Receive PudgyPenguins #7238",
                "rawInfo":{
                  "kind":"ERC721_TRANSFER",
                  "data":{
                    "amount":{
                      "after":"1",
                      "before":"0"
                    },
                    "metadata":{
                      "rawImageUrl":"https://pudgy-penguins.png"
                    },
                    "tokenId":"7238",
                    "asset":{
                      "address":"0xbd3531da5cf5857e7cfaa92426877b022e612cf8",
                      "name":"PudgyPenguins",
                      "collection":"PudgyPenguins",
                      "symbol":"PPG",
                      "price":{
                        "source":"Simplehash",
                        "updatedAt":"1679331222",
                        "dollarValuePerToken":"594.99"
                      }
                    },
                    "counterparty":{
                      "kind":"ACCOUNT",
                      "address":"0x06924592cdf28acd3c1d23c37875c6c6a667bdf7"
                    }
                  }
                }
              },
              {
                "humanReadableDiff":"Send 3.181 ETH",
                "rawInfo":{
                  "kind":"NATIVE_ASSET_TRANSFER",
                  "data":{
                    "amount":{
                      "after":"998426264937289938488",
                      "before":"1001607264937289938488"
                    },
                    "contract":{
                      "address":"0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
                      "kind":"ACCOUNT"
                    },
                    "asset":{
                      "address":"0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
                      "symbol":"ETH",
                      "name":"Ether",
                      "decimals":"18",
                      "verified":true,
                      "imageUrl":"https//eth.png",
                      "price":{
                        "source":"Coingecko",
                        "updatedAt":"1681958792",
                        "dollarValuePerToken":"1945.92"
                      }
                    },
                    "counterparty":{
                      "kind":"ACCOUNT",
                      "address":"0x06924592cdf28acd3c1d23c37875c6c6a667bdf7"
                    }
                  }
                }
              }
            ]
          },
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
          "error":null
        }
      }
    }
  )");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action, mojom::BlowfishSuggestedAction::kNone);
  EXPECT_EQ(simulation_response->warnings.size(), 0u);
  EXPECT_FALSE(simulation_response->error);
  ASSERT_EQ(simulation_response->expected_state_changes.size(), 2u);

  const auto& state_change_0 =
      simulation_response->expected_state_changes.at(0);
  EXPECT_EQ(state_change_0->human_readable_diff, "Receive PudgyPenguins #7238");
  EXPECT_EQ(state_change_0->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kErc721Transfer);
  ASSERT_TRUE(state_change_0->raw_info->data->is_erc721_transfer_data());
  const auto& state_change_0_raw_info =
      state_change_0->raw_info->data->get_erc721_transfer_data();
  EXPECT_EQ(state_change_0_raw_info->amount->before, "0");
  EXPECT_EQ(state_change_0_raw_info->amount->after, "1");
  EXPECT_EQ(state_change_0_raw_info->metadata->raw_image_url,
            "https://pudgy-penguins.png");
  ASSERT_TRUE(state_change_0_raw_info->counterparty);
  EXPECT_EQ(state_change_0_raw_info->counterparty->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_0_raw_info->counterparty->address,
            "0x06924592cdf28acd3c1d23c37875c6c6a667bdf7");
  ASSERT_TRUE(state_change_0_raw_info->asset);
  EXPECT_EQ(state_change_0_raw_info->asset->address,
            "0xbd3531da5cf5857e7cfaa92426877b022e612cf8");
  EXPECT_EQ(state_change_0_raw_info->asset->symbol, "PPG");
  EXPECT_EQ(state_change_0_raw_info->asset->name, "PudgyPenguins");
  EXPECT_EQ(state_change_0_raw_info->asset->collection, "PudgyPenguins");
  EXPECT_EQ(state_change_0_raw_info->asset->token_id, "7238");
  EXPECT_EQ(state_change_0_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kSimplehash);
  EXPECT_EQ(state_change_0_raw_info->asset->price->last_updated_at,
            "1679331222");
  EXPECT_EQ(state_change_0_raw_info->asset->price->dollar_value_per_token,
            "594.99");

  const auto& state_change_1 =
      simulation_response->expected_state_changes.at(1);
  EXPECT_EQ(state_change_1->human_readable_diff, "Send 3.181 ETH");
  EXPECT_EQ(state_change_1->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kNativeAssetTransfer);
  ASSERT_TRUE(state_change_1->raw_info->data->is_native_asset_transfer_data());
  const auto& state_change_1_raw_info =
      state_change_1->raw_info->data->get_native_asset_transfer_data();
  EXPECT_EQ(state_change_1_raw_info->amount->before, "1001607264937289938488");
  EXPECT_EQ(state_change_1_raw_info->amount->after, "998426264937289938488");
  ASSERT_TRUE(state_change_1_raw_info->counterparty);
  EXPECT_EQ(state_change_1_raw_info->counterparty->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_1_raw_info->counterparty->address,
            "0x06924592cdf28acd3c1d23c37875c6c6a667bdf7");
  ASSERT_TRUE(state_change_1_raw_info->asset);
  EXPECT_EQ(state_change_1_raw_info->asset->address,
            "0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee");
  EXPECT_EQ(state_change_1_raw_info->asset->symbol, "ETH");
  EXPECT_EQ(state_change_1_raw_info->asset->name, "Ether");
  EXPECT_EQ(state_change_1_raw_info->asset->decimals, 18);
  EXPECT_TRUE(state_change_1_raw_info->asset->verified);
  ASSERT_EQ(state_change_1_raw_info->asset->lists.size(), 0u);
  EXPECT_EQ(state_change_1_raw_info->asset->image_url, "https//eth.png");
  EXPECT_EQ(state_change_1_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_1_raw_info->asset->price->last_updated_at,
            "1681958792");
  EXPECT_EQ(state_change_1_raw_info->asset->price->dollar_value_per_token,
            "1945.92");
}

// Example from https://docs.blowfish.xyz/reference/scan-transactions-evm
TEST(SimulationResponseParserUnitTest, ParseEvmErc721ApprovalForAll) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"WARN",
      "warnings":[
        {
          "kind":"UNLIMITED_ALLOWANCE_TO_NFTS",
          "message":"You are allowing this website to withdraw funds from your account in the future.",
          "severity":"WARNING"
        }
      ],
      "simulationResults":{
        "aggregated":{
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045":[
              {
                "humanReadableDiff":"Approve to transfer all your BoredApeYachtClub",
                "rawInfo":{
                  "kind":"ERC721_APPROVAL_FOR_ALL",
                  "data":{
                    "amount":{
                      "after":"115792089237316195423570985008687907853269984665640564039457584007913129639935",
                      "before":"0"
                    },
                    "owner":{
                      "address":"0x38191ca1307ebf67ca1a7caf5346dbd91d882ca6",
                      "kind":"ACCOUNT"
                    },
                    "spender":{
                      "address":"0x1e0049783f008a0085193e00003d00cd54003c71",
                      "kind":"ACCOUNT"
                    },
                    "asset":{
                      "address":"0xbc4ca0eda7647a8ab7c2061c2e118a18a936f13d",
                      "name":"BoredApeYachtClub",
                      "collection":"BoredApeYachtClub",
                      "symbol":"BAYC",
                      "price":{
                        "source":"Simplehash",
                        "updatedAt":"1679331222",
                        "dollarValuePerToken":"7865.43"
                      }
                    }
                  }
                }
              }
            ]
          },
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
          "error":null
        }
      }
    }
  )");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action, mojom::BlowfishSuggestedAction::kWarn);
  ASSERT_EQ(simulation_response->warnings.size(), 1u);
  EXPECT_EQ(simulation_response->warnings.at(0)->kind,
            mojom::BlowfishWarningKind::kUnlimitedAllowanceToNfts);
  EXPECT_EQ(simulation_response->warnings.at(0)->message,
            "You are allowing this website to withdraw funds from your account "
            "in the future.");
  EXPECT_EQ(simulation_response->warnings.at(0)->severity,
            mojom::BlowfishWarningSeverity::kWarning);
  EXPECT_FALSE(simulation_response->error);
  ASSERT_EQ(simulation_response->expected_state_changes.size(), 1u);

  const auto& state_change = simulation_response->expected_state_changes.at(0);
  EXPECT_EQ(state_change->human_readable_diff,
            "Approve to transfer all your BoredApeYachtClub");
  EXPECT_EQ(state_change->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kErc721ApprovalForAll);
  ASSERT_TRUE(state_change->raw_info->data->is_erc721_approval_for_all_data());
  const auto& state_change_raw_info =
      state_change->raw_info->data->get_erc721_approval_for_all_data();
  EXPECT_EQ(state_change_raw_info->amount->before, "0");
  EXPECT_EQ(state_change_raw_info->amount->after,
            "115792089237316195423570985008687907853269984665640564039457584007"
            "913129639935");
  ASSERT_TRUE(state_change_raw_info->owner);
  EXPECT_EQ(state_change_raw_info->owner->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_raw_info->owner->address,
            "0x38191ca1307ebf67ca1a7caf5346dbd91d882ca6");
  ASSERT_TRUE(state_change_raw_info->spender);
  EXPECT_EQ(state_change_raw_info->spender->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_raw_info->spender->address,
            "0x1e0049783f008a0085193e00003d00cd54003c71");
  ASSERT_TRUE(state_change_raw_info->asset);
  EXPECT_EQ(state_change_raw_info->asset->address,
            "0xbc4ca0eda7647a8ab7c2061c2e118a18a936f13d");
  EXPECT_EQ(state_change_raw_info->asset->symbol, "BAYC");
  EXPECT_EQ(state_change_raw_info->asset->name, "BoredApeYachtClub");
  EXPECT_EQ(state_change_raw_info->asset->collection, "BoredApeYachtClub");
  EXPECT_EQ(state_change_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kSimplehash);
  EXPECT_EQ(state_change_raw_info->asset->price->last_updated_at, "1679331222");
  EXPECT_EQ(state_change_raw_info->asset->price->dollar_value_per_token,
            "7865.43");
}

// Example from https://docs.blowfish.xyz/reference/scan-transactions-evm
TEST(SimulationResponseParserUnitTest, ParseEvmErc721Approval) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "simulationResults":{
        "aggregated":{
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045":[
              {
                "humanReadableDiff":"Approve to transfer BoredApeYachtClub",
                "rawInfo":{
                  "kind":"ERC721_APPROVAL",
                  "data":{
                    "amount":{
                      "after":"1",
                      "before":"0"
                    },
                    "metadata":{
                      "rawImageUrl":"https://bayc.png"
                    },
                    "owner":{
                      "address":"0xed2ab4948ba6a909a7751dec4f34f303eb8c7236",
                      "kind":"ACCOUNT"
                    },
                    "spender":{
                      "address":"0x1e0049783f008a0085193e00003d00cd54003c71",
                      "kind":"ACCOUNT"
                    },
                    "tokenId":"6603",
                    "asset":{
                      "address":"0xbc4ca0eda7647a8ab7c2061c2e118a18a936f13d",
                      "name":"BoredApeYachtClub",
                      "collection":"BoredApeYachtClub",
                      "symbol":"BAYC",
                      "price":{
                        "source":"Simplehash",
                        "updatedAt":"1679331222",
                        "dollarValuePerToken":"7865.43"
                      }
                    }
                  }
                }
              }
            ]
          },
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
          "error":null
        }
      }
    }
  )");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action, mojom::BlowfishSuggestedAction::kNone);
  EXPECT_EQ(simulation_response->warnings.size(), 0u);
  EXPECT_FALSE(simulation_response->error);
  ASSERT_EQ(simulation_response->expected_state_changes.size(), 1u);

  const auto& state_change = simulation_response->expected_state_changes.at(0);
  EXPECT_EQ(state_change->human_readable_diff,
            "Approve to transfer BoredApeYachtClub");
  EXPECT_EQ(state_change->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kErc721Approval);
  ASSERT_TRUE(state_change->raw_info->data->is_erc721_approval_data());
  const auto& state_change_raw_info =
      state_change->raw_info->data->get_erc721_approval_data();
  EXPECT_EQ(state_change_raw_info->amount->before, "0");
  EXPECT_EQ(state_change_raw_info->amount->after, "1");
  EXPECT_EQ(state_change_raw_info->metadata->raw_image_url, "https://bayc.png");
  ASSERT_TRUE(state_change_raw_info->owner);
  EXPECT_EQ(state_change_raw_info->owner->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_raw_info->owner->address,
            "0xed2ab4948ba6a909a7751dec4f34f303eb8c7236");
  ASSERT_TRUE(state_change_raw_info->spender);
  EXPECT_EQ(state_change_raw_info->spender->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_raw_info->spender->address,
            "0x1e0049783f008a0085193e00003d00cd54003c71");
  ASSERT_TRUE(state_change_raw_info->asset);
  EXPECT_EQ(state_change_raw_info->asset->address,
            "0xbc4ca0eda7647a8ab7c2061c2e118a18a936f13d");
  EXPECT_EQ(state_change_raw_info->asset->symbol, "BAYC");
  EXPECT_EQ(state_change_raw_info->asset->name, "BoredApeYachtClub");
  EXPECT_EQ(state_change_raw_info->asset->collection, "BoredApeYachtClub");
  EXPECT_EQ(state_change_raw_info->asset->token_id, "6603");
  EXPECT_EQ(state_change_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kSimplehash);
  EXPECT_EQ(state_change_raw_info->asset->price->last_updated_at, "1679331222");
  EXPECT_EQ(state_change_raw_info->asset->price->dollar_value_per_token,
            "7865.43");
}

// Example from https://docs.blowfish.xyz/reference/scan-transactions-evm
TEST(SimulationResponseParserUnitTest, ParseEvmBuyErc1155TokenWithEth) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "simulationResults":{
        "aggregated":{
          "error":null,
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045":[
              {
                "humanReadableDiff":"Send 0.033 ETH",
                "rawInfo":{
                  "kind":"NATIVE_ASSET_TRANSFER",
                  "data":{
                    "amount":{
                      "after":"71057321770366572",
                      "before":"104057321770366572"
                    },
                    "contract":{
                      "address":"0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
                      "kind":"ACCOUNT"
                    },
                    "asset":{
                      "address":"0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
                      "symbol":"ETH",
                      "name":"Ether",
                      "decimals":"18",
                      "verified":true,
                      "imageUrl":"https://eth.png",
                      "price":{
                        "source":"Coingecko",
                        "updatedAt":"1681958792",
                        "dollarValuePerToken":"1945.92"
                      }
                    },
                    "counterparty":{
                      "kind":"ACCOUNT",
                      "address":"0x06924592cdf28acd3c1d23c37875c6c6a667bdf7"
                    }
                  }
                }
              },
              {
                "humanReadableDiff":"Receive Corgi",
                "rawInfo":{
                  "kind":"ERC1155_TRANSFER",
                  "data":{
                    "amount":{
                      "after":"1",
                      "before":"0"
                    },
                    "metadata":{
                      "rawImageUrl":"https://corgi.png"
                    },
                    "tokenId":"13014975",
                    "counterparty":{
                      "kind":"ACCOUNT",
                      "address":"0x06924592cdf28acd3c1d23c37875c6c6a667bdf7"
                    },
                    "asset":{
                      "address":"0x51e613727fdd2e0b91b51c3e5427e9440a7957e4",
                      "name":"Corgi",
                      "price":{
                        "source":"Simplehash",
                        "updatedAt":"1679331222",
                        "dollarValuePerToken":"232.43"
                      }
                    }
                  }
                }
              }
            ]
          }
        }
      },
      "warnings":[]
    }
  )");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action, mojom::BlowfishSuggestedAction::kNone);
  EXPECT_EQ(simulation_response->warnings.size(), 0u);
  EXPECT_FALSE(simulation_response->error);
  ASSERT_EQ(simulation_response->expected_state_changes.size(), 2u);

  const auto& state_change_0 =
      simulation_response->expected_state_changes.at(0);
  EXPECT_EQ(state_change_0->human_readable_diff, "Send 0.033 ETH");
  EXPECT_EQ(state_change_0->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kNativeAssetTransfer);
  ASSERT_TRUE(state_change_0->raw_info->data->is_native_asset_transfer_data());
  const auto& state_change_0_raw_info =
      state_change_0->raw_info->data->get_native_asset_transfer_data();
  EXPECT_EQ(state_change_0_raw_info->amount->before, "104057321770366572");
  EXPECT_EQ(state_change_0_raw_info->amount->after, "71057321770366572");
  ASSERT_TRUE(state_change_0_raw_info->counterparty);
  EXPECT_EQ(state_change_0_raw_info->counterparty->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_0_raw_info->counterparty->address,
            "0x06924592cdf28acd3c1d23c37875c6c6a667bdf7");
  ASSERT_TRUE(state_change_0_raw_info->asset);
  EXPECT_EQ(state_change_0_raw_info->asset->address,
            "0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee");
  EXPECT_EQ(state_change_0_raw_info->asset->symbol, "ETH");
  EXPECT_EQ(state_change_0_raw_info->asset->name, "Ether");
  EXPECT_EQ(state_change_0_raw_info->asset->decimals, 18);
  EXPECT_TRUE(state_change_0_raw_info->asset->verified);
  ASSERT_EQ(state_change_0_raw_info->asset->lists.size(), 0u);
  EXPECT_EQ(state_change_0_raw_info->asset->image_url, "https://eth.png");
  EXPECT_EQ(state_change_0_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_0_raw_info->asset->price->last_updated_at,
            "1681958792");
  EXPECT_EQ(state_change_0_raw_info->asset->price->dollar_value_per_token,
            "1945.92");

  const auto& state_change_1 =
      simulation_response->expected_state_changes.at(1);
  EXPECT_EQ(state_change_1->human_readable_diff, "Receive Corgi");
  EXPECT_EQ(state_change_1->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kErc1155Transfer);
  ASSERT_TRUE(state_change_1->raw_info->data->is_erc1155_transfer_data());
  const auto& state_change_1_raw_info =
      state_change_1->raw_info->data->get_erc1155_transfer_data();
  EXPECT_EQ(state_change_1_raw_info->amount->before, "0");
  EXPECT_EQ(state_change_1_raw_info->amount->after, "1");
  EXPECT_EQ(state_change_1_raw_info->metadata->raw_image_url,
            "https://corgi.png");
  ASSERT_TRUE(state_change_1_raw_info->counterparty);
  EXPECT_EQ(state_change_1_raw_info->counterparty->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_1_raw_info->counterparty->address,
            "0x06924592cdf28acd3c1d23c37875c6c6a667bdf7");
  ASSERT_TRUE(state_change_1_raw_info->asset);
  EXPECT_EQ(state_change_1_raw_info->asset->address,
            "0x51e613727fdd2e0b91b51c3e5427e9440a7957e4");
  EXPECT_EQ(state_change_1_raw_info->asset->name, "Corgi");
  EXPECT_EQ(state_change_1_raw_info->asset->token_id, "13014975");
  EXPECT_EQ(state_change_1_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kSimplehash);
  EXPECT_EQ(state_change_1_raw_info->asset->price->last_updated_at,
            "1679331222");
  EXPECT_EQ(state_change_1_raw_info->asset->price->dollar_value_per_token,
            "232.43");
}

// Example from https://docs.blowfish.xyz/reference/scan-transactions-evm
TEST(SimulationResponseParserUnitTest, ParseEvmErc1155ApprovalForAll) {
  constexpr char kJson[] = R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"WARN",
      "warnings":[
        {
          "kind":"UNLIMITED_ALLOWANCE_TO_NFTS",
          "message":"You are allowing this website to withdraw funds from your account in the future.",
          "severity":"WARNING"
        }
      ],
      "simulationResults":{
        "aggregated":{
          "error":null,
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045":[
              {
                "humanReadableDiff":"Approve to transfer all your Sandbox's ASSETs",
                "rawInfo":{
                  "kind":"ERC1155_APPROVAL_FOR_ALL",
                  "data":{
                    "amount":{
                      "after":"115792089237316195423570985008687907853269984665640564039457584007913129639935",
                      "before":"0"
                    },
                    "owner":{
                      "address":"0xed2ab4948ba6a909a7751dec4f34f303eb8c7236",
                      "kind":"ACCOUNT"
                    },
                    "spender":{
                      "address":"0x00000000006c3852cbef3e08e8df289169ede581",
                      "kind":"ACCOUNT"
                    },
                    "asset":{
                      "address":"0xa342f5d851e866e18ff98f351f2c6637f4478db5",
                      "name":%s,
                      "price":{
                        "source":"Simplehash",
                        "updatedAt":"1679331222",
                        "dollarValuePerToken":"232.43"
                      }
                    }
                  }
                }
              }
            ]
          }
        }
      }
    }
  )";

  auto json_with_token_name = absl::StrFormat(kJson, "\"Sandbox ASSET\"");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json_with_token_name),
      "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action, mojom::BlowfishSuggestedAction::kWarn);
  ASSERT_EQ(simulation_response->warnings.size(), 1u);
  EXPECT_EQ(simulation_response->warnings.at(0)->kind,
            mojom::BlowfishWarningKind::kUnlimitedAllowanceToNfts);
  EXPECT_EQ(simulation_response->warnings.at(0)->message,
            "You are allowing this website to withdraw funds from your account "
            "in the future.");
  EXPECT_EQ(simulation_response->warnings.at(0)->severity,
            mojom::BlowfishWarningSeverity::kWarning);
  EXPECT_FALSE(simulation_response->error);
  ASSERT_EQ(simulation_response->expected_state_changes.size(), 1u);

  const auto& state_change = simulation_response->expected_state_changes.at(0);
  EXPECT_EQ(state_change->human_readable_diff,
            "Approve to transfer all your Sandbox's ASSETs");
  EXPECT_EQ(state_change->raw_info->kind,
            mojom::BlowfishEVMRawInfoKind::kErc1155ApprovalForAll);
  ASSERT_TRUE(state_change->raw_info->data->is_erc1155_approval_for_all_data());
  const auto& state_change_raw_info =
      state_change->raw_info->data->get_erc1155_approval_for_all_data();
  EXPECT_EQ(state_change_raw_info->amount->before, "0");
  EXPECT_EQ(state_change_raw_info->amount->after,
            "115792089237316195423570985008687907853269984665640564039457584007"
            "913129639935");
  ASSERT_TRUE(state_change_raw_info->owner);
  EXPECT_EQ(state_change_raw_info->owner->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_raw_info->owner->address,
            "0xed2ab4948ba6a909a7751dec4f34f303eb8c7236");
  ASSERT_TRUE(state_change_raw_info->spender);
  EXPECT_EQ(state_change_raw_info->spender->kind,
            mojom::BlowfishEVMAddressKind::kAccount);
  EXPECT_EQ(state_change_raw_info->spender->address,
            "0x00000000006c3852cbef3e08e8df289169ede581");
  ASSERT_TRUE(state_change_raw_info->asset);
  EXPECT_EQ(state_change_raw_info->asset->address,
            "0xa342f5d851e866e18ff98f351f2c6637f4478db5");
  EXPECT_EQ(state_change_raw_info->asset->name, "Sandbox ASSET");
  EXPECT_EQ(state_change_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kSimplehash);
  EXPECT_EQ(state_change_raw_info->asset->price->last_updated_at, "1679331222");
  EXPECT_EQ(state_change_raw_info->asset->price->dollar_value_per_token,
            "232.43");

  json_with_token_name = absl::StrFormat(kJson, "null");
  EXPECT_TRUE(evm::ParseSimulationResponse(
      ParseJson(json_with_token_name),
      "0xd8da6bf26964af9d7eed9e03e53415d37aa96045"));

  json_with_token_name = absl::StrFormat(kJson, "[]");
  EXPECT_FALSE(evm::ParseSimulationResponse(
      ParseJson(json_with_token_name),
      "0xd8da6bf26964af9d7eed9e03e53415d37aa96045"));

  json_with_token_name = absl::StrFormat(kJson, "{}");
  EXPECT_FALSE(evm::ParseSimulationResponse(
      ParseJson(json_with_token_name),
      "0xd8da6bf26964af9d7eed9e03e53415d37aa96045"));

  json_with_token_name = absl::StrFormat(kJson, "false");
  EXPECT_FALSE(evm::ParseSimulationResponse(
      ParseJson(json_with_token_name),
      "0xd8da6bf26964af9d7eed9e03e53415d37aa96045"));
}

TEST(SimulationResponseParserUnitTest, ParseEvmSimulationErrorResponse) {
  std::string json(R"(
    {
      "error": "No transactions to simulate"
    }
  )");

  auto error_response = ParseSimulationErrorResponse(ParseJson(json));
  ASSERT_TRUE(error_response);
  EXPECT_EQ(*error_response, "No transactions to simulate");

  json = R"(
    {
      "foo": "bar"
    }
  )";
  error_response = ParseSimulationErrorResponse(ParseJson(json));
  EXPECT_FALSE(error_response);
}

TEST(SimulationResponseParserUnitTest, ParseEvmInvalidDecimals) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "simulationResults":{
        "aggregated":{
          "error":null,
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045":[
              {
                "humanReadableDiff":"Send 3.181 ETH",
                "rawInfo":{
                  "kind":"NATIVE_ASSET_TRANSFER",
                  "data":{
                    "amount":{
                      "after":"998426264937289938488",
                      "before":"1001607264937289938488"
                    },
                    "asset":{
                      "address":"0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
                      "symbol":"ETH",
                      "name":"Ether",
                      "decimals":"boo",
                      "verified":true,
                      "imageUrl":"https//eth.png",
                      "price":null
                    },
                    "counterparty":{
                      "kind":"ACCOUNT",
                      "address":"0x06924592cdf28acd3c1d23c37875c6c6a667bdf7"
                    }
                  }
                }
              }
            ]
          }
        }
      }
    }
  )");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  EXPECT_FALSE(simulation_response);
}

TEST(SimulationResponseParserUnitTest, ParseEvmUnknownError) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "simulationResults":{
        "aggregated": {
          "error": {
            "humanReadableError": "Unable to simulate transaction",
            "kind": "UNKNOWN_ERROR"
          },
          "expectedStateChanges": {
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045": []
          },
        }
      }
    }
  )");
  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action, mojom::BlowfishSuggestedAction::kNone);
  EXPECT_EQ(simulation_response->warnings.size(), 0ULL);
  ASSERT_TRUE(simulation_response->error);
  EXPECT_EQ(simulation_response->error->kind,
            mojom::BlowfishEVMErrorKind::kUnknownError);
  EXPECT_EQ(simulation_response->error->human_readable_error,
            "Unable to simulate transaction");
  EXPECT_EQ(simulation_response->expected_state_changes.size(), 0ULL);
}

TEST(SimulationResponseParserUnitTest, ParseEvmErrorKinds) {
  constexpr char kJson[] = R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "simulationResults":{
        "aggregated": {
          "error": {
            "humanReadableError": "%s",
            "kind": "%s"
          },
          "expectedStateChanges": {
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045": []
          }
        }
      }
    }
  )";

  struct {
    const char* kind;
    mojom::BlowfishEVMErrorKind expected;
  } kCases[] = {
      {"SIMULATION_FAILED", mojom::BlowfishEVMErrorKind::kSimulationFailed},
      {"TRANSACTION_REVERTED",
       mojom::BlowfishEVMErrorKind::kTransactionReverted},
      {"TRANSACTION_ERROR", mojom::BlowfishEVMErrorKind::kTransactionError},
      {"UNKNOWN_ERROR", mojom::BlowfishEVMErrorKind::kUnknownError},
  };

  for (const auto& test_case : kCases) {
    SCOPED_TRACE(test_case.kind);
    auto json = absl::StrFormat(kJson, "Error for kind", test_case.kind);
    auto simulation_response = evm::ParseSimulationResponse(
        ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
    ASSERT_TRUE(simulation_response);
    ASSERT_TRUE(simulation_response->error);
    EXPECT_EQ(simulation_response->error->kind, test_case.expected);
    EXPECT_EQ(simulation_response->error->human_readable_error,
              "Error for kind");
    EXPECT_EQ(simulation_response->expected_state_changes.size(), 0u);
  }
}

TEST(SimulationResponseParserUnitTest, ParseEvmUserAccountKeyMatching) {
  constexpr char kJson[] = R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "simulationResults":{
        "aggregated":{
          "error":null,
          "expectedStateChanges":{
            "%s":[
              {
                "humanReadableDiff":"Send 0.033 ETH",
                "rawInfo":{
                  "kind":"NATIVE_ASSET_TRANSFER",
                  "data":{
                    "amount":{
                      "after":"71057321770366572",
                      "before":"104057321770366572"
                    },
                    "asset":{
                      "address":"0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
                      "symbol":"ETH",
                      "name":"Ether",
                      "decimals":"18",
                      "verified":true,
                      "imageUrl":"https://eth.png",
                      "price":{
                        "source":"Coingecko",
                        "updatedAt":"1681958792",
                        "dollarValuePerToken":"1945.92"
                      }
                    },
                    "counterparty":{
                      "kind":"ACCOUNT",
                      "address":"0x06924592cdf28acd3c1d23c37875c6c6a667bdf7"
                    }
                  }
                }
              }
            ]
          }
        }
      }
    }
  )";
  constexpr char kChecksummedAccount[] =
      "0xd8dA6BF26964aF9D7eEd9e03E53415D37aA96045";
  constexpr char kLowercaseAccount[] =
      "0xd8da6bf26964af9d7eed9e03e53415d37aa96045";

  {
    // The lowercase key is found when a checksummed account is passed.
    auto json = absl::StrFormat(kJson, kLowercaseAccount);
    auto simulation_response =
        evm::ParseSimulationResponse(ParseJson(json), kChecksummedAccount);
    ASSERT_TRUE(simulation_response);
    EXPECT_FALSE(simulation_response->error);
    ASSERT_EQ(simulation_response->expected_state_changes.size(), 1u);
    EXPECT_EQ(
        simulation_response->expected_state_changes.at(0)->human_readable_diff,
        "Send 0.033 ETH");
  }

  {
    // An exact key match is preferred.
    auto json = absl::StrFormat(kJson, kChecksummedAccount);
    auto simulation_response =
        evm::ParseSimulationResponse(ParseJson(json), kChecksummedAccount);
    ASSERT_TRUE(simulation_response);
    ASSERT_EQ(simulation_response->expected_state_changes.size(), 1u);
    EXPECT_EQ(
        simulation_response->expected_state_changes.at(0)->human_readable_diff,
        "Send 0.033 ETH");
  }

  {
    // No key for the account yields a response without state changes.
    auto json =
        absl::StrFormat(kJson, "0x06924592cdf28acd3c1d23c37875c6c6a667bdf7");
    auto simulation_response =
        evm::ParseSimulationResponse(ParseJson(json), kChecksummedAccount);
    ASSERT_TRUE(simulation_response);
    EXPECT_EQ(simulation_response->action,
              mojom::BlowfishSuggestedAction::kNone);
    EXPECT_FALSE(simulation_response->error);
    EXPECT_EQ(simulation_response->expected_state_changes.size(), 0u);
  }
}

TEST(SimulationResponseParserUnitTest, ParseEvmUnknownWarnings) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"BLOCK",
      "warnings": [
        {
          "severity": "CRITICAL",
          "kind": "THIS_IS_AN_UNKNOWN_CRITICAL_ERROR",
          "message": "There's something wrong with this transaction, but we don't know what it is."
        },
        {
          "severity": "WARNING",
          "kind": "SUSPECTED_MALICIOUS",
          "message": "We suspect this transaction is malicious. Approving may lead to loss of funds."
        }
      ],
      "simulationResults":{
        "aggregated":{
          "error":null,
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045": []
          }
        }
      }
    }
  )");
  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action,
            mojom::BlowfishSuggestedAction::kBlock);
  ASSERT_EQ(simulation_response->warnings.size(), 2ULL);

  EXPECT_EQ(simulation_response->warnings.at(0)->severity,
            mojom::BlowfishWarningSeverity::kCritical);
  EXPECT_EQ(simulation_response->warnings.at(0)->kind,
            mojom::BlowfishWarningKind::kUnknown);
  EXPECT_EQ(simulation_response->warnings.at(0)->message,
            "There's something wrong with this transaction, but we don't know "
            "what it is.");

  EXPECT_EQ(simulation_response->warnings.at(1)->severity,
            mojom::BlowfishWarningSeverity::kWarning);
  EXPECT_EQ(simulation_response->warnings.at(1)->kind,
            mojom::BlowfishWarningKind::kSuspectedMalicious);
  EXPECT_EQ(simulation_response->warnings.at(1)->message,
            "We suspect this transaction is malicious. Approving may lead to "
            "loss of funds.");

  EXPECT_FALSE(simulation_response->error);
  EXPECT_EQ(simulation_response->expected_state_changes.size(), 0ULL);
}

TEST(SimulationResponseParserUnitTest, ParseEvmNullableFields) {
  constexpr char kJson[] = R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "simulationResults":{
        "aggregated":{
          "error":null,
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045":[
              {
                "humanReadableDiff":"Send 3.181 ETH",
                "rawInfo":{
                  "kind":"NATIVE_ASSET_TRANSFER",
                  "data":{
                    "amount":{
                      "after":"998426264937289938488",
                      "before":"1001607264937289938488"
                    },
                    "asset":{
                      "address":"0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
                      "symbol":%s,
                      "name":%s,
                      "decimals":"18",
                      "verified":true,
                      "imageUrl":%s,
                      "price":%s
                    },
                    "counterparty":{
                      "kind":"ACCOUNT",
                      "address":"0x06924592cdf28acd3c1d23c37875c6c6a667bdf7"
                    }
                  }
                }
              }
            ]
          }
        }
      }
    }
  )";

  {
    auto json = absl::StrFormat(kJson, "null", "null", "null", "null");
    auto simulation_response = evm::ParseSimulationResponse(
        ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");

    // OK: null values are allowed for the following fields:
    //     - asset->imageUrl
    //     - asset->price
    //     - asset->name
    //     - asset->symbol
    ASSERT_TRUE(simulation_response);

    EXPECT_EQ(simulation_response->action,
              mojom::BlowfishSuggestedAction::kNone);
    EXPECT_EQ(simulation_response->warnings.size(), 0ULL);
    EXPECT_FALSE(simulation_response->error);
    ASSERT_EQ(simulation_response->expected_state_changes.size(), 1ULL);

    const auto& state_change =
        simulation_response->expected_state_changes.at(0);
    EXPECT_EQ(state_change->human_readable_diff, "Send 3.181 ETH");
    EXPECT_EQ(state_change->raw_info->kind,
              mojom::BlowfishEVMRawInfoKind::kNativeAssetTransfer);
    ASSERT_TRUE(state_change->raw_info->data->is_native_asset_transfer_data());
    const auto& state_change_raw_info =
        state_change->raw_info->data->get_native_asset_transfer_data();
    EXPECT_EQ(state_change_raw_info->amount->before, "1001607264937289938488");
    EXPECT_EQ(state_change_raw_info->amount->after, "998426264937289938488");
    ASSERT_TRUE(state_change_raw_info->counterparty);
    EXPECT_EQ(state_change_raw_info->counterparty->kind,
              mojom::BlowfishEVMAddressKind::kAccount);
    EXPECT_EQ(state_change_raw_info->counterparty->address,
              "0x06924592cdf28acd3c1d23c37875c6c6a667bdf7");
    ASSERT_TRUE(state_change_raw_info->asset);
    EXPECT_EQ(state_change_raw_info->asset->address,
              "0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee");
    EXPECT_EQ(state_change_raw_info->asset->symbol, "");
    EXPECT_EQ(state_change_raw_info->asset->name, "");
    EXPECT_EQ(state_change_raw_info->asset->decimals, 18);
    EXPECT_TRUE(state_change_raw_info->asset->verified);
    ASSERT_EQ(state_change_raw_info->asset->lists.size(), 0u);
    EXPECT_EQ(state_change_raw_info->asset->image_url, "");
    EXPECT_FALSE(state_change_raw_info->asset->price);
  }

  {
    auto json = absl::StrFormat(kJson, "null", "null", "true", "null");
    // OK: invalid values for nullable field asset->imageUrl are treated as
    // null.
    auto simulation_response = evm::ParseSimulationResponse(
        ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
    ASSERT_TRUE(simulation_response);
    const auto& state_change =
        simulation_response->expected_state_changes.at(0);
    const auto& state_change_raw_info =
        state_change->raw_info->data->get_native_asset_transfer_data();
    EXPECT_EQ(state_change_raw_info->asset->image_url, "");
  }

  {
    auto json = absl::StrFormat(kJson, "null", "null", "null", "true");
    // OK: invalid values for nullable field asset->price are treated as
    // null.
    auto simulation_response = evm::ParseSimulationResponse(
        ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
    ASSERT_TRUE(simulation_response);
    const auto& state_change =
        simulation_response->expected_state_changes.at(0);
    const auto& state_change_raw_info =
        state_change->raw_info->data->get_native_asset_transfer_data();
    EXPECT_FALSE(state_change_raw_info->asset->price);
  }

  {
    auto json = absl::StrFormat(kJson, "null", "null", "null", "{\"foo\": 1}");
    // OK: invalid dict for nullable field asset->price is treated as null.
    auto simulation_response = evm::ParseSimulationResponse(
        ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
    ASSERT_TRUE(simulation_response);
    const auto& state_change =
        simulation_response->expected_state_changes.at(0);
    const auto& state_change_raw_info =
        state_change->raw_info->data->get_native_asset_transfer_data();
    EXPECT_FALSE(state_change_raw_info->asset->price);
  }
}

TEST(SimulationResponseParserUnitTest, ParseEvmInvalidRawInfoData) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "simulationResults":{
        "aggregated":{
          "error": null,
          "userAccount":"0xd8da6bf26964af9d7eed9e03e53415d37aa96045",
          "expectedStateChanges":{
            "0xd8da6bf26964af9d7eed9e03e53415d37aa96045":[
              {
                "humanReadableDiff":"Send 3.181 ETH",
                "rawInfo":{
                  "kind":"NATIVE_ASSET_TRANSFER",
                  "data":null
                }
              }
            ]
          }
        }
      }
    }
  )");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  EXPECT_FALSE(simulation_response);
}

TEST(SimulationResponseParserUnitTest, ParseEvmInvalidError) {
  std::string json(R"(
    {
      "requestId":"e8cd35ce-f743-4ef2-8e94-f26857744db7",
      "action":"NONE",
      "warnings":[],
      "error":false,
      "simulationResults":{
        "aggregated":{
          "expectedStateChanges":{}
        }
      }
    }
  )");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  EXPECT_FALSE(simulation_response);
}

TEST(SimulationResponseParserUnitTest, ParseEvmResponseNotDict) {
  std::string json(R"([])");

  auto simulation_response = evm::ParseSimulationResponse(
      ParseJson(json), "0xd8da6bf26964af9d7eed9e03e53415d37aa96045");
  EXPECT_FALSE(simulation_response);
}

// Example from https://docs.blowfish.xyz/reference/scan-transactions-solana
TEST(SimulationResponseParserUnitTest, ParseSolanaStateChanges) {
  std::string json(R"(
    {
      "aggregated": {
        "action": "NONE",
        "warnings": [],
        "expectedStateChanges": {
          "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT": [
            {
              "humanReadableDiff": "Receive 0.05657 SOL",
              "suggestedColor": "CREDIT",
              "rawInfo": {
                "kind": "SOL_TRANSFER",
                "data": {
                  "asset": {
                    "symbol": "SOL",
                    "name": "Solana Native Token",
                    "decimals": "9",
                    "price": {
                      "source": "Coingecko",
                      "updatedAt": "1679331222",
                      "dollarValuePerToken": "100.92"
                    },
                    "imageUrl": "https://sol.png"
                  },
                  "diff": {
                    "sign": "PLUS",
                    "digits": "56573477"
                  }
                }
              }
            },
            {
              "humanReadableDiff": "Send 2 USDT",
              "suggestedColor": "DEBIT",
              "rawInfo": {
                "kind": "SPL_TRANSFER",
                "data": {
                  "asset": {
                    "symbol": "USDT",
                    "name": "USDT",
                    "mint": "Es9vMFrzaCERmJfrF4H2FYD4KCoNkY11McCe8BenwNYB",
                    "decimals": "6",
                    "supply": "1000000000",
                    "metaplexTokenStandard": "unknown",
                    "price": {
                      "source": "Coingecko",
                      "updatedAt": "1679331222",
                      "dollarValuePerToken": "0.99"
                    },
                    "imageUrl": "https://usdt.png"
                  },
                  "diff": {
                    "sign": "MINUS",
                    "digits": "2000000"
                  },
                  "counterparty": "5wytVPbjLb2VCXbynhUQabEZZD2B6Wxrkvwm6v6Cuy5X"
                }
              }
            },
            {
              "humanReadableDiff": "Approve to transfer Phantom QA NFT",
              "suggestedColor": "DEBIT",
              "rawInfo": {
                "kind": "SPL_APPROVAL",
                "data": {
                  "delegate": "CL38BiCb5fs3qGnKKSusaJdY24aFUUZ6vkvkujrmah83",
                  "asset": {
                    "symbol": "PHANTOMQA",
                    "name": "Phantom QA NFT",
                    "mint": "4ERKJVpwqS6Kcj115YSAjqU4WYV3YCDiYHPS72eQTY6p",
                    "decimals": "0",
                    "supply": "1",
                    "metaplexTokenStandard": "non_fungible",
                    "price": null
                  },
                  "diff": {
                    "sign": "PLUS",
                    "digits": "1525878906250000000"
                  }
                }
              }
            },
            {
              "humanReadableDiff": "Unapprove from transferring up to 0.00132 USDC",
              "suggestedColor": "CREDIT",
              "rawInfo": {
                "kind": "SPL_APPROVAL",
                "data": {
                  "delegate": "FCRBwXC5vrzHi2Vxgn3L2NB2KKFuRhiHBjioC47sSm2o",
                  "asset": {
                    "symbol": "USDC",
                    "name": "USD Coin",
                    "mint": "EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v",
                    "decimals": "6",
                    "supply": "5034964468128435",
                    "metaplexTokenStandard": "unknown",
                    "price": {
                      "source": "Coingecko",
                      "updatedAt": "1679331222",
                      "dollarValuePerToken": "1.01"
                    },
                    "imageUrl": "https://usdc.png"
                  },
                  "diff": {
                    "sign": "MINUS",
                    "digits": "1321"
                  }
                }
              }
            },
            {
              "humanReadableDiff": "Transfer control over your SOL staking account 2AG3be..p2vFQS",
              "suggestedColor": "DEBIT",
              "rawInfo": {
                "kind": "SOL_STAKE_AUTHORITY_CHANGE",
                "data": {
                  "stakeAccount": "2AG3beWwvyvEMLfwJcQS9DKMV62C3UWTTf8d7gp2vFQS",
                  "currentAuthorities": {
                    "staker": "J58MrVr9qJPzJJS8RPQUDfaFirN3PiVHXU48zr95FY48",
                    "withdrawer": "J58MrVr9qJPzJJS8RPQUDfaFirN3PiVHXU48zr95FY48"
                  },
                  "futureAuthorities": {
                    "staker": "EpochxXNkmM2akxBTuCEizW1oWyzgrPZ1CVZ3GpD7Egm",
                    "withdrawer": "EpochxXNkmM2akxBTuCEizW1oWyzgrPZ1CVZ3GpD7Egm"
                  },
                  "asset": {
                    "symbol": "SOL",
                    "name": "Solana Native Token",
                    "decimals": "9",
                    "price": {
                      "source": "Coingecko",
                      "updatedAt": "1679331222",
                      "dollarValuePerToken": "100.92"
                    },
                    "imageUrl": "https://sol.png"
                  },
                  "solStaked": "228895995552"
                }
              }
            },
            {
              "humanReadableDiff": "Program owner for 8eekKf..AtXzrT changed to BUfrp4..dJA75E",
              "suggestedColor": "INFO",
              "rawInfo": {
                "kind": "USER_ACCOUNT_OWNER_CHANGE",
                "data": {
                  "account": "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT",
                  "lamports": "1024632398",
                  "currentOwner": "11111111111111111111111111111111",
                  "futureOwner": "BUfrp43eBVbhc5RPsg52CDMAQKHXAj87MnZM5BdJA75E"
                }
              }
            }
          ]
        },
        "error": null
      }
    }
  )");

  auto simulation_response = solana::ParseSimulationResponse(
      ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");
  ASSERT_TRUE(simulation_response);

  EXPECT_EQ(simulation_response->action, mojom::BlowfishSuggestedAction::kNone);
  EXPECT_EQ(simulation_response->warnings.size(), 0u);
  EXPECT_FALSE(simulation_response->error);
  ASSERT_EQ(simulation_response->expected_state_changes.size(), 6u);

  const auto& state_change_0 =
      simulation_response->expected_state_changes.at(0);
  EXPECT_EQ(state_change_0->human_readable_diff, "Receive 0.05657 SOL");
  EXPECT_EQ(state_change_0->suggested_color,
            mojom::BlowfishSuggestedColor::kCredit);
  EXPECT_EQ(state_change_0->raw_info->kind,
            mojom::BlowfishSolanaRawInfoKind::kSolTransfer);
  ASSERT_TRUE(state_change_0->raw_info->data->is_sol_transfer_data());
  const auto& state_change_0_raw_info =
      state_change_0->raw_info->data->get_sol_transfer_data();
  EXPECT_EQ(state_change_0_raw_info->asset->symbol, "SOL");
  EXPECT_EQ(state_change_0_raw_info->asset->name, "Solana Native Token");
  EXPECT_EQ(state_change_0_raw_info->asset->mint, "");
  EXPECT_EQ(state_change_0_raw_info->asset->decimals, 9);
  ASSERT_TRUE(state_change_0_raw_info->asset->price);
  EXPECT_EQ(state_change_0_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_0_raw_info->asset->price->last_updated_at,
            "1679331222");
  EXPECT_EQ(state_change_0_raw_info->asset->price->dollar_value_per_token,
            "100.92");
  EXPECT_EQ(state_change_0_raw_info->diff->sign,
            mojom::BlowfishDiffSign::kPlus);
  EXPECT_EQ(state_change_0_raw_info->diff->digits, "56573477");

  const auto& state_change_1 =
      simulation_response->expected_state_changes.at(1);
  EXPECT_EQ(state_change_1->human_readable_diff, "Send 2 USDT");
  EXPECT_EQ(state_change_1->suggested_color,
            mojom::BlowfishSuggestedColor::kDebit);
  EXPECT_EQ(state_change_1->raw_info->kind,
            mojom::BlowfishSolanaRawInfoKind::kSplTransfer);
  ASSERT_TRUE(state_change_1->raw_info->data->is_spl_transfer_data());
  const auto& state_change_1_raw_info =
      state_change_1->raw_info->data->get_spl_transfer_data();
  EXPECT_EQ(state_change_1_raw_info->asset->symbol, "USDT");
  EXPECT_EQ(state_change_1_raw_info->asset->name, "USDT");
  EXPECT_EQ(state_change_1_raw_info->asset->mint,
            "Es9vMFrzaCERmJfrF4H2FYD4KCoNkY11McCe8BenwNYB");
  EXPECT_EQ(state_change_1_raw_info->asset->decimals, 6);
  EXPECT_EQ(state_change_1_raw_info->asset->metaplex_token_standard,
            mojom::BlowfishMetaplexTokenStandardKind::kUnknown);
  ASSERT_TRUE(state_change_1_raw_info->asset->price);
  EXPECT_EQ(state_change_1_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_1_raw_info->asset->price->last_updated_at,
            "1679331222");
  EXPECT_EQ(state_change_1_raw_info->asset->price->dollar_value_per_token,
            "0.99");
  EXPECT_EQ(state_change_1_raw_info->diff->sign,
            mojom::BlowfishDiffSign::kMinus);
  EXPECT_EQ(state_change_1_raw_info->diff->digits, "2000000");
  EXPECT_EQ(state_change_1_raw_info->counterparty,
            "5wytVPbjLb2VCXbynhUQabEZZD2B6Wxrkvwm6v6Cuy5X");

  const auto& state_change_2 =
      simulation_response->expected_state_changes.at(2);
  EXPECT_EQ(state_change_2->human_readable_diff,
            "Approve to transfer Phantom QA NFT");
  EXPECT_EQ(state_change_2->suggested_color,
            mojom::BlowfishSuggestedColor::kDebit);
  EXPECT_EQ(state_change_2->raw_info->kind,
            mojom::BlowfishSolanaRawInfoKind::kSplApproval);
  ASSERT_TRUE(state_change_2->raw_info->data->is_spl_approval_data());
  const auto& state_change_2_raw_info =
      state_change_2->raw_info->data->get_spl_approval_data();
  EXPECT_EQ(state_change_2_raw_info->delegate,
            "CL38BiCb5fs3qGnKKSusaJdY24aFUUZ6vkvkujrmah83");
  EXPECT_EQ(state_change_2_raw_info->asset->symbol, "PHANTOMQA");
  EXPECT_EQ(state_change_2_raw_info->asset->name, "Phantom QA NFT");
  EXPECT_EQ(state_change_2_raw_info->asset->mint,
            "4ERKJVpwqS6Kcj115YSAjqU4WYV3YCDiYHPS72eQTY6p");
  EXPECT_EQ(state_change_2_raw_info->asset->decimals, 0);
  EXPECT_EQ(state_change_2_raw_info->asset->metaplex_token_standard,
            mojom::BlowfishMetaplexTokenStandardKind::kNonFungible);
  EXPECT_FALSE(state_change_2_raw_info->asset->price);
  EXPECT_EQ(state_change_2_raw_info->diff->sign,
            mojom::BlowfishDiffSign::kPlus);
  EXPECT_EQ(state_change_2_raw_info->diff->digits, "1525878906250000000");

  const auto& state_change_3 =
      simulation_response->expected_state_changes.at(3);
  EXPECT_EQ(state_change_3->human_readable_diff,
            "Unapprove from transferring up to 0.00132 USDC");
  EXPECT_EQ(state_change_3->suggested_color,
            mojom::BlowfishSuggestedColor::kCredit);
  EXPECT_EQ(state_change_3->raw_info->kind,
            mojom::BlowfishSolanaRawInfoKind::kSplApproval);
  ASSERT_TRUE(state_change_3->raw_info->data->is_spl_approval_data());
  const auto& state_change_3_raw_info =
      state_change_3->raw_info->data->get_spl_approval_data();
  EXPECT_EQ(state_change_3_raw_info->delegate,
            "FCRBwXC5vrzHi2Vxgn3L2NB2KKFuRhiHBjioC47sSm2o");
  EXPECT_EQ(state_change_3_raw_info->asset->symbol, "USDC");
  EXPECT_EQ(state_change_3_raw_info->asset->name, "USD Coin");
  EXPECT_EQ(state_change_3_raw_info->asset->mint,
            "EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v");
  EXPECT_EQ(state_change_3_raw_info->asset->decimals, 6);
  EXPECT_EQ(state_change_3_raw_info->asset->metaplex_token_standard,
            mojom::BlowfishMetaplexTokenStandardKind::kUnknown);
  ASSERT_TRUE(state_change_3_raw_info->asset->price);
  EXPECT_EQ(state_change_3_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_3_raw_info->asset->price->last_updated_at,
            "1679331222");
  EXPECT_EQ(state_change_3_raw_info->asset->price->dollar_value_per_token,
            "1.01");
  EXPECT_EQ(state_change_3_raw_info->diff->sign,
            mojom::BlowfishDiffSign::kMinus);
  EXPECT_EQ(state_change_3_raw_info->diff->digits, "1321");

  const auto& state_change_4 =
      simulation_response->expected_state_changes.at(4);
  EXPECT_EQ(state_change_4->human_readable_diff,
            "Transfer control over your SOL staking account 2AG3be..p2vFQS");
  EXPECT_EQ(state_change_4->suggested_color,
            mojom::BlowfishSuggestedColor::kDebit);
  EXPECT_EQ(state_change_4->raw_info->kind,
            mojom::BlowfishSolanaRawInfoKind::kSolStakeAuthorityChange);
  ASSERT_TRUE(
      state_change_4->raw_info->data->is_sol_stake_authority_change_data());
  const auto& state_change_4_raw_info =
      state_change_4->raw_info->data->get_sol_stake_authority_change_data();
  EXPECT_EQ(state_change_4_raw_info->stake_account,
            "2AG3beWwvyvEMLfwJcQS9DKMV62C3UWTTf8d7gp2vFQS");
  EXPECT_EQ(state_change_4_raw_info->current_authorities->staker,
            "J58MrVr9qJPzJJS8RPQUDfaFirN3PiVHXU48zr95FY48");
  EXPECT_EQ(state_change_4_raw_info->current_authorities->withdrawer,
            "J58MrVr9qJPzJJS8RPQUDfaFirN3PiVHXU48zr95FY48");
  EXPECT_EQ(state_change_4_raw_info->future_authorities->staker,
            "EpochxXNkmM2akxBTuCEizW1oWyzgrPZ1CVZ3GpD7Egm");
  EXPECT_EQ(state_change_4_raw_info->future_authorities->withdrawer,
            "EpochxXNkmM2akxBTuCEizW1oWyzgrPZ1CVZ3GpD7Egm");
  EXPECT_EQ(state_change_4_raw_info->asset->symbol, "SOL");
  EXPECT_EQ(state_change_4_raw_info->asset->name, "Solana Native Token");
  EXPECT_EQ(state_change_4_raw_info->asset->mint, "");
  EXPECT_EQ(state_change_4_raw_info->asset->decimals, 9);
  ASSERT_TRUE(state_change_4_raw_info->asset->price);
  EXPECT_EQ(state_change_4_raw_info->asset->price->source,
            mojom::BlowfishAssetPriceSource::kCoingecko);
  EXPECT_EQ(state_change_4_raw_info->asset->price->last_updated_at,
            "1679331222");
  EXPECT_EQ(state_change_4_raw_info->asset->price->dollar_value_per_token,
            "100.92");
  EXPECT_EQ(state_change_4_raw_info->sol_staked, "228895995552");

  const auto& state_change_5 =
      simulation_response->expected_state_changes.at(5);
  EXPECT_EQ(state_change_5->human_readable_diff,
            "Program owner for 8eekKf..AtXzrT changed to BUfrp4..dJA75E");
  EXPECT_EQ(state_change_5->suggested_color,
            mojom::BlowfishSuggestedColor::kInfo);
  EXPECT_EQ(state_change_5->raw_info->kind,
            mojom::BlowfishSolanaRawInfoKind::kUserAccountOwnerChange);
  ASSERT_TRUE(
      state_change_5->raw_info->data->is_user_account_owner_change_data());
  const auto& state_change_5_raw_info =
      state_change_5->raw_info->data->get_user_account_owner_change_data();
  EXPECT_EQ(state_change_5_raw_info->account,
            "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");
  EXPECT_EQ(state_change_5_raw_info->current_owner,
            "11111111111111111111111111111111");
  EXPECT_EQ(state_change_5_raw_info->future_owner,
            "BUfrp43eBVbhc5RPsg52CDMAQKHXAj87MnZM5BdJA75E");
}

// Example adapted from
// https://docs.blowfish.xyz/reference/scan-transactions-solana
TEST(SimulationResponseParserUnitTest, ParseSolanaWarnings) {
  std::string json(R"(
    {
      "aggregated": {
        "action": "BLOCK",
        "warnings": [
          {
            "severity": "CRITICAL",
            "kind": "TRUSTED_BLOCKLIST_DOMAIN",
            "message": "This transaction originates from a known malicious domain."
          },
          {
            "severity": "WARNING",
            "kind": "SUSPECTED_MALICIOUS",
            "message": "We suspect this transaction is malicious. Approving may lead to loss of funds."
          }
        ],
        "expectedStateChanges": {
          "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT": []
        },
        "error": null
      }
    }
  )");

  auto simulation_response = solana::ParseSimulationResponse(
      ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");
  ASSERT_TRUE(simulation_response);
  EXPECT_EQ(simulation_response->action,
            mojom::BlowfishSuggestedAction::kBlock);
  ASSERT_EQ(simulation_response->warnings.size(), 2ULL);

  const auto& warning_1 = simulation_response->warnings.at(0);
  EXPECT_EQ(warning_1->severity, mojom::BlowfishWarningSeverity::kCritical);
  EXPECT_EQ(warning_1->kind,
            mojom::BlowfishWarningKind::kTrustedBlocklistDomain);
  EXPECT_EQ(warning_1->message,
            "This transaction originates from a known malicious domain.");

  const auto& warning_2 = simulation_response->warnings.at(1);
  EXPECT_EQ(warning_2->severity, mojom::BlowfishWarningSeverity::kWarning);
  EXPECT_EQ(warning_2->kind, mojom::BlowfishWarningKind::kSuspectedMalicious);
  EXPECT_EQ(warning_2->message,
            "We suspect this transaction is malicious. Approving may lead to "
            "loss of funds.");

  EXPECT_FALSE(simulation_response->error);
  EXPECT_EQ(simulation_response->expected_state_changes.size(), 0ULL);
}

TEST(SimulationResponseParserUnitTest, ParseSolanaNullableFields) {
  constexpr char kJson[] = R"(
    {
      "aggregated": {
        "action": "NONE",
        "warnings": [],
        "expectedStateChanges": {
          "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT": [
            {
              "humanReadableDiff": "Send 2 USDT",
              "suggestedColor": "DEBIT",
              "rawInfo": {
                "kind": "SPL_TRANSFER",
                "data": {
                  "asset": {
                    "symbol": "USDT",
                    "name": "USDT",
                    "mint": "Es9vMFrzaCERmJfrF4H2FYD4KCoNkY11McCe8BenwNYB",
                    "decimals": "6",
                    "supply": "1000000000",
                    "metaplexTokenStandard": "unknown",
                    "price": %s,
                    "imageUrl": "https://usdt.png"
                  },
                  "diff": {
                    "sign": "MINUS",
                    "digits": "2000000"
                  },
                  "counterparty": "5wytVPbjLb2VCXbynhUQabEZZD2B6Wxrkvwm6v6Cuy5X"
                }
              }
            }
          ]
        },
        "error": null,
      }
    }
  )";

  {
    auto json = absl::StrFormat(kJson, "null");
    auto simulation_response = solana::ParseSimulationResponse(
        ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");

    // OK: null value for asset->price is allowed
    ASSERT_TRUE(simulation_response);
    ASSERT_EQ(simulation_response->expected_state_changes.size(), 1u);

    const auto& state_change =
        simulation_response->expected_state_changes.at(0);
    const auto& state_change_raw_info =
        state_change->raw_info->data->get_spl_transfer_data();

    EXPECT_FALSE(state_change_raw_info->asset->price);
  }

  {
    auto json = absl::StrFormat(kJson, "true");
    auto simulation_response = solana::ParseSimulationResponse(
        ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");

    // OK: invalid values for nullable field asset->price are treated as
    // null.
    ASSERT_TRUE(simulation_response);
    ASSERT_EQ(simulation_response->expected_state_changes.size(), 1u);

    const auto& state_change =
        simulation_response->expected_state_changes.at(0);
    const auto& state_change_raw_info =
        state_change->raw_info->data->get_spl_transfer_data();

    EXPECT_FALSE(state_change_raw_info->asset->price);
  }

  {
    auto json = absl::StrFormat(kJson, "{\"foo\": 1}");
    auto simulation_response = solana::ParseSimulationResponse(
        ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");

    // OK: invalid dict for nullable field asset->price is treated as null.
    ASSERT_TRUE(simulation_response);
    ASSERT_EQ(simulation_response->expected_state_changes.size(), 1u);

    const auto& state_change =
        simulation_response->expected_state_changes.at(0);
    const auto& state_change_raw_info =
        state_change->raw_info->data->get_spl_transfer_data();

    EXPECT_FALSE(state_change_raw_info->asset->price);
  }
}

TEST(SimulationResponseParserUnitTest, ParseSolanaInvalidRawInfoData) {
  std::string json(R"(
    {
      "aggregated": {
        "status": "CHECKS_PASSED",
        "action": "NONE",
        "warnings": [],
        "expectedStateChanges": {
          "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT": [
            {
              "humanReadableDiff": "Send 2 USDT",
              "suggestedColor": "DEBIT",
              "rawInfo": {
                "kind": "SPL_TRANSFER",
                "data": null
              }
            }
          ]
        },
        "error": null
      }
    }
  )");

  auto simulation_response = solana::ParseSimulationResponse(
      ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");
  EXPECT_FALSE(simulation_response);
}

TEST(SimulationResponseParserUnitTest, ParseSolanaInvalidError) {
  std::string json(R"(
    {
      "aggregated": {
        "action": "NONE",
        "warnings": [],
        "expectedStateChanges": {
          "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT": []
        },
        "error": true
      }
    }
  )");

  auto simulation_response = solana::ParseSimulationResponse(
      ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");
  EXPECT_FALSE(simulation_response);
}

TEST(SimulationResponseParserUnitTest, ParseSolanaErrorKinds) {
  constexpr char kJson[] = R"(
    {
      "aggregated": {
        "action": "NONE",
        "warnings": [],
        "expectedStateChanges": {
          "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT": []
        },
        "error": {
          "kind": "%s",
          "humanReadableError": "%s"
        }
      }
    }
  )";

  struct {
    const char* kind;
    const char* human_readable_error;
    mojom::BlowfishSolanaErrorKind expected;
  } kCases[] = {
      {"BAD_REQUEST", "User account supplied in request not found",
       mojom::BlowfishSolanaErrorKind::kBadRequest},
      {"ERROR_PROCESSING_INSTRUCTION_0:_x", "Instruction 0 failed",
       mojom::BlowfishSolanaErrorKind::kErrorProcessingInstruction},
      {"SIMULATION_FAILED", "Simulation failed",
       mojom::BlowfishSolanaErrorKind::kSimulationFailed},
      {"UNKNOWN_ERROR", "Unknown error",
       mojom::BlowfishSolanaErrorKind::kUnknownError},
      {"SOMETHING_NOT_DOCUMENTED", "Undocumented error",
       mojom::BlowfishSolanaErrorKind::kUnknownError},
  };

  for (const auto& test_case : kCases) {
    SCOPED_TRACE(test_case.kind);
    auto json =
        absl::StrFormat(kJson, test_case.kind, test_case.human_readable_error);
    auto simulation_response = solana::ParseSimulationResponse(
        ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");
    ASSERT_TRUE(simulation_response);
    ASSERT_TRUE(simulation_response->error);
    EXPECT_EQ(simulation_response->error->kind, test_case.expected);
    EXPECT_EQ(simulation_response->error->human_readable_error,
              test_case.human_readable_error);
    EXPECT_EQ(simulation_response->expected_state_changes.size(), 0u);
  }
}

TEST(SimulationResponseParserUnitTest, ParseSolanaMissingUserAccount) {
  std::string json(R"(
    {
      "aggregated": {
        "action": "NONE",
        "warnings": [],
        "expectedStateChanges": {
          "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8": []
        },
        "error": null
      }
    }
  )");

  auto simulation_response = solana::ParseSimulationResponse(
      ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");
  ASSERT_TRUE(simulation_response);
  EXPECT_FALSE(simulation_response->error);
  EXPECT_EQ(simulation_response->expected_state_changes.size(), 0u);
}

TEST(SimulationResponseParserUnitTest, ParseSolanaResponseNotDict) {
  std::string json(R"([])");

  auto simulation_response = solana::ParseSimulationResponse(
      ParseJson(json), "8eekKfUAGSJbq3CdA2TmHb8tKuyzd5gtEas3MYAtXzrT");
  EXPECT_FALSE(simulation_response);
}

namespace {

constexpr char kAccount[] = "0xd8dA6BF26964aF9D7eEd9e03E53415D37aA96045";
constexpr char kOther[] = "0x7a250d5630b4cf539739df2c5dacb4c659f2488d";
constexpr char kToken[] = "0xa0b86991c6218b36c1d19d4a2e9eb0ce3606eb48";
constexpr char kToken2[] = "0x6b175474e89094c44da98b954eedeac495271d0f";
constexpr char kWeth[] = "0xc02aaa39b223fe8d0a0e5c4f27ead9083c756cc2";
constexpr char kNft[] = "0xbc4ca0eda7647a8ab7c2061c2e118a18a936f13d";
// Where traceTransfers, and EIP-7708 once active, log native transfers.
constexpr char kTraceTransfersLog[] =
    "0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee";
constexpr char kEip7708TransferLog[] =
    "0xfffffffffffffffffffffffffffffffffffffffe";
constexpr char kZero[] = "0x0000000000000000000000000000000000000000";
constexpr char kMaxUint256[] =
    "0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff";

using AssetKind = mojom::EvmSimulationAssetKind;
using ApprovalKind = mojom::EvmSimulationApprovalKind;
using BalanceChange = mojom::EvmSimulationBalanceChange;

// Computing topics here also checks the hardcoded topic hashes.
std::string Topic(std::string_view event_signature) {
  return ToHex(KeccakHash(base::as_byte_span(event_signature)));
}

// Left-pads a hex value or address to a 32 byte word.
std::string Word(std::string_view hex) {
  std::string word;
  EXPECT_TRUE(PadHexEncodedParameter(hex, &word));
  return word;
}

// ABI-encodes static words back to back.
std::string Words(std::initializer_list<std::string_view> hex_values) {
  std::string result = "0x";
  for (auto hex : hex_values) {
    result += Word(hex).substr(2);
  }
  return result;
}

Log MakeLog(std::string_view address,
            std::vector<std::string> topics,
            std::string_view data = "0x") {
  Log log;
  log.address = address;
  log.topics = std::move(topics);
  log.data = data;
  return log;
}

Log TransferLog(std::string_view contract,
                std::string_view from,
                std::string_view to,
                std::string_view amount) {
  return MakeLog(
      contract,
      {Topic("Transfer(address,address,uint256)"), Word(from), Word(to)},
      Word(amount));
}

Log ApprovalLog(std::string_view contract,
                std::string_view owner,
                std::string_view spender,
                std::string_view amount) {
  return MakeLog(
      contract,
      {Topic("Approval(address,address,uint256)"), Word(owner), Word(spender)},
      Word(amount));
}

EthSimulateV1CallResult Call(std::vector<Log> logs) {
  EthSimulateV1CallResult call;
  call.success = true;
  call.logs = std::move(logs);
  return call;
}

// A balance probe that answered `word`, or nullopt for one that failed.
using ProbeAnswer = std::optional<std::string_view>;

EthSimulateV1CallResult Probe(ProbeAnswer word) {
  EthSimulateV1CallResult probe;
  probe.success = word.has_value();
  probe.return_data = word ? Word(*word) : "0x";
  return probe;
}

// The result of `logs` between probes of `assets` that answered `before` and
// `after`.
mojom::EvmSimulationResultPtr GetProbedResult(
    std::vector<Log> logs,
    const std::vector<EvmSimulationAsset>& assets,
    const std::vector<ProbeAnswer>& before,
    const std::vector<ProbeAnswer>& after) {
  std::vector<EthSimulateV1CallResult> calls;
  for (auto word : before) {
    calls.push_back(Probe(word));
  }
  calls.push_back(Call(std::move(logs)));
  for (auto word : after) {
    calls.push_back(Probe(word));
  }
  return evm::ParseEthSimulateV1Result(calls, assets, kAccount);
}

std::vector<EvmSimulationAsset> GetAssets(std::vector<Log> logs) {
  return evm::GetEthSimulateV1Assets(Call(std::move(logs)), kAccount);
}

// The result of `logs` with every probe failing, which leaves native changes
// and the approvals that come from logs.
mojom::EvmSimulationResultPtr GetResult(std::vector<Log> logs) {
  auto assets = GetAssets(logs);
  const std::vector<ProbeAnswer> failed(assets.size(), std::nullopt);
  return GetProbedResult(std::move(logs), assets, failed, failed);
}

template <typename... Ts>
std::vector<mojom::EvmSimulationBalanceChangePtr> Changes(Ts&&... changes) {
  std::vector<mojom::EvmSimulationBalanceChangePtr> result;
  (result.push_back(std::forward<Ts>(changes)), ...);
  return result;
}

}  // namespace

// Captured from Uniswap V2 swapExactETHForTokens on mainnet, swapping 0.1 ETH
// for USDC. The router wraps the ETH, so the user never holds WETH and only
// USDC is probed.
TEST(SimulationResponseParserUnitTest, EthSimulateV1EthToTokenSwap) {
  constexpr char kRouter[] = "0x7a250d5630b4cf539739df2c5dacb4c659f2488d";
  constexpr char kPair[] = "0xb4e16d0168e52d35cacd2c6185b44281ec28c9dc";
  const std::vector<Log> logs = {
      TransferLog(kTraceTransfersLog, kAccount, kRouter, "0x16345785d8a0000"),
      TransferLog(kTraceTransfersLog, kRouter, kWeth, "0x16345785d8a0000"),
      MakeLog(kWeth, {Topic("Deposit(address,uint256)"), Word(kRouter)},
              Word("0x16345785d8a0000")),
      TransferLog(kWeth, kRouter, kPair, "0x16345785d8a0000"),
      TransferLog(kToken, kPair, kAccount, "0x8c8b727"),
      MakeLog(kPair, {Topic("Sync(uint112,uint112)")}, Word("0x1"))};
  const std::vector<EvmSimulationAsset> assets = {{AssetKind::kErc20, kToken}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result = GetProbedResult(logs, assets, {"0x0"}, {"0x8c8b727"});
  ASSERT_TRUE(result);
  EXPECT_TRUE(result->success);
  EXPECT_EQ(result->balance_changes,
            Changes(BalanceChange::New(AssetKind::kNative, "", "",
                                       "0x16345785d8a0000", false),
                    BalanceChange::New(AssetKind::kErc20, kToken, "",
                                       "0x8c8b727", true)));
  EXPECT_TRUE(result->approvals.empty());
}

// Captured from WETH deposit() on mainnet. WETH emits Deposit, not Transfer.
TEST(SimulationResponseParserUnitTest, EthSimulateV1WrapNative) {
  const std::vector<Log> logs = {
      TransferLog(kTraceTransfersLog, kAccount, kWeth, "0xde0b6b3a7640000"),
      MakeLog(kWeth, {Topic("Deposit(address,uint256)"), Word(kAccount)},
              Word("0xde0b6b3a7640000"))};
  const std::vector<EvmSimulationAsset> assets = {{AssetKind::kErc20, kWeth}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result = GetProbedResult(logs, assets, {"0x0"}, {"0xde0b6b3a7640000"});
  ASSERT_TRUE(result);
  EXPECT_EQ(result->balance_changes,
            Changes(BalanceChange::New(AssetKind::kNative, "", "",
                                       "0xde0b6b3a7640000", false),
                    BalanceChange::New(AssetKind::kErc20, kWeth, "",
                                       "0xde0b6b3a7640000", true)));
}

// Shaped like a Sepolia eth_simulateV1 response: with EIP-7708 active, the
// protocol logs native transfers from 0xff..fe instead.
TEST(SimulationResponseParserUnitTest, EthSimulateV1Eip7708NativeTransfer) {
  const std::vector<Log> logs = {
      TransferLog(kEip7708TransferLog, kAccount, kOther, "0x1")};
  EXPECT_TRUE(GetAssets(logs).empty());

  auto result = GetResult(logs);
  ASSERT_TRUE(result);
  EXPECT_EQ(
      result->balance_changes,
      Changes(BalanceChange::New(AssetKind::kNative, "", "", "0x1", false)));
}

// Real native amounts can't overflow, so ones that do mean a broken response.
TEST(SimulationResponseParserUnitTest, EthSimulateV1NativeOverflowFails) {
  EXPECT_FALSE(
      GetResult({TransferLog(kTraceTransfersLog, kOther, kAccount, kMaxUint256),
                 TransferLog(kTraceTransfersLog, kOther, kAccount, "0x1")}));
  EXPECT_FALSE(
      GetResult({TransferLog(kTraceTransfersLog, kAccount, kOther, kMaxUint256),
                 TransferLog(kTraceTransfersLog, kAccount, kOther, "0x1")}));
}

TEST(SimulationResponseParserUnitTest, EthSimulateV1UnwrapNative) {
  const std::vector<Log> logs = {
      MakeLog(kWeth, {Topic("Withdrawal(address,uint256)"), Word(kAccount)},
              Word("0x5")),
      TransferLog(kTraceTransfersLog, kWeth, kAccount, "0x5")};
  const std::vector<EvmSimulationAsset> assets = {{AssetKind::kErc20, kWeth}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result = GetProbedResult(logs, assets, {"0x5"}, {"0x0"});
  ASSERT_TRUE(result);
  EXPECT_EQ(
      result->balance_changes,
      Changes(BalanceChange::New(AssetKind::kNative, "", "", "0x5", true),
              BalanceChange::New(AssetKind::kErc20, kWeth, "", "0x5", false)));
}

// Fee-on-transfer and rebasing tokens log amounts that differ from the
// balance change. The balances win.
TEST(SimulationResponseParserUnitTest, EthSimulateV1BalancesOverrideLogs) {
  auto result =
      GetProbedResult({TransferLog(kToken, kOther, kAccount, "0x64")},
                      {{AssetKind::kErc20, kToken}}, {"0x0"}, {"0x62"});
  ASSERT_TRUE(result);
  EXPECT_EQ(
      result->balance_changes,
      Changes(BalanceChange::New(AssetKind::kErc20, kToken, "", "0x62", true)));
}

// Contracts other than WETH emit Deposit(address,uint256) too, and transfers
// can cancel out. Only a changed balance is shown.
TEST(SimulationResponseParserUnitTest, EthSimulateV1UnchangedBalanceHidden) {
  const std::vector<Log> logs = {
      MakeLog(kToken, {Topic("Deposit(address,uint256)"), Word(kAccount)},
              Word("0x5")),
      TransferLog(kToken2, kAccount, kOther, "0x5"),
      TransferLog(kToken2, kOther, kAccount, "0x5")};
  const std::vector<EvmSimulationAsset> assets = {{AssetKind::kErc20, kToken},
                                                  {AssetKind::kErc20, kToken2}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result = GetProbedResult(logs, assets, {"0x1", "0x7"}, {"0x1", "0x7"});
  ASSERT_TRUE(result);
  EXPECT_TRUE(result->balance_changes.empty());
}

// Real tokens always answer balanceOf, so one that doesn't is left out.
TEST(SimulationResponseParserUnitTest, EthSimulateV1FailedProbeHidesAsset) {
  constexpr char kToken3[] = "0xdac17f958d2ee523a2206206994597c13d831ec7";
  auto result = GetProbedResult({},
                                {{AssetKind::kErc20, kToken},
                                 {AssetKind::kErc20, kToken2},
                                 {AssetKind::kErc20, kToken3}},
                                {std::nullopt, "0x5", "0x5"},
                                {"0x5", std::nullopt, "0x3"});
  ASSERT_TRUE(result);
  EXPECT_EQ(result->balance_changes,
            Changes(BalanceChange::New(AssetKind::kErc20, kToken3, "", "0x2",
                                       false)));

  // Return data shorter than a word is no answer either.
  std::vector<EthSimulateV1CallResult> calls = {Probe("0x1"), Call({}),
                                                Probe("0x2")};
  calls[2].return_data = "0x02";
  result = evm::ParseEthSimulateV1Result(calls, {{AssetKind::kErc20, kToken}},
                                         kAccount);
  ASSERT_TRUE(result);
  EXPECT_TRUE(result->balance_changes.empty());
}

TEST(SimulationResponseParserUnitTest, EthSimulateV1IgnoresOtherAccounts) {
  const std::vector<Log> logs = {
      TransferLog(kToken, kOther, kZero, "0x5"),
      ApprovalLog(kToken, kOther, kAccount, "0x5"),
      TransferLog(kTraceTransfersLog, kOther, kZero, "0x5")};
  EXPECT_TRUE(GetAssets(logs).empty());

  auto result = GetResult(logs);
  ASSERT_TRUE(result);
  EXPECT_TRUE(result->balance_changes.empty());
  EXPECT_TRUE(result->approvals.empty());
}

// ownerOf reverts for tokens that are not minted yet or burned.
TEST(SimulationResponseParserUnitTest, EthSimulateV1Erc721) {
  const std::string topic = Topic("Transfer(address,address,uint256)");
  const std::vector<Log> logs = {
      MakeLog(kNft, {topic, Word(kZero), Word(kAccount), Word("0x2a")}),
      MakeLog(kNft, {topic, Word(kAccount), Word(kZero), Word("0x3")}),
      MakeLog(kNft, {topic, Word(kAccount), Word(kOther), Word("0x7")}),
      MakeLog(kNft, {topic, Word(kOther), Word(kZero), Word("0x9")}),
  };
  const std::vector<EvmSimulationAsset> assets = {
      {AssetKind::kErc721, kNft, 0x2a},
      {AssetKind::kErc721, kNft, 0x3},
      {AssetKind::kErc721, kNft, 0x7}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result =
      GetProbedResult(logs, assets, {std::nullopt, kAccount, kAccount},
                      {kAccount, std::nullopt, kOther});
  ASSERT_TRUE(result);
  EXPECT_EQ(
      result->balance_changes,
      Changes(
          BalanceChange::New(AssetKind::kErc721, kNft, "0x2a", "0x1", true),
          BalanceChange::New(AssetKind::kErc721, kNft, "0x3", "0x1", false),
          BalanceChange::New(AssetKind::kErc721, kNft, "0x7", "0x1", false)));
}

TEST(SimulationResponseParserUnitTest, EthSimulateV1Erc1155) {
  constexpr char kMultiToken[] = "0x76be3b62873462d2142405439777e971754e8e77";
  const std::string single_topic =
      Topic("TransferSingle(address,address,address,uint256,uint256)");
  const std::string batch_topic =
      Topic("TransferBatch(address,address,address,uint256[],uint256[])");
  // (ids [0x1, 0x2], values [0x3, 0x4])
  const std::string batch_data =
      Words({"0x40", "0xa0", "0x2", "0x1", "0x2", "0x2", "0x3", "0x4"});
  const std::vector<Log> logs = {
      MakeLog(kMultiToken,
              {single_topic, Word(kOther), Word(kOther), Word(kAccount)},
              Words({"0x1", "0x5"})),
      MakeLog(kMultiToken,
              {batch_topic, Word(kOther), Word(kAccount), Word(kOther)},
              batch_data),
  };
  const std::vector<EvmSimulationAsset> assets = {
      {AssetKind::kErc1155, kMultiToken, 0x1},
      {AssetKind::kErc1155, kMultiToken, 0x2}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result = GetProbedResult(logs, assets, {"0x3", "0x4"}, {"0x5", "0x0"});
  ASSERT_TRUE(result);
  EXPECT_EQ(result->balance_changes,
            Changes(BalanceChange::New(AssetKind::kErc1155, kMultiToken, "0x1",
                                       "0x2", true),
                    BalanceChange::New(AssetKind::kErc1155, kMultiToken, "0x2",
                                       "0x4", false)));
}

// Captured from USDC approve(router, max) on mainnet. Allowances are read,
// since tokens also log Approval when an allowance is spent.
TEST(SimulationResponseParserUnitTest, EthSimulateV1Erc20Approval) {
  const std::vector<Log> logs = {
      ApprovalLog(kToken, kAccount, kOther, kMaxUint256)};
  const std::vector<EvmSimulationAsset> assets = {
      {AssetKind::kErc20, kToken, 0, kOther}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result = GetProbedResult(logs, assets, {"0x0"}, {kMaxUint256});
  ASSERT_TRUE(result);
  EXPECT_TRUE(result->balance_changes.empty());
  ASSERT_EQ(result->approvals.size(), 1u);
  EXPECT_EQ(result->approvals[0],
            mojom::EvmSimulationApproval::New(ApprovalKind::kErc20, kToken,
                                              kOther, "", kMaxUint256, true));

  // Approving what is already allowed changes nothing.
  result = GetProbedResult(logs, assets, {kMaxUint256}, {kMaxUint256});
  ASSERT_TRUE(result);
  EXPECT_TRUE(result->approvals.empty());

  // Nor does an allowance that can't be read.
  result = GetProbedResult(logs, assets, {std::nullopt}, {kMaxUint256});
  ASSERT_TRUE(result);
  EXPECT_TRUE(result->approvals.empty());
}

// Tokens such as OpenZeppelin v4 log Approval with the remaining allowance
// when a spender calls transferFrom.
TEST(SimulationResponseParserUnitTest, EthSimulateV1AllowanceSpendIsNotGrant) {
  const std::vector<Log> logs = {ApprovalLog(kToken, kAccount, kOther, "0x384"),
                                 TransferLog(kToken, kAccount, kZero, "0x64")};
  const std::vector<EvmSimulationAsset> assets = {
      {AssetKind::kErc20, kToken, 0, kOther}, {AssetKind::kErc20, kToken}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result =
      GetProbedResult(logs, assets, {"0x3e8", "0x3e8"}, {"0x384", "0x384"});
  ASSERT_TRUE(result);
  EXPECT_EQ(result->balance_changes,
            Changes(BalanceChange::New(AssetKind::kErc20, kToken, "", "0x64",
                                       false)));
  EXPECT_TRUE(result->approvals.empty());

  // Spending all of it is no revoke either.
  result = GetProbedResult(logs, assets, {"0x64", "0x64"}, {"0x0", "0x0"});
  ASSERT_TRUE(result);
  EXPECT_TRUE(result->approvals.empty());
}

// permit followed by transferFrom can log just the grant and the transfer,
// and leaves the rest of the grant.
TEST(SimulationResponseParserUnitTest, EthSimulateV1PermitThenTransferFrom) {
  const std::vector<Log> logs = {ApprovalLog(kToken, kAccount, kOther, "0x3e8"),
                                 TransferLog(kToken, kAccount, kOther, "0x64")};
  const std::vector<EvmSimulationAsset> assets = {
      {AssetKind::kErc20, kToken, 0, kOther}, {AssetKind::kErc20, kToken}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result =
      GetProbedResult(logs, assets, {"0x0", "0x3e8"}, {"0x384", "0x384"});
  ASSERT_TRUE(result);
  ASSERT_EQ(result->approvals.size(), 1u);
  EXPECT_EQ(result->approvals[0],
            mojom::EvmSimulationApproval::New(ApprovalKind::kErc20, kToken,
                                              kOther, "", "0x384", true));
}

TEST(SimulationResponseParserUnitTest, EthSimulateV1Erc20Revoke) {
  const std::vector<Log> logs = {ApprovalLog(kToken, kAccount, kOther, "0x0")};
  const std::vector<EvmSimulationAsset> assets = {
      {AssetKind::kErc20, kToken, 0, kOther}};
  EXPECT_EQ(GetAssets(logs), assets);

  auto result = GetProbedResult(logs, assets, {"0x5"}, {"0x0"});
  ASSERT_TRUE(result);
  ASSERT_EQ(result->approvals.size(), 1u);
  EXPECT_EQ(result->approvals[0],
            mojom::EvmSimulationApproval::New(ApprovalKind::kErc20, kToken,
                                              kOther, "", "0x0", true));
}

// An ERC-721 token has one approved address, which approving the zero address
// clears, and so does a transfer, which not every token logs.
TEST(SimulationResponseParserUnitTest, EthSimulateV1Erc721ApprovalFinalState) {
  const std::string topic = Topic("Approval(address,address,uint256)");
  auto result = GetResult({
      MakeLog(kNft, {topic, Word(kAccount), Word(kOther), Word("0x8")}),
      MakeLog(kNft, {topic, Word(kAccount), Word(kToken2), Word("0x8")}),
      MakeLog(kNft, {topic, Word(kAccount), Word(kOther), Word("0x9")}),
      MakeLog(kNft, {topic, Word(kAccount), Word(kZero), Word("0x9")}),
      MakeLog(kNft, {Topic("Transfer(address,address,uint256)"), Word(kAccount),
                     Word(kToken2), Word("0x9")}),
      MakeLog(kNft, {topic, Word(kAccount), Word(kOther), Word("0xa")}),
      MakeLog(kNft, {Topic("Transfer(address,address,uint256)"), Word(kAccount),
                     Word(kOther), Word("0xa")}),
  });

  ASSERT_TRUE(result);
  ASSERT_EQ(result->approvals.size(), 1u);
  EXPECT_EQ(result->approvals[0],
            mojom::EvmSimulationApproval::New(ApprovalKind::kErc721, kNft,
                                              kToken2, "0x8", "", true));
}

TEST(SimulationResponseParserUnitTest,
     EthSimulateV1ApprovalForAllKeepsFinalState) {
  const std::string topic = Topic("ApprovalForAll(address,address,bool)");
  auto result = GetResult(
      {MakeLog(kNft, {topic, Word(kAccount), Word(kOther)}, Word("0x1")),
       MakeLog(kNft, {topic, Word(kAccount), Word(kOther)}, Word("0x0"))});

  ASSERT_TRUE(result);
  ASSERT_EQ(result->approvals.size(), 1u);
  EXPECT_EQ(result->approvals[0],
            mojom::EvmSimulationApproval::New(ApprovalKind::kApprovalForAll,
                                              kNft, kOther, "", "", false));
}

TEST(SimulationResponseParserUnitTest, EthSimulateV1Reverted) {
  EthSimulateV1CallResult reverted;
  reverted.revert_reason = "execution reverted";
  reverted.logs.push_back(TransferLog(kToken, kOther, kAccount, "0x5"));

  // The transaction can also revert between the probes, when the chain moved
  // on since it was first simulated.
  for (size_t asset_count : {0u, 1u}) {
    SCOPED_TRACE(asset_count);
    std::vector<EthSimulateV1CallResult> calls(2 * asset_count + 1,
                                               Probe("0x1"));
    calls[asset_count] = reverted;
    std::vector<EvmSimulationAsset> assets(asset_count,
                                           {AssetKind::kErc20, kToken});
    auto result = evm::ParseEthSimulateV1Result(calls, assets, kAccount);

    ASSERT_TRUE(result);
    EXPECT_FALSE(result->success);
    EXPECT_EQ(result->revert_reason, "execution reverted");
    EXPECT_TRUE(result->balance_changes.empty());
    EXPECT_TRUE(result->approvals.empty());
  }
}

// The chain can move on between the two simulations, so that the transaction
// changes an asset that the first one didn't, such as the next NFT of a mint.
TEST(SimulationResponseParserUnitTest, EthSimulateV1UnprobedAssetFails) {
  const std::vector<Log> logs = {
      MakeLog(kNft, {Topic("Transfer(address,address,uint256)"), Word(kZero),
                     Word(kAccount), Word("0x2b")}),
  };
  EXPECT_FALSE(GetProbedResult(logs, {{AssetKind::kErc721, kNft, 0x2a}},
                               {std::nullopt}, {kAccount}));
  EXPECT_FALSE(GetProbedResult(logs, {}, {}, {}));
  EXPECT_TRUE(GetProbedResult(logs, {{AssetKind::kErc721, kNft, 0x2b}},
                              {std::nullopt}, {kAccount}));
}

TEST(SimulationResponseParserUnitTest, EthSimulateV1WrongShape) {
  const std::vector<EvmSimulationAsset> assets = {{AssetKind::kErc20, kToken}};
  EXPECT_FALSE(evm::ParseEthSimulateV1Result({}, {}, kAccount));
  EXPECT_FALSE(evm::ParseEthSimulateV1Result({Call({})}, assets, kAccount));
  EXPECT_FALSE(evm::ParseEthSimulateV1Result(
      {Probe("0x1"), Call({}), Probe("0x1"), Probe("0x1")}, assets, kAccount));
}

TEST(SimulationResponseParserUnitTest,
     EthSimulateV1AddressesAreCaseInsensitive) {
  auto assets = evm::GetEthSimulateV1Assets(
      Call({TransferLog(base::ToUpperASCII(kToken), kOther, kAccount, "0x5")}),
      base::ToLowerASCII(kAccount));
  EXPECT_EQ(assets,
            (std::vector<EvmSimulationAsset>{{AssetKind::kErc20, kToken}}));

  std::vector<EthSimulateV1CallResult> calls = {Call({TransferLog(
      base::ToUpperASCII(kTraceTransfersLog), kOther, kAccount, "0x5")})};
  auto result =
      evm::ParseEthSimulateV1Result(calls, {}, base::ToUpperASCII(kAccount));
  ASSERT_TRUE(result);
  EXPECT_EQ(
      result->balance_changes,
      Changes(BalanceChange::New(AssetKind::kNative, "", "", "0x5", true)));
}

TEST(SimulationResponseParserUnitTest, EthSimulateV1MalformedLogsSkipped) {
  auto assets = GetAssets(
      {MakeLog(kToken, {}, Word("0x1")),
       MakeLog(
           kToken,
           {Topic("Transfer(address,address,uint256)"), "0x1", Word(kAccount)},
           Word("0x1")),
       MakeLog(kToken, {Topic("Deposit(address,uint256)")}, Word("0x1")),
       MakeLog(kNft, {Topic("Transfer(address,address,uint256)"), Word(kOther),
                      Word(kAccount), "0xzz"}),
       MakeLog(kNft,
               {Topic("TransferSingle(address,address,address,uint256,"
                      "uint256)"),
                Word(kOther), Word(kOther), Word(kAccount)},
               "0x1"),
       MakeLog(
           kToken,
           {Topic("Approval(address,address,uint256)"), Word(kAccount), "0x1"},
           Word("0x1")),
       TransferLog(kToken2, kOther, kAccount, "0x2")});
  EXPECT_EQ(assets,
            (std::vector<EvmSimulationAsset>{{AssetKind::kErc20, kToken2}}));
}

// Token balances are read, so a token Transfer whose value can't be decoded
// still names the token. A native one is left out, since its value is the
// change.
TEST(SimulationResponseParserUnitTest,
     EthSimulateV1TransferValueOnlyForNative) {
  const std::string topic = Topic("Transfer(address,address,uint256)");
  EXPECT_EQ(GetAssets({MakeLog(kToken, {topic, Word(kOther), Word(kAccount)},
                               "0xzz")}),
            (std::vector<EvmSimulationAsset>{{AssetKind::kErc20, kToken}}));

  auto result = GetResult({MakeLog(
      kTraceTransfersLog, {topic, Word(kOther), Word(kAccount)}, "0xzz")});
  ASSERT_TRUE(result);
  EXPECT_TRUE(result->balance_changes.empty());
}

}  // namespace brave_wallet
