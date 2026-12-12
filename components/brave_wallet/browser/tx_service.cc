/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/tx_service.h"

#include <optional>
#include <utility>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/check_op.h"
#include "brave/components/brave_wallet/browser/account_resolver_delegate_impl.h"
#include "brave/components/brave_wallet/browser/bitcoin/bitcoin_tx_manager.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/cardano/cardano_tx_manager.h"
#include "brave/components/brave_wallet/browser/eth_tx_manager.h"
#include "brave/components/brave_wallet/browser/fil_tx_manager.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_tx_manager.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_wallet_service.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/solana_tx_manager.h"
#include "brave/components/brave_wallet/browser/tx_manager.h"
#include "brave/components/brave_wallet/browser/tx_storage.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_tx_manager.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/fil_address.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "components/grit/brave_components_strings.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_wallet {

namespace {

size_t CalculatePendingTxCount(
    const std::vector<mojom::TransactionInfoPtr>& result) {
  size_t counter = 0u;
  for (const auto& tx : result) {
    if (tx->tx_status == mojom::TransactionStatus::Unapproved) {
      counter++;
    }
  }
  return counter;
}

}  // namespace

TxService::TxService(JsonRpcService* json_rpc_service,
                     BitcoinWalletService* bitcoin_wallet_service,
                     ZCashWalletService* zcash_wallet_service,
                     CardanoWalletService* cardano_wallet_service,
                     PolkadotWalletService* polkadot_wallet_service,
                     KeyringService& keyring_service,
                     PrefService* prefs,
                     std::unique_ptr<TxStorage> tx_storage,
                     OriginPermissionChecker origin_permission_checker)
    : prefs_(prefs),
      json_rpc_service_(json_rpc_service),
      tx_storage_(std::move(tx_storage)),
      origin_permission_checker_(std::move(origin_permission_checker)) {
  CHECK(!origin_permission_checker_.is_null());
  account_resolver_delegate_ =
      std::make_unique<AccountResolverDelegateImpl>(keyring_service);

  tx_manager_map_[mojom::CoinType::ETH] = std::unique_ptr<TxManager>(
      new EthTxManager(*this, json_rpc_service, keyring_service, *tx_storage_,
                       *account_resolver_delegate_));
  tx_manager_map_[mojom::CoinType::SOL] = std::unique_ptr<TxManager>(
      new SolanaTxManager(*this, json_rpc_service, keyring_service,
                          *tx_storage_, *account_resolver_delegate_));
  tx_manager_map_[mojom::CoinType::FIL] = std::unique_ptr<TxManager>(
      new FilTxManager(*this, json_rpc_service, keyring_service, *tx_storage_,
                       *account_resolver_delegate_));
  if (IsBitcoinEnabled()) {
    if (!bitcoin_wallet_service) {
      CHECK_IS_TEST();
    } else {
      tx_manager_map_[mojom::CoinType::BTC] =
          std::make_unique<BitcoinTxManager>(*this, *bitcoin_wallet_service,
                                             keyring_service, *tx_storage_,
                                             *account_resolver_delegate_);
    }
  }

  if (IsZCashEnabled()) {
    if (!zcash_wallet_service) {
      CHECK_IS_TEST();
    } else {
      tx_manager_map_[mojom::CoinType::ZEC] = std::make_unique<ZCashTxManager>(
          *this, *zcash_wallet_service, keyring_service, *tx_storage_,
          *account_resolver_delegate_);
    }
  }

  if (IsCardanoEnabled()) {
    if (!cardano_wallet_service) {
      CHECK_IS_TEST();
    } else {
      tx_manager_map_[mojom::CoinType::ADA] =
          std::make_unique<CardanoTxManager>(*this, *cardano_wallet_service,
                                             keyring_service, *tx_storage_,
                                             *account_resolver_delegate_);
    }
  }

  if (IsPolkadotEnabled()) {
    if (!polkadot_wallet_service) {
      CHECK_IS_TEST();
    } else {
      tx_manager_map_[mojom::CoinType::DOT] =
          std::make_unique<PolkadotTxManager>(
              *this, *polkadot_wallet_service,
              polkadot_wallet_service->GetNetworkManager(), keyring_service,
              *tx_storage_, *account_resolver_delegate_);
    }
  }
}

TxService::~TxService() = default;

TxManager* TxService::GetTxManager(mojom::CoinType coin_type) {
  auto* service = tx_manager_map_[coin_type].get();
  DCHECK(service);
  return service;
}

EthTxManager* TxService::GetEthTxManager() {
  return static_cast<EthTxManager*>(GetTxManager(mojom::CoinType::ETH));
}

SolanaTxManager* TxService::GetSolanaTxManager() {
  return static_cast<SolanaTxManager*>(GetTxManager(mojom::CoinType::SOL));
}

FilTxManager* TxService::GetFilTxManager() {
  return static_cast<FilTxManager*>(GetTxManager(mojom::CoinType::FIL));
}

BitcoinTxManager* TxService::GetBitcoinTxManager() {
  return static_cast<BitcoinTxManager*>(GetTxManager(mojom::CoinType::BTC));
}

ZCashTxManager* TxService::GetZCashTxManager() {
  return static_cast<ZCashTxManager*>(GetTxManager(mojom::CoinType::ZEC));
}

CardanoTxManager* TxService::GetCardanoTxManager() {
  return static_cast<CardanoTxManager*>(GetTxManager(mojom::CoinType::ADA));
}

PolkadotTxManager* TxService::GetPolkadotTxManager() {
  return static_cast<PolkadotTxManager*>(GetTxManager(mojom::CoinType::DOT));
}

template <>
void TxService::Bind(mojo::PendingReceiver<mojom::TxService> receiver) {
  tx_service_receivers_.Add(this, std::move(receiver));
}

template <>
void TxService::Bind(mojo::PendingReceiver<mojom::EthTxManagerProxy> receiver) {
  eth_tx_manager_receivers_.Add(this, std::move(receiver));
}

template <>
void TxService::Bind(
    mojo::PendingReceiver<mojom::SolanaTxManagerProxy> receiver) {
  solana_tx_manager_receivers_.Add(this, std::move(receiver));
}

template <>
void TxService::Bind(mojo::PendingReceiver<mojom::FilTxManagerProxy> receiver) {
  fil_tx_manager_receivers_.Add(this, std::move(receiver));
}

template <>
void TxService::Bind(mojo::PendingReceiver<mojom::BtcTxManagerProxy> receiver) {
  btc_tx_manager_receivers_.Add(this, std::move(receiver));
}

void TxService::AddUnapprovedEvmDappTransaction(
    mojom::TxData1559Ptr tx_data_1559,
    mojom::AccountIdPtr from,
    const url::Origin& origin,
    bool sign_only,
    AddUnapprovedEvmTransactionCallback callback) {
  CHECK(IsValidDappOrigin(origin));

  if (auto sender = account_resolver_delegate_->ResolveAddress(from);
      sender &&
      BlockchainRegistry::GetInstance()->IsRestrictedAddress(*sender)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  if (BlockchainRegistry::GetInstance()->IsRestrictedAddress(
          tx_data_1559->base_data->to)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetEthTxManager()->AddUnapprovedEvmDappTransaction(
      std::move(tx_data_1559), std::move(from), origin, sign_only,
      std::move(callback));
}

void TxService::AddUnapprovedEvmDappTransaction(
    mojom::TxDataPtr tx_data,
    mojom::AccountIdPtr from,
    const url::Origin& origin,
    bool sign_only,
    AddUnapprovedEvmTransactionCallback callback) {
  CHECK(IsValidDappOrigin(origin));

  if (auto sender = account_resolver_delegate_->ResolveAddress(from);
      sender &&
      BlockchainRegistry::GetInstance()->IsRestrictedAddress(*sender)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  if (BlockchainRegistry::GetInstance()->IsRestrictedAddress(tx_data->to)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetEthTxManager()->AddUnapprovedEvmDappTransaction(
      std::move(tx_data), std::move(from), origin, sign_only,
      std::move(callback));
}

void TxService::AddUnapprovedSolanaDappTransaction(
    mojom::SolanaTxDataPtr solana_tx_data,
    const std::string& chain_id,
    mojom::AccountIdPtr from,
    const url::Origin& origin,
    AddUnapprovedSolanaTransactionCallback callback) {
  if (auto sender = account_resolver_delegate_->ResolveAddress(from);
      sender &&
      BlockchainRegistry::GetInstance()->IsRestrictedAddress(*sender)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  if (BlockchainRegistry::GetInstance()->IsRestrictedAddress(
          solana_tx_data->to_wallet_address)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetSolanaTxManager()->AddUnapprovedSolanaTransaction(
      chain_id, std::move(solana_tx_data), from, origin, nullptr,
      std::move(callback));
}

void TxService::AddUnapprovedEvmTransaction(
    mojom::NewEvmTransactionParamsPtr params,
    AddUnapprovedEvmTransactionCallback callback) {
  CHECK_EQ(params->from->coin, mojom::CoinType::ETH);

  if (auto sender = account_resolver_delegate_->ResolveAddress(params->from);
      sender &&
      BlockchainRegistry::GetInstance()->IsRestrictedAddress(*sender)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  if (!account_resolver_delegate_->ValidateAccountId(params->from)) {
    std::move(callback).Run(
        false, "",
        l10n_util::GetStringUTF8(IDS_WALLET_SEND_TRANSACTION_FROM_EMPTY));
    return;
  }

  if (BlockchainRegistry::GetInstance()->IsRestrictedAddress(params->to)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetEthTxManager()->AddUnapprovedEvmTransaction(std::move(params),
                                                 std::move(callback));
}

void TxService::AddUnapprovedSolanaTransaction(
    mojom::SolanaTxDataPtr solana_tx_data,
    const std::string& chain_id,
    mojom::AccountIdPtr from,
    mojom::SwapInfoPtr swap_info,
    AddUnapprovedSolanaTransactionCallback callback) {
  if (auto sender = account_resolver_delegate_->ResolveAddress(from);
      sender &&
      BlockchainRegistry::GetInstance()->IsRestrictedAddress(*sender)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  if (BlockchainRegistry::GetInstance()->IsRestrictedAddress(
          solana_tx_data->to_wallet_address)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetSolanaTxManager()->AddUnapprovedSolanaTransaction(
      chain_id, std::move(solana_tx_data), from, std::nullopt,
      std::move(swap_info), std::move(callback));
}

void TxService::AddUnapprovedFilecoinTransaction(
    mojom::FilTxDataPtr fil_tx_data,
    const std::string& chain_id,
    mojom::AccountIdPtr from,
    mojom::SwapInfoPtr swap_info,
    AddUnapprovedFilecoinTransactionCallback callback) {
  if (auto sender = account_resolver_delegate_->ResolveAddress(from);
      sender &&
      BlockchainRegistry::GetInstance()->IsRestrictedAddress(*sender)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  if (BlockchainRegistry::GetInstance()->IsRestrictedAddress(fil_tx_data->to)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetFilTxManager()->AddUnapprovedFilecoinTransaction(
      chain_id, std::move(fil_tx_data), from, std::move(swap_info),
      std::move(callback));
}

void TxService::AddUnapprovedBitcoinTransaction(
    mojom::NewBitcoinTransactionParamsPtr params,
    AddUnapprovedBitcoinTransactionCallback callback) {
  CHECK_EQ(params->from->coin, mojom::CoinType::BTC);
  if (!account_resolver_delegate_->ValidateAccountId(params->from)) {
    std::move(callback).Run(
        false, "",
        l10n_util::GetStringUTF8(IDS_WALLET_SEND_TRANSACTION_FROM_EMPTY));
    return;
  }

  if (BlockchainRegistry::GetInstance()->IsRestrictedAddress(params->to)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetBitcoinTxManager()->AddUnapprovedBitcoinTransaction(std::move(params),
                                                         std::move(callback));
}

void TxService::AddUnapprovedZCashTransaction(
    mojom::NewZCashTransactionParamsPtr params,
    AddUnapprovedZCashTransactionCallback callback) {
  CHECK_EQ(params->from->coin, mojom::CoinType::ZEC);
  if (!account_resolver_delegate_->ValidateAccountId(params->from)) {
    std::move(callback).Run(
        false, "",
        l10n_util::GetStringUTF8(IDS_WALLET_SEND_TRANSACTION_FROM_EMPTY));
    return;
  }

  std::optional<std::string> transparent_part;
  if (IsUnifiedAddress(params->to)) {
    const bool testnet = IsZCashTestnetKeyring(params->from->keyring_id);
    auto receivers = ParseZCashUnifiedAddress(params->to, testnet);
    if (!receivers.has_value()) {
      int message_id = IDS_BRAVE_WALLET_ZCASH_INVALID_UNIFIED_ADDRESS;
      if (receivers.error() ==
          mojom::ZCashAddressError::kInvalidRecipientType) {
        message_id = IDS_BRAVE_WALLET_ZCASH_INVALID_RECIPIENT_TYPE;
      } else if (receivers.error() ==
                 mojom::ZCashAddressError::kInvalidAddressNetworkMismatch) {
        message_id = IDS_BRAVE_WALLET_ZCASH_INVALID_ADDRESS_NETWORK_MISMATCH;
      } else if (receivers.error() ==
                 mojom::ZCashAddressError::
                     kInvalidUnifiedAddressMissingOrchardPart) {
        message_id =
            IDS_BRAVE_WALLET_ZCASH_INVALID_UNIFIED_ADDRESS_MISSING_ORCHARD_PART;
      }
      std::move(callback).Run(false, "", l10n_util::GetStringUTF8(message_id));
      return;
    }

    auto transparent = GetTransparentReceiverAddress(*receivers, testnet);
    if (transparent.has_value()) {
      transparent_part = std::move(*transparent);
    }
  }

  auto* registry = BlockchainRegistry::GetInstance();
  if (registry->IsRestrictedAddress(params->to) ||
      (transparent_part && registry->IsRestrictedAddress(*transparent_part))) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetZCashTxManager()->AddUnapprovedZCashTransaction(std::move(params),
                                                     std::move(callback));
}

void TxService::AddUnapprovedCardanoTransaction(
    mojom::NewCardanoTransactionParamsPtr params,
    AddUnapprovedCardanoTransactionCallback callback) {
  CHECK_EQ(params->from->coin, mojom::CoinType::ADA);
  if (!account_resolver_delegate_->ValidateAccountId(params->from)) {
    std::move(callback).Run(
        false, "",
        l10n_util::GetStringUTF8(IDS_WALLET_SEND_TRANSACTION_FROM_EMPTY));
    return;
  }

  if (BlockchainRegistry::GetInstance()->IsRestrictedAddress(params->to)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetCardanoTxManager()->AddUnapprovedCardanoTransaction(std::move(params),
                                                         std::move(callback));
}

void TxService::AddUnapprovedPolkadotTransaction(
    mojom::NewPolkadotTransactionParamsPtr params,
    AddUnapprovedPolkadotTransactionCallback callback) {
  CHECK_EQ(params->from->coin, mojom::CoinType::DOT);
  if (!account_resolver_delegate_->ValidateAccountId(params->from)) {
    std::move(callback).Run(
        false, "",
        l10n_util::GetStringUTF8(IDS_WALLET_SEND_TRANSACTION_FROM_EMPTY));
    return;
  }

  if (auto sender = account_resolver_delegate_->ResolveAddress(params->from);
      sender &&
      BlockchainRegistry::GetInstance()->IsRestrictedAddress(*sender)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  if (BlockchainRegistry::GetInstance()->IsRestrictedAddress(params->to)) {
    std::move(callback).Run(false, "", WalletInternalErrorMessage());
    return;
  }

  GetPolkadotTxManager()->AddUnapprovedPolkadotTransaction(std::move(params),
                                                           std::move(callback));
}

void TxService::ApproveTransaction(mojom::CoinType coin_type,
                                   const std::string& chain_id,
                                   const std::string& tx_meta_id,
                                   ApproveTransactionCallback callback) {
  GetTxManager(coin_type)->ApproveTransaction(tx_meta_id, std::move(callback));
}

void TxService::RejectTransaction(mojom::CoinType coin_type,
                                  const std::string& chain_id,
                                  const std::string& tx_meta_id,
                                  RejectTransactionCallback callback) {
  GetTxManager(coin_type)->RejectTransaction(tx_meta_id, std::move(callback));
}

void TxService::GetTransactionInfo(mojom::CoinType coin_type,
                                   const std::string& tx_meta_id,
                                   GetTransactionInfoCallback callback) {
  std::move(callback).Run(GetTransactionInfoSync(coin_type, tx_meta_id));
}

mojom::TransactionInfoPtr TxService::GetTransactionInfoSync(
    mojom::CoinType coin_type,
    const std::string& tx_meta_id) {
  return GetTxManager(coin_type)->GetTransactionInfo(tx_meta_id);
}

std::optional<std::string> TxService::GetEthSignedTransaction(
    const std::string& tx_meta_id) {
  return GetEthTxManager()->GetSignedTransaction(tx_meta_id);
}

void TxService::GetAllTransactionInfo(
    mojom::CoinType coin_type,
    const std::optional<std::string>& chain_id,
    mojom::AccountIdPtr from,
    GetAllTransactionInfoCallback callback) {
  std::optional<mojom::AccountIdPtr> from_opt =
      from ? std::move(from) : std::optional<mojom::AccountIdPtr>();

  std::move(callback).Run(GetTxManager(coin_type)->GetAllTransactionInfo(
      chain_id, std::move(from_opt)));
}

void TxService::GetPendingTransactionsCount(
    GetPendingTransactionsCountCallback callback) {
  std::move(callback).Run(GetPendingTransactionsCountSync());
}

uint32_t TxService::GetPendingTransactionsCountSync() {
  uint32_t counter = 0;

  for (auto& tx_manager : tx_manager_map_) {
    auto transactions =
        tx_manager.second->GetAllTransactionInfo(std::nullopt, std::nullopt);
    counter += CalculatePendingTxCount(transactions);
  }

  return counter;
}

void TxService::SpeedupOrCancelTransaction(
    mojom::CoinType coin_type,
    const std::string& chain_id,
    const std::string& tx_meta_id,
    bool cancel,
    SpeedupOrCancelTransactionCallback callback) {
  GetTxManager(coin_type)->SpeedupOrCancelTransaction(tx_meta_id, cancel,
                                                      std::move(callback));
}

void TxService::RetryTransaction(mojom::CoinType coin_type,
                                 const std::string& chain_id,
                                 const std::string& tx_meta_id,
                                 RetryTransactionCallback callback) {
  GetTxManager(coin_type)->RetryTransaction(tx_meta_id, std::move(callback));
}

void TxService::GetEthTransactionMessageToSign(
    const std::string& tx_meta_id,
    GetEthTransactionMessageToSignCallback callback) {
  GetEthTxManager()->GetEthTransactionMessageToSign(tx_meta_id,
                                                    std::move(callback));
}

void TxService::AddObserver(
    ::mojo::PendingRemote<mojom::TxServiceObserver> observer) {
  observers_.Add(std::move(observer));
}

void TxService::OnTransactionStatusChanged(mojom::TransactionInfoPtr tx_info) {
  for (const auto& observer : observers_) {
    observer->OnTransactionStatusChanged(tx_info->Clone());
  }
}

void TxService::OnNewUnapprovedTx(mojom::TransactionInfoPtr tx_info) {
  for (const auto& observer : observers_) {
    observer->OnNewUnapprovedTx(tx_info->Clone());
  }
}

void TxService::OnUnapprovedTxUpdated(mojom::TransactionInfoPtr tx_info) {
  for (const auto& observer : observers_) {
    observer->OnUnapprovedTxUpdated(tx_info->Clone());
  }
}

void TxService::Reset() {
  tx_storage_->Clear();
  for (auto const& service : tx_manager_map_) {
    service.second->Reset();
  }
  for (const auto& observer : observers_) {
    observer->OnTxServiceReset();
  }
}

void TxService::MakeFilForwarderTransferData(
    const std::string& to_address,
    MakeFilForwarderTransferDataCallback callback) {
  GetEthTxManager()->MakeFilForwarderTransferData(
      FilAddress::FromAddress(to_address), std::move(callback));
}

void TxService::MakeERC20TransferData(const std::string& to_address,
                                      const std::string& amount,
                                      MakeERC20TransferDataCallback callback) {
  GetEthTxManager()->MakeERC20TransferData(to_address, amount,
                                           std::move(callback));
}

void TxService::MakeERC20ApproveData(const std::string& spender_address,
                                     const std::string& amount,
                                     MakeERC20ApproveDataCallback callback) {
  GetEthTxManager()->MakeERC20ApproveData(spender_address, amount,
                                          std::move(callback));
}

void TxService::MakeERC721TransferFromData(
    const std::string& from,
    const std::string& to,
    const std::string& token_id,
    const std::string& contract_address,
    MakeERC721TransferFromDataCallback callback) {
  GetEthTxManager()->MakeERC721TransferFromData(
      from, to, token_id, contract_address, std::move(callback));
}

void TxService::MakeERC1155TransferFromData(
    const std::string& from,
    const std::string& to,
    const std::string& token_id,
    const std::string& value,
    const std::string& contract_address,
    MakeERC1155TransferFromDataCallback callback) {
  GetEthTxManager()->MakeERC1155TransferFromData(
      from, to, token_id, value, contract_address, std::move(callback));
}

void TxService::SetGasPriceAndLimitForUnapprovedTransaction(
    const std::string& chain_id,
    const std::string& tx_meta_id,
    const std::string& gas_price,
    const std::string& gas_limit,
    SetGasPriceAndLimitForUnapprovedTransactionCallback callback) {
  GetEthTxManager()->SetGasPriceAndLimitForUnapprovedTransaction(
      tx_meta_id, gas_price, gas_limit, std::move(callback));
}

void TxService::SetGasFeeAndLimitForUnapprovedTransaction(
    const std::string& chain_id,
    const std::string& tx_meta_id,
    const std::string& max_priority_fee_per_gas,
    const std::string& max_fee_per_gas,
    const std::string& gas_limit,
    SetGasFeeAndLimitForUnapprovedTransactionCallback callback) {
  GetEthTxManager()->SetGasFeeAndLimitForUnapprovedTransaction(
      tx_meta_id, max_priority_fee_per_gas, max_fee_per_gas, gas_limit,
      std::move(callback));
}

void TxService::SetDataForUnapprovedTransaction(
    const std::string& chain_id,
    const std::string& tx_meta_id,
    const std::vector<uint8_t>& data,
    SetDataForUnapprovedTransactionCallback callback) {
  GetEthTxManager()->SetDataForUnapprovedTransaction(tx_meta_id, data,
                                                     std::move(callback));
}

void TxService::SetNonceForUnapprovedTransaction(
    const std::string& chain_id,
    const std::string& tx_meta_id,
    const std::string& nonce,
    SetNonceForUnapprovedTransactionCallback callback) {
  GetEthTxManager()->SetNonceForUnapprovedTransaction(tx_meta_id, nonce,
                                                      std::move(callback));
}

void TxService::GetNonceForHardwareTransaction(
    const std::string& tx_meta_id,
    GetNonceForHardwareTransactionCallback callback) {
  GetEthTxManager()->GetNonceForHardwareTransaction(tx_meta_id,
                                                    std::move(callback));
}

void TxService::ProcessEthHardwareSignature(
    const std::string& tx_meta_id,
    mojom::EthereumSignatureVRSPtr hw_signature,
    ProcessEthHardwareSignatureCallback callback) {
  GetEthTxManager()->ProcessEthHardwareSignature(
      tx_meta_id, std::move(hw_signature), std::move(callback));
}

void TxService::GetGasEstimation1559(const std::string& chain_id,
                                     GetGasEstimation1559Callback callback) {
  GetEthTxManager()->GetGasEstimation1559(chain_id, std::move(callback));
}

void TxService::MakeSystemProgramTransferTxData(
    const std::string& from,
    const std::string& to,
    uint64_t lamports,
    MakeSystemProgramTransferTxDataCallback callback) {
  GetSolanaTxManager()->MakeSystemProgramTransferTxData(from, to, lamports,
                                                        std::move(callback));
}

void TxService::MakeTokenProgramTransferTxData(
    const std::string& chain_id,
    const std::string& spl_token_mint_address,
    const std::string& from_wallet_address,
    const std::string& to_wallet_address,
    uint64_t amount,
    uint8_t decimals,
    MakeTokenProgramTransferTxDataCallback callback) {
  GetSolanaTxManager()->MakeTokenProgramTransferTxData(
      chain_id, spl_token_mint_address, from_wallet_address, to_wallet_address,
      amount, decimals, std::move(callback));
}

void TxService::MakeTxDataFromBase64EncodedTransaction(
    const std::string& encoded_transaction,
    const mojom::TransactionType tx_type,
    mojom::SolanaSendTransactionOptionsPtr send_options,
    MakeTxDataFromBase64EncodedTransactionCallback callback) {
  GetSolanaTxManager()->MakeTxDataFromBase64EncodedTransaction(
      encoded_transaction, std::move(tx_type), std::move(send_options),
      std::move(callback));
}

void TxService::GetSolanaTxFeeEstimation(
    const std::string& chain_id,
    const std::string& tx_meta_id,
    GetSolanaTxFeeEstimationCallback callback) {
  GetSolanaTxManager()->GetSolanaTxFeeEstimation(chain_id, tx_meta_id,
                                                 std::move(callback));
}

void TxService::MakeBubbleGumProgramTransferTxData(
    const std::string& chain_id,
    const std::string& token_address,
    const std::string& from_wallet_address,
    const std::string& to_wallet_address,
    MakeBubbleGumProgramTransferTxDataCallback callback) {
  GetSolanaTxManager()->MakeBubbleGumProgramTransferTxData(
      chain_id, token_address, from_wallet_address, to_wallet_address,
      std::move(callback));
}

void TxService::GetSolTransactionMessageToSign(
    const std::string& tx_meta_id,
    GetSolTransactionMessageToSignCallback callback) {
  GetSolanaTxManager()->GetSolTransactionMessageToSign(tx_meta_id,
                                                       std::move(callback));
}

void TxService::ProcessSolanaHardwareSignature(
    const std::string& tx_meta_id,
    mojom::SolanaSignaturePtr hw_signature,
    ProcessSolanaHardwareSignatureCallback callback) {
  GetSolanaTxManager()->ProcessSolanaHardwareSignature(
      tx_meta_id, std::move(hw_signature), std::move(callback));
}

void TxService::GetFilTransactionMessageToSign(
    const std::string& tx_meta_id,
    GetFilTransactionMessageToSignCallback callback) {
  GetFilTxManager()->GetFilTransactionMessageToSign(tx_meta_id,
                                                    std::move(callback));
}

void TxService::ProcessFilHardwareSignature(
    const std::string& tx_meta_id,
    mojom::FilecoinSignaturePtr hw_signature,
    ProcessFilHardwareSignatureCallback callback) {
  GetFilTxManager()->ProcessFilHardwareSignature(
      tx_meta_id, std::move(hw_signature), std::move(callback));
}

void TxService::GetBtcHardwareTransactionSignData(
    const std::string& tx_meta_id,
    GetBtcHardwareTransactionSignDataCallback callback) {
  GetBitcoinTxManager()->GetBtcHardwareTransactionSignData(tx_meta_id,
                                                           std::move(callback));
}

void TxService::ProcessBtcHardwareSignature(
    const std::string& tx_meta_id,
    mojom::BitcoinSignaturePtr hw_signature,
    ProcessBtcHardwareSignatureCallback callback) {
  GetBitcoinTxManager()->ProcessBtcHardwareSignature(
      tx_meta_id, std::move(hw_signature), std::move(callback));
}

TxStorage* TxService::GetTxStorageForTesting() {
  return tx_storage_.get();
}

bool TxService::HasOriginPermission(const url::Origin& origin,
                                    const mojom::AccountIdPtr& account_id) {
  return origin_permission_checker_.Run(origin, account_id);
}

void TxService::RejectUnapprovedTransactionsWithoutPermission() {
  for (auto& tx_manager : tx_manager_map_) {
    auto transactions =
        tx_manager.second->GetAllTransactionInfo(std::nullopt, std::nullopt);
    for (auto& tx : transactions) {
      if (tx->tx_status != mojom::TransactionStatus::Unapproved) {
        continue;
      }
      if (!tx->dapp_origin_info) {
        continue;
      }
      auto origin =
          url::Origin::Create(GURL(tx->dapp_origin_info->origin_spec));
      if (HasOriginPermission(origin, tx->from_account_id)) {
        continue;
      }
      // Fire-and-forget: the callback result is intentionally ignored.
      tx_manager.second->RejectTransaction(tx->id, base::DoNothing());
    }
  }
}

}  // namespace brave_wallet
