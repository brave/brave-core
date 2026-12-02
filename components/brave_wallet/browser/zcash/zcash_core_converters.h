// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CONVERTERS_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CONVERTERS_H_

#include <optional>

#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proposal.h"
#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proven_transaction.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"

// Conversions between the requests/results used by the ZCash tasks and the
// zcash_core.mojom structs of the wasm core. Results coming from the core
// (a less trusted process) are validated; nullopt means malformed.
namespace brave_wallet {

mojom::ZCashCoreProposeRequestPtr ToMojomProposeRequest(
    const orchard::ZCashProposeRequest& request);

std::optional<orchard::ZCashProposal> FromMojomProposal(
    const mojom::ZCashCoreProposal& proposal);

mojom::ZCashCoreTxRequestPtr ToMojomTxRequest(
    const orchard::ZCashTxBuildRequest& request);

std::optional<orchard::ZCashExtractedTransaction> FromMojomExtractedTransaction(
    const mojom::ZCashCoreExtractedTransaction& transaction);

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CONVERTERS_H_
