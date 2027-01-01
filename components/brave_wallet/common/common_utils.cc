/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/common/common_utils.h"

#include <stddef.h>

#include <utility>

#include "base/check.h"
#include "base/check_op.h"
#include "base/dcheck_is_on.h"
#include "base/feature_list.h"
#include "base/metrics/field_trial_params.h"
#include "base/notreached.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/net/base/url_util.h"

namespace brave_wallet {

bool IsFilecoinLedgerEnabled() {
  return base::FeatureList::IsEnabled(features::kBraveWalletFilecoinLedger);
}

bool IsBitcoinEnabled() {
  return base::FeatureList::IsEnabled(features::kBraveWalletBitcoinFeature);
}

bool IsBitcoinImportEnabled() {
  return IsBitcoinEnabled() && base::FeatureList::IsEnabled(
                                   features::kBraveWalletBitcoinImportFeature);
}

bool IsBitcoinLedgerEnabled() {
  return IsBitcoinEnabled() && base::FeatureList::IsEnabled(
                                   features::kBraveWalletBitcoinLedgerFeature);
}

bool IsCardanoEnabled() {
  return base::FeatureList::IsEnabled(features::kBraveWalletCardanoFeature);
}

bool IsCardanoDAppSupportEnabled() {
  return IsCardanoEnabled() && features::kCardanoDAppSupport.Get();
}

bool IsZCashEnabled() {
  return base::FeatureList::IsEnabled(features::kBraveWalletZCashFeature);
}

bool IsZCashShieldedTransactionsEnabled() {
  return IsZCashEnabled() && features::kZCashShieldedTransactionsEnabled.Get();
}

bool IsZCashIronwoodEnabled() {
  return IsZCashEnabled() && IsZCashShieldedTransactionsEnabled() &&
         features::kZCashIronwoodEnabled.Get();
}

bool IsPolkadotEnabled() {
  return base::FeatureList::IsEnabled(features::kBraveWalletPolkadotFeature);
}

bool IsPolkadotDAppSupportEnabled() {
  return IsPolkadotEnabled() && features::kPolkadotDAppSupport.Get();
}

bool IsWalletDebugEnabled() {
#if !defined(OFFICIAL_BUILD)
  return base::FeatureList::IsEnabled(features::kBraveWalletDebugFeature);
#else
  return false;
#endif
}

bool IsMojoForLedgerEnabled() {
  return base::FeatureList::IsEnabled(
      features::kBraveWalletMojoForLedgerFeature);
}

bool IsAnkrBalancesEnabled() {
  return base::FeatureList::IsEnabled(
      features::kBraveWalletAnkrBalancesFeature);
}

bool IsTransactionSimulationsEnabled() {
  return base::FeatureList::IsEnabled(
      features::kBraveWalletTransactionSimulationsFeature);
}

bool IsAccountHidingEnabled() {
  return base::FeatureList::IsEnabled(
      features::kBraveWalletAccountHidingFeature);
}

bool IsSnapFeatureEnabled() {
#if BUILDFLAG(ENABLE_SNAP)
  return base::FeatureList::IsEnabled(features::kBraveWalletSnapFeature);
#else
  return false;
#endif
}

bool IsCardStackUiEnabled() {
  return base::FeatureList::IsEnabled(features::kBraveWalletCardStackUiFeature);
}

bool IsEthereumKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kDefault;
}

bool IsEthereumAccount(const mojom::AccountIdPtr& account_id) {
  return account_id && account_id->coin == mojom::CoinType::ETH &&
         IsEthereumKeyring(account_id->keyring_id);
}

bool IsSolanaKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kSolana;
}

bool IsSolanaAccount(const mojom::AccountIdPtr& account_id) {
  return account_id && account_id->coin == mojom::CoinType::SOL &&
         IsSolanaKeyring(account_id->keyring_id);
}

bool IsFilecoinKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kFilecoin ||
         keyring_id == mojom::KeyringId::kFilecoinTestnet;
}

bool IsFilecoinAccount(const mojom::AccountIdPtr& account_id) {
  return account_id && account_id->coin == mojom::CoinType::FIL &&
         IsFilecoinKeyring(account_id->keyring_id);
}

mojom::KeyringId GetFilecoinKeyringId(const std::string& network) {
  if (network == mojom::kFilecoinMainnet) {
    return mojom::KeyringId::kFilecoin;
  } else if (network == mojom::kFilecoinTestnet) {
    return mojom::KeyringId::kFilecoinTestnet;
  }
  NOTREACHED() << "Unsupported chain id for filecoin " << network;
}

std::string GetFilecoinChainId(mojom::KeyringId keyring_id) {
  if (keyring_id == mojom::KeyringId::kFilecoin) {
    return mojom::kFilecoinMainnet;
  } else if (keyring_id == mojom::KeyringId::kFilecoinTestnet) {
    return mojom::kFilecoinTestnet;
  }
  NOTREACHED() << "Unsupported keyring id for filecoin";
}

bool IsBitcoinKeyring(mojom::KeyringId keyring_id) {
  return IsBitcoinHDKeyring(keyring_id) || IsBitcoinImportKeyring(keyring_id) ||
         IsBitcoinHardwareKeyring(keyring_id);
}

bool IsBitcoinMainnetKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kBitcoin84 ||
         keyring_id == mojom::KeyringId::kBitcoinImport ||
         keyring_id == mojom::KeyringId::kBitcoinHardware;
}

bool IsBitcoinTestnetKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kBitcoin84Testnet ||
         keyring_id == mojom::KeyringId::kBitcoinImportTestnet ||
         keyring_id == mojom::KeyringId::kBitcoinHardwareTestnet;
}

bool IsBitcoinHDKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kBitcoin84 ||
         keyring_id == mojom::KeyringId::kBitcoin84Testnet;
}

bool IsBitcoinImportKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kBitcoinImport ||
         keyring_id == mojom::KeyringId::kBitcoinImportTestnet;
}

bool IsBitcoinHardwareKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kBitcoinHardware ||
         keyring_id == mojom::KeyringId::kBitcoinHardwareTestnet;
}

bool IsBitcoinNetwork(const std::string& network_id) {
  return network_id == mojom::kBitcoinMainnet ||
         network_id == mojom::kBitcoinTestnet;
}

bool IsBitcoinAccount(const mojom::AccountIdPtr& account_id) {
  return account_id && account_id->coin == mojom::CoinType::BTC &&
         IsBitcoinKeyring(account_id->keyring_id);
}

std::string GetNetworkForBitcoinKeyring(const mojom::KeyringId& keyring_id) {
  if (IsBitcoinMainnetKeyring(keyring_id)) {
    return mojom::kBitcoinMainnet;
  }
  if (IsBitcoinTestnetKeyring(keyring_id)) {
    return mojom::kBitcoinTestnet;
  }
  NOTREACHED();
}

std::string GetNetworkForBitcoinAccount(const mojom::AccountIdPtr& account_id) {
  CHECK(IsBitcoinAccount(account_id));
  return GetNetworkForBitcoinKeyring(account_id->keyring_id);
}

bool IsZCashKeyring(mojom::KeyringId keyring_id) {
  return IsZCashHDKeyring(keyring_id) || IsZCashHardwareKeyring(keyring_id);
}

bool IsZCashMainnetKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kZCashMainnet ||
         keyring_id == mojom::KeyringId::kZCashHardware;
}

bool IsZCashTestnetKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kZCashTestnet ||
         keyring_id == mojom::KeyringId::kZCashHardwareTestnet;
}

bool IsZCashHDKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kZCashMainnet ||
         keyring_id == mojom::KeyringId::kZCashTestnet;
}

bool IsZCashHardwareKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kZCashHardware ||
         keyring_id == mojom::KeyringId::kZCashHardwareTestnet;
}

bool HasTransparentAddress(const mojom::ZCashAddressPtr& address) {
  return address && !address->address_string.empty();
}

bool IsZCashNetwork(const std::string& network_id) {
  return network_id == mojom::kZCashMainnet ||
         network_id == mojom::kZCashTestnet;
}

bool IsZCashAccount(const mojom::AccountIdPtr& account_id) {
  if (!account_id || account_id->coin != mojom::CoinType::ZEC) {
    return false;
  }
  if (IsZCashHDKeyring(account_id->keyring_id)) {
    return account_id->kind == mojom::AccountKind::kDerived;
  }
  if (IsZCashHardwareKeyring(account_id->keyring_id)) {
    return account_id->kind == mojom::AccountKind::kHardware;
  }
  return false;
}

std::string GetNetworkForZCashKeyring(const mojom::KeyringId& keyring_id) {
  if (IsZCashMainnetKeyring(keyring_id)) {
    return mojom::kZCashMainnet;
  }
  if (IsZCashTestnetKeyring(keyring_id)) {
    return mojom::kZCashTestnet;
  }
  NOTREACHED();
}

std::string GetNetworkForZCashAccount(const mojom::AccountIdPtr& account_id) {
  return GetNetworkForZCashKeyring(account_id->keyring_id);
}

bool IsCardanoKeyring(mojom::KeyringId keyring_id) {
  return IsCardanoHDKeyring(keyring_id) || IsCardanoImportKeyring(keyring_id) ||
         IsCardanoHardwareKeyring(keyring_id);
}

bool IsCardanoMainnetKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kCardanoMainnet;
}

bool IsCardanoTestnetKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kCardanoTestnet;
}

bool IsCardanoHDKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kCardanoMainnet ||
         keyring_id == mojom::KeyringId::kCardanoTestnet;
}

bool IsCardanoImportKeyring(mojom::KeyringId keyring_id) {
  return false;  // Not supported yet.
}

bool IsCardanoHardwareKeyring(mojom::KeyringId keyring_id) {
  return false;  // Not supported yet.
}

bool IsCardanoNetwork(const std::string& network_id) {
  return network_id == mojom::kCardanoMainnet ||
         network_id == mojom::kCardanoTestnet;
}

bool IsCardanoAccount(const mojom::AccountIdPtr& account_id) {
  return account_id && account_id->coin == mojom::CoinType::ADA &&
         IsCardanoKeyring(account_id->keyring_id);
}

std::string GetNetworkForCardanoKeyring(const mojom::KeyringId& keyring_id) {
  if (IsCardanoMainnetKeyring(keyring_id)) {
    return mojom::kCardanoMainnet;
  }
  if (IsCardanoTestnetKeyring(keyring_id)) {
    return mojom::kCardanoTestnet;
  }
  NOTREACHED();
}

std::string GetNetworkForCardanoAccount(const mojom::AccountIdPtr& account_id) {
  CHECK(IsCardanoAccount(account_id));
  return GetNetworkForCardanoKeyring(account_id->keyring_id);
}

bool IsPolkadotKeyring(mojom::KeyringId keyring_id) {
  return std::ranges::contains(GetPolkadotKeyrings(), keyring_id);
}

bool IsPolkadotImportKeyring(mojom::KeyringId keyring_id) {
  return keyring_id == mojom::KeyringId::kPolkadotImport ||
         keyring_id == mojom::KeyringId::kPolkadotImportTestnet;
}

std::vector<mojom::KeyringId> GetPolkadotKeyrings() {
  return {
      mojom::KeyringId::kPolkadotMainnet,
      mojom::KeyringId::kPolkadotTestnet,
      mojom::KeyringId::kPolkadotImport,
      mojom::KeyringId::kPolkadotImportTestnet,
  };
}

bool IsPolkadotRelayNetwork(std::string_view network_id) {
  return network_id == mojom::kPolkadotMainnet ||
         network_id == mojom::kPolkadotTestnet;
}

bool IsPolkadotAccount(const mojom::AccountIdPtr& account_id) {
  return account_id && account_id->coin == mojom::CoinType::DOT &&
         IsPolkadotKeyring(account_id->keyring_id);
}

mojom::CoinType GetCoinForKeyring(mojom::KeyringId keyring_id) {
  if (IsEthereumKeyring(keyring_id)) {
    return mojom::CoinType::ETH;
  }

  if (IsSolanaKeyring(keyring_id)) {
    return mojom::CoinType::SOL;
  }

  if (IsFilecoinKeyring(keyring_id)) {
    return mojom::CoinType::FIL;
  }

  if (IsBitcoinKeyring(keyring_id)) {
    return mojom::CoinType::BTC;
  }

  if (IsZCashKeyring(keyring_id)) {
    return mojom::CoinType::ZEC;
  }

  if (IsCardanoKeyring(keyring_id)) {
    return mojom::CoinType::ADA;
  }

  if (IsPolkadotKeyring(keyring_id)) {
    return mojom::CoinType::DOT;
  }

  NOTREACHED() << "Unknown keyring: " << keyring_id;
}

bool IsAccountBasedCoin(mojom::CoinType coin) {
  return (coin == mojom::CoinType::ETH) || (coin == mojom::CoinType::SOL) ||
         (coin == mojom::CoinType::FIL) || (coin == mojom::CoinType::DOT);
}

GURL GetActiveEndpointUrl(const mojom::NetworkInfo& chain) {
  if (chain.active_rpc_endpoint_index >= 0 &&
      static_cast<size_t>(chain.active_rpc_endpoint_index) <
          chain.rpc_endpoints.size()) {
    return chain.rpc_endpoints[chain.active_rpc_endpoint_index];
  }
  return GURL();
}

std::vector<mojom::CoinType> GetEnabledCoins() {
  std::vector<mojom::CoinType> coins = {
      mojom::CoinType::ETH, mojom::CoinType::SOL, mojom::CoinType::FIL};

  if (IsBitcoinEnabled()) {
    coins.push_back(mojom::CoinType::BTC);
  }
  if (IsZCashEnabled()) {
    coins.push_back(mojom::CoinType::ZEC);
  }
  if (IsCardanoEnabled()) {
    coins.push_back(mojom::CoinType::ADA);
  }
  if (IsPolkadotEnabled()) {
    coins.push_back(mojom::CoinType::DOT);
  }
  return coins;
}

std::vector<mojom::KeyringId> GetEnabledKeyrings() {
  std::vector<mojom::KeyringId> ids = {mojom::KeyringId::kDefault};
  ids.push_back(mojom::KeyringId::kFilecoin);
  ids.push_back(mojom::KeyringId::kFilecoinTestnet);
  ids.push_back(mojom::KeyringId::kSolana);
  if (IsBitcoinEnabled()) {
    ids.push_back(mojom::KeyringId::kBitcoin84);
    ids.push_back(mojom::KeyringId::kBitcoin84Testnet);
    if (IsBitcoinImportEnabled()) {
      ids.push_back(mojom::KeyringId::kBitcoinImport);
      ids.push_back(mojom::KeyringId::kBitcoinImportTestnet);
    }
    if (IsBitcoinLedgerEnabled()) {
      ids.push_back(mojom::KeyringId::kBitcoinHardware);
      ids.push_back(mojom::KeyringId::kBitcoinHardwareTestnet);
    }
  }
  if (IsZCashEnabled()) {
    ids.push_back(mojom::KeyringId::kZCashMainnet);
    ids.push_back(mojom::KeyringId::kZCashTestnet);
    ids.push_back(mojom::KeyringId::kZCashHardware);
    ids.push_back(mojom::KeyringId::kZCashHardwareTestnet);
  }
  if (IsCardanoEnabled()) {
    ids.push_back(mojom::KeyringId::kCardanoMainnet);
    ids.push_back(mojom::KeyringId::kCardanoTestnet);
  }
  if (IsPolkadotEnabled()) {
    ids.push_back(mojom::KeyringId::kPolkadotMainnet);
    ids.push_back(mojom::KeyringId::kPolkadotTestnet);
    ids.push_back(mojom::KeyringId::kPolkadotImport);
    ids.push_back(mojom::KeyringId::kPolkadotImportTestnet);
  }

  DCHECK_GT(ids.size(), 0u);
  return ids;
}

bool CoinSupportsDapps(mojom::CoinType coin) {
  return coin == mojom::CoinType::ETH || coin == mojom::CoinType::SOL ||
         coin == mojom::CoinType::ADA ||
         (coin == mojom::CoinType::DOT && IsPolkadotDAppSupportEnabled());
}

bool IsDeprecatedAddressBasedCoin(mojom::CoinType coin) {
  return coin == mojom::CoinType::ETH || coin == mojom::CoinType::SOL ||
         coin == mojom::CoinType::FIL;
}

bool IsDeprecatedAddressBasedKeyring(mojom::KeyringId keyring_id) {
  return IsEthereumKeyring(keyring_id) || IsSolanaKeyring(keyring_id) ||
         IsFilecoinKeyring(keyring_id);
}

bool IsFixedSelectedNetworkCoin(mojom::CoinType coin) {
  // This might need to be extended with ZEC and FIL.
  return coin == mojom::CoinType::BTC || coin == mojom::CoinType::ADA;
}

std::vector<mojom::KeyringId> GetSupportedKeyringsForKnownNetwork(
    mojom::CoinType coin,
    const std::string& chain_id) {
  // TODO(https://github.com/brave/brave-browser/issues/55499) validate chain_id
  // is hardcoded one.
  switch (coin) {
    case mojom::CoinType::ETH:
      return {mojom::KeyringId::kDefault};
    case mojom::CoinType::SOL:
      return {mojom::KeyringId::kSolana};
    case mojom::CoinType::FIL: {
      if (chain_id == mojom::kFilecoinMainnet) {
        return {mojom::KeyringId::kFilecoin};
      } else {
        return {mojom::KeyringId::kFilecoinTestnet};
      }
    }
    case mojom::CoinType::BTC:
      if (chain_id == mojom::kBitcoinMainnet) {
        return {mojom::KeyringId::kBitcoin84, mojom::KeyringId::kBitcoinImport,
                mojom::KeyringId::kBitcoinHardware};
      } else {
        return {mojom::KeyringId::kBitcoin84Testnet,
                mojom::KeyringId::kBitcoinImportTestnet,
                mojom::KeyringId::kBitcoinHardwareTestnet};
      }
    case mojom::CoinType::ZEC:
      if (chain_id == mojom::kZCashMainnet) {
        return {mojom::KeyringId::kZCashMainnet,
                mojom::KeyringId::kZCashHardware};
      } else {
        return {mojom::KeyringId::kZCashTestnet,
                mojom::KeyringId::kZCashHardwareTestnet};
      }
    case mojom::CoinType::ADA:
      if (chain_id == mojom::kCardanoMainnet) {
        return {mojom::KeyringId::kCardanoMainnet};
      } else {
        return {mojom::KeyringId::kCardanoTestnet};
      }
    case mojom::CoinType::DOT:
      if (chain_id == mojom::kPolkadotMainnet ||
          chain_id == mojom::kPolkadotMainnetAssetHub) {
        return {mojom::KeyringId::kPolkadotMainnet,
                mojom::KeyringId::kPolkadotImport};
      }
      if (chain_id == mojom::kPolkadotTestnet ||
          chain_id == mojom::kPolkadotTestnetAssetHub ||
          chain_id == mojom::kPolkadotPaseoAssetHub) {
        return {mojom::KeyringId::kPolkadotTestnet,
                mojom::KeyringId::kPolkadotImportTestnet};
      }
  }
  NOTREACHED();
}

mojom::AccountIdPtr MakeAccountId(mojom::CoinType coin,
                                  mojom::KeyringId keyring_id,
                                  mojom::AccountKind kind,
                                  const std::string& address) {
  DCHECK(IsDeprecatedAddressBasedCoin(coin));
  DCHECK(IsDeprecatedAddressBasedKeyring(keyring_id));
  std::string unique_key =
      base::JoinString({base::NumberToString(static_cast<int>(coin)),
                        base::NumberToString(static_cast<int>(keyring_id)),
                        base::NumberToString(static_cast<int>(kind)), address},
                       "_");
  return mojom::AccountId::New(coin, keyring_id, kind, address, 0,
                               std::move(unique_key));
}

mojom::AccountIdPtr MakeIndexBasedAccountId(mojom::CoinType coin,
                                            mojom::KeyringId keyring_id,
                                            mojom::AccountKind kind,
                                            uint32_t account_index) {
#if DCHECK_IS_ON()
  DCHECK(coin == mojom::CoinType::BTC || coin == mojom::CoinType::ZEC ||
         coin == mojom::CoinType::ADA || coin == mojom::CoinType::DOT);
  if (coin == mojom::CoinType::BTC) {
    DCHECK(IsBitcoinKeyring(keyring_id));
    if (IsBitcoinHDKeyring(keyring_id)) {
      DCHECK_EQ(kind, mojom::AccountKind::kDerived);
    }
    if (IsBitcoinImportKeyring(keyring_id)) {
      DCHECK_EQ(kind, mojom::AccountKind::kImported);
    }
    if (IsBitcoinHardwareKeyring(keyring_id)) {
      DCHECK_EQ(kind, mojom::AccountKind::kHardware);
    }
  }
  if (coin == mojom::CoinType::ZEC) {
    DCHECK(IsZCashKeyring(keyring_id));
    if (IsZCashHDKeyring(keyring_id)) {
      DCHECK_EQ(kind, mojom::AccountKind::kDerived);
    }
    if (IsZCashHardwareKeyring(keyring_id)) {
      DCHECK_EQ(kind, mojom::AccountKind::kHardware);
    }
  }
  if (coin == mojom::CoinType::ADA) {
    DCHECK(IsCardanoKeyring(keyring_id));
    DCHECK_EQ(kind, mojom::AccountKind::kDerived);
  }
  if (coin == mojom::CoinType::DOT) {
    DCHECK(IsPolkadotKeyring(keyring_id));
    if (IsPolkadotImportKeyring(keyring_id)) {
      DCHECK_EQ(kind, mojom::AccountKind::kImported);
    } else {
      DCHECK_EQ(kind, mojom::AccountKind::kDerived);
    }
  }
#endif

  std::string unique_key =
      base::JoinString({base::NumberToString(static_cast<int>(coin)),
                        base::NumberToString(static_cast<int>(keyring_id)),
                        base::NumberToString(static_cast<int>(kind)),
                        base::NumberToString(account_index)},
                       "_");
  return mojom::AccountId::New(coin, keyring_id, kind, "", account_index,
                               std::move(unique_key));
}

bool IsHTTPSOrLocalhostURL(const std::string& url_string) {
  return net::IsHTTPSOrLocalhostURL(GURL(url_string));
}

bool IsValidDappOrigin(const url::Origin& origin) {
  if (origin.opaque()) {
    return false;
  }
  return origin.scheme() == url::kHttpsScheme ||
         origin.scheme() == url::kHttpScheme;
}

}  // namespace brave_wallet
