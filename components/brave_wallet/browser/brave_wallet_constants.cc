/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/brave_wallet_constants.h"

#include <string>

#include "base/command_line.h"
#include "base/containers/fixed_flat_map.h"
#include "base/containers/map_util.h"
#include "base/types/optional_util.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/switches.h"

namespace brave_wallet {

std::string GetAssetRatioBaseURL() {
  std::string ratios_url =
      base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
          switches::kAssetRatioDevUrl);
  if (ratios_url.empty()) {
    return "https://ratios.wallet.brave.com";
  }

  return ratios_url;
}

// Ref:
// https://docs.0x.org/docs/core-concepts/0x-cheat-sheet#allowanceholder-recommended
std::optional<std::string_view> GetZeroExAllowanceHolderAddress(
    std::string_view chain_id) {
  // key = chain_id, value = allowance_holder_contract_address
  static constexpr auto kAllowanceHolderAddress =
      base::MakeFixedFlatMap<std::string_view, std::string_view>(
          {{mojom::kMainnetChainId, kZeroExAllowanceHolderCancun},
           {mojom::kArbitrumMainnetChainId, kZeroExAllowanceHolderCancun},
           {mojom::kAvalancheMainnetChainId, kZeroExAllowanceHolderCancun},
           {mojom::kBaseMainnetChainId, kZeroExAllowanceHolderCancun},
           {mojom::kBlastMainnetChainId, kZeroExAllowanceHolderCancun},
           {mojom::kBnbSmartChainMainnetChainId, kZeroExAllowanceHolderCancun},
           {mojom::kLineaChainId, kZeroExAllowanceHolderCancun},
           {mojom::kOptimismMainnetChainId, kZeroExAllowanceHolderCancun},
           {mojom::kPolygonMainnetChainId, kZeroExAllowanceHolderCancun},
           {mojom::kScrollChainId, kZeroExAllowanceHolderCancun}});

  return base::OptionalFromPtr(
      base::FindOrNull(kAllowanceHolderAddress, chain_id));
}

// Maps coin type strings to mojom::CoinType enum values
std::optional<mojom::CoinType> GetCoinTypeFromString(const std::string& coin) {
  // key = coin_type_string, value = mojom::CoinType
  static constexpr auto kCoinTypeStringToEnum =
      base::MakeFixedFlatMap<std::string_view, mojom::CoinType>(
          {{"btc", mojom::CoinType::BTC},
           {"eth", mojom::CoinType::ETH},
           {"sol", mojom::CoinType::SOL},
           {"fil", mojom::CoinType::FIL},
           {"ada", mojom::CoinType::ADA},
           {"zec", mojom::CoinType::ZEC},
           {"dot", mojom::CoinType::DOT}});

  return base::OptionalFromPtr(
      base::FindOrNull(kCoinTypeStringToEnum, base::ToLowerASCII(coin)));
}

// Maps mojom::CoinType enum values to coin type strings
std::optional<std::string> GetStringFromCoinType(mojom::CoinType coin_type) {
  // key = mojom::CoinType, value = coin_type_string
  static constexpr auto kCoinTypeEnumToString =
      base::MakeFixedFlatMap<mojom::CoinType, std::string_view>(
          {{mojom::CoinType::BTC, "btc"},
           {mojom::CoinType::ETH, "eth"},
           {mojom::CoinType::SOL, "sol"},
           {mojom::CoinType::FIL, "fil"},
           {mojom::CoinType::ADA, "ada"},
           {mojom::CoinType::ZEC, "zec"},
           {mojom::CoinType::DOT, "dot"}});

  auto* result = base::FindOrNull(kCoinTypeEnumToString, coin_type);
  if (result) {
    return base::ToUpperASCII(*result);
  }
  return std::nullopt;
}

}  // namespace brave_wallet
