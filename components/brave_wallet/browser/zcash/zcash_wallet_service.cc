/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/zcash/zcash_wallet_service.h"

#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/barrier_callback.h"
#include "base/check.h"
#include "base/check_is_test.h"
#include "base/containers/span.h"
#include "base/feature_list.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_auto_sync_manager.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_tree_runner.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_create_ironwood_to_ironwood_transaction_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_create_ironwood_to_transparent_transaction_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_create_orchard_to_ironwood_transaction_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_create_orchard_to_transparent_transaction_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_create_transaction_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_create_transparent_to_ironwood_transaction_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_create_transparent_transaction_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_discover_next_unused_zcash_address_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_get_transparent_utxos_context.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_get_zcash_chain_tip_status_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_keyring.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_resolve_balance_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_resolve_transaction_status_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_serializer.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_tx_meta.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "components/grit/brave_components_strings.h"
#include "crypto/secure_util.h"
#include "ui/base/l10n/l10n_util.h"
namespace brave_wallet {

void ZCashWalletService::Bind(
    mojo::PendingReceiver<mojom::ZCashWalletService> receiver) {
  receivers_.Add(this, std::move(receiver));
}

ZCashWalletService::ZCashWalletService(KeyringService& keyring_service,
                                       std::unique_ptr<ZCashRpc> zcash_rpc)
    : keyring_service_(keyring_service), zcash_rpc_(std::move(zcash_rpc)) {
  keyring_service_->AddObserver(
      keyring_observer_receiver_.BindNewPipeAndPassRemote());
}

ZCashWalletService::~ZCashWalletService() = default;

void ZCashWalletService::SetupSyncState(
    scoped_refptr<base::SequencedTaskRunner> sequence,
    std::unique_ptr<OrchardSyncState> sync_state) {
  CHECK(!sync_state_);
  sync_state_.emplace(std::move(sequence), std::move(sync_state));
}

namespace {

void OnOrchardKeysDerived(
    uint32_t account,
    base::OnceCallback<void(std::optional<ZCashOrchardAccountKeys>)> callback,
    std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>> keys,
    const std::optional<std::string>& error) {
  std::optional<ZCashOrchardAccountKeys> result;
  if (keys && keys->size() == 1u && keys->front() &&
      keys->front()->account == account) {
    // Sizes are checked by mojo.
    auto& derived = *keys->front();
    result.emplace();
    base::span(result->fvk).copy_from(derived.fvk);
    base::span(result->spending_key).copy_from(derived.spending_key);
    base::span(result->external_address).copy_from(derived.external_address);
    base::span(result->internal_address).copy_from(derived.internal_address);
  } else {
    LOG(ERROR) << "ZCash core failed to derive Orchard keys: "
               << error.value_or("malformed reply");
  }
  if (keys) {
    for (auto& derived : *keys) {
      if (derived) {
        crypto::SecureZeroBuffer(derived->spending_key);
      }
    }
  }
  std::move(callback).Run(std::move(result));
}

void DeriveOrchardKeysWithCore(
    base::WeakPtr<ZCashCoreClient> client,
    base::span<const uint8_t> seed,
    bool testnet,
    uint32_t account,
    base::OnceCallback<void(std::optional<ZCashOrchardAccountKeys>)> callback) {
  if (!client) {
    std::move(callback).Run(std::nullopt);
    return;
  }
  client->DeriveOrchardAccounts(
      seed, testnet, {account},
      base::BindOnce(&OnOrchardKeysDerived, account, std::move(callback)));
}

}  // namespace

void ZCashWalletService::SetupZCashCore(
    std::unique_ptr<ZCashCoreLauncher> launcher) {
  CHECK(!zcash_core_client_);
  CHECK(sync_state_);
  zcash_core_client_ = std::make_unique<ZCashCoreClient>(std::move(launcher));
  zcash_core_client_->SetShardStoreBinder(base::BindRepeating(
      [](OrchardSyncState::SequenceBound* sync_state,
         mojo::PendingReceiver<mojom::ZCashShardStore> receiver) {
        sync_state->AsyncCall(&OrchardSyncState::BindShardStore)
            .WithArgs(std::move(receiver));
      },
      base::Unretained(&sync_state_)));
  core_tree_runner_ =
      std::make_unique<ZCashCoreTreeRunner>(*zcash_core_client_, sync_state_);
  // ZCash keyrings created from now on (unlock, restore) get their Orchard
  // keys from the core.
  keyring_service_->SetZCashOrchardKeysDeriver(base::BindRepeating(
      &DeriveOrchardKeysWithCore, zcash_core_client_->GetWeakPtr()));
}

void ZCashWalletService::DisableCoreTreeOperationsForTesting() {
  CHECK_IS_TEST();
  core_tree_runner_.reset();
}

void ZCashWalletService::DisableCoreKeysForTesting() {
  CHECK_IS_TEST();
  keyring_service_->SetZCashOrchardKeysDeriver({});
}

void ZCashWalletService::GetBalance(mojom::AccountIdPtr account_id,
                                    GetBalanceCallback callback) {
  auto [task_it, inserted] =
      resolve_balance_tasks_.insert(std::make_unique<ZCashResolveBalanceTask>(
          base::PassKey<ZCashWalletService>(), *this,
          CreateActionContext(account_id)));
  CHECK(inserted);
  auto* task_ptr = task_it->get();

  task_ptr->Start(base::BindOnce(&ZCashWalletService::OnResolveBalanceResult,
                                 weak_ptr_factory_.GetWeakPtr(), task_ptr,
                                 std::move(callback)));
}

void ZCashWalletService::OnResolveBalanceResult(
    ZCashResolveBalanceTask* task,
    GetBalanceCallback callback,
    base::expected<mojom::ZCashBalancePtr, std::string> result) {
  CHECK(resolve_balance_tasks_.erase(task));

  if (result.has_value()) {
    std::move(callback).Run(std::move(result.value()), std::nullopt);
  } else {
    std::move(callback).Run(nullptr, result.error());
  }
}

void ZCashWalletService::GetReceiverAddress(
    mojom::AccountIdPtr account_id,
    GetReceiverAddressCallback callback) {
  auto id = mojom::ZCashKeyId::New(account_id->account_index, 0, 0);
  auto addr = keyring_service_->GetZCashAddress(account_id, *id);
  if (!addr) {
    std::move(callback).Run(nullptr, WalletInternalErrorMessage());
    return;
  }
  auto str_addr = addr->address_string;
  std::move(callback).Run(mojom::ZCashAddress::New(str_addr, std::move(id)),
                          std::nullopt);
}

void ZCashWalletService::GetZCashAccountInfo(
    mojom::AccountIdPtr account_id,
    GetZCashAccountInfoCallback callback) {
  std::move(callback).Run(keyring_service_->GetZCashAccountInfo(account_id));
}

void ZCashWalletService::MakeAccountShielded(
    mojom::AccountIdPtr account_id,
    uint32_t account_birthday_block,
    MakeAccountShieldedCallback callback) {
  if (IsZCashShieldedTransactionsEnabled()) {
    // Only 1 account can be shieldable at the moment
    const auto& accounts = keyring_service_->GetAllAccountInfos();
    for (const auto& account : accounts) {
      if (IsZCashAccount(account->account_id) &&
          !GetAccountShieldBirthday(account->account_id).is_null()) {
        std::move(callback).Run("Already has shieldable account");
        return;
      }
    }
    if (account_birthday_block == 0) {
      GetLatestBlockForAccountBirthday(
          account_id.Clone(),
          base::BindOnce(
              &ZCashWalletService::OnMakeAccountShieldedAccountBirthday,
              weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
              std::move(callback)));
    } else {
      GetTreeStateForAccountBirthday(
          account_id.Clone(), account_birthday_block,
          base::BindOnce(
              &ZCashWalletService::OnMakeAccountShieldedAccountBirthday,
              weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
              std::move(callback)));
    }
    return;
  }
  std::move(callback).Run("Not supported");
}

void ZCashWalletService::StartShieldSync(mojom::AccountIdPtr account_id,
                                         uint32_t to,
                                         StartShieldSyncCallback callback) {
  if (!IsZCashShieldedTransactionsEnabled()) {
    std::move(callback).Run("Not supported");
    return;
  }

  auto account_birthday = GetAccountShieldBirthday(account_id);
  if (!account_birthday) {
    std::move(callback).Run("Account not supported");
    return;
  }

  auto fvk = keyring_service_->GetOrchardFullViewKey(account_id);
  if (!fvk) {
    std::move(callback).Run("Cannot resolve FVK");
    return;
  }

  if (shield_sync_services_.contains(account_id)) {
    std::move(callback).Run("Already in sync");
    return;
  }

  if (!IsZCashIronwoodEnabled() &&
      keyring_service_->GetZCashIronwoodSyncStateReset(account_id)) {
    keyring_service_->SetZCashIronwoodSyncStateReset(account_id, false);
  }

  if (IsZCashIronwoodEnabled() &&
      !keyring_service_->GetZCashIronwoodSyncStateReset(account_id)) {
    if (!pending_sync_callback_.is_null()) {
      std::move(callback).Run("Already in sync");
      return;
    }
    pending_sync_callback_ = std::move(callback);
    ResetSyncStateToIronwoodActivationInternal(
        account_id.Clone(), /*persist_flag_on_success=*/true,
        base::BindOnce(&ZCashWalletService::OnIronwoodRewindBeforeShieldSync,
                       ironwood_rewind_weak_ptr_factory_.GetWeakPtr(),
                       account_id.Clone(), to));
    return;
  }

  StartShieldSyncInternal(std::move(account_id), to, std::move(callback));
}

void ZCashWalletService::StartShieldSyncInternal(
    mojom::AccountIdPtr account_id,
    uint32_t to,
    StartShieldSyncCallback callback) {
  auto account_birthday = GetAccountShieldBirthday(account_id);
  if (!account_birthday) {
    std::move(callback).Run("Account not supported");
    return;
  }

  auto fvk = keyring_service_->GetOrchardFullViewKey(account_id);
  if (!fvk) {
    std::move(callback).Run("Cannot resolve FVK");
    return;
  }

  if (shield_sync_services_.contains(account_id)) {
    std::move(callback).Run("Already in sync");
    return;
  }

  auto sync_service = std::make_unique<ZCashShieldSyncService>(
      *this, CreateActionContext(account_id), account_birthday, fvk.value(),
      weak_ptr_factory_.GetWeakPtr());
  auto [it, inserted] = shield_sync_services_.emplace(std::move(account_id),
                                                      std::move(sync_service));
  CHECK(inserted);
  it->second->StartSyncing(to == 0 ? std::nullopt
                                   : std::optional<uint32_t>(to));

  std::move(callback).Run(std::nullopt);
}

void ZCashWalletService::OnIronwoodRewindBeforeShieldSync(
    mojom::AccountIdPtr account_id,
    uint32_t to,
    const std::optional<std::string>& error) {
  if (pending_sync_callback_.is_null()) {
    return;
  }
  auto callback = std::move(pending_sync_callback_);

  if (error) {
    OnSyncError(account_id, *error);
    std::move(callback).Run(error);
    return;
  }

  StartShieldSyncInternal(std::move(account_id), to, std::move(callback));
}

void ZCashWalletService::StopShieldSync(mojom::AccountIdPtr account_id,
                                        StopShieldSyncCallback callback) {
  if (IsZCashShieldedTransactionsEnabled()) {
    auto it = shield_sync_services_.find(account_id);
    if (it != shield_sync_services_.end()) {
      shield_sync_services_.erase(it);
      OnSyncStop(account_id);
    } else {
      std::move(callback).Run("Not syncing");
      return;
    }
    std::move(callback).Run(std::nullopt);
    return;
  }
  std::move(callback).Run("Not supported");
}

void ZCashWalletService::IsSyncInProgress(mojom::AccountIdPtr account_id,
                                          IsSyncInProgressCallback callback) {
  if (IsZCashShieldedTransactionsEnabled()) {
    std::move(callback).Run(shield_sync_services_.contains(account_id) ||
                                !pending_sync_callback_.is_null(),
                            std::nullopt);
    return;
  }
  std::move(callback).Run(false, "Not supported");
}

void ZCashWalletService::GetChainTipStatus(mojom::AccountIdPtr account_id,
                                           GetChainTipStatusCallback callback) {
  if (IsZCashShieldedTransactionsEnabled()) {
    auto [task_it, inserted] = get_zcash_chain_tip_status_tasks_.insert(
        std::make_unique<ZCashGetZCashChainTipStatusTask>(
            base::PassKey<ZCashWalletService>(), *this,
            CreateActionContext(account_id)));
    CHECK(inserted);
    auto* task_ptr = task_it->get();

    task_ptr->Start(base::BindOnce(
        &ZCashWalletService::OnGetChainTipStatusResult,
        weak_ptr_factory_.GetWeakPtr(), task_ptr, std::move(callback)));
  } else {
    std::move(callback).Run(nullptr, "Not supported");
  }
}

void ZCashWalletService::RunDiscovery(mojom::AccountIdPtr account_id,
                                      RunDiscoveryCallback callback) {
  auto barrier_callback = base::BarrierCallback<
      base::expected<mojom::ZCashAddressPtr, std::string>>(
      2, base::BindOnce(&ZCashWalletService::OnRunDiscoveryDone,
                        weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
                        std::move(callback)));

  DiscoverNextUnusedAddress(
      account_id, false,
      base::BindOnce(&ZCashWalletService::AccumulateRunDiscovery,
                     weak_ptr_factory_.GetWeakPtr(), barrier_callback));
  DiscoverNextUnusedAddress(
      account_id, true,
      base::BindOnce(&ZCashWalletService::AccumulateRunDiscovery,
                     weak_ptr_factory_.GetWeakPtr(), barrier_callback));
}

void ZCashWalletService::AccumulateRunDiscovery(
    base::OnceCallback<void(
        base::expected<mojom::ZCashAddressPtr, std::string>)> barrier_callback,
    base::expected<mojom::ZCashAddressPtr, std::string> data) {
  std::move(barrier_callback).Run(std::move(data));
}

void ZCashWalletService::OnRunDiscoveryDone(
    mojom::AccountIdPtr account_id,
    RunDiscoveryCallback callback,
    std::vector<base::expected<mojom::ZCashAddressPtr, std::string>>
        discovered_address) {
  std::vector<mojom::ZCashAddressPtr> result;
  for (const auto& item : discovered_address) {
    if (item.has_value()) {
      UpdateNextUnusedAddressForAccount(account_id, *item);
      result.push_back(item->Clone());
    } else {
      std::move(callback).Run(base::unexpected(WalletInternalErrorMessage()));
      return;
    }
  }

  std::move(callback).Run(std::move(result));
}

void ZCashWalletService::UpdateNextUnusedAddressForAccount(
    const mojom::AccountIdPtr& account_id,
    const mojom::ZCashAddressPtr& address) {
  std::optional<uint32_t> next_receive_index = address->key_id->change
                                                   ? std::optional<uint32_t>()
                                                   : address->key_id->index;
  std::optional<uint32_t> next_change_index = !address->key_id->change
                                                  ? std::optional<uint32_t>()
                                                  : address->key_id->index;
  keyring_service_->UpdateNextUnusedAddressForZCashAccount(
      account_id, next_receive_index, next_change_index);
}

void ZCashWalletService::DiscoverNextUnusedAddress(
    const mojom::AccountIdPtr& account_id,
    bool change,
    DiscoverNextUnusedAddressCallback callback) {
  CHECK(IsZCashAccount(account_id));

  auto account_info = keyring_service_->GetZCashAccountInfo(account_id);
  if (!account_info) {
    return std::move(callback).Run(
        base::unexpected(WalletInternalErrorMessage()));
  }
  auto start_address =
      change ? account_info->next_transparent_change_address.Clone()
             : account_info->next_transparent_receive_address.Clone();
  auto task = base::MakeRefCounted<ZCashDiscoverNextUnusedZCashAddressTask>(
      base::PassKey<ZCashWalletService>(), weak_ptr_factory_.GetWeakPtr(),
      account_id, start_address, std::move(callback));
  task->Start();
}

void ZCashWalletService::GetUtxos(const mojom::AccountIdPtr& account_id,
                                  GetUtxosCallback callback) {
  if (!IsZCashAccount(account_id)) {
    // Desktop frontend sometimes does that.
    std::move(callback).Run(base::unexpected(WalletInternalErrorMessage()));
    return;
  }

  const auto& addresses = keyring_service_->GetZCashAddresses(account_id);
  if (!addresses) {
    std::move(callback).Run(base::unexpected(WalletInternalErrorMessage()));
    return;
  }

  auto context = base::WrapRefCounted<ZCashGetTransparentUtxosContext>(
      new ZCashGetTransparentUtxosContext());

  context->callback = std::move(callback);
  for (const auto& address : addresses.value()) {
    context->addresses.insert(address->address_string);
  }

  if (context->addresses.empty()) {
    std::move(context->callback).Run(UtxoMap());
    return;
  }

  // Copy context->addresses to allow sync calls in tests
  for (const auto& address : std::set<std::string>(context->addresses)) {
    zcash_rpc_->GetUtxoList(
        GetNetworkForZCashAccount(account_id), address,
        base::BindOnce(&ZCashWalletService::OnGetUtxos,
                       weak_ptr_factory_.GetWeakPtr(), context, address));
  }
}

void ZCashWalletService::OnCompleteTransactionTaskDoneImpl(
    mojom::AccountIdPtr account_id,
    ZCashTransaction original_zcash_transaction,
    SignAndPostTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(original_zcash_transaction.ValidateAmounts());

  if (!result.has_value()) {
    std::move(callback).Run("", std::move(original_zcash_transaction),
                            result.error());
    return;
  }

  CHECK(result.value().ValidateAmounts());

  auto tx = ZCashSerializer::SerializeRawTransaction(result.value());

  zcash_rpc_->SendTransaction(
      GetNetworkForZCashAccount(account_id), std::move(tx),
      base::BindOnce(&ZCashWalletService::OnSendTransactionResult,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback),
                     std::move(result.value())));
}

void ZCashWalletService::OnCompleteTransactionTaskV5Done(
    ZCashCompleteTransactionTaskV5* task,
    mojom::AccountIdPtr account_id,
    ZCashTransaction original_zcash_transaction,
    SignAndPostTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(complete_transaction_tasks_v5_.erase(task));
  OnCompleteTransactionTaskDoneImpl(std::move(account_id),
                                    std::move(original_zcash_transaction),
                                    std::move(callback), std::move(result));
}

void ZCashWalletService::OnCompleteTransactionTaskV6Done(
    ZCashCompleteTransactionTaskV6* task,
    mojom::AccountIdPtr account_id,
    ZCashTransaction original_zcash_transaction,
    SignAndPostTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(complete_transaction_tasks_v6_.erase(task));
  OnCompleteTransactionTaskDoneImpl(std::move(account_id),
                                    std::move(original_zcash_transaction),
                                    std::move(callback), std::move(result));
}

void ZCashWalletService::SignAndPostTransaction(
    const mojom::AccountIdPtr& account_id,
    const ZCashTransaction& zcash_transaction,
    SignAndPostTransactionCallback callback) {
  if (base::FeatureList::IsEnabled(
          features::kBraveWalletZCashRustTxBuilderFeature)) {
    auto [task_it, inserted] = complete_transaction_tasks_.insert(
        std::make_unique<ZCashCompleteTransactionTask>(
            CreateActionContext(account_id), keyring_service_.get(),
            zcash_core_client_.get(), zcash_transaction));
    CHECK(inserted);
    auto* task_ptr = task_it->get();
    task_ptr->Start(base::BindOnce(
        &ZCashWalletService::OnCompleteTransactionTaskDone,
        weak_ptr_factory_.GetWeakPtr(), task_ptr, account_id.Clone(),
        zcash_transaction, std::move(callback)));
    return;
  }

  if (zcash_transaction.is_v6()) {
    auto [task_it, inserted] = complete_transaction_tasks_v6_.insert(
        std::make_unique<ZCashCompleteTransactionTaskV6>(
            base::PassKey<ZCashWalletService>(), *this,
            CreateActionContext(account_id), keyring_service_.get(),
            zcash_transaction));
    CHECK(inserted);
    auto* task_ptr = task_it->get();

    task_ptr->Start(base::BindOnce(
        &ZCashWalletService::OnCompleteTransactionTaskV6Done,
        weak_ptr_factory_.GetWeakPtr(), task_ptr, account_id.Clone(),
        zcash_transaction, std::move(callback)));
    return;
  }

  CHECK(zcash_transaction.is_v5());
  auto [task_it, inserted] = complete_transaction_tasks_v5_.insert(
      std::make_unique<ZCashCompleteTransactionTaskV5>(
          base::PassKey<ZCashWalletService>(), *this,
          CreateActionContext(account_id), keyring_service_.get(),
          zcash_transaction));
  CHECK(inserted);
  auto* task_ptr = task_it->get();

  task_ptr->Start(base::BindOnce(
      &ZCashWalletService::OnCompleteTransactionTaskV5Done,
      weak_ptr_factory_.GetWeakPtr(), task_ptr, account_id.Clone(),
      zcash_transaction, std::move(callback)));
}

void ZCashWalletService::AddObserver(
    mojo::PendingRemote<mojom::ZCashWalletServiceObserver> observer) {
  observers_.Add(std::move(observer));
}

bool ZCashWalletService::IsOwnInternalShieldAddress(
    const mojom::AccountIdPtr& account_id,
    const std::string& addr) {
  const auto& account_infos = keyring_service_->GetAllAccountInfos();
  for (const auto& account_info : account_infos) {
    if (account_info->account_id->keyring_id != account_id->keyring_id) {
      continue;
    }
    auto zcash_account_info =
        keyring_service_->GetZCashAccountInfo(account_info->account_id);
    if (zcash_account_info->orchard_internal_address == addr) {
      return true;
    }
  }
  return false;
}

base::expected<mojom::ZCashTxType, mojom::ZCashAddressError>
ZCashWalletService::GetTransactionType(const mojom::AccountIdPtr& account_id,
                                       mojom::ZCashTokenType from_token_type,
                                       const std::string& addr) {
  // Returns the ZCash transaction type based on the sender pool
  // (from_token_type), the Ironwood feature flag, and the recipient address.
  // Covered test cases: GetTransactionType_IronwoodEnabled,
  // GetTransactionType_IronwoodDisabled, GetTransactionType_ShieldedDisabled.
  //
  // When shielded transactions and Ironwood are enabled:
  //   Shielded sender (Orchard or Ironwood):
  //     Orchard sender + same-keyring account's internal orchard address
  //                                      → kMigratingIronwood
  //     recipient orchard addr           → k{Orchard,Ironwood}ToIronwood
  //     recipient same-keyring account's next transparent receive address
  //                                      → kUnshielding{Orchard,Ironwood}
  //     recipient transparent addr       → k{Orchard,Ironwood}ToTransparent
  //   Non-shielded sender:
  //     recipient same-keyring account's internal orchard address
  //                                      → kShieldingIronwood
  //     recipient orchard addr              → kTransparentToIronwood
  //     recipient transparent addr          → kTransparentToTransparent
  //
  // Ironwood-related transactions require the Ironwood feature; otherwise
  // their sender or recipient is rejected with the corresponding type error.
  // Orchard → transparent (o→t) remains available without Ironwood.
  //
  // Shielded transactions disabled:
  //   Shielded sender (Orchard or Ironwood) → kInvalidSenderType
  //   Transparent sender + transparent addr → kTransparentToTransparent
  //   Transparent sender + orchard addr     → transparent recipient error
  if (!IsZCashAccount(account_id)) {
    return base::unexpected(mojom::ZCashAddressError::kNotZCashAccount);
  }
  bool testnet = IsZCashTestnetKeyring(account_id->keyring_id);
  const bool ironwood_enabled = IsZCashIronwoodEnabled();

  // Sending from the Ironwood pool requires the Ironwood feature.
  if (from_token_type == mojom::ZCashTokenType::kIronwood &&
      !ironwood_enabled) {
    return base::unexpected(mojom::ZCashAddressError::kInvalidSenderType);
  }

  if (IsZCashShieldedTransactionsEnabled()) {
    if (from_token_type == mojom::ZCashTokenType::kOrchard ||
        from_token_type == mojom::ZCashTokenType::kIronwood) {
      auto orchard_validation_result =
          ValidateOrchardRecipientAddress(testnet, addr);
      if (orchard_validation_result.has_value()) {
        if (!ironwood_enabled) {
          return base::unexpected(
              mojom::ZCashAddressError::kInvalidRecipientType);
        }
        if (from_token_type == mojom::ZCashTokenType::kOrchard &&
            IsOwnInternalShieldAddress(account_id, addr)) {
          return base::ok(mojom::ZCashTxType::kMigratingIronwood);
        }
        if (from_token_type == mojom::ZCashTokenType::kIronwood) {
          return base::ok(mojom::ZCashTxType::kIronwoodToIronwood);
        }
        return base::ok(mojom::ZCashTxType::kOrchardToIronwood);
      }

      const auto& account_infos = keyring_service_->GetAllAccountInfos();
      for (const auto& account_info : account_infos) {
        if (account_info->account_id->keyring_id != account_id->keyring_id) {
          continue;
        }
        auto zcash_account_info =
            keyring_service_->GetZCashAccountInfo(account_info->account_id);
        if (zcash_account_info->next_transparent_receive_address
                ->address_string == addr) {
          return base::ok(from_token_type == mojom::ZCashTokenType::kIronwood
                              ? mojom::ZCashTxType::kUnshieldingIronwood
                              : mojom::ZCashTxType::kUnshieldingOrchard);
        }
      }

      auto transparent_validation_result =
          ValidateTransparentRecipientAddress(testnet, addr);
      if (transparent_validation_result.has_value()) {
        return base::ok(from_token_type == mojom::ZCashTokenType::kIronwood
                            ? mojom::ZCashTxType::kIronwoodToTransparent
                            : mojom::ZCashTxType::kOrchardToTransparent);
      }

      return base::unexpected(orchard_validation_result.error());
    }

    if (ValidateOrchardRecipientAddress(testnet, addr).has_value()) {
      if (!ironwood_enabled) {
        return base::unexpected(
            mojom::ZCashAddressError::kInvalidRecipientType);
      }
      if (IsOwnInternalShieldAddress(account_id, addr)) {
        return base::ok(mojom::ZCashTxType::kShieldingIronwood);
      }
      return base::ok(mojom::ZCashTxType::kTransparentToIronwood);
    }
  }

  if (from_token_type == mojom::ZCashTokenType::kOrchard ||
      from_token_type == mojom::ZCashTokenType::kIronwood) {
    return base::unexpected(mojom::ZCashAddressError::kInvalidSenderType);
  }

  auto validation_result = ValidateTransparentRecipientAddress(testnet, addr);
  if (validation_result.has_value()) {
    return base::ok(mojom::ZCashTxType::kTransparentToTransparent);
  }

  return base::unexpected(validation_result.error());
}

void ZCashWalletService::GetTransactionType(
    mojom::AccountIdPtr account_id,
    mojom::ZCashTokenType from_token_type,
    const std::string& addr,
    GetTransactionTypeCallback callback) {
  auto result = GetTransactionType(account_id, from_token_type, addr);
  if (result.has_value()) {
    std::move(callback).Run(result.value(), mojom::ZCashAddressError::kNoError);
  } else {
    std::move(callback).Run(mojom::ZCashTxType::kUnknown, result.error());
  }
}

void ZCashWalletService::StartCreateTransactionTask(
    mojom::AccountIdPtr account_id,
    orchard::ZCashProposalPool source_pool,
    const std::string& address_to,
    std::variant<std::string, OrchardAddrRawPart> recipient,
    uint64_t amount,
    std::optional<OrchardMemo> memo,
    CreateTransactionCallback callback) {
  auto [task_it, inserted] =
      create_tasks_.insert(std::make_unique<ZCashCreateTransactionTask>(
          *this, CreateActionContext(account_id), source_pool, address_to,
          std::move(recipient), amount, std::move(memo)));
  CHECK(inserted);
  auto* task_ptr = task_it->get();
  task_ptr->Start(base::BindOnce(
      &ZCashWalletService::OnCreateTransactionTaskDone,
      weak_ptr_factory_.GetWeakPtr(), task_ptr, std::move(callback)));
}

void ZCashWalletService::OnCreateTransactionTaskDone(
    ZCashCreateTransactionTask* task,
    CreateTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(create_tasks_.erase(task));
  std::move(callback).Run(std::move(result));
}

void ZCashWalletService::OnCompleteTransactionTaskDone(
    ZCashCompleteTransactionTask* task,
    mojom::AccountIdPtr account_id,
    ZCashTransaction original_zcash_transaction,
    SignAndPostTransactionCallback callback,
    base::expected<ZCashSignedTransaction, std::string> result) {
  CHECK(complete_transaction_tasks_.erase(task));
  if (!result.has_value()) {
    std::move(callback).Run("", std::move(original_zcash_transaction),
                            result.error());
    return;
  }

  auto raw_tx = std::move(result->raw_tx);
  zcash_rpc_->SendTransaction(
      GetNetworkForZCashAccount(account_id), std::move(raw_tx),
      base::BindOnce(&ZCashWalletService::OnSendSignedTransactionResult,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback),
                     std::move(result->transaction), std::move(result->tx_id)));
}

void ZCashWalletService::OnSendSignedTransactionResult(
    SignAndPostTransactionCallback callback,
    ZCashTransaction zcash_transaction,
    std::string tx_id,
    base::expected<zcash::mojom::SendResponsePtr, std::string> result) {
  if (result.has_value() && result.value() && (*result)->error_code == 0) {
    std::move(callback).Run(tx_id, std::move(zcash_transaction), "");
  } else {
    std::move(callback).Run("", std::move(zcash_transaction),
                            WalletInternalErrorMessage());
  }
}

void ZCashWalletService::OnSendTransactionResult(
    SignAndPostTransactionCallback callback,
    ZCashTransaction tx,
    base::expected<zcash::mojom::SendResponsePtr, std::string> result) {
  if (result.has_value() && result.value() && (*result)->error_code == 0) {
    auto tx_id = ZCashSerializer::CalculateTxIdDigest(tx);
    auto tx_id_hex = ToHex(tx_id);
    CHECK(tx_id_hex.starts_with("0x"));
    std::move(callback).Run(tx_id_hex.substr(2), std::move(tx), "");
  } else {
    std::move(callback).Run("", std::move(tx), WalletInternalErrorMessage());
  }
}

void ZCashWalletService::OnDiscoveryDoneForBalance(
    mojom::AccountIdPtr account_id,
    GetBalanceCallback callback,
    RunDiscoveryResult discovery_result) {
  if (!discovery_result.has_value()) {
    std::move(callback).Run(nullptr, WalletInternalErrorMessage());
    return;
  }
  GetUtxos(std::move(account_id),
           base::BindOnce(&ZCashWalletService::OnUtxosResolvedForBalance,
                          weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void ZCashWalletService::OnUtxosResolvedForBalance(
    GetBalanceCallback initial_callback,
    base::expected<UtxoMap, std::string> utxos) {
  if (!utxos.has_value()) {
    std::move(initial_callback).Run(nullptr, utxos.error());
    return;
  }

  auto result = mojom::ZCashBalance::New();
  result->total_balance = 0;
  for (const auto& by_addr : utxos.value()) {
    uint64_t balance_by_addr = 0;
    for (const auto& by_utxo : by_addr.second) {
      balance_by_addr += by_utxo->value_zat;
    }
    result->total_balance += balance_by_addr;
    result->balances[by_addr.first] = balance_by_addr;
  }
  std::move(initial_callback).Run(std::move(result), std::nullopt);
}

void ZCashWalletService::OnGetUtxos(
    scoped_refptr<ZCashGetTransparentUtxosContext> context,
    const std::string& address,
    base::expected<zcash::mojom::GetAddressUtxosResponsePtr, std::string>
        result) {
  DCHECK(context->addresses.contains(address));
  DCHECK(!context->utxos.contains(address));

  if (!result.has_value()) {
    context->SetError(result.error());
    WorkOnGetUtxos(std::move(context));
    return;
  }
  if (!result.value()) {
    context->SetError(WalletParsingErrorMessage());
    WorkOnGetUtxos(std::move(context));
    return;
  }

  context->addresses.erase(address);
  context->utxos[address] = std::move(result.value()->address_utxos);

  WorkOnGetUtxos(std::move(context));
}

void ZCashWalletService::WorkOnGetUtxos(
    scoped_refptr<ZCashGetTransparentUtxosContext> context) {
  if (!context->ShouldRespond()) {
    return;
  }

  if (context->error) {
    std::move(context->callback)
        .Run(base::unexpected(std::move(*context->error)));
    return;
  }

  std::move(context->callback).Run(std::move(context->utxos));
}

void ZCashWalletService::CreateFullyTransparentTransaction(
    mojom::AccountIdPtr account_id,
    const std::string& address_to,
    uint64_t amount,
    CreateTransactionCallback callback) {
  std::string final_address = address_to;
  if (IsUnifiedAddress(address_to)) {
    auto transparent = ExtractTransparentPart(
        address_to, IsZCashTestnetKeyring(account_id->keyring_id));
    if (!transparent) {
      std::move(callback).Run(base::unexpected(l10n_util::GetStringUTF8(
          IDS_BRAVE_WALLET_ZCASH_UNIFIED_ADDRESS_ERROR)));
      return;
    }
    final_address = transparent.value();
  }

  if (base::FeatureList::IsEnabled(
          features::kBraveWalletZCashRustInputSelectionFeature)) {
    StartCreateTransactionTask(std::move(account_id),
                               orchard::ZCashProposalPool::kTransparent,
                               final_address, final_address, amount,
                               std::nullopt, std::move(callback));
    return;
  }

  auto [task_it, inserted] = create_transaction_tasks_.insert(
      std::make_unique<ZCashCreateTransparentTransactionTask>(
          base::PassKey<ZCashWalletService>(), *this,
          CreateActionContext(account_id), final_address, amount));
  CHECK(inserted);
  auto* task_ptr = task_it->get();

  task_ptr->Start(base::BindOnce(
      &ZCashWalletService::OnCreateTransparentTransactionTaskDone,
      weak_ptr_factory_.GetWeakPtr(), task_ptr, std::move(callback)));
}

void ZCashWalletService::ShieldAllFunds(mojom::AccountIdPtr account_id,
                                        ShieldAllFundsCallback callback) {
  if (IsZCashShieldedTransactionsEnabled()) {
    CreateShieldAllTransaction(
        account_id.Clone(),
        base::BindOnce(&ZCashWalletService::CreateShieldAllTransactionTaskDone,
                       weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
                       std::move(callback)));
  } else {
    std::move(callback).Run(
        std::nullopt,
        l10n_util::GetStringUTF8(IDS_WALLET_METHOD_NOT_SUPPORTED_ERROR));
  }
}

void ZCashWalletService::ResetSyncState(mojom::AccountIdPtr account_id,
                                        uint32_t account_birthday_block,
                                        ResetSyncStateCallback callback) {
  if (IsZCashShieldedTransactionsEnabled()) {
    if (shield_sync_services_.contains(account_id)) {
      std::move(callback).Run("Sync in progress");
      return;
    }
    if (account_birthday_block != 0) {
      GetTreeStateForAccountBirthday(
          account_id.Clone(), account_birthday_block,
          base::BindOnce(
              &ZCashWalletService::OnGetAccountBirthdayForResetSyncState,
              weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
              std::move(callback)));
      return;
    }

    sync_state()
        .AsyncCall(&OrchardSyncState::ResetAccountSyncState)
        .WithArgs(account_id.Clone(), std::nullopt)
        .Then(base::BindOnce(&ZCashWalletService::OnResetSyncState,
                             weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
                             mojom::ZCashAccountShieldBirthdayPtr(),
                             std::move(callback)));
  } else {
    std::move(callback).Run(
        l10n_util::GetStringUTF8(IDS_WALLET_METHOD_NOT_SUPPORTED_ERROR));
  }
}

void ZCashWalletService::ResetSyncStateToIronwoodActivation(
    mojom::AccountIdPtr account_id,
    ResetSyncStateToIronwoodActivationCallback callback) {
  if (!pending_sync_callback_.is_null()) {
    std::move(callback).Run("Sync in progress");
    return;
  }
  ResetSyncStateToIronwoodActivationInternal(account_id.Clone(),
                                             /*persist_flag_on_success=*/true,
                                             std::move(callback));
}

void ZCashWalletService::ResetSyncStateToIronwoodActivationInternal(
    mojom::AccountIdPtr account_id,
    bool persist_flag_on_success,
    ResetSyncStateToIronwoodActivationCallback callback) {
  if (!IsZCashShieldedTransactionsEnabled()) {
    std::move(callback).Run(
        l10n_util::GetStringUTF8(IDS_WALLET_METHOD_NOT_SUPPORTED_ERROR));
    return;
  }

  if (shield_sync_services_.contains(account_id)) {
    std::move(callback).Run("Sync in progress");
    return;
  }

  sync_state()
      .AsyncCall(&OrchardSyncState::GetAccountMeta)
      .WithArgs(account_id.Clone())
      .Then(base::BindOnce(
          &ZCashWalletService::
              OnGetAccountMetaForResetSyncStateToIronwoodActivation,
          ironwood_rewind_weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
          persist_flag_on_success, std::move(callback)));
}

void ZCashWalletService::StartAutoSyncManagerForAccount(
    mojom::AccountIdPtr account_id) {
  if (auto_sync_managers_.contains(account_id)) {
    return;
  }

  auto async_manager = std::make_unique<ZCashAutoSyncManager>(
      *this, CreateActionContext(account_id));
  async_manager->Start();
  auto_sync_managers_[account_id.Clone()] = std::move(async_manager);
}

void ZCashWalletService::MaybeInitAutoSyncManagers() {
  if (!IsZCashShieldedTransactionsEnabled()) {
    return;
  }
  if (keyring_service_->IsLockedSync()) {
    return;
  }
  const auto& accounts = keyring_service_->GetAllAccountInfos();
  for (const auto& account : accounts) {
    if (account->account_id->coin != mojom::CoinType::ZEC) {
      continue;
    }

    if (!IsZCashAccount(account->account_id)) {
      continue;
    }

    auto account_info =
        keyring_service_->GetZCashAccountInfo(account->account_id);
    if (!account_info || !account_info->account_shield_birthday) {
      continue;
    }

    StartAutoSyncManagerForAccount(account->account_id.Clone());
  }
}

void ZCashWalletService::CreateShieldAllTransaction(
    mojom::AccountIdPtr account_id,
    CreateTransactionCallback callback) {
  CHECK(IsZCashShieldedTransactionsEnabled());
  if (!IsZCashIronwoodEnabled()) {
    std::move(callback).Run(base::unexpected(
        l10n_util::GetStringUTF8(IDS_WALLET_METHOD_NOT_SUPPORTED_ERROR)));
    return;
  }

  auto zcash_account_info = keyring_service_->GetZCashAccountInfo(account_id);
  if (!zcash_account_info || !zcash_account_info->orchard_internal_address) {
    std::move(callback).Run(base::unexpected(WalletInternalErrorMessage()));
    return;
  }

  CreateTransparentToIronwoodTransaction(
      std::move(account_id), *zcash_account_info->orchard_internal_address,
      kZCashFullAmount, std::nullopt, std::move(callback));
}

void ZCashWalletService::CreateOrchardToTransparentTransaction(
    mojom::AccountIdPtr account_id,
    const std::string& address_to,
    uint64_t amount,
    CreateTransactionCallback callback) {
  CHECK(IsZCashShieldedTransactionsEnabled());

  // Validate the transparent address
  bool testnet = IsZCashTestnetKeyring(account_id->keyring_id);
  auto validation_result =
      ValidateTransparentRecipientAddress(testnet, address_to);
  if (!validation_result.has_value()) {
    std::move(callback).Run(base::unexpected(WalletInternalErrorMessage()));
    return;
  }

  if (base::FeatureList::IsEnabled(
          features::kBraveWalletZCashRustInputSelectionFeature)) {
    StartCreateTransactionTask(
        std::move(account_id), orchard::ZCashProposalPool::kOrchard, address_to,
        address_to, amount, std::nullopt, std::move(callback));
    return;
  }

  auto [task_it, inserted] =
      create_orchard_to_transparent_transaction_tasks_.insert(
          std::make_unique<ZCashCreateOrchardToTransparentTransactionTask>(
              base::PassKey<ZCashWalletService>(), *this,
              CreateActionContext(account_id), address_to, amount));
  CHECK(inserted);
  auto* task_ptr = task_it->get();

  task_ptr->Start(base::BindOnce(
      &ZCashWalletService::OnCreateOrchardToTransparentTransactionTaskDone,
      weak_ptr_factory_.GetWeakPtr(), task_ptr, std::move(callback)));
}

void ZCashWalletService::OnCreateOrchardToTransparentTransactionTaskDone(
    ZCashCreateOrchardToTransparentTransactionTask* task,
    CreateTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(create_orchard_to_transparent_transaction_tasks_.erase(task));

  std::move(callback).Run(result);
}

void ZCashWalletService::CreateTransparentToIronwoodTransaction(
    mojom::AccountIdPtr account_id,
    const std::string& address_to,
    uint64_t amount,
    std::optional<OrchardMemo> memo,
    CreateTransactionCallback callback) {
  CHECK(IsZCashShieldedTransactionsEnabled());
  if (!IsZCashIronwoodEnabled()) {
    std::move(callback).Run(base::unexpected(
        l10n_util::GetStringUTF8(IDS_WALLET_METHOD_NOT_SUPPORTED_ERROR)));
    return;
  }
  auto receiver_addr = GetOrchardRawBytes(
      address_to, IsZCashTestnetKeyring(account_id->keyring_id));
  if (!receiver_addr) {
    std::move(callback).Run(base::unexpected(WalletInternalErrorMessage()));
    return;
  }

  if (base::FeatureList::IsEnabled(
          features::kBraveWalletZCashRustInputSelectionFeature)) {
    StartCreateTransactionTask(std::move(account_id),
                               orchard::ZCashProposalPool::kTransparent,
                               address_to, *receiver_addr, amount,
                               std::move(memo), std::move(callback));
    return;
  }

  auto [task_it, inserted] =
      create_transparent_to_ironwood_transaction_tasks_.insert(
          std::make_unique<ZCashCreateTransparentToIronwoodTransactionTask>(
              base::PassKey<ZCashWalletService>(), *this,
              CreateActionContext(account_id), *receiver_addr, std::move(memo),
              amount));
  CHECK(inserted);
  auto* task_ptr = task_it->get();
  task_ptr->Start(base::BindOnce(
      &ZCashWalletService::OnCreateTransparentToIronwoodTransactionTaskDone,
      weak_ptr_factory_.GetWeakPtr(), task_ptr, std::move(callback)));
}

void ZCashWalletService::OnCreateTransparentToIronwoodTransactionTaskDone(
    ZCashCreateTransparentToIronwoodTransactionTask* task,
    CreateTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(create_transparent_to_ironwood_transaction_tasks_.erase(task));
  std::move(callback).Run(result);
}

void ZCashWalletService::CreateIronwoodToIronwoodTransaction(
    mojom::AccountIdPtr account_id,
    const std::string& address_to,
    uint64_t amount,
    std::optional<OrchardMemo> memo,
    CreateTransactionCallback callback) {
  CHECK(IsZCashShieldedTransactionsEnabled());
  if (!IsZCashIronwoodEnabled()) {
    std::move(callback).Run(base::unexpected(
        l10n_util::GetStringUTF8(IDS_WALLET_METHOD_NOT_SUPPORTED_ERROR)));
    return;
  }
  auto receiver_addr = GetOrchardRawBytes(
      address_to, IsZCashTestnetKeyring(account_id->keyring_id));
  if (!receiver_addr) {
    std::move(callback).Run(base::unexpected(WalletInternalErrorMessage()));
    return;
  }

  if (base::FeatureList::IsEnabled(
          features::kBraveWalletZCashRustInputSelectionFeature)) {
    StartCreateTransactionTask(std::move(account_id),
                               orchard::ZCashProposalPool::kIronwood,
                               address_to, *receiver_addr, amount,
                               std::move(memo), std::move(callback));
    return;
  }

  auto [task_it, inserted] =
      create_ironwood_to_ironwood_transaction_tasks_.insert(
          std::make_unique<ZCashCreateIronwoodToIronwoodTransactionTask>(
              base::PassKey<ZCashWalletService>(), *this,
              CreateActionContext(account_id), *receiver_addr, std::move(memo),
              amount));
  CHECK(inserted);
  auto* task_ptr = task_it->get();
  task_ptr->Start(base::BindOnce(
      &ZCashWalletService::OnCreateIronwoodToIronwoodTransactionTaskDone,
      weak_ptr_factory_.GetWeakPtr(), task_ptr, std::move(callback)));
}

void ZCashWalletService::OnCreateIronwoodToIronwoodTransactionTaskDone(
    ZCashCreateIronwoodToIronwoodTransactionTask* task,
    CreateTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(create_ironwood_to_ironwood_transaction_tasks_.erase(task));
  std::move(callback).Run(result);
}

void ZCashWalletService::CreateOrchardToIronwoodTransaction(
    mojom::AccountIdPtr account_id,
    const std::string& address_to,
    uint64_t amount,
    std::optional<OrchardMemo> memo,
    CreateTransactionCallback callback) {
  CHECK(IsZCashShieldedTransactionsEnabled());
  if (!IsZCashIronwoodEnabled()) {
    std::move(callback).Run(base::unexpected(
        l10n_util::GetStringUTF8(IDS_WALLET_METHOD_NOT_SUPPORTED_ERROR)));
    return;
  }
  auto receiver_addr = GetOrchardRawBytes(
      address_to, IsZCashTestnetKeyring(account_id->keyring_id));
  if (!receiver_addr) {
    std::move(callback).Run(base::unexpected(WalletInternalErrorMessage()));
    return;
  }

  if (base::FeatureList::IsEnabled(
          features::kBraveWalletZCashRustInputSelectionFeature)) {
    StartCreateTransactionTask(
        std::move(account_id), orchard::ZCashProposalPool::kOrchard, address_to,
        *receiver_addr, amount, std::move(memo), std::move(callback));
    return;
  }

  auto [task_it, inserted] =
      create_orchard_to_ironwood_transaction_tasks_.insert(
          std::make_unique<ZCashCreateOrchardToIronwoodTransactionTask>(
              base::PassKey<ZCashWalletService>(), *this,
              CreateActionContext(account_id), *receiver_addr, std::move(memo),
              amount));
  CHECK(inserted);
  auto* task_ptr = task_it->get();
  task_ptr->Start(base::BindOnce(
      &ZCashWalletService::OnCreateOrchardToIronwoodTransactionTaskDone,
      weak_ptr_factory_.GetWeakPtr(), task_ptr, std::move(callback)));
}

void ZCashWalletService::OnCreateOrchardToIronwoodTransactionTaskDone(
    ZCashCreateOrchardToIronwoodTransactionTask* task,
    CreateTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(create_orchard_to_ironwood_transaction_tasks_.erase(task));
  std::move(callback).Run(result);
}

void ZCashWalletService::CreateIronwoodToTransparentTransaction(
    mojom::AccountIdPtr account_id,
    const std::string& address_to,
    uint64_t amount,
    CreateTransactionCallback callback) {
  CHECK(IsZCashShieldedTransactionsEnabled());
  if (!IsZCashIronwoodEnabled()) {
    std::move(callback).Run(base::unexpected(
        l10n_util::GetStringUTF8(IDS_WALLET_METHOD_NOT_SUPPORTED_ERROR)));
    return;
  }

  bool testnet = IsZCashTestnetKeyring(account_id->keyring_id);
  auto validation_result =
      ValidateTransparentRecipientAddress(testnet, address_to);
  if (!validation_result.has_value()) {
    std::move(callback).Run(base::unexpected(WalletInternalErrorMessage()));
    return;
  }

  if (base::FeatureList::IsEnabled(
          features::kBraveWalletZCashRustInputSelectionFeature)) {
    StartCreateTransactionTask(
        std::move(account_id), orchard::ZCashProposalPool::kIronwood,
        address_to, address_to, amount, std::nullopt, std::move(callback));
    return;
  }

  auto [task_it, inserted] =
      create_ironwood_to_transparent_transaction_tasks_.insert(
          std::make_unique<ZCashCreateIronwoodToTransparentTransactionTask>(
              base::PassKey<ZCashWalletService>(), *this,
              CreateActionContext(account_id), address_to, amount));
  CHECK(inserted);
  auto* task_ptr = task_it->get();
  task_ptr->Start(base::BindOnce(
      &ZCashWalletService::OnCreateIronwoodToTransparentTransactionTaskDone,
      weak_ptr_factory_.GetWeakPtr(), task_ptr, std::move(callback)));
}

void ZCashWalletService::OnCreateIronwoodToTransparentTransactionTaskDone(
    ZCashCreateIronwoodToTransparentTransactionTask* task,
    CreateTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(create_ironwood_to_transparent_transaction_tasks_.erase(task));
  std::move(callback).Run(result);
}

void ZCashWalletService::CreateShieldAllTransactionTaskDone(
    mojom::AccountIdPtr account_id,
    ShieldAllFundsCallback callback,
    base::expected<ZCashTransaction, std::string> transaction) {
  if (!transaction.has_value()) {
    std::move(callback).Run(std::nullopt, transaction.error());
    return;
  }
  SignAndPostTransaction(
      account_id.Clone(), std::move(transaction.value()),
      base::BindOnce(&ZCashWalletService::OnPostShieldTransactionDone,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void ZCashWalletService::OnPostShieldTransactionDone(
    ShieldAllFundsCallback callback,
    std::string tx_id,
    ZCashTransaction transaction,
    std::string error) {
  if (!tx_id.empty()) {
    std::move(callback).Run(tx_id, std::nullopt);
  } else {
    std::move(callback).Run(std::nullopt, error);
  }
}

void ZCashWalletService::GetLatestBlockForAccountBirthday(
    mojom::AccountIdPtr account_id,
    AccountBirthdayCallback callback) {
  CHECK(account_id);
  zcash_rpc_->GetLatestBlock(
      GetNetworkForZCashKeyring(account_id->keyring_id),
      base::BindOnce(&ZCashWalletService::OnGetLatestBlockForAccountBirthday,
                     weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
                     std::move(callback)));
}

void ZCashWalletService::OnGetLatestBlockForAccountBirthday(
    mojom::AccountIdPtr account_id,
    AccountBirthdayCallback callback,
    base::expected<zcash::mojom::BlockIDPtr, std::string> result) {
  CHECK(account_id);
  if (!result.has_value() || !result.value()) {
    std::move(callback).Run(nullptr, "Failed to retrieve latest block");
    return;
  }

  GetTreeStateForAccountBirthday(std::move(account_id), (*result)->height,
                                 std::move(callback));
}

void ZCashWalletService::GetTreeStateForAccountBirthday(
    mojom::AccountIdPtr account_id,
    uint32_t block_id,
    AccountBirthdayCallback callback) {
  // Get block info for the block that is back from latest block for
  // kChainReorgBlockDelta to ensure account birthday won't be affected by chain
  // reorg.
  if (block_id < kChainReorgBlockDelta) {
    std::move(callback).Run(nullptr, "Failed to retrieve latest block");
    return;
  }

  auto block_id_param = zcash::mojom::BlockID::New(
      block_id - kChainReorgBlockDelta, std::vector<uint8_t>());

  zcash_rpc_->GetTreeState(
      GetNetworkForZCashKeyring(account_id->keyring_id),
      std::move(block_id_param),
      base::BindOnce(&ZCashWalletService::OnGetTreeStateForAccountBirthday,
                     weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
                     std::move(callback)));
}

void ZCashWalletService::OnGetTreeStateForAccountBirthday(
    mojom::AccountIdPtr account_id,
    AccountBirthdayCallback callback,
    base::expected<zcash::mojom::TreeStatePtr, std::string> result) {
  if (!result.has_value() || !result.value()) {
    std::move(callback).Run(nullptr, "Failed to retrieve tree state");
    return;
  }

  std::move(callback).Run(mojom::ZCashAccountShieldBirthday::New(
                              (*result)->height, (*result)->hash),
                          std::nullopt);
}

void ZCashWalletService::OnMakeAccountShieldedAccountBirthday(
    mojom::AccountIdPtr account_id,
    MakeAccountShieldedCallback callback,
    mojom::ZCashAccountShieldBirthdayPtr account_birthday,
    const std::optional<std::string>& error_message) {
  if (error_message) {
    std::move(callback).Run(error_message);
    return;
  }
  CHECK(account_birthday);

  keyring_service_->SetZCashAccountBirthday(account_id,
                                            std::move(account_birthday));

  MaybeInitAutoSyncManagers();
  std::move(callback).Run(std::nullopt);
}

void ZCashWalletService::OnGetAccountBirthdayForResetSyncState(
    mojom::AccountIdPtr account_id,
    ResetSyncStateCallback callback,
    mojom::ZCashAccountShieldBirthdayPtr account_birthday,
    const std::optional<std::string>& error_message) {
  if (error_message) {
    std::move(callback).Run(error_message);
    return;
  }
  CHECK(account_birthday);

  sync_state()
      .AsyncCall(&OrchardSyncState::ResetAccountSyncState)
      .WithArgs(account_id.Clone(), account_birthday->value)
      .Then(base::BindOnce(&ZCashWalletService::OnResetSyncState,
                           weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
                           std::move(account_birthday), std::move(callback)));
}

mojom::ZCashAccountShieldBirthdayPtr
ZCashWalletService::GetAccountShieldBirthday(
    const mojom::AccountIdPtr& account_id) {
  auto account_info = keyring_service_->GetZCashAccountInfo(account_id);
  if (!account_info || !account_info->account_shield_birthday) {
    return nullptr;
  }
  return account_info->account_shield_birthday.Clone();
}

void ZCashWalletService::OnSyncStart(const mojom::AccountIdPtr& account_id) {
  for (const auto& observer : observers_) {
    observer->OnSyncStart(account_id.Clone());
  }
}

void ZCashWalletService::OnSyncStop(const mojom::AccountIdPtr& account_id) {
  for (const auto& observer : observers_) {
    observer->OnSyncStop(account_id.Clone());
  }
}

void ZCashWalletService::OnSyncError(const mojom::AccountIdPtr& account_id,
                                     const std::string& error) {
  for (const auto& observer : observers_) {
    observer->OnSyncError(account_id.Clone(), error);
  }
}

void ZCashWalletService::OnSyncStatusUpdate(
    const mojom::AccountIdPtr& account_id,
    const mojom::ZCashShieldSyncStatusPtr& status) {
  for (const auto& observer : observers_) {
    observer->OnSyncStatusUpdate(account_id.Clone(), status.Clone());
  }
}

void ZCashWalletService::OnResetSyncState(
    mojom::AccountIdPtr account_id,
    mojom::ZCashAccountShieldBirthdayPtr account_birthday,
    ResetSyncStateCallback callback,
    base::expected<OrchardStorage::Result, OrchardStorage::Error> result) {
  if (result.has_value()) {
    if (result.value() != OrchardStorage::Result::kSuccess) {
      std::move(callback).Run("Account data wasn't deleted");
      return;
    }

    if (account_birthday) {
      if (!keyring_service_->SetZCashAccountBirthday(
              account_id, std::move(account_birthday))) {
        std::move(callback).Run("Failed to persist account birthday");
        return;
      }
      MaybeInitAutoSyncManagers();
    }

    std::move(callback).Run(std::nullopt);
    return;
  }

  std::move(callback).Run(result.error().message);
}

void ZCashWalletService::OnGetAccountMetaForResetSyncStateToIronwoodActivation(
    mojom::AccountIdPtr account_id,
    bool persist_flag_on_success,
    ResetSyncStateToIronwoodActivationCallback callback,
    base::expected<std::optional<OrchardStorage::AccountMeta>,
                   OrchardStorage::Error> result) {
  if (!result.has_value()) {
    std::move(callback).Run(result.error().message);
    return;
  }

  const auto chain_id = GetNetworkForZCashKeyring(account_id->keyring_id);
  const uint32_t ironwood_activation_height =
      GetIronwoodActivationHeight(chain_id);
  if (!result.value() || !result.value()->latest_scanned_block_id) {
    if (persist_flag_on_success) {
      keyring_service_->SetZCashIronwoodSyncStateReset(account_id, true);
    }
    std::move(callback).Run(std::nullopt);
    return;
  }

  if (result.value()->latest_scanned_block_id.value() <
      ironwood_activation_height) {
    if (persist_flag_on_success) {
      keyring_service_->SetZCashIronwoodSyncStateReset(account_id, true);
    }
    std::move(callback).Run(std::nullopt);
    return;
  }

  CHECK_GT(ironwood_activation_height, 0u);
  const uint32_t rewind_height = ironwood_activation_height - 1;
  auto block_id =
      zcash::mojom::BlockID::New(rewind_height, std::vector<uint8_t>());
  zcash_rpc_->GetTreeState(
      chain_id, std::move(block_id),
      base::BindOnce(&ZCashWalletService::
                         OnGetTreeStateForResetSyncStateToIronwoodActivation,
                     ironwood_rewind_weak_ptr_factory_.GetWeakPtr(),
                     account_id.Clone(), rewind_height, persist_flag_on_success,
                     std::move(callback)));
}

void ZCashWalletService::OnGetTreeStateForResetSyncStateToIronwoodActivation(
    mojom::AccountIdPtr account_id,
    uint32_t rewind_height,
    bool persist_flag_on_success,
    ResetSyncStateToIronwoodActivationCallback callback,
    base::expected<zcash::mojom::TreeStatePtr, std::string> result) {
  if (!result.has_value() || !result.value() ||
      result.value()->height != rewind_height) {
    std::move(callback).Run("Failed to retrieve tree state");
    return;
  }

  auto reverted_hash = RevertHex(result.value()->hash);
  if (!reverted_hash) {
    std::move(callback).Run("Wrong block hash format");
    return;
  }

  auto on_rewind = base::BindOnce(
      &ZCashWalletService::OnRewindForResetSyncStateToIronwoodActivation,
      ironwood_rewind_weak_ptr_factory_.GetWeakPtr(), account_id.Clone(),
      persist_flag_on_success, std::move(callback));
  if (core_tree_runner_) {
    core_tree_runner_->Rewind(account_id.Clone(), rewind_height, *reverted_hash,
                              std::move(on_rewind));
    return;
  }
  sync_state()
      .AsyncCall(&OrchardSyncState::Rewind)
      .WithArgs(account_id.Clone(), rewind_height, *reverted_hash)
      .Then(std::move(on_rewind));
}

void ZCashWalletService::OnRewindForResetSyncStateToIronwoodActivation(
    mojom::AccountIdPtr account_id,
    bool persist_flag_on_success,
    ResetSyncStateToIronwoodActivationCallback callback,
    base::expected<OrchardStorage::Result, OrchardStorage::Error> result) {
  if (!result.has_value()) {
    std::move(callback).Run(result.error().message);
    return;
  }

  if (result.value() != OrchardStorage::Result::kSuccess) {
    std::move(callback).Run("Failed to rewind sync state");
    return;
  }

  if (persist_flag_on_success) {
    keyring_service_->SetZCashIronwoodSyncStateReset(account_id, true);
  }
  std::move(callback).Run(std::nullopt);
}

void ZCashWalletService::OnGetChainTipStatusResult(
    ZCashGetZCashChainTipStatusTask* task,
    GetChainTipStatusCallback callback,
    base::expected<mojom::ZCashChainTipStatusPtr, std::string> result) {
  CHECK(get_zcash_chain_tip_status_tasks_.erase(task));

  if (result.has_value()) {
    std::move(callback).Run(std::move(result.value()), std::nullopt);
  } else {
    std::move(callback).Run(nullptr, result.error());
  }
}

void ZCashWalletService::OnSyncFinished(const mojom::AccountIdPtr& account_id) {
  shield_sync_services_.erase(account_id);
}

OrchardSyncState::SequenceBound& ZCashWalletService::sync_state() {
  CHECK(sync_state_);
  return sync_state_;
}

void ZCashWalletService::GetTransactionStatus(
    const mojom::AccountIdPtr& account_id,
    std::unique_ptr<ZCashTxMeta> tx_meta,
    GetTransactionStatusCallback callback) {
  auto [task_it, inserted] = resolve_transaction_status_tasks_.insert(
      std::make_unique<ZCashResolveTransactionStatusTask>(
          base::PassKey<ZCashWalletService>(), CreateActionContext(account_id),
          *this, std::move(tx_meta)));
  CHECK(inserted);
  auto* task_ptr = task_it->get();

  task_ptr->Start(base::BindOnce(
      &ZCashWalletService::OnTransactionResolvedForStatus,
      weak_ptr_factory_.GetWeakPtr(), task_ptr, std::move(callback)));
}

void ZCashWalletService::OnTransactionResolvedForStatus(
    ZCashResolveTransactionStatusTask* task,
    GetTransactionStatusCallback callback,
    base::expected<ResolveTransactionStatusResult, std::string> result) {
  CHECK(resolve_transaction_status_tasks_.erase(task));

  std::move(callback).Run(std::move(result));
}

void ZCashWalletService::OnCreateTransparentTransactionTaskDone(
    ZCashCreateTransparentTransactionTask* task,
    CreateTransactionCallback callback,
    base::expected<ZCashTransaction, std::string> result) {
  CHECK(create_transaction_tasks_.erase(task));

  std::move(callback).Run(std::move(result));
}

ZCashRpc& ZCashWalletService::zcash_rpc() {
  return *zcash_rpc_;
}

KeyringService& ZCashWalletService::keyring_service() {
  return *keyring_service_;
}

void ZCashWalletService::Unlocked() {
  auto accounts = keyring_service_->GetAllAccountsSync();
  for (const auto& account : accounts->accounts) {
    if (IsZCashKeyring(account->account_id->keyring_id)) {
      RunDiscovery(account->account_id.Clone(), base::DoNothing());
    }
  }

  MaybeInitAutoSyncManagers();
}

void ZCashWalletService::Locked() {
  if (!pending_sync_callback_.is_null()) {
    std::move(pending_sync_callback_).Run("Wallet locked");
  }
  ironwood_rewind_weak_ptr_factory_.InvalidateWeakPtrs();
  auto_sync_managers_.clear();
  shield_sync_services_.clear();
}

void ZCashWalletService::Reset() {
  weak_ptr_factory_.InvalidateWeakPtrs();
  ironwood_rewind_weak_ptr_factory_.InvalidateWeakPtrs();
  pending_sync_callback_.Reset();
  shield_sync_services_.clear();
  sync_state().AsyncCall(&OrchardSyncState::ResetDatabase);
}

void ZCashWalletService::ShutdownSyncStateForTesting() {
  // Tear down async work before resetting sync_state. Auto-sync managers start
  // chain tip tasks that post back to the current sequence; if those run while
  // sync_state is being reset, AsyncCall DCHECKs because storage is null.
  auto_sync_managers_.clear();
  get_zcash_chain_tip_status_tasks_.clear();
  pending_sync_callback_.Reset();
  shield_sync_services_.clear();
  ironwood_rewind_weak_ptr_factory_.InvalidateWeakPtrs();
  weak_ptr_factory_.InvalidateWeakPtrs();
  sync_state().SynchronouslyResetForTest();
}

ZCashActionContext ZCashWalletService::CreateActionContext(
    const mojom::AccountIdPtr& account_id) {
  std::optional<OrchardAddrRawPart> internal_addr;
  if (IsZCashShieldedTransactionsEnabled()) {
    internal_addr = keyring_service_->GetOrchardRawBytes(
        account_id, mojom::ZCashKeyId::New(account_id->account_index, 1, 0));
  }
  ZCashActionContext context(*zcash_rpc_, internal_addr, sync_state(),
                             account_id.Clone());
  context.core_tree_runner = core_tree_runner_.get();
  return context;
}

base::PassKey<ZCashWalletService>
ZCashWalletService::CreatePassKeyForTesting() {
  CHECK_IS_TEST();
  return base::PassKey<ZCashWalletService>();
}

}  // namespace brave_wallet
