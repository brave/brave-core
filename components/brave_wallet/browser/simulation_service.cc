/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "brave/components/brave_wallet/browser/simulation_service.h"

#include <optional>
#include <utility>

#include "base/check.h"
#include "base/containers/fixed_flat_map.h"
#include "base/containers/map_util.h"
#include "base/types/optional_util.h"
#include "brave/components/brave_wallet/browser/brave_wallet_constants.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/json_rpc_response_parser.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/simulation_request_helper.h"
#include "brave/components/brave_wallet/browser/simulation_response_parser.h"
#include "brave/components/brave_wallet/browser/tx_service.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "net/base/url_util.h"
#include "net/http/http_request_headers.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/l10n/l10n_util.h"

namespace {

net::NetworkTrafficAnnotationTag GetNetworkTrafficAnnotationTag() {
  return net::DefineNetworkTrafficAnnotation("simulation_service", R"(
      semantics {
        sender: "Simulation Service"
        description:
          "This service is used scan proposed transactions and simulate expected state changes."
        trigger:
          "Triggered by uses of the native Brave wallet."
        data:
          "Blowfish API response bodies."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting:
          "You can enable or disable this feature on chrome://flags."
        policy_exception_justification:
          "Not implemented."
      }
    )");
}

}  // namespace

namespace brave_wallet {

namespace {

constexpr auto kRelativeScanPathSol =
    base::MakeFixedFlatMap<std::string_view, std::string_view>(
        {{brave_wallet::mojom::kSolanaMainnet, "solana/v0/mainnet/scan"},
         {brave_wallet::mojom::kSolanaTestnet, "solana/v0/testnet/scan"},
         {brave_wallet::mojom::kSolanaDevnet, "solana/v0/devnet/scan"}});

constexpr auto kRelativeScanPathEth = base::MakeFixedFlatMap<std::string_view,
                                                             std::string_view>(
    {{brave_wallet::mojom::kArbitrumMainnetChainId, "arbitrum/v0/one/scan"},
     {brave_wallet::mojom::kArbitrumSepoliaChainId, "arbitrum/v0/sepolia/scan"},
     {brave_wallet::mojom::kAvalancheFujiTestnetChainId,
      "avalanche/v0/fuji/scan"},
     {brave_wallet::mojom::kAvalancheMainnetChainId,
      "avalanche/v0/mainnet/scan"},
     {brave_wallet::mojom::kBaseMainnetChainId, "base/v0/mainnet/scan"},
     {brave_wallet::mojom::kBaseSepoliaTestnetChainId, "base/v0/sepolia/scan"},
     {brave_wallet::mojom::kBlastMainnetChainId, "blast/v0/mainnet/scan"},
     {brave_wallet::mojom::kBlastSepoliaTestnetChainId,
      "blast/v0/sepolia/scan"},
     {brave_wallet::mojom::kBnbSmartChainMainnetChainId, "bnb/v0/mainnet/scan"},
     {brave_wallet::mojom::kDegenChainId, "degen/v0/mainnet/scan"},
     {brave_wallet::mojom::kMainnetChainId, "ethereum/v0/mainnet/scan"},
     {brave_wallet::mojom::kGnosisChainId, "gnosis/v0/mainnet/scan"},
     {brave_wallet::mojom::kLineaChainId, "linea/v0/mainnet/scan"},
     {brave_wallet::mojom::kOptimismMainnetChainId, "optimism/v0/mainnet/scan"},
     {brave_wallet::mojom::kOptimismSepoliaChainId, "optimism/v0/sepolia/scan"},
     {brave_wallet::mojom::kPolygonMainnetChainId, "polygon/v0/mainnet/scan"},
     {brave_wallet::mojom::kSepoliaChainId, "ethereum/v0/sepolia/scan"},
     {brave_wallet::mojom::kZoraChainId, "zora/v0/mainnet/scan"}});

std::optional<std::string_view> GetRelativeScanPath(std::string_view chain_id,
                                                    mojom::CoinType coin) {
  if (coin == mojom::CoinType::SOL) {
    return base::OptionalFromPtr(
        base::FindOrNull(kRelativeScanPathSol, chain_id));
  }

  if (coin == mojom::CoinType::ETH) {
    return base::OptionalFromPtr(
        base::FindOrNull(kRelativeScanPathEth, chain_id));
  }

  return std::nullopt;
}

bool HasTransactionScanSupportInternal(const std::string& chain_id,
                                       mojom::CoinType coin) {
  return GetRelativeScanPath(chain_id, coin).has_value();
}

bool HasMessageScanSupportInternal(const std::string& chain_id,
                                   mojom::CoinType coin) {
  // Only EVM is supported
  // SVM tx signature requests are handled by the scan-transactions endpoint
  if (coin == mojom::CoinType::ETH) {
    return GetRelativeScanPath(chain_id, coin).has_value();
  }

  return false;
}

base::flat_map<std::string, std::string> GetHeaders() {
  return AddBraveServicesKeyHeaders({
      {kBlowfishAPIVersionHeader, kBlowfishAPIVersion},
      {net::HttpRequestHeaders::kContentType, "application/json"},
  });
}

}  // namespace

SimulationService::SimulationService(
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    BraveWalletService* brave_wallet_service)
    : api_request_helper_(GetNetworkTrafficAnnotationTag(), url_loader_factory),
      brave_wallet_service_(brave_wallet_service) {
  DCHECK(brave_wallet_service_);
}

SimulationService::~SimulationService() = default;

void SimulationService::Bind(
    mojo::PendingReceiver<mojom::SimulationService> receiver) {
  receivers_.Add(this, std::move(receiver));
}

// static
GURL SimulationService::GetScanTransactionURL(const std::string& chain_id,
                                              mojom::CoinType coin,
                                              const std::string& language) {
  DCHECK(coin == mojom::CoinType::SOL || coin == mojom::CoinType::ETH);

  auto scan_path = GetRelativeScanPath(chain_id, coin);

  if (!scan_path.has_value()) {
    return GURL();
  }

  std::string spec = absl::StrFormat("%s/%s/%s", kBlowfishBaseAPIURL,
                                     *scan_path, "transactions");
  return net::AppendQueryParameter(GURL(spec), "language", language);
}

// static
GURL SimulationService::GetScanMessageURL(const std::string& chain_id,
                                          mojom::CoinType coin,
                                          const std::string& language) {
  std::string spec =
      absl::StrFormat("%s/%s/message", kBlowfishBaseAPIURL,
                      GetRelativeScanPath(chain_id, coin).value_or(""));
  return net::AppendQueryParameter(GURL(spec), "language", language);
}

void SimulationService::SimulateEvmTransaction(
    const std::string& tx_meta_id,
    SimulateEvmTransactionCallback callback) {
  auto tx_info = brave_wallet_service_->tx_service()->GetTransactionInfoSync(
      mojom::CoinType::ETH, tx_meta_id);
  if (!tx_info) {
    std::move(callback).Run(
        nullptr, mojom::ProviderError::kInternalError,
        l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  SimulateEvmTransactionInternal(std::move(tx_info), std::move(callback));
}

void SimulationService::SimulateEvmTransactionInternal(
    mojom::TransactionInfoPtr tx_info,
    SimulateEvmTransactionCallback callback) {
  if (!IsTransactionSimulationsEnabled()) {
    std::move(callback).Run(
        nullptr, mojom::ProviderError::kInternalError,
        l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  auto call = evm::EncodeSimulateV1Call(*tx_info);
  if (!call) {
    std::move(callback).Run(
        nullptr, mojom::ProviderError::kInternalError,
        l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  // The transaction is simulated once to find the assets it moves, then again
  // between reads of their balances.
  base::ListValue calls;
  calls.Append(call->Clone());
  brave_wallet_service_->json_rpc_service()->EthSimulateV1(
      tx_info->chain_id, std::move(calls),
      base::BindOnce(&SimulationService::OnEthSimulateV1Transaction,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback),
                     tx_info->chain_id, tx_info->from_account_id->address,
                     std::move(*call)));
}

void SimulationService::OnEthSimulateV1Transaction(
    SimulateEvmTransactionCallback callback,
    const std::string& chain_id,
    const std::string& account_address,
    base::DictValue tx_call,
    std::vector<EthSimulateV1CallResult> calls,
    mojom::ProviderError error,
    const std::string& error_message) {
  std::vector<EvmSimulationAsset> assets;
  if (error == mojom::ProviderError::kSuccess && calls.size() == 1 &&
      calls[0].success) {
    assets = evm::GetEthSimulateV1Assets(calls[0], account_address);
  }
  if (assets.empty()) {
    OnEthSimulateV1BalanceProbes(std::move(callback), account_address, {},
                                 std::move(calls), error, error_message);
    return;
  }

  auto probes = evm::EncodeSimulateV1BalanceProbes(assets, account_address);
  if (!probes) {
    std::move(callback).Run(
        nullptr, mojom::ProviderError::kInternalError,
        l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }
  base::ListValue probed_calls = probes->Clone();
  probed_calls.Append(std::move(tx_call));
  for (auto& probe : *probes) {
    probed_calls.Append(std::move(probe));
  }
  brave_wallet_service_->json_rpc_service()->EthSimulateV1(
      chain_id, std::move(probed_calls),
      base::BindOnce(&SimulationService::OnEthSimulateV1BalanceProbes,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback),
                     account_address, std::move(assets)));
}

void SimulationService::OnEthSimulateV1BalanceProbes(
    SimulateEvmTransactionCallback callback,
    const std::string& account_address,
    std::vector<EvmSimulationAsset> assets,
    std::vector<EthSimulateV1CallResult> calls,
    mojom::ProviderError error,
    const std::string& error_message) {
  if (error != mojom::ProviderError::kSuccess) {
    std::move(callback).Run(nullptr, error, error_message);
    return;
  }

  auto result = evm::ParseEthSimulateV1Result(calls, assets, account_address);
  if (!result) {
    std::move(callback).Run(nullptr, mojom::ProviderError::kParsingError,
                            l10n_util::GetStringUTF8(IDS_WALLET_PARSING_ERROR));
    return;
  }
  std::move(callback).Run(std::move(result), mojom::ProviderError::kSuccess,
                          "");
}

void SimulationService::HasTransactionScanSupport(
    mojom::ChainIdPtr chain_id,
    HasTransactionScanSupportCallback callback) {
  std::move(callback).Run(
      IsTransactionSimulationsEnabled() &&
      HasTransactionScanSupportInternal(chain_id->chain_id, chain_id->coin));
}

void SimulationService::HasMessageScanSupport(
    mojom::ChainIdPtr chain_id,
    HasMessageScanSupportCallback callback) {
  std::move(callback).Run(
      IsTransactionSimulationsEnabled() &&
      HasMessageScanSupportInternal(chain_id->chain_id, chain_id->coin));
}

std::optional<std::string> SimulationService::CanScanTransaction(
    const std::string& chain_id,
    mojom::CoinType coin) {
  if (!IsTransactionSimulationsEnabled()) {
    return l10n_util::GetStringUTF8(IDS_WALLET_REQUEST_PROCESSING_ERROR);
  }

  if (brave_wallet_service_->GetTransactionSimulationOptInStatusSync() !=
      mojom::BlowfishOptInStatus::kAllowed) {
    return l10n_util::GetStringUTF8(IDS_WALLET_REQUEST_PROCESSING_ERROR);
  }

  if (!HasTransactionScanSupportInternal(chain_id, coin)) {
    return l10n_util::GetStringUTF8(IDS_BRAVE_WALLET_UNSUPPORTED_NETWORK);
  }

  return std::nullopt;
}

void SimulationService::ScanSolanaTransaction(
    const std::string& tx_meta_id,
    const std::string& language,
    ScanSolanaTransactionCallback callback) {
  auto tx_info = brave_wallet_service_->tx_service()->GetTransactionInfoSync(
      mojom::CoinType::SOL, tx_meta_id);

  if (!tx_info) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  ScanSolanaTransactionInternal(std::move(tx_info), language,
                                std::move(callback));
}

void SimulationService::ScanSolanaTransactionInternal(
    mojom::TransactionInfoPtr tx_info,
    const std::string& language,
    ScanSolanaTransactionCallback callback) {
  if (auto error =
          CanScanTransaction(tx_info->chain_id, mojom::CoinType::SOL)) {
    std::move(callback).Run(nullptr, "", *error);
    return;
  }

  auto has_empty_recent_blockhash = solana::HasEmptyRecentBlockhash(*tx_info);

  auto chain_id = tx_info->chain_id;
  if (has_empty_recent_blockhash) {
    brave_wallet_service_->json_rpc_service()->GetSolanaLatestBlockhash(
        chain_id,
        base::BindOnce(&SimulationService::ContinueScanSolanaTransaction,
                       weak_ptr_factory_.GetWeakPtr(), std::move(tx_info),
                       language, std::move(callback)));
  } else {
    SimulationService::ContinueScanSolanaTransaction(
        std::move(tx_info), language, std::move(callback), "", 0,
        mojom::SolanaProviderError::kSuccess, "");
  }
}

void SimulationService::ContinueScanSolanaTransaction(
    mojom::TransactionInfoPtr tx_info,
    const std::string& language,
    ScanSolanaTransactionCallback callback,
    const std::string& latest_blockhash,
    uint64_t last_valid_block_height,
    mojom::SolanaProviderError error,
    const std::string& error_message) {
  CHECK(tx_info);

  if (error != mojom::SolanaProviderError::kSuccess) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  auto account = FindAccount(tx_info->from_account_id);
  if (!account) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  if (!latest_blockhash.empty()) {
    solana::PopulateRecentBlockhash(*tx_info, latest_blockhash);
  }

  const auto& encoded_params =
      solana::EncodeScanTransactionParams(*tx_info, account->address);
  if (!encoded_params) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  auto internal_callback = base::BindOnce(
      &SimulationService::OnScanSolanaTransaction,
      weak_ptr_factory_.GetWeakPtr(), std::move(callback), account->address);

  auto conversion_callback = base::BindOnce(&ConvertAllNumbersToString, "");

  api_request_helper_.Request(
      net::HttpRequestHeaders::kPostMethod,
      GetScanTransactionURL(tx_info->chain_id, mojom::CoinType::SOL, language),
      *encoded_params, "application/json", std::move(internal_callback),
      GetHeaders(), {.auto_retry_on_network_change = true},
      std::move(conversion_callback));
}

void SimulationService::ScanSignSolTransactionsRequest(
    int32_t id,
    const std::string& language,
    ScanSignSolTransactionsRequestCallback callback) {
  auto request =
      brave_wallet_service_->GetPendingSignSolTransactionsRequest(id);

  if (!request) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  ScanSignSolTransactionsRequestInternal(std::move(request), language,
                                         std::move(callback));
}

void SimulationService::ScanSignSolTransactionsRequestInternal(
    mojom::SignSolTransactionsRequestPtr request,
    const std::string& language,
    ScanSignSolTransactionsRequestCallback callback)

{
  if (auto error = CanScanTransaction(request->chain_id->chain_id,
                                      request->chain_id->coin)) {
    std::move(callback).Run(nullptr, "", *error);
    return;
  }

  auto has_empty_recent_blockhash = solana::HasEmptyRecentBlockhash(*request);
  if (has_empty_recent_blockhash) {
    auto chain_id = request->chain_id->chain_id;
    brave_wallet_service_->json_rpc_service()->GetSolanaLatestBlockhash(
        chain_id,
        base::BindOnce(
            &SimulationService::ContinueScanSignSolTransactionsRequest,
            weak_ptr_factory_.GetWeakPtr(), std::move(request), language,
            std::move(callback)));
  } else {
    SimulationService::ContinueScanSignSolTransactionsRequest(
        std::move(request), language, std::move(callback), "", 0,
        mojom::SolanaProviderError::kSuccess, "");
  }
}

void SimulationService::ContinueScanSignSolTransactionsRequest(
    mojom::SignSolTransactionsRequestPtr request,
    const std::string& language,
    ScanSignSolTransactionsRequestCallback callback,
    const std::string& latest_blockhash,
    uint64_t last_valid_block_height,
    mojom::SolanaProviderError error,
    const std::string& error_message) {
  CHECK(request);

  if (error != mojom::SolanaProviderError::kSuccess) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  auto account = FindAccount(request->from_account_id);
  if (!account) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  if (!latest_blockhash.empty()) {
    solana::PopulateRecentBlockhash(*request, latest_blockhash);
  }

  const auto& encoded_params =
      solana::EncodeScanTransactionParams(*request, account->address);
  if (!encoded_params) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  auto internal_callback = base::BindOnce(
      &SimulationService::OnScanSolanaTransaction,
      weak_ptr_factory_.GetWeakPtr(), std::move(callback), account->address);

  auto conversion_callback = base::BindOnce(&ConvertAllNumbersToString, "");

  api_request_helper_.Request(
      net::HttpRequestHeaders::kPostMethod,
      GetScanTransactionURL(request->chain_id->chain_id, mojom::CoinType::SOL,
                            language),
      *encoded_params, "application/json", std::move(internal_callback),
      GetHeaders(), {.auto_retry_on_network_change = true},
      std::move(conversion_callback));
}

void SimulationService::OnScanSolanaTransaction(
    ScanSolanaTransactionCallback callback,
    const std::string& user_account,
    APIRequestResult api_request_result) {
  if (!api_request_result.Is2XXResponseCode()) {
    if (auto error_response =
            ParseSimulationErrorResponse(api_request_result.value_body())) {
      std::move(callback).Run(nullptr, std::move(*error_response), "");
    } else {
      std::move(callback).Run(
          nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_PARSING_ERROR));
    }

    return;
  }

  if (auto simulation_response = solana::ParseSimulationResponse(
          api_request_result.value_body(), user_account)) {
    std::move(callback).Run(std::move(simulation_response), "", "");
  } else {
    std::move(callback).Run(nullptr, "",
                            l10n_util::GetStringUTF8(IDS_WALLET_PARSING_ERROR));
  }
}

void SimulationService::ScanEVMTransaction(
    const std::string& tx_meta_id,
    const std::string& language,
    ScanEVMTransactionCallback callback) {
  auto tx_info = brave_wallet_service_->tx_service()->GetTransactionInfoSync(
      mojom::CoinType::ETH, tx_meta_id);

  if (!tx_info) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  ScanEVMTransactionInternal(std::move(tx_info), language, std::move(callback));
}

void SimulationService::ScanEVMTransactionInternal(
    mojom::TransactionInfoPtr tx_info,
    const std::string& language,
    ScanEVMTransactionCallback callback) {
  if (auto error =
          CanScanTransaction(tx_info->chain_id, mojom::CoinType::ETH)) {
    std::move(callback).Run(nullptr, "", *error);
    return;
  }
  auto account = FindAccount(tx_info->from_account_id);
  if (!account) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  const auto& encoded_params =
      evm::EncodeScanTransactionParams(*tx_info, account->address);
  if (!encoded_params) {
    std::move(callback).Run(
        nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
    return;
  }

  auto internal_callback = base::BindOnce(
      &SimulationService::OnScanEVMTransaction, weak_ptr_factory_.GetWeakPtr(),
      std::move(callback), account->address);

  auto conversion_callback = base::BindOnce(&ConvertAllNumbersToString, "");

  api_request_helper_.Request(
      net::HttpRequestHeaders::kPostMethod,
      GetScanTransactionURL(tx_info->chain_id, mojom::CoinType::ETH, language),
      *encoded_params, "application/json", std::move(internal_callback),
      GetHeaders(), {.auto_retry_on_network_change = true},
      std::move(conversion_callback));
}

void SimulationService::OnScanEVMTransaction(
    ScanEVMTransactionCallback callback,
    const std::string& user_account,
    APIRequestResult api_request_result) {
  if (!api_request_result.Is2XXResponseCode()) {
    if (auto error_response =
            ParseSimulationErrorResponse(api_request_result.value_body())) {
      std::move(callback).Run(nullptr, std::move(*error_response), "");
    } else {
      std::move(callback).Run(
          nullptr, "", l10n_util::GetStringUTF8(IDS_WALLET_PARSING_ERROR));
    }

    return;
  }

  if (auto simulation_response = evm::ParseSimulationResponse(
          api_request_result.value_body(), user_account)) {
    std::move(callback).Run(std::move(simulation_response), "", "");
  } else {
    std::move(callback).Run(nullptr, "",
                            l10n_util::GetStringUTF8(IDS_WALLET_PARSING_ERROR));
  }
}

mojom::AccountInfoPtr SimulationService::FindAccount(
    const mojom::AccountIdPtr& account_id) {
  return brave_wallet_service_->keyring_service()->FindAccount(account_id);
}

}  // namespace brave_wallet
