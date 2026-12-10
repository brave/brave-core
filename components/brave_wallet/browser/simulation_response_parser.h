/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_SIMULATION_RESPONSE_PARSER_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_SIMULATION_RESPONSE_PARSER_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/brave_wallet_types.h"

namespace brave_wallet {

namespace evm {

mojom::EVMSimulationResponsePtr ParseSimulationResponse(
    const base::Value& json_value,
    const std::string& user_account);

// The tokens and NFTs that `account_address` sends or receives in an
// eth_simulateV1 call, by its event logs, sorted.
std::vector<EvmSimulationAsset> GetEthSimulateV1Assets(
    const EthSimulateV1CallResult& call,
    std::string_view account_address);

// Computes a transaction's balance changes and approvals for
// `account_address`. `calls` are the balance probes for `assets` (see
// EncodeSimulateV1BalanceProbes), then the transaction, then the probes again.
// Token changes come from the probes, and native changes and approvals from
// the transaction's logs. Returns nullptr if `calls` has another shape.
mojom::EvmSimulationResultPtr ParseEthSimulateV1Result(
    const std::vector<EthSimulateV1CallResult>& calls,
    const std::vector<EvmSimulationAsset>& assets,
    std::string_view account_address);

}  // namespace evm

namespace solana {

mojom::SolanaSimulationResponsePtr ParseSimulationResponse(
    const base::Value& json_value,
    const std::string& user_account);

}  // namespace solana

std::optional<std::string> ParseSimulationErrorResponse(
    const base::Value& json_value);

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_SIMULATION_RESPONSE_PARSER_H_
