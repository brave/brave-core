/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/settings/brave_wallet_handler.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/values.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/value_conversion_utils.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_ui.h"
#include "ui/base/l10n/l10n_util.h"

namespace {

base::DictValue MakeSelectValue(const std::u16string& name,
                                ::brave_wallet::mojom::DefaultWallet value) {
  base::DictValue item;
  item.Set("value", static_cast<int>(value));
  item.Set("name", name);
  return item;
}

base::DictValue MakeSelectValue(
    const std::u16string& name,
    ::brave_wallet::mojom::BlowfishOptInStatus value) {
  base::DictValue item;
  item.Set("value", static_cast<int>(value));
  item.Set("name", name);
  return item;
}

std::optional<brave_wallet::mojom::CoinType> ToCoinType(
    std::optional<int> val) {
  if (!val) {
    return std::nullopt;
  }
  auto result = static_cast<brave_wallet::mojom::CoinType>(*val);
  if (!brave_wallet::mojom::IsKnownEnumValue(result)) {
    return std::nullopt;
  }
  return result;
}

}  // namespace

BraveWalletHandler::BraveWalletHandler() = default;
BraveWalletHandler::~BraveWalletHandler() = default;

void BraveWalletHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "getAutoLockMinutes",
      base::BindRepeating(&BraveWalletHandler::GetAutoLockMinutes,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getSolanaProviderOptions",
      base::BindRepeating(&BraveWalletHandler::GetSolanaProviderOptions,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getCardanoProviderOptions",
      base::BindRepeating(&BraveWalletHandler::GetCardanoProviderOptions,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getPolkadotProviderOptions",
      base::BindRepeating(&BraveWalletHandler::GetPolkadotProviderOptions,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getTransactionSimulationOptInStatusOptions",
      base::BindRepeating(
          &BraveWalletHandler::GetTransactionSimulationOptInStatusOptions,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "removeChain", base::BindRepeating(&BraveWalletHandler::RemoveChain,
                                         base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "resetChain", base::BindRepeating(&BraveWalletHandler::ResetChain,
                                        base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getNetworksList",
      base::BindRepeating(&BraveWalletHandler::GetNetworksList,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getPrepopulatedNetworksList",
      base::BindRepeating(&BraveWalletHandler::GetPrepopulatedNetworksList,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "addChain", base::BindRepeating(&BraveWalletHandler::AddChain,
                                      base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setDefaultNetwork",
      base::BindRepeating(&BraveWalletHandler::SetDefaultNetwork,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "addHiddenNetwork",
      base::BindRepeating(&BraveWalletHandler::AddHiddenNetwork,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "removeHiddenNetwork",
      base::BindRepeating(&BraveWalletHandler::RemoveHiddenNetwork,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "isBitcoinEnabled",
      base::BindRepeating(&BraveWalletHandler::IsBitcoinEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "isZCashEnabled", base::BindRepeating(&BraveWalletHandler::IsZCashEnabled,
                                            base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "isZCashShieldedTxEnabled",
      base::BindRepeating(&BraveWalletHandler::IsZCashShieldedTxEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "isCardanoEnabled",
      base::BindRepeating(&BraveWalletHandler::IsCardanoEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "isPolkadotEnabled",
      base::BindRepeating(&BraveWalletHandler::IsPolkadotEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "isCardanoDAppSupportEnabled",
      base::BindRepeating(&BraveWalletHandler::IsCardanoDAppSupportEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "isPolkadotDAppSupportEnabled",
      base::BindRepeating(&BraveWalletHandler::IsPolkadotDAppSupportEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "isTransactionSimulationsFeatureEnabled",
      base::BindRepeating(&BraveWalletHandler::IsTransactionSimulationsEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setWalletInPrivateWindowsEnabled",
      base::BindRepeating(&BraveWalletHandler::SetWalletInPrivateWindowsEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getWalletInPrivateWindowsEnabled",
      base::BindRepeating(&BraveWalletHandler::GetWalletInPrivateWindowsEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getWeb3ProviderList",
      base::BindRepeating(&BraveWalletHandler::GetWeb3ProviderList,
                          base::Unretained(this)));
}

void BraveWalletHandler::GetAutoLockMinutes(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0],
                            base::Value(GetPrefs()->GetInteger(
                                brave_wallet::kBraveWalletAutoLockMinutes)));
}

void BraveWalletHandler::GetSolanaProviderOptions(const base::ListValue& args) {
  base::ListValue list;
  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(
          IDS_BRAVE_WALLET_WEB3_PROVIDER_BRAVE_PREFER_EXTENSIONS),
      ::brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension));
  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_WEB3_PROVIDER_BRAVE),
      ::brave_wallet::mojom::DefaultWallet::BraveWallet));
  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_WEB3_PROVIDER_NONE),
      ::brave_wallet::mojom::DefaultWallet::None));
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0], list);
}

void BraveWalletHandler::GetCardanoProviderOptions(
    const base::ListValue& args) {
  base::ListValue list;
  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_WEB3_PROVIDER_BRAVE),
      ::brave_wallet::mojom::DefaultWallet::BraveWallet));
  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_WEB3_PROVIDER_NONE),
      ::brave_wallet::mojom::DefaultWallet::None));
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0], list);
}

void BraveWalletHandler::GetPolkadotProviderOptions(
    const base::ListValue& args) {
  base::ListValue list;
  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_WEB3_PROVIDER_BRAVE),
      ::brave_wallet::mojom::DefaultWallet::BraveWallet));
  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_WEB3_PROVIDER_NONE),
      ::brave_wallet::mojom::DefaultWallet::None));
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0], list);
}

void BraveWalletHandler::GetTransactionSimulationOptInStatusOptions(
    const base::ListValue& args) {
  base::ListValue list;
  list.Append(
      MakeSelectValue(l10n_util::GetStringUTF16(IDS_SETTINGS_SELECT_VALUE_ASK),
                      ::brave_wallet::mojom::BlowfishOptInStatus::kUnset));
  list.Append(
      MakeSelectValue(l10n_util::GetStringUTF16(IDS_SETTINGS_SELECT_VALUE_YES),
                      ::brave_wallet::mojom::BlowfishOptInStatus::kAllowed));
  list.Append(
      MakeSelectValue(l10n_util::GetStringUTF16(IDS_SETTINGS_SELECT_VALUE_NO),
                      ::brave_wallet::mojom::BlowfishOptInStatus::kDenied));

  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0], list);
}

void BraveWalletHandler::RemoveChain(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3U);
  AllowJavascript();

  auto* chain_id = args[1].GetIfString();
  auto coin = ToCoinType(args[2].GetIfInt());
  if (!chain_id || !coin) {
    ResolveJavascriptCallback(args[0], base::Value());
    return;
  }

  GetNetworkManager()->RemoveCustomNetwork(*chain_id, *coin);
  ResolveJavascriptCallback(args[0], base::Value(true));
}

void BraveWalletHandler::ResetChain(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3U);
  AllowJavascript();

  auto* chain_id = args[1].GetIfString();
  auto coin = ToCoinType(args[2].GetIfInt());
  if (!chain_id || !coin) {
    ResolveJavascriptCallback(args[0], base::Value());
    return;
  }

  DCHECK(GetNetworkManager()->CustomChainExists(*chain_id, *coin));
  GetNetworkManager()->RemoveCustomNetwork(*chain_id, *coin);
  DCHECK(GetNetworkManager()->KnownChainExists(*chain_id, *coin));
  ResolveJavascriptCallback(args[0], base::Value(true));
}

void BraveWalletHandler::GetNetworksList(const base::ListValue& args) {
  CHECK_EQ(args.size(), 2U);
  base::DictValue result;
  auto coin = ToCoinType(args[1].GetIfInt());
  if (!coin) {
    ResolveJavascriptCallback(args[0], base::Value());
    return;
  }

  result.Set("defaultNetwork",
             GetNetworkManager()->GetCurrentChainId(*coin, std::nullopt));

  auto& networks = result.Set("networks", base::ListValue())->GetList();
  for (const auto& it : GetNetworkManager()->GetAllChains()) {
    if (it->coin == coin) {
      networks.Append(brave_wallet::NetworkInfoToValue(*it));
    }
  }
  auto& known_networks =
      result.Set("knownNetworks", base::ListValue())->GetList();
  for (const auto& it : GetNetworkManager()->GetAllKnownChains(*coin)) {
    known_networks.Append(it->chain_id);
  }

  auto& custom_networks =
      result.Set("customNetworks", base::ListValue())->GetList();
  for (const auto& it : GetNetworkManager()->GetAllCustomChains(*coin)) {
    custom_networks.Append(it->chain_id);
  }

  auto& hidden_networks =
      result.Set("hiddenNetworks", base::ListValue())->GetList();
  for (const auto& it : GetNetworkManager()->GetHiddenNetworks(*coin)) {
    hidden_networks.Append(it);
  }

  AllowJavascript();
  ResolveJavascriptCallback(args[0], result);
}

void BraveWalletHandler::GetPrepopulatedNetworksList(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();

  base::ListValue networks;

  auto* blockchain_registry = brave_wallet::BlockchainRegistry::GetInstance();
  if (!blockchain_registry) {
    ResolveJavascriptCallback(args[0], networks);
    return;
  }

  for (const auto& it : blockchain_registry->GetPrepopulatedNetworks()) {
    networks.Append(brave_wallet::NetworkInfoToValue(*it));
  }

  ResolveJavascriptCallback(args[0], networks);
}

void BraveWalletHandler::OnAddChain(base::Value javascript_callback,
                                    const std::string& chain_id,
                                    brave_wallet::mojom::ProviderError error,
                                    const std::string& error_message) {
  base::ListValue result;
  result.Append(error == brave_wallet::mojom::ProviderError::kSuccess);
  result.Append(error_message);
  ResolveJavascriptCallback(javascript_callback, result);
  if (chain_callback_for_testing_) {
    std::move(chain_callback_for_testing_).Run();
  }
}

void BraveWalletHandler::AddChain(const base::ListValue& args) {
  CHECK_EQ(args.size(), 2U);
  AllowJavascript();
  auto* brave_wallet_service =
      brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
          Profile::FromWebUI(web_ui()));

  brave_wallet::mojom::NetworkInfoPtr chain =
      brave_wallet::ValueToNetworkInfo(args[1]);

  if (!chain || !brave_wallet_service) {
    base::ListValue result;
    result.Append(false);
    result.Append(l10n_util::GetStringUTF8(
        IDS_SETTINGS_WALLET_NETWORKS_SUMBISSION_FAILED));
    ResolveJavascriptCallback(args[0], result);
    return;
  }

  brave_wallet_service->json_rpc_service()->AddChain(
      std::move(chain),
      base::BindOnce(&BraveWalletHandler::OnAddChain,
                     weak_ptr_factory_.GetWeakPtr(), args[0].Clone()));
}

void BraveWalletHandler::SetDefaultNetwork(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3U);

  auto* chain_id = args[1].GetIfString();
  auto coin = ToCoinType(args[2].GetIfInt());
  if (!chain_id || !coin) {
    ResolveJavascriptCallback(args[0], base::Value());
    return;
  }

  AllowJavascript();
  auto* brave_wallet_service =
      brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
          Profile::FromWebUI(web_ui()));
  auto result = brave_wallet_service &&
                brave_wallet_service->json_rpc_service()->SetNetwork(
                    *chain_id, *coin, std::nullopt);
  ResolveJavascriptCallback(args[0], base::Value(result));
}

void BraveWalletHandler::AddHiddenNetwork(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3U);
  auto* chain_id = args[1].GetIfString();
  auto coin = ToCoinType(args[2].GetIfInt());
  if (!chain_id || !coin) {
    ResolveJavascriptCallback(args[0], base::Value());
    return;
  }

  AllowJavascript();
  GetNetworkManager()->AddHiddenNetwork(*coin, *chain_id);
  ResolveJavascriptCallback(args[0], base::Value(true));
}

void BraveWalletHandler::RemoveHiddenNetwork(const base::ListValue& args) {
  CHECK_EQ(args.size(), 3U);
  auto* chain_id = args[1].GetIfString();
  auto coin = ToCoinType(args[2].GetIfInt());
  if (!chain_id || !coin) {
    ResolveJavascriptCallback(args[0], base::Value());
    return;
  }

  AllowJavascript();
  GetNetworkManager()->RemoveHiddenNetwork(*coin, *chain_id);
  ResolveJavascriptCallback(args[0], base::Value(true));
}

PrefService* BraveWalletHandler::GetPrefs() {
  return Profile::FromWebUI(web_ui())->GetPrefs();
}

brave_wallet::NetworkManager* BraveWalletHandler::GetNetworkManager() {
  return brave_wallet::BraveWalletServiceFactory::GetInstance()
      ->GetServiceForContext(Profile::FromWebUI(web_ui()))
      ->network_manager();
}

void BraveWalletHandler::IsBitcoinEnabled(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0],
                            base::Value(::brave_wallet::IsBitcoinEnabled()));
}

void BraveWalletHandler::IsZCashEnabled(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0],
                            base::Value(::brave_wallet::IsZCashEnabled()));
}

void BraveWalletHandler::IsZCashShieldedTxEnabled(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(
      args[0],
      base::Value(::brave_wallet::IsZCashShieldedTransactionsEnabled()));
}

void BraveWalletHandler::IsCardanoEnabled(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0],
                            base::Value(::brave_wallet::IsCardanoEnabled()));
}

void BraveWalletHandler::IsPolkadotEnabled(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0],
                            base::Value(::brave_wallet::IsPolkadotEnabled()));
}

void BraveWalletHandler::IsCardanoDAppSupportEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(
      args[0], base::Value(::brave_wallet::IsCardanoDAppSupportEnabled()));
}

void BraveWalletHandler::IsPolkadotDAppSupportEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(
      args[0], base::Value(::brave_wallet::IsPolkadotDAppSupportEnabled()));
}

void BraveWalletHandler::IsTransactionSimulationsEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(
      args[0], base::Value(::brave_wallet::IsTransactionSimulationsEnabled()));
}

void BraveWalletHandler::SetWalletInPrivateWindowsEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 2U);
  bool enabled = args[1].GetBool();
  Profile::FromWebUI(web_ui())->GetPrefs()->SetBoolean(
      brave_wallet::kBraveWalletPrivateWindowsEnabled, enabled);
  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(true));
}

void BraveWalletHandler::GetWalletInPrivateWindowsEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  bool enabled = Profile::FromWebUI(web_ui())->GetPrefs()->GetBoolean(
      brave_wallet::kBraveWalletPrivateWindowsEnabled);
  AllowJavascript();
  ResolveJavascriptCallback(args[0], enabled);
}

void BraveWalletHandler::GetWeb3ProviderList(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  base::ListValue list;
  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(
          IDS_BRAVE_WALLET_WEB3_PROVIDER_BRAVE_PREFER_EXTENSIONS),
      ::brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension));

  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_WEB3_PROVIDER_BRAVE),
      ::brave_wallet::mojom::DefaultWallet::BraveWallet));

  list.Append(MakeSelectValue(
      l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_WEB3_PROVIDER_NONE),
      ::brave_wallet::mojom::DefaultWallet::None));

  std::string json_string;
  base::JSONWriter::Write(list, &json_string);

  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(json_string));
}
