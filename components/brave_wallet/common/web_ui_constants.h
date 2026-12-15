
/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_WEB_UI_CONSTANTS_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_WEB_UI_CONSTANTS_H_

#include "brave/components/brave_wallet/common/buildflags/buildflags.h"

inline constexpr char kBraveUIWalletURL[] = "chrome://wallet/";
inline constexpr char kBraveUIWalletAccountCreationURL[] =
    "brave://wallet/crypto/accounts/add-account/create/";
inline constexpr char kBraveUIWalletPanelURL[] =
    "chrome://wallet-panel.top-chrome/";
// Same host as the bubble; ?isSidePanel=true is the sole isSidePanel signal.
inline constexpr char kBraveUIWalletSidePanelURL[] =
    "chrome://wallet-panel.top-chrome/?isSidePanel=true";
inline constexpr char kWalletPanelHost[] = "wallet-panel.top-chrome";
inline constexpr char kBraveUIWalletPageURL[] = "chrome://wallet/";
inline constexpr char kWalletPageHost[] = "wallet";
inline constexpr char kWalletSettingsURL[] = "brave://settings/wallet";
inline constexpr char kUntrustedLedgerHost[] = "ledger-bridge";
inline constexpr char kUntrustedLedgerURL[] =
    "chrome-untrusted://ledger-bridge/";
inline constexpr char kUntrustedNftHost[] = "nft-display";
inline constexpr char kUntrustedNftURL[] = "chrome-untrusted://nft-display/";
inline constexpr char kUntrustedLineChartHost[] = "line-chart-display";
inline constexpr char kUntrustedLineChartURL[] =
    "chrome-untrusted://line-chart-display/";
inline constexpr char kUntrustedMarketHost[] = "market-display";
inline constexpr char kUntrustedMarketURL[] =
    "chrome-untrusted://market-display/";
inline constexpr char kUntrustedTrezorHost[] = "trezor-bridge";
inline constexpr char kUntrustedTrezorURL[] =
    "chrome-untrusted://trezor-bridge/";
inline constexpr char kTrezorConnectHost[] = "connect.trezor.io";
inline constexpr char kTrezorConnectURL[] = "https://connect.trezor.io/";
inline constexpr char kUntrustedPolkadotHost[] = "polkadot-bridge";
inline constexpr char kUntrustedPolkadotURL[] =
    "chrome-untrusted://polkadot-bridge/";
#if BUILDFLAG(ENABLE_ZCASH_WASM_CORE)
inline constexpr char kUntrustedZCashCoreHost[] = "zcash-core";
inline constexpr char kUntrustedZCashCoreURL[] =
    "chrome-untrusted://zcash-core/";
#endif  // BUILDFLAG(ENABLE_ZCASH_WASM_CORE)
inline constexpr char kUntrustedSnapHost[] = "snap-host";
inline constexpr char kUntrustedSnapURL[] = "chrome-untrusted://snap-host/";
inline constexpr char kSnapsContainerHost[] = "snaps-container";
inline constexpr char kBraveUISnapsContainerURL[] = "chrome://snaps-container/";

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_WEB_UI_CONSTANTS_H_
