/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/ens_address_utils.h"

#include "base/containers/span.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_number_conversions.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/eth_address.h"

namespace brave_wallet {

namespace {

constexpr uint64_t kEthMainnetChainId = 0x1;
constexpr uint64_t kEthSepoliaChainId = 0xaa36a7;
constexpr uint64_t kEthHoodiChainId = 0x88bb0;
constexpr uint32_t kEnsEvmCoinTypeBase = 0x80000000;  // ENSIP-11

}  // namespace

std::optional<uint32_t> GetEnsCoinType(mojom::CoinType coin,
                                       std::string_view chain_id) {
  if (coin != mojom::CoinType::ETH) {
    return std::nullopt;
  }

  uint64_t id = 0;
  if (!chain_id.starts_with("0x") || !base::HexStringToUInt64(chain_id, &id) ||
      id == 0 || id >= kEnsEvmCoinTypeBase) {
    return std::nullopt;
  }
  // ENSIP-19: L1 testnets may use coin type 60. They share mainnet records, as
  // EnsGetEthAddr does.
  if (id == kEthMainnetChainId || id == kEthSepoliaChainId ||
      id == kEthHoodiChainId) {
    return kEnsEthCoinType;
  }
  return kEnsEvmCoinTypeBase | base::checked_cast<uint32_t>(id);
}

std::optional<std::string> EnsAddrRecordToAddress(
    mojom::CoinType coin,
    base::span<const uint8_t> record) {
  if (coin != mojom::CoinType::ETH) {
    return std::nullopt;
  }

  auto bytes = record.to_fixed_extent<kEthAddressLength>();
  if (!bytes) {
    return std::nullopt;
  }
  auto address = EthAddress::FromBytes(*bytes);
  if (address.IsZeroAddress()) {
    return std::nullopt;
  }
  return address.ToHex();
}

}  // namespace brave_wallet
