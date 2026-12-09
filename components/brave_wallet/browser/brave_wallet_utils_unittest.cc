/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/strings/string_util.h"
#include "base/test/gtest_util.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/values_test_util.h"
#include "base/values.h"
#include "brave/components/brave_wallet/browser/network_manager.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/brave_wallet_types.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/test_utils.h"
#include "brave/components/brave_wallet/common/value_conversion_utils.h"
#include "build/build_config.h"
#include "components/prefs/testing_pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/origin.h"

using base::test::ParseJsonDict;
using testing::Contains;
using testing::ElementsAreArray;
using testing::Eq;
using testing::Not;

namespace brave_wallet {

namespace {

constexpr size_t kDefaultAssetCount = 20u;

}

TEST(BraveWalletUtilsUnitTest, EncodeString) {
  std::string output;
  EXPECT_TRUE(EncodeString("one", &output));
  EXPECT_EQ(output,
            // Count for input string.
            "0x0000000000000000000000000000000000000000000000000000000000000003"
            // Encoding for input string.
            "6f6e650000000000000000000000000000000000000000000000000000000000");

  output.clear();
  EXPECT_TRUE(EncodeString(
      "oneoneoneoneoneoneoneoneoneoneoneoneoneoneoneoneoneoneoneoneoneoneoneon"
      "e",
      &output));
  EXPECT_EQ(
      output,
      // Count for input string.
      "0x0000000000000000000000000000000000000000000000000000000000000048"
      // Encoding for input string.
      "6f6e656f6e656f6e656f6e656f6e656f6e656f6e656f6e656f6e656f6e656f6e656f6e"
      "656f6e656f6e656f6e656f6e656f6e656f6e656f6e656f6e656f6e656f6e656f6e656f"
      "6e65000000000000000000000000000000000000000000000000");

  output.clear();
  EXPECT_TRUE(EncodeString("", &output));
  EXPECT_EQ(
      output,
      "0x0000000000000000000000000000000000000000000000000000000000000000");

  output.clear();
  std::string invalid_input = "\xF0\x8F\xBF\xBE";
  EXPECT_FALSE(base::IsStringUTF8(invalid_input));
  EXPECT_FALSE(EncodeString(invalid_input, &output));
}

TEST(BraveWalletUtilsUnitTest, EncodeStringArray) {
  std::vector<std::string> input({"one", "two", "three"});
  std::string output;
  EXPECT_TRUE(EncodeStringArray(input, &output));
  EXPECT_EQ(output,
            // count of elements in input array
            "0x0000000000000000000000000000000000000000000000000000000000000003"
            // offsets to array elements
            "0000000000000000000000000000000000000000000000000000000000000060"
            "00000000000000000000000000000000000000000000000000000000000000a0"
            "00000000000000000000000000000000000000000000000000000000000000e0"
            // count for "one"
            "0000000000000000000000000000000000000000000000000000000000000003"
            // encoding for "one"
            "6f6e650000000000000000000000000000000000000000000000000000000000"
            // count for "two"
            "0000000000000000000000000000000000000000000000000000000000000003"
            // encoding for "two"
            "74776f0000000000000000000000000000000000000000000000000000000000"
            // count for "three"
            "0000000000000000000000000000000000000000000000000000000000000005"
            // encoding for "three"
            "7468726565000000000000000000000000000000000000000000000000000000");

  input = {"one", "one two three four five six seven eight nine", "two",
           "one two three four five six seven eight nine ten", "three"};
  output.clear();
  EXPECT_TRUE(EncodeStringArray(input, &output));

  EXPECT_EQ(output,
            // count of elements in input array
            "0x0000000000000000000000000000000000000000000000000000000000000005"
            // offsets to array elements
            "00000000000000000000000000000000000000000000000000000000000000a0"
            "00000000000000000000000000000000000000000000000000000000000000e0"
            "0000000000000000000000000000000000000000000000000000000000000140"
            "0000000000000000000000000000000000000000000000000000000000000180"
            "00000000000000000000000000000000000000000000000000000000000001e0"
            // count for "one"
            "0000000000000000000000000000000000000000000000000000000000000003"
            // encoding for "one"
            "6f6e650000000000000000000000000000000000000000000000000000000000"
            // count for "one two three four five six seven eight nine"
            "000000000000000000000000000000000000000000000000000000000000002c"
            // encoding for "one two three four five six seven eight nine"
            "6f6e652074776f20746872656520666f75722066697665207369782073657665"
            "6e206569676874206e696e650000000000000000000000000000000000000000"
            // count for "two"
            "0000000000000000000000000000000000000000000000000000000000000003"
            // encoding for "two"
            "74776f0000000000000000000000000000000000000000000000000000000000"
            // count for "one two three four five six seven eight nine ten"
            "0000000000000000000000000000000000000000000000000000000000000030"
            // encoding for "one two three four five six seven eight nine ten"
            "6f6e652074776f20746872656520666f75722066697665207369782073657665"
            "6e206569676874206e696e652074656e00000000000000000000000000000000"
            // count for "three"
            "0000000000000000000000000000000000000000000000000000000000000005"
            // encoding for "three"
            "7468726565000000000000000000000000000000000000000000000000000000");

  input = {"", "one", "", "two", "", "three"};
  output.clear();
  EXPECT_TRUE(EncodeStringArray(input, &output));

  EXPECT_EQ(output,
            "0x0000000000000000000000000000000000000000000000000000000000000006"
            // offsets to array elements
            "00000000000000000000000000000000000000000000000000000000000000c0"
            "00000000000000000000000000000000000000000000000000000000000000e0"
            "0000000000000000000000000000000000000000000000000000000000000120"
            "0000000000000000000000000000000000000000000000000000000000000140"
            "0000000000000000000000000000000000000000000000000000000000000180"
            "00000000000000000000000000000000000000000000000000000000000001a0"
            // count for ""
            "0000000000000000000000000000000000000000000000000000000000000000"
            // count for "one"
            "0000000000000000000000000000000000000000000000000000000000000003"
            // encoding for "one"
            "6f6e650000000000000000000000000000000000000000000000000000000000"
            // count for ""
            "0000000000000000000000000000000000000000000000000000000000000000"
            // count for "two"
            "0000000000000000000000000000000000000000000000000000000000000003"
            // encoding for "two"
            "74776f0000000000000000000000000000000000000000000000000000000000"
            // count for ""
            "0000000000000000000000000000000000000000000000000000000000000000"
            // count for "three"
            "0000000000000000000000000000000000000000000000000000000000000005"
            // encoding for "three"
            "7468726565000000000000000000000000000000000000000000000000000000");

  input = {"one", "\xF0\x8F\xBF\xBE"};
  output.clear();
  EXPECT_FALSE(EncodeStringArray(input, &output));
}

TEST(BraveWalletUtilsUnitTest, DecodeString) {
  std::string output;
  EXPECT_TRUE(DecodeString(
      0,
      // count for "one"
      "0000000000000000000000000000000000000000000000000000000000000003"
      // encoding for "one"
      "6f6e650000000000000000000000000000000000000000000000000000000000",
      &output));
  EXPECT_EQ(output, "one");

  output.clear();
  EXPECT_TRUE(DecodeString(
      0,
      // count for "one two three four five six seven eight nine"
      "000000000000000000000000000000000000000000000000000000000000002c"
      // encoding for "one two three four five six seven eight nine"
      "6f6e652074776f20746872656520666f75722066697665207369782073657665"
      "6e206569676874206e696e650000000000000000000000000000000000000000",
      &output));
  EXPECT_EQ(output, "one two three four five six seven eight nine");

  output.clear();
  EXPECT_TRUE(DecodeString(
      0,
      // count for ""
      "0000000000000000000000000000000000000000000000000000000000000000",
      &output));
  EXPECT_EQ(output, "");

  // Test invalid inputs.
  output.clear();
  EXPECT_FALSE(DecodeString(0, "", &output));
  EXPECT_FALSE(DecodeString(0, "invalid string", &output));
  EXPECT_FALSE(DecodeString(
      0,
      // invalid count
      "6f6e650000000000000000000000000000000000000000000000000000000000",
      &output));

  EXPECT_FALSE(DecodeString(
      0,
      // count for "one"
      "0000000000000000000000000000000000000000000000000000000000000003"
      // invalid encoding for "one": len < expected len of encoding for "one"
      "6f6e",
      &output));

  EXPECT_FALSE(DecodeString(
      0,
      // count for "one" without encoding of string
      "0000000000000000000000000000000000000000000000000000000000000003",
      &output));

  EXPECT_FALSE(DecodeString(
      64,  // out-of-bound offset
      "0000000000000000000000000000000000000000000000000000000000000001",
      &output));

  EXPECT_FALSE(DecodeString(
      999999,  // out-of-bound invalid offset
      // count for "one two three four five six seven eight nine"
      "000000000000000000000000000000000000000000000000000000000000002c"
      // encoding for "one two three four five six seven eight nine"
      "6f6e652074776f20746872656520666f75722066697665207369782073657665"
      "6e206569676874206e696e650000000000000000000000000000000000000000",
      &output));
}

TEST(BraveWalletUtilsUnitTest, TransactionReceiptAndValue) {
  TransactionReceipt tx_receipt;
  tx_receipt.transaction_hash =
      "0xb903239f8543d04b5dc1ba6579132b143087c68db1b2168786408fcbce568238";
  tx_receipt.transaction_index = 0x1;
  tx_receipt.block_number = 0xb;
  tx_receipt.block_hash =
      "0xc6ef2fc5426d6ad6fd9e2a26abeab0aa2411b7ab17f30a99d3cb96aed1d1055b";
  tx_receipt.cumulative_gas_used = 0x33bc;
  tx_receipt.gas_used = 0x4dc;
  tx_receipt.from = "0x2f015c60e0be116b1f0cd534704db9c92118fb6a";
  tx_receipt.to = "0x3535353535353535353535353535353535353535";
  tx_receipt.contract_address = "0xb60e8dd61c5d32be8058bb8eb970870f07233155";
  tx_receipt.logs_bloom = "0x00000000000000000000000000000f10";
  tx_receipt.status = true;

  base::DictValue tx_receipt_value = TransactionReceiptToValue(tx_receipt);
  auto tx_receipt_from_value = ValueToTransactionReceipt(tx_receipt_value);
  ASSERT_NE(tx_receipt_from_value, std::nullopt);
  EXPECT_EQ(tx_receipt, *tx_receipt_from_value);

  // Every key is required.
  for (const char* key :
       {"transaction_hash", "transaction_index", "block_hash", "block_number",
        "from", "to", "cumulative_gas_used", "gas_used", "contract_address",
        "logs_bloom", "status"}) {
    SCOPED_TRACE(key);
    base::DictValue value = tx_receipt_value.Clone();
    ASSERT_TRUE(value.Remove(key));
    EXPECT_EQ(ValueToTransactionReceipt(value), std::nullopt);
  }

  // Numeric fields must be valid 0x-prefixed hex.
  for (const char* key : {"transaction_index", "block_number",
                          "cumulative_gas_used", "gas_used"}) {
    for (const char* invalid : {"zz", "1"}) {
      SCOPED_TRACE(testing::Message() << key << "=" << invalid);
      base::DictValue value = tx_receipt_value.Clone();
      value.Set(key, invalid);
      EXPECT_EQ(ValueToTransactionReceipt(value), std::nullopt);
    }
  }

  // Status must be a bool.
  {
    base::DictValue value = tx_receipt_value.Clone();
    value.Set("status", "true");
    EXPECT_EQ(ValueToTransactionReceipt(value), std::nullopt);
  }
}

TEST(BraveWalletUtilsUnitTest, SwapInfoToValue_Basic) {
  auto swap_info = mojom::SwapInfo::New();
  swap_info->source_coin = mojom::CoinType::ETH;
  swap_info->source_chain_id = mojom::kMainnetChainId;
  swap_info->source_token_address =
      "0x0D8775F648430679A709E98d2b0Cb6250d2887EF";
  swap_info->source_amount = "1000000000000000000";
  swap_info->destination_coin = mojom::CoinType::ETH;
  swap_info->destination_chain_id = mojom::kMainnetChainId;
  swap_info->destination_token_address =
      "0xdAC17F958D2ee523a2206206994597C13D831ec7";
  swap_info->destination_amount = "2000000";
  swap_info->destination_amount_min = "1950000";
  swap_info->recipient = "0x742d35Cc6634C0532925a3b844Bc9e7595f0bEb";
  swap_info->provider = mojom::SwapProvider::kZeroEx;
  swap_info->route_id = "test-route-id";

  base::DictValue value = SwapInfoToValue(swap_info);

  // Verify all fields are correctly serialized
  EXPECT_EQ(value, ParseJsonDict(R"({
    "source_coin": "ETH",
    "source_chain_id": "0x1",
    "source_token_address": "0x0D8775F648430679A709E98d2b0Cb6250d2887EF",
    "source_amount": "1000000000000000000",
    "destination_coin": "ETH",
    "destination_chain_id": "0x1",
    "destination_token_address":
        "0xdAC17F958D2ee523a2206206994597C13D831ec7",
    "destination_amount": "2000000",
    "destination_amount_min": "1950000",
    "recipient": "0x742d35Cc6634C0532925a3b844Bc9e7595f0bEb",
    "provider": "ZERO_EX",
    "route_id": "test-route-id"
  })"));
}

TEST(BraveWalletUtilsUnitTest, SwapInfoToValueAndBack_RoundTrip) {
  auto swap_info = mojom::SwapInfo::New();
  swap_info->source_coin = mojom::CoinType::SOL;
  swap_info->source_chain_id = mojom::kSolanaMainnet;
  swap_info->source_token_address =
      "So11111111111111111111111111111111111111112";
  swap_info->source_amount = "1000000000";
  swap_info->destination_coin = mojom::CoinType::SOL;
  swap_info->destination_chain_id = mojom::kSolanaMainnet;
  swap_info->destination_token_address =
      "EPjFWdd5AufqSSqeM2qN1xzybapC8G4wEGGkZwyTDt1v";
  swap_info->destination_amount = "50000000";
  swap_info->destination_amount_min = "49000000";
  swap_info->recipient = "5tzFkiKscXHK5ZXCGbXZxdw7gTjjD1mBwuoFbhUvuAi9";
  swap_info->provider = mojom::SwapProvider::kJupiter;
  swap_info->route_id = "test-route-id";

  base::DictValue value = SwapInfoToValue(swap_info);
  auto swap_info_from_value = ValueToSwapInfo(value);

  ASSERT_TRUE(swap_info_from_value);
  EXPECT_EQ(swap_info, swap_info_from_value);
}

TEST(BraveWalletUtilsUnitTest, SwapInfoToValue_NullPtr) {
  mojom::SwapInfoPtr null_swap_info;
  base::DictValue value = SwapInfoToValue(null_swap_info);
  EXPECT_TRUE(value.empty());
}

TEST(BraveWalletUtilsUnitTest, SwapInfoToValue_DifferentProviders) {
  std::vector<mojom::SwapProvider> providers = {
      mojom::SwapProvider::kAuto,    mojom::SwapProvider::kLiFi,
      mojom::SwapProvider::kZeroEx,  mojom::SwapProvider::kJupiter,
      mojom::SwapProvider::kSquid,   mojom::SwapProvider::kNearIntents,
      mojom::SwapProvider::kCowSwap,
  };

  for (auto provider : providers) {
    auto swap_info = mojom::SwapInfo::New();
    swap_info->source_coin = mojom::CoinType::ETH;
    swap_info->source_chain_id = mojom::kMainnetChainId;
    swap_info->source_token_address = "";
    swap_info->source_amount = "1000000000000000000";
    swap_info->destination_coin = mojom::CoinType::ETH;
    swap_info->destination_chain_id = mojom::kMainnetChainId;
    swap_info->destination_token_address = "";
    swap_info->destination_amount = "2000000000000000000";
    swap_info->destination_amount_min = "";
    swap_info->recipient = "0x742d35Cc6634C0532925a3b844Bc9e7595f0bEb";
    swap_info->provider = provider;
    swap_info->route_id = "test-route-id";

    base::DictValue value = SwapInfoToValue(swap_info);
    auto swap_info_from_value = ValueToSwapInfo(value);

    ASSERT_TRUE(swap_info_from_value);
    EXPECT_EQ(swap_info->provider, swap_info_from_value->provider);

    if (provider == mojom::SwapProvider::kCowSwap) {
      ASSERT_TRUE(value.FindString("provider"));
      EXPECT_EQ(*value.FindString("provider"), "COW_SWAP");
    }
  }
}

TEST(BraveWalletUtilsUnitTest, ValueToSwapInfo_InvalidCoin) {
  base::DictValue value;
  value.Set("source_coin", "INVALID_COIN");
  value.Set("source_chain_id", mojom::kMainnetChainId);
  value.Set("source_token_address", "");
  value.Set("source_amount", "1000000000000000000");
  value.Set("destination_coin", "ETH");
  value.Set("destination_chain_id", mojom::kMainnetChainId);
  value.Set("destination_token_address", "");
  value.Set("destination_amount", "2000000000000000000");
  value.Set("recipient", "0x742d35Cc6634C0532925a3b844Bc9e7595f0bEb");
  value.Set("provider", "AUTO");
  value.Set("route_id", "test-route-id");

  auto swap_info = ValueToSwapInfo(value);
  EXPECT_FALSE(swap_info);

  value.Set("source_coin", "ETH");
  swap_info = ValueToSwapInfo(value);
  EXPECT_TRUE(swap_info);

  value.Set("destination_coin", "INVALID_COIN");
  swap_info = ValueToSwapInfo(value);
  EXPECT_FALSE(swap_info);
}

TEST(BraveWalletUtilsUnitTest, ValueToSwapInfo_MissingRequiredFields) {
  // All required fields for mojom::SwapInfo
  const char* required_fields[] = {"source_coin",
                                   "source_chain_id",
                                   "source_token_address",
                                   "source_amount",
                                   "destination_coin",
                                   "destination_chain_id",
                                   "destination_token_address",
                                   "destination_amount",
                                   "recipient",
                                   "provider",
                                   "route_id"};

  base::DictValue base_value;
  base_value.Set("source_coin", "ETH");
  base_value.Set("source_chain_id", mojom::kMainnetChainId);
  base_value.Set("source_token_address", "");
  base_value.Set("source_amount", "1000000000000000000");
  base_value.Set("destination_coin", "ETH");
  base_value.Set("destination_chain_id", mojom::kMainnetChainId);
  base_value.Set("destination_token_address", "");
  base_value.Set("destination_amount", "2000000000000000000");
  base_value.Set("recipient", "0x742d35Cc6634C0532925a3b844Bc9e7595f0bEb");
  base_value.Set("provider", "AUTO");
  base_value.Set("route_id", "test-route-id");

  // The valid dict should be accepted
  auto valid_swap_info = ValueToSwapInfo(base_value);
  ASSERT_TRUE(valid_swap_info);
  // destination_amount_min is optional and defaults to an empty string.
  EXPECT_EQ(valid_swap_info->destination_amount_min, "");
  EXPECT_EQ(valid_swap_info->route_id, "test-route-id");

  for (const auto* field : required_fields) {
    base::DictValue value = base_value.Clone();
    value.Remove(field);
    auto swap_info = ValueToSwapInfo(value);
    EXPECT_FALSE(swap_info) << "Field missing: " << field;
  }
}

TEST(BraveWalletUtilsTest, IsEndpointUsingBraveWalletProxy) {
  // Test with valid URLs that should match the proxy domains
  EXPECT_TRUE(IsEndpointUsingBraveWalletProxy(
      GURL("https://ethereum-mainnet.wallet.brave.com")));
  EXPECT_TRUE(IsEndpointUsingBraveWalletProxy(
      GURL("https://ethereum-mainnet.wallet.bravesoftware.com")));
  EXPECT_TRUE(IsEndpointUsingBraveWalletProxy(
      GURL("https://ethereum-mainnet.wallet.s.brave.io")));

  // Test with invalid URLs that should not match the proxy domains
  EXPECT_FALSE(IsEndpointUsingBraveWalletProxy(GURL("https://example.com")));
  EXPECT_FALSE(
      IsEndpointUsingBraveWalletProxy(GURL("https://wallet.brave.io")));
  EXPECT_FALSE(IsEndpointUsingBraveWalletProxy(GURL("https://brave.com")));
  EXPECT_TRUE(IsEndpointUsingBraveWalletProxy(
      GURL("https://zcash.wallet.brave.software")));
  EXPECT_FALSE(
      IsEndpointUsingBraveWalletProxy(GURL("https://zcash.brave.software")));
  EXPECT_FALSE(
      IsEndpointUsingBraveWalletProxy(GURL("https://zcash.wallet.brave.soft")));
}

TEST(BraveWalletUtilsUnitTest, GetPrefKeyForCoinType) {
  EXPECT_EQ(GetPrefKeyForCoinType(mojom::CoinType::ETH), "ethereum");
  EXPECT_EQ(GetPrefKeyForCoinType(mojom::CoinType::FIL), "filecoin");
  EXPECT_EQ(GetPrefKeyForCoinType(mojom::CoinType::SOL), "solana");
  EXPECT_EQ(GetPrefKeyForCoinType(mojom::CoinType::BTC), "bitcoin");
  EXPECT_EQ(GetPrefKeyForCoinType(mojom::CoinType::ZEC), "zcash");
  EXPECT_EQ(GetPrefKeyForCoinType(mojom::CoinType::ADA), "cardano");
  EXPECT_EQ(GetPrefKeyForCoinType(mojom::CoinType::DOT), "polkadot");

  static_assert(AllCoinsTested<7>());
}

TEST(BraveWalletUtilsDeathTest, GetPrefKeyForCoinTypeInvalid) {
  EXPECT_NOTREACHED_DEATH(
      GetPrefKeyForCoinType(static_cast<mojom::CoinType>(2016)));
}

TEST(BraveWalletUtilsUnitTest, eTLDPlusOne) {
  EXPECT_EQ("", eTLDPlusOne(url::Origin()));
  EXPECT_EQ("brave.com",
            eTLDPlusOne(url::Origin::Create(GURL("https://blog.brave.com"))));
  EXPECT_EQ("brave.com",
            eTLDPlusOne(url::Origin::Create(GURL("https://...brave.com"))));
  EXPECT_EQ(
      "brave.com",
      eTLDPlusOne(url::Origin::Create(GURL("https://a.b.c.d.brave.com/1"))));
  EXPECT_EQ("brave.github.io", eTLDPlusOne(url::Origin::Create(GURL(
                                   "https://a.b.brave.github.io/example"))));
  EXPECT_EQ("", eTLDPlusOne(url::Origin::Create(GURL("https://github.io"))));
}

TEST(BraveWalletUtilsUnitTest, MakeOriginInfo) {
  auto origin_info =
      MakeOriginInfo(url::Origin::Create(GURL("https://blog.brave.com:443")));
  EXPECT_EQ("https://blog.brave.com", origin_info->origin_spec);
  EXPECT_EQ("brave.com", origin_info->e_tld_plus_one);
}

TEST(BraveWalletUtilsUnitTest, MakeOriginInfoAllowsNonDappOrigins) {
  const url::Origin wallet_origin =
      url::Origin::Create(GURL("chrome://wallet"));
  auto wallet_origin_info = MakeOriginInfo(wallet_origin);
  ASSERT_TRUE(wallet_origin_info);
  EXPECT_EQ(wallet_origin.Serialize(), wallet_origin_info->origin_spec);

  const url::Origin opaque_origin;
  auto opaque_origin_info = MakeOriginInfo(opaque_origin);
  ASSERT_TRUE(opaque_origin_info);
  EXPECT_EQ(opaque_origin.Serialize(), opaque_origin_info->origin_spec);
}

TEST(BraveWalletUtilsUnitTest, GenerateRandomHexString) {
  std::set<std::string> strings;
  for (int i = 0; i < 1000; ++i) {
    auto random_string = GenerateRandomHexString();
    EXPECT_EQ(64u, random_string.size());
    EXPECT_TRUE(std::ranges::all_of(random_string, base::IsHexDigit<char>));
    EXPECT_FALSE(strings.contains(random_string));
    strings.insert(random_string);
  }
}

TEST(BraveWalletUtilsUnitTest, BitcoinNativeAssets) {
  EXPECT_EQ(
      BlockchainTokenToValue(GetBitcoinNativeToken(mojom::kBitcoinMainnet)),
      ParseJsonDict(R"(
      {
        "address": "",
        "chain_id": "bitcoin_mainnet",
        "coin": 0,
        "coingecko_id": "btc",
        "decimals": 8,
        "is_compressed": false,
        "is_erc1155": false,
        "is_erc20": false,
        "is_erc721": false,
        "spl_token_program": 1,
        "is_nft": false,
        "is_spam": false,
        "logo": "btc.png",
        "name": "Bitcoin",
        "symbol": "BTC",
        "token_id": "",
        "visible": true,
        "zcash_token_type": 0
      }
      )"));

  EXPECT_EQ(
      BlockchainTokenToValue(GetBitcoinNativeToken(mojom::kBitcoinTestnet)),
      ParseJsonDict(R"(
      {
        "address": "",
        "chain_id": "bitcoin_testnet",
        "coin": 0,
        "coingecko_id": "",
        "decimals": 8,
        "is_compressed": false,
        "is_erc1155": false,
        "is_erc20": false,
        "is_erc721": false,
        "spl_token_program": 1,
        "is_nft": false,
        "is_spam": false,
        "logo": "btc.png",
        "name": "Bitcoin",
        "symbol": "BTC",
        "token_id": "",
        "visible": true,
        "zcash_token_type": 0
      }
      )"));
}

TEST(BraveWalletUtilsUnitTest, ZcashNativeAssets) {
  EXPECT_EQ(BlockchainTokenToValue(GetZcashNativeToken(mojom::kZCashMainnet)),
            [] {
              auto dict = ParseJsonDict(R"(
      {
        "address": "",
        "chain_id": "zcash_mainnet",
        "coin": 133,
        "coingecko_id": "zec",
        "decimals": 8,
        "is_compressed": false,
        "is_erc1155": false,
        "is_erc20": false,
        "is_erc721": false,
        "spl_token_program": 1,
        "is_nft": false,
        "is_spam": false,
        "logo": "zec.png",
        "name": "Zcash",
        "symbol": "ZEC",
        "token_id": "",
        "visible": true
      }
      )");
              dict.Set("zcash_token_type",
                       static_cast<int>(mojom::ZCashTokenType::kTransparent));
              return dict;
            }());

  EXPECT_EQ(BlockchainTokenToValue(GetZcashNativeToken(mojom::kZCashTestnet)),
            [] {
              auto dict = ParseJsonDict(R"(
      {
        "address": "",
        "chain_id": "zcash_testnet",
        "coin": 133,
        "coingecko_id": "zec",
        "decimals": 8,
        "is_compressed": false,
        "is_erc1155": false,
        "is_erc20": false,
        "is_erc721": false,
        "spl_token_program": 1,
        "is_nft": false,
        "is_spam": false,
        "logo": "zec.png",
        "name": "Zcash",
        "symbol": "ZEC",
        "token_id": "",
        "visible": true
      }
      )");
              dict.Set("zcash_token_type",
                       static_cast<int>(mojom::ZCashTokenType::kTransparent));
              return dict;
            }());
}

TEST(BraveWalletUtilsUnitTest, PolkadotNativeAssets) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletPolkadotFeature, {{"parachains_enabled", "true"}});

  // Relay chain DOT carries the "dot" coingecko_id for price lookups.
  EXPECT_EQ(
      BlockchainTokenToValue(GetPolkadotNativeToken(mojom::kPolkadotMainnet)),
      ParseJsonDict(R"(
      {
        "address": "",
        "chain_id": "polkadot_mainnet",
        "coin": 354,
        "coingecko_id": "dot",
        "decimals": 10,
        "is_compressed": false,
        "is_erc1155": false,
        "is_erc20": false,
        "is_erc721": false,
        "spl_token_program": 1,
        "is_nft": false,
        "is_spam": false,
        "logo": "dot.png",
        "name": "Polkadot",
        "symbol": "DOT",
        "token_id": "",
        "visible": true,
        "zcash_token_type": 0
      }
      )"));

  // Asset Hub holds the same teleported DOT, so it shares the "dot"
  // coingecko_id. Without it, Asset Hub DOT shows no price info.
  EXPECT_EQ(BlockchainTokenToValue(
                GetPolkadotNativeToken(mojom::kPolkadotMainnetAssetHub)),
            ParseJsonDict(R"(
      {
        "address": "",
        "chain_id": "polkadot_asset_hub",
        "coin": 354,
        "coingecko_id": "dot",
        "decimals": 10,
        "is_compressed": false,
        "is_erc1155": false,
        "is_erc20": false,
        "is_erc721": false,
        "spl_token_program": 1,
        "is_nft": false,
        "is_spam": false,
        "logo": "dot.png",
        "name": "Polkadot",
        "symbol": "DOT",
        "token_id": "",
        "visible": true,
        "zcash_token_type": 0
      }
      )"));

  // Testnet chains (Westend relay, Westend Asset Hub, Paseo Asset Hub) hold
  // valueless test tokens and intentionally have no coingecko_id.
  for (const auto* chain_id :
       {mojom::kPolkadotTestnet, mojom::kPolkadotTestnetAssetHub,
        mojom::kPolkadotPaseoAssetHub}) {
    EXPECT_EQ(GetPolkadotNativeToken(chain_id)->coingecko_id, "")
        << "chain_id: " << chain_id;
  }
}

TEST(BraveWalletUtilsUnitTest, DefaultZCashShieldedAssets_FeatureEnabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitWithFeaturesAndParameters(
      {
          {features::kBraveWalletZCashFeature,
           {{"zcash_shielded_transactions_enabled", "true"}}},
      },
      {}  // disabled features
  );

  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  auto assets = GetAllUserAssets(&prefs);

  {
    const auto count = std::ranges::count_if(
        assets, [](const mojom::BlockchainTokenPtr& item) {
          return item->zcash_token_type == mojom::ZCashTokenType::kOrchard &&
                 item->coin == mojom::CoinType::ZEC;
        });

    EXPECT_EQ(0, count);
  }

  {
    const auto count = std::ranges::count_if(
        assets, [](const mojom::BlockchainTokenPtr& item) {
          return item->zcash_token_type != mojom::ZCashTokenType::kOrchard &&
                 item->coin == mojom::CoinType::ZEC;
        });

    EXPECT_EQ(2, count);
  }
}

TEST(BraveWalletUtilsUnitTest, DefaultZCashShieldedAssets_FeatureDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"}});

  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  auto assets = GetAllUserAssets(&prefs);

  {
    const auto count = std::ranges::count_if(
        assets, [](const mojom::BlockchainTokenPtr& item) {
          return item->zcash_token_type == mojom::ZCashTokenType::kOrchard &&
                 item->coin == mojom::CoinType::ZEC;
        });

    EXPECT_EQ(0, count);
  }

  {
    const auto count = std::ranges::count_if(
        assets, [](const mojom::BlockchainTokenPtr& item) {
          return item->zcash_token_type != mojom::ZCashTokenType::kOrchard &&
                 item->coin == mojom::CoinType::ZEC;
        });

    EXPECT_EQ(2, count);
  }
}

TEST(BraveWalletUtilsUnitTest, GetAllUserAssets) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"}});

  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  auto assets = GetAllUserAssets(&prefs);
  EXPECT_EQ(kDefaultAssetCount, assets.size());
  for (auto& asset : assets) {
    EXPECT_NE(asset->name, "");
    if (asset->symbol == "BAT") {
      EXPECT_EQ(asset->contract_address,
                "0x0D8775F648430679A709E98d2b0Cb6250d2887EF");
      EXPECT_TRUE(asset->is_erc20);
    } else {
      EXPECT_EQ(asset->contract_address, "");
      EXPECT_FALSE(asset->is_erc20);
    }
    EXPECT_FALSE(asset->is_erc721);
    EXPECT_FALSE(asset->is_erc1155);
    EXPECT_FALSE(asset->is_nft);
    EXPECT_FALSE(asset->is_spam);
    EXPECT_NE(asset->symbol, "");
    EXPECT_GT(asset->decimals, 0);
    EXPECT_TRUE(asset->visible);
    EXPECT_EQ(asset->token_id, "");
    EXPECT_NE(asset->chain_id, "");
    EXPECT_TRUE(mojom::IsKnownEnumValue(asset->coin));
  }
}

TEST(BraveWalletUtilsUnitTest, GetUserAsset) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"}});

  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  EXPECT_EQ(kDefaultAssetCount, GetAllUserAssets(&prefs).size());
  EXPECT_EQ(GetAllUserAssets(&prefs)[1],
            GetUserAsset(&prefs, mojom::CoinType::ETH, mojom::kMainnetChainId,
                         "0x0D8775F648430679A709E98d2b0Cb6250d2887EF", "",
                         false, false));
  EXPECT_FALSE(GetUserAsset(
      &prefs, mojom::CoinType::SOL, mojom::kMainnetChainId,
      "0x0D8775F648430679A709E98d2b0Cb6250d2887EF", "", false, false))
      << "Coin type should match";
  EXPECT_FALSE(GetUserAsset(&prefs, mojom::CoinType::ETH, mojom::kSolanaMainnet,
                            "0x0D8775F648430679A709E98d2b0Cb6250d2887EF", "",
                            false, false))
      << "Chain id should match";
  EXPECT_FALSE(GetUserAsset(
      &prefs, mojom::CoinType::ETH, mojom::kMainnetChainId,
      "0x06012c8cf97BEaD5deAe237070F9587f8E7A266d", "", false, false))
      << "Address should match";

  // Test token ID cases.
  auto erc721_token = mojom::BlockchainToken::New(
      "0x06012c8cf97BEaD5deAe237070F9587f8E7A266d", "name1", "logo",
      false /* is_compressed */, false /* is_erc20 */, true /* is_erc721 */,
      false /* is_erc1155 */, mojom::SPLTokenProgram::kUnsupported,
      true /* is_nft */, false /* is_spam */, "SYMBOL", 8 /* decimals */,
      true /* visible */, "0x11", "" /* coingecko_id */, mojom::kMainnetChainId,
      mojom::CoinType::ETH, mojom::ZCashTokenType::kNone);
  ASSERT_TRUE(AddUserAsset(&prefs, erc721_token.Clone()));
  EXPECT_EQ(erc721_token,
            GetUserAsset(&prefs, mojom::CoinType::ETH, mojom::kMainnetChainId,
                         "0x06012c8cf97BEaD5deAe237070F9587f8E7A266d", "0x11",
                         true, false));
  EXPECT_FALSE(GetUserAsset(
      &prefs, mojom::CoinType::ETH, mojom::kMainnetChainId,
      "0x06012c8cf97BEaD5deAe237070F9587f8E7A266d", "0x22", true, false))
      << "Token ID should match";

  auto erc1155_token = mojom::BlockchainToken::New(
      "0x1f9840a85d5aF5bf1D1762F925BDADdC4201F984", "name2", "logo",
      false /* is_compressed */, false /* is_erc20 */, false /* is_erc721 */,
      true /* is_erc1155 */, mojom::SPLTokenProgram::kUnsupported,
      true /* is_nft */, false /* is_spam */, "SYMBOL2", 8 /* decimals */,
      true /* visible */, "0x22", "" /* coingecko_id */, mojom::kMainnetChainId,
      mojom::CoinType::ETH, mojom::ZCashTokenType::kNone);
  ASSERT_TRUE(AddUserAsset(&prefs, erc1155_token.Clone()));
  EXPECT_EQ(erc1155_token,
            GetUserAsset(&prefs, mojom::CoinType::ETH, mojom::kMainnetChainId,
                         "0x1f9840a85d5aF5bf1D1762F925BDADdC4201F984", "0x22",
                         false, true));
  EXPECT_FALSE(GetUserAsset(
      &prefs, mojom::CoinType::ETH, mojom::kMainnetChainId,
      "0x1f9840a85d5aF5bf1D1762F925BDADdC4201F984", "0x11", false, true))
      << "Token ID should match";

  EXPECT_FALSE(GetUserAsset(&prefs, mojom::CoinType::ETH, mojom::kZCashMainnet,
                            "0x1f9840a85d5aF5bf1D1762F925BDADdC4201F984",
                            "0x11", false, true,
                            mojom::ZCashTokenType::kOrchard))
      << "Invalid ZEC token";

  EXPECT_EQ(GetZcashNativeShieldedToken(mojom::kZCashMainnet),
            GetUserAsset(&prefs, mojom::CoinType::ZEC, mojom::kZCashMainnet, "",
                         "", false, false, mojom::ZCashTokenType::kOrchard))
      << "Invalid ZEC token";

  EXPECT_EQ(GetZcashNativeShieldedToken(mojom::kZCashTestnet),
            GetUserAsset(&prefs, mojom::CoinType::ZEC, mojom::kZCashTestnet, "",
                         "", false, false, mojom::ZCashTokenType::kOrchard))
      << "Invalid ZEC token";
}

TEST(BraveWalletUtilsUnitTest, AddUserAsset) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"}});

  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  EXPECT_EQ(kDefaultAssetCount, GetAllUserAssets(&prefs).size());

  auto asset = GetAllUserAssets(&prefs)[4]->Clone();
  asset->chain_id = "0x98765";
  asset->contract_address = "0x5AAEB6053F3E94C9B9A09F33669435E7EF1BEAED";

  EnsureNativeTokenForNetwork(
      &prefs, GetTestNetworkInfo1("0x98765", mojom::CoinType::ETH));

  EXPECT_EQ(kDefaultAssetCount + 1, GetAllUserAssets(&prefs).size());

  ASSERT_TRUE(AddUserAsset(&prefs, asset->Clone()));

  // Address gets checksum format.
  asset->contract_address = "0x5aAeb6053F3E94C9b9A09f33669435E7Ef1BeAed";

  EXPECT_EQ(kDefaultAssetCount + 2, GetAllUserAssets(&prefs).size());
  EXPECT_THAT(GetAllUserAssets(&prefs), Contains(Eq(std::ref(asset))));

  // Adding same asset again fails.
  ASSERT_FALSE(AddUserAsset(&prefs, asset->Clone()));

  ASSERT_TRUE(RemoveUserAsset(&prefs, asset));

  EXPECT_EQ(kDefaultAssetCount + 1, GetAllUserAssets(&prefs).size());
  EXPECT_THAT(GetAllUserAssets(&prefs), Not(Contains(Eq(std::ref(asset)))));

  // SPL token program is set to unsupported for non-SPL tokens.
  asset->contract_address = "0x06012c8cf97BEaD5deAe237070F9587f8E7A266d";
  asset->spl_token_program = mojom::SPLTokenProgram::kUnknown;
  ASSERT_TRUE(AddUserAsset(&prefs, asset.Clone()));
  asset->spl_token_program = mojom::SPLTokenProgram::kUnsupported;
  EXPECT_THAT(GetAllUserAssets(&prefs), Contains(Eq(std::ref(asset))));

  // SPL token program stay as is for SPL tokens.
  asset->contract_address = "2inRoG4DuMRRzZxAt913CCdNZCu2eGsDD9kZTrsj2DAZ";
  asset->coin = mojom::CoinType::SOL;
  asset->chain_id = mojom::kSolanaMainnet;
  asset->spl_token_program = mojom::SPLTokenProgram::kUnknown;
  ASSERT_TRUE(AddUserAsset(&prefs, asset.Clone()));
  EXPECT_THAT(GetAllUserAssets(&prefs), Contains(Eq(std::ref(asset))));

  // Invalid contract address is rejected.
  asset->coin = mojom::CoinType::ETH;
  asset->chain_id = mojom::kMainnetChainId;
  asset->contract_address = "not_eth_address";
  ASSERT_FALSE(AddUserAsset(&prefs, asset->Clone()));

  // Invalid contract address is rejected.
  asset->coin = mojom::CoinType::SOL;
  asset->chain_id = mojom::kSolanaMainnet;
  asset->contract_address = "not_base58_encoded_string";
  ASSERT_FALSE(AddUserAsset(&prefs, asset->Clone()));
}

TEST(BraveWalletUtilsUnitTest, EnsureNativeTokenForNetwork) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"}});

  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  EXPECT_EQ(kDefaultAssetCount, GetAllUserAssets(&prefs).size());

  auto network_info = GetTestNetworkInfo1("0x98765");
  EnsureNativeTokenForNetwork(&prefs, network_info);

  EXPECT_EQ(GetAllUserAssets(&prefs).back()->chain_id, "0x98765");
  EXPECT_EQ(GetAllUserAssets(&prefs).back()->contract_address, "");
  EXPECT_EQ(GetAllUserAssets(&prefs).back()->decimals, 11);

  network_info.decimals = 55;
  EnsureNativeTokenForNetwork(&prefs, network_info);
  EXPECT_EQ(GetAllUserAssets(&prefs).back()->chain_id, "0x98765");
  EXPECT_EQ(GetAllUserAssets(&prefs).back()->contract_address, "");
  EXPECT_EQ(GetAllUserAssets(&prefs).back()->decimals, 55);
}

TEST(BraveWalletUtilsUnitTest, RemoveUserAsset) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kBraveWalletZCashFeature,
      {{"zcash_shielded_transactions_enabled", "false"}});

  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  EXPECT_EQ(kDefaultAssetCount, GetAllUserAssets(&prefs).size());

  auto asset = GetAllUserAssets(&prefs)[4]->Clone();

  EXPECT_TRUE(RemoveUserAsset(&prefs, asset));
  EXPECT_EQ(kDefaultAssetCount - 1, GetAllUserAssets(&prefs).size());
  EXPECT_THAT(GetAllUserAssets(&prefs), Not(Contains(Eq(std::ref(asset)))));

  asset->chain_id = "0x98765";
  EXPECT_FALSE(RemoveUserAsset(&prefs, asset));
}

TEST(BraveWalletUtilsUnitTest, SetUserAssetVisible) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  auto asset = GetAllUserAssets(&prefs)[4]->Clone();

  EXPECT_TRUE(asset->visible);

  EXPECT_TRUE(SetUserAssetVisible(&prefs, asset, false));
  asset->visible = false;
  EXPECT_EQ(asset, GetAllUserAssets(&prefs)[4]->Clone());

  EXPECT_TRUE(SetUserAssetVisible(&prefs, asset, true));
  asset->visible = true;
  EXPECT_EQ(asset, GetAllUserAssets(&prefs)[4]->Clone());

  asset->chain_id = "0x98765";
  EXPECT_FALSE(SetUserAssetVisible(&prefs, asset, false));
}

TEST(BraveWalletUtilsUnitTest, SetUserAssetVisible_ShieldedZCash) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  auto transparent = GetZcashNativeToken(mojom::kZCashMainnet);
  auto legacy = GetZcashNativeShieldedToken(mojom::kZCashMainnet);
  auto ironwood = GetZcashNativeIronwoodToken(mojom::kZCashMainnet);

  // Shielded Legacy (Orchard) is not in the default list. Hiding it must
  // persist without changing transparent or Ironwood ZEC.
  EXPECT_TRUE(SetUserAssetVisible(&prefs, legacy.Clone(), false));
  legacy->visible = false;

  EXPECT_THAT(GetAllUserAssets(&prefs), Contains(Eq(std::ref(legacy))));
  EXPECT_EQ(
      transparent,
      GetUserAsset(&prefs, mojom::CoinType::ZEC, mojom::kZCashMainnet, "", "",
                   false, false, mojom::ZCashTokenType::kTransparent));
  EXPECT_EQ(legacy,
            GetUserAsset(&prefs, mojom::CoinType::ZEC, mojom::kZCashMainnet, "",
                         "", false, false, mojom::ZCashTokenType::kOrchard));

  EXPECT_TRUE(SetUserAssetVisible(&prefs, legacy.Clone(), true));
  legacy->visible = true;
  EXPECT_EQ(legacy,
            GetUserAsset(&prefs, mojom::CoinType::ZEC, mojom::kZCashMainnet, "",
                         "", false, false, mojom::ZCashTokenType::kOrchard));

  EXPECT_TRUE(SetUserAssetVisible(&prefs, ironwood.Clone(), false));
  ironwood->visible = false;
  EXPECT_EQ(ironwood,
            GetUserAsset(&prefs, mojom::CoinType::ZEC, mojom::kZCashMainnet, "",
                         "", false, false, mojom::ZCashTokenType::kIronwood));
  EXPECT_EQ(legacy,
            GetUserAsset(&prefs, mojom::CoinType::ZEC, mojom::kZCashMainnet, "",
                         "", false, false, mojom::ZCashTokenType::kOrchard));
  auto transparent_asset =
      GetUserAsset(&prefs, mojom::CoinType::ZEC, mojom::kZCashMainnet, "", "",
                   false, false, mojom::ZCashTokenType::kTransparent);
  ASSERT_TRUE(transparent_asset);
  EXPECT_TRUE(transparent_asset->visible);
}

TEST(BraveWalletUtilsUnitTest, SetAssetSpamStatus) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  auto asset = GetAllUserAssets(&prefs)[4]->Clone();

  EXPECT_FALSE(asset->is_spam);
  EXPECT_TRUE(asset->visible);

  EXPECT_TRUE(SetAssetSpamStatus(&prefs, asset, true));
  asset->is_spam = true;
  asset->visible = false;
  EXPECT_EQ(asset, GetAllUserAssets(&prefs)[4]->Clone());

  EXPECT_TRUE(SetAssetSpamStatus(&prefs, asset, false));
  asset->is_spam = false;
  asset->visible = true;
  EXPECT_EQ(asset, GetAllUserAssets(&prefs)[4]->Clone());

  asset->chain_id = "0x98765";
  EXPECT_FALSE(SetAssetSpamStatus(&prefs, asset, true));
}

TEST(BraveWalletUtilsUnitTest, SetAssetSPLTokenProgram) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  auto asset = mojom::BlockchainToken::New(
      "2inRoG4DuMRRzZxAt913CCdNZCu2eGsDD9kZTrsj2DAZ", "TSLA", "tsla.png", false,
      false, false, false, mojom::SPLTokenProgram::kUnknown, false, false,
      "TSLA", 8, true, "", "", mojom::kSolanaMainnet, mojom::CoinType::SOL,
      mojom::ZCashTokenType::kNone);
  ASSERT_TRUE(AddUserAsset(&prefs, asset->Clone()));

  ASSERT_TRUE(
      SetAssetSPLTokenProgram(&prefs, asset, mojom::SPLTokenProgram::kToken));
  asset->spl_token_program = mojom::SPLTokenProgram::kToken;
  EXPECT_EQ(asset,
            GetUserAsset(&prefs, mojom::CoinType::SOL, mojom::kSolanaMainnet,
                         "2inRoG4DuMRRzZxAt913CCdNZCu2eGsDD9kZTrsj2DAZ", "",
                         false, false));

  EXPECT_TRUE(SetAssetSPLTokenProgram(&prefs, asset,
                                      mojom::SPLTokenProgram::kToken2022));
  asset->spl_token_program = mojom::SPLTokenProgram::kToken2022;
  EXPECT_EQ(asset,
            GetUserAsset(&prefs, mojom::CoinType::SOL, mojom::kSolanaMainnet,
                         "2inRoG4DuMRRzZxAt913CCdNZCu2eGsDD9kZTrsj2DAZ", "",
                         false, false));
}

TEST(BraveWalletUtilsUnitTest, SetAssetCompressed) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());

  // Can't set is_compressed for ETH asset.
  auto assets = GetAllUserAssets(&prefs);
  auto eth_asset = assets[0]->Clone();
  EXPECT_FALSE(eth_asset->is_compressed);
  EXPECT_FALSE(SetAssetCompressed(&prefs, eth_asset));
  EXPECT_FALSE(GetAllUserAssets(&prefs)[0]->is_compressed);

  // Can set is_compressed for SOL asset.
  auto sol_asset = assets[13]->Clone();
  EXPECT_FALSE(sol_asset->is_compressed);
  EXPECT_TRUE(SetAssetCompressed(&prefs, sol_asset));
  EXPECT_TRUE(GetAllUserAssets(&prefs)[13]->is_compressed);
}

TEST(BraveWalletUtilsUnitTest, GetAccountPermissionIdentifier) {
  auto cardano_addr = mojom::AccountId::New(
      mojom::CoinType::ADA, mojom::KeyringId::kCardanoMainnet,
      mojom::AccountKind::kHardware, "addr", 1, "unique_key");
  auto non_cardano_addr = mojom::AccountId::New(
      mojom::CoinType::ETH, mojom::KeyringId::kCardanoMainnet,
      mojom::AccountKind::kHardware, "addr", 1, "unique_key");
  EXPECT_EQ("unique_key", GetAccountPermissionIdentifier(cardano_addr));
  EXPECT_EQ("addr", GetAccountPermissionIdentifier(non_cardano_addr));
}

TEST(BraveWalletUtilsUnitTest, GetAccountsCoinType) {
  auto make_account = [](mojom::CoinType coin) {
    return mojom::AccountId::New(coin, mojom::KeyringId::kCardanoMainnet,
                                 mojom::AccountKind::kHardware, "addr", 1,
                                 "unique_key");
  };

  std::vector<mojom::AccountIdPtr> accounts;
  EXPECT_EQ(std::nullopt, GetAccountsCoinType(accounts));

  accounts.push_back(make_account(mojom::CoinType::ETH));
  EXPECT_EQ(mojom::CoinType::ETH, GetAccountsCoinType(accounts));

  accounts.push_back(make_account(mojom::CoinType::ETH));
  EXPECT_EQ(mojom::CoinType::ETH, GetAccountsCoinType(accounts));

  accounts.push_back(make_account(mojom::CoinType::SOL));
  EXPECT_EQ(std::nullopt, GetAccountsCoinType(accounts));
}

TEST(BraveWalletCommonUIUnitTest, IsBraveWalletOrigin) {
  ASSERT_TRUE(IsBraveWalletOrigin(
      url::Origin::Create(GURL("chrome://wallet-panel.top-chrome/"))));
  ASSERT_TRUE(
      IsBraveWalletOrigin(url::Origin::Create(GURL("chrome://wallet/"))));
  ASSERT_FALSE(IsBraveWalletOrigin(url::Origin::Create(GURL("https://a.com"))));
  ASSERT_FALSE(IsBraveWalletOrigin(url::Origin::Create(GURL())));
}

class BraveWalletPolicyTest : public testing::Test {
 public:
  BraveWalletPolicyTest() {
    prefs_.registry()->RegisterBooleanPref(kBraveWalletDisabledByPolicy, false);
  }

 protected:
  void BlockWalletByPolicy(bool value) {
    prefs_.SetManagedPref(kBraveWalletDisabledByPolicy, base::Value(value));
  }

  TestingPrefServiceSimple prefs_;
};

TEST_F(BraveWalletPolicyTest, PolicyDisablesWallet) {
  // Set policy to disable Brave Wallet
  BlockWalletByPolicy(true);

  // Test that the policy preference is set correctly
  EXPECT_TRUE(prefs_.GetBoolean(kBraveWalletDisabledByPolicy));

  // Policy should be enforced
  EXPECT_FALSE(IsAllowed(&prefs_));
}

TEST_F(BraveWalletPolicyTest, PolicyEnablesWallet) {
  // Set policy to enable Brave Wallet
  BlockWalletByPolicy(false);

  // Test that the policy preference is set correctly
  EXPECT_FALSE(prefs_.GetBoolean(kBraveWalletDisabledByPolicy));

  // Test that IsAllowed returns true when policy enables it
  // This should be true on all platforms
  EXPECT_TRUE(IsAllowed(&prefs_));
}

TEST_F(BraveWalletPolicyTest, DefaultBehavior) {
  // Test that IsAllowed returns true when no policy is set
  EXPECT_TRUE(IsAllowed(&prefs_));
}

}  // namespace brave_wallet
