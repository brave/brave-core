/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_FEATURES_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_FEATURES_H_

#include "base/feature.h"
#include "base/feature_list.h"
#include "base/metrics/field_trial_params.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "build/build_config.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_WALLET));
namespace brave_wallet::features {

BASE_DECLARE_FEATURE(kBraveWalletBitcoinFeature);
extern const base::FeatureParam<int> kBitcoinRpcThrottle;
extern const base::FeatureParam<bool> kBitcoinTestnetDiscovery;
BASE_DECLARE_FEATURE(kBraveWalletBitcoinImportFeature);
BASE_DECLARE_FEATURE(kBraveWalletBitcoinLedgerFeature);

BASE_DECLARE_FEATURE(kBraveWalletZCashFeature);
// Builds ZCash transactions with librustzcash instead of the C++ serializer.
BASE_DECLARE_FEATURE(kBraveWalletZCashRustTxBuilderFeature);
// Selects inputs, fee and change with zcash_client_backend.
BASE_DECLARE_FEATURE(kBraveWalletZCashRustInputSelectionFeature);
// Runs the ZCash Rust core as wasm in a hidden chrome-untrusted:// page
// instead of in the browser process.
BASE_DECLARE_FEATURE(kBraveWalletZCashWasmCoreFeature);
// Adds shielded operations support for Z Cash
extern const base::FeatureParam<bool> kZCashShieldedTransactionsEnabled;
// Adds Ironwood transaction support for Z Cash
extern const base::FeatureParam<bool> kZCashIronwoodEnabled;

BASE_DECLARE_FEATURE(kBraveWalletPolkadotFeature);
// Injects `window.injectedWeb3['brave-wallet']` for Polkadot dApps.
extern const base::FeatureParam<bool> kPolkadotDAppSupport;

#if !defined(OFFICIAL_BUILD)
BASE_DECLARE_FEATURE(kBraveWalletDebugFeature);
#endif

BASE_DECLARE_FEATURE(kBraveWalletCardanoFeature);
extern const base::FeatureParam<int> kCardanoRpcThrottle;
extern const base::FeatureParam<bool> kCardanoDAppSupport;

BASE_DECLARE_FEATURE(kBraveWalletAnkrBalancesFeature);
BASE_DECLARE_FEATURE(kBraveWalletTransactionSimulationsFeature);
BASE_DECLARE_FEATURE(kBraveWalletAccountHidingFeature);

#if BUILDFLAG(ENABLE_SNAP)
BASE_DECLARE_FEATURE(kBraveWalletSnapFeature);
#endif

BASE_DECLARE_FEATURE(kBraveWalletSidePanel);

BASE_DECLARE_FEATURE(kBraveWalletMojoForLedgerFeature);

BASE_DECLARE_FEATURE(kBraveWalletFilecoinLedger);

BASE_DECLARE_FEATURE(kBraveWalletCardStackUiFeature);

}  // namespace brave_wallet::features

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_FEATURES_H_
