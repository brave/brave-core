/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/ens_address_utils.h"

#include <stdint.h>

#include <optional>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

std::vector<uint8_t> FromHex(const char* hex) {
  std::vector<uint8_t> bytes;
  EXPECT_TRUE(base::HexStringToBytes(hex, &bytes)) << hex;
  return bytes;
}

}  // namespace

TEST(EnsAddressUtilsTest, GetEnsCoinType_EthereumMainnet) {
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, mojom::kMainnetChainId), 60u);
  // Matched by value, not by string.
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x01"), 60u);
}

TEST(EnsAddressUtilsTest, GetEnsCoinType_OtherEvmChainsUseEnsip11) {
  // 0x80000000 | chainId.
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x2105"),
            2147492101u);  // Base
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0xa4b1"),
            2147525809u);  // Arbitrum One
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0xa"),
            2147483658u);  // OP Mainnet
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x89"),
            2147483785u);  // Polygon
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0xa86a"),
            2147526762u);  // Avalanche C-Chain, not SLIP-44 9000
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH,
                           mojom::kFilecoinEthereumMainnetChainId),
            2147483962u);  // Filecoin EVM, not FIL 461
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x7fffffff"), 0xffffffffu);
}

TEST(EnsAddressUtilsTest, GetEnsCoinType_EthereumL1TestnetsUseMainnet) {
  // ENSIP-19: L1 testnets may use coin type 60.
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, mojom::kSepoliaChainId), 60u);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x88bb0"), 60u);  // Hoodi
  // L2 testnets use ENSIP-11.
  EXPECT_EQ(
      GetEnsCoinType(mojom::CoinType::ETH, mojom::kBaseSepoliaTestnetChainId),
      0x80000000u | 0x14a34u);
  EXPECT_EQ(
      GetEnsCoinType(mojom::CoinType::ETH, mojom::kArbitrumSepoliaChainId),
      0x80000000u | 0x66eeeu);
}

TEST(EnsAddressUtilsTest, GetEnsCoinType_UnsupportedEvmChainIds) {
  // Larger than 31 bits, e.g. Palm.
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x80000000"), std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x2a15c308d"), std::nullopt);
  // 0x80000000 alone is ENSIP-19's default EVM record, not a chain.
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x0"), std::nullopt);
  // Malformed.
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, ""), std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x"), std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "2105"), std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0xzz"), std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ETH, "0x0x2105"), std::nullopt);
}

TEST(EnsAddressUtilsTest, GetEnsCoinType_NonEvmCoinsAreUnsupported) {
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::SOL, mojom::kSolanaMainnet),
            std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::BTC, mojom::kBitcoinMainnet),
            std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ZEC, mojom::kZCashMainnet),
            std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::ADA, mojom::kCardanoMainnet),
            std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::DOT, mojom::kPolkadotMainnet),
            std::nullopt);
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::FIL, mojom::kFilecoinMainnet),
            std::nullopt);
  // An EVM chain ID doesn't make another coin supported.
  EXPECT_EQ(GetEnsCoinType(mojom::CoinType::SOL, mojom::kMainnetChainId),
            std::nullopt);
}

TEST(EnsAddressUtilsTest, EnsAddrRecordToAddress_Evm) {
  EXPECT_EQ(EnsAddrRecordToAddress(
                mojom::CoinType::ETH,
                FromHex("314159265dd8dbb310642f98f50c066173c1259b")),
            "0x314159265dd8dbb310642f98f50c066173c1259b");
}

TEST(EnsAddressUtilsTest, EnsAddrRecordToAddress_InvalidEvmRecords) {
  // Empty.
  EXPECT_EQ(EnsAddrRecordToAddress(mojom::CoinType::ETH, {}), std::nullopt);
  // Zero address.
  EXPECT_EQ(EnsAddrRecordToAddress(
                mojom::CoinType::ETH,
                FromHex("0000000000000000000000000000000000000000")),
            std::nullopt);
  // 19 bytes.
  EXPECT_EQ(
      EnsAddrRecordToAddress(mojom::CoinType::ETH,
                             FromHex("314159265dd8dbb310642f98f50c066173c125")),
      std::nullopt);
  // 21 bytes.
  EXPECT_EQ(EnsAddrRecordToAddress(
                mojom::CoinType::ETH,
                FromHex("314159265dd8dbb310642f98f50c066173c1259b00")),
            std::nullopt);
}

TEST(EnsAddressUtilsTest, EnsAddrRecordToAddress_NonEvmCoinsAreUnsupported) {
  // A valid Solana record and a 20-byte record.
  const auto sol_record = FromHex(
      "8a11e71b96cabbe3216e3153b09694f39fc85022cbc076f79846a3ab4d8c1991");
  const auto evm_record = FromHex("314159265dd8dbb310642f98f50c066173c1259b");
  for (auto coin :
       {mojom::CoinType::SOL, mojom::CoinType::BTC, mojom::CoinType::ZEC,
        mojom::CoinType::ADA, mojom::CoinType::DOT, mojom::CoinType::FIL}) {
    SCOPED_TRACE(testing::Message() << "coin " << coin);
    EXPECT_EQ(EnsAddrRecordToAddress(coin, sol_record), std::nullopt);
    EXPECT_EQ(EnsAddrRecordToAddress(coin, evm_record), std::nullopt);
  }
}

}  // namespace brave_wallet
