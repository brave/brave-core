/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_ZCASH_WALLET_SERVICE_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_ZCASH_WALLET_SERVICE_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "base/functional/callback_forward.h"
#include "base/memory/scoped_refptr.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/keyring_service_observer_base.h"
#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proposal.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_action_context.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_complete_transaction_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_complete_transaction_task_v5.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_complete_transaction_task_v6.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_rpc.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_shield_sync_service.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_transaction.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "brave/components/services/brave_wallet/public/mojom/zcash_decoder.mojom.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_set.h"

namespace brave_wallet {

class ZCashCoreClient;
class ZCashCoreLauncher;
class ZCashCoreTreeRunner;

class OrchardSyncState;
class ZCashAutoSyncManager;
class ZCashCreateIronwoodToIronwoodTransactionTask;
class ZCashCreateIronwoodToTransparentTransactionTask;
class ZCashCreateOrchardToIronwoodTransactionTask;
class ZCashCreateOrchardToTransparentTransactionTask;
class ZCashCreateTransparentToIronwoodTransactionTask;
class ZCashCreateTransparentTransactionTask;
class ZCashGetTransparentUtxosContext;
class ZCashGetZCashChainTipStatusTask;
class ZCashResolveBalanceTask;
class ZCashResolveTransactionStatusTask;
class ZCashTxMeta;

class ZCashCreateTransactionTask;

class ZCashWalletService : public mojom::ZCashWalletService,
                           public ZCashShieldSyncService::Observer,
                           KeyringServiceObserverBase {
 public:
  enum class ResolveTransactionStatusResult {
    kCompleted,
    kExpired,
    kInProgress,
  };

  using UtxoMap =
      std::map<std::string, std::vector<zcash::mojom::ZCashUtxoPtr>>;
  using RunDiscoveryResult =
      base::expected<std::vector<mojom::ZCashAddressPtr>, std::string>;
  using GetUtxosCallback =
      base::OnceCallback<void(base::expected<UtxoMap, std::string>)>;
  using CreateTransactionCallback =
      base::OnceCallback<void(base::expected<ZCashTransaction, std::string>)>;
  using GetTransactionStatusCallback = base::OnceCallback<void(
      base::expected<ResolveTransactionStatusResult, std::string>)>;
  using SignAndPostTransactionCallback =
      base::OnceCallback<void(std::string, ZCashTransaction, std::string)>;
  using RunDiscoveryCallback = base::OnceCallback<void(RunDiscoveryResult)>;
  using DiscoverNextUnusedAddressCallback = base::OnceCallback<void(
      base::expected<mojom::ZCashAddressPtr, std::string>)>;

  ZCashWalletService(KeyringService& keyring_service,
                     std::unique_ptr<ZCashRpc> zcash_rpc);
  ~ZCashWalletService() override;

  // Bind `sync_state` with `sequence` into `sync_state_`. Must be called after
  // service is constructed.
  virtual void SetupSyncState(scoped_refptr<base::SequencedTaskRunner> sequence,
                              std::unique_ptr<OrchardSyncState> sync_state);

  // Enables the wasm ZCash core (kBraveWalletZCashWasmCoreFeature).
  void SetupZCashCore(std::unique_ptr<ZCashCoreLauncher> launcher);
  // Null unless SetupZCashCore() was called.
  ZCashCoreClient* zcash_core_client() { return zcash_core_client_.get(); }
  // Keeps shard tree operations in this process while the rest goes through
  // the core. Tests only, for cores that do not implement the tree.
  void DisableCoreTreeOperationsForTesting();
  // Keeps deriving Orchard keys in this process. Tests only, for those that
  // use keys right after unlocking.
  void DisableCoreKeysForTesting();
  ZCashCoreTreeRunner* core_tree_runner_for_testing() {
    return core_tree_runner_.get();
  }
  OrchardSyncState::SequenceBound& sync_state_for_testing() {
    return sync_state_;
  }

  void Bind(mojo::PendingReceiver<mojom::ZCashWalletService> receiver);

  // Returns transparent balance for the account
  void GetBalance(mojom::AccountIdPtr account_id, GetBalanceCallback) override;

  void GetZCashAccountInfo(mojom::AccountIdPtr account_id,
                           GetZCashAccountInfoCallback callback) override;

  void MakeAccountShielded(mojom::AccountIdPtr account_id,
                           uint32_t account_birthday_block,
                           MakeAccountShieldedCallback callback) override;

  // Starts Orchard pool syncing for the provided account.
  void StartShieldSync(mojom::AccountIdPtr account_id,
                       uint32_t to,
                       StartShieldSyncCallback callback) override;
  void StopShieldSync(mojom::AccountIdPtr account_id,
                      StopShieldSyncCallback callback) override;
  void IsSyncInProgress(mojom::AccountIdPtr account_id,
                        IsSyncInProgressCallback callback) override;

  void GetChainTipStatus(mojom::AccountIdPtr account_id,
                         GetChainTipStatusCallback callback) override;

  /**
   * Used for internal transfers between own accounts
   */
  void GetReceiverAddress(mojom::AccountIdPtr account_id,
                          GetReceiverAddressCallback callback) override;

  // TODO(cypt4): Make this a part of zcash
  // transaction
  // Sends all account funds from transparent pool to orchard pool.
  void ShieldAllFunds(mojom::AccountIdPtr account_id,
                      ShieldAllFundsCallback callback) override;

  void ResetSyncState(mojom::AccountIdPtr account_id,
                      uint32_t account_birthday_block,
                      ResetSyncStateCallback callback) override;

  void ResetSyncStateToIronwoodActivation(
      mojom::AccountIdPtr account_id,
      ResetSyncStateToIronwoodActivationCallback callback) override;

  void RunDiscovery(mojom::AccountIdPtr account_id,
                    RunDiscoveryCallback callback);

  virtual void DiscoverNextUnusedAddress(
      const mojom::AccountIdPtr& account_id,
      bool change,
      DiscoverNextUnusedAddressCallback callback);

  base::expected<mojom::ZCashTxType, mojom::ZCashAddressError>
  GetTransactionType(const mojom::AccountIdPtr& account_id,
                     mojom::ZCashTokenType from_token_type,
                     const std::string& addr);

  void GetTransactionType(mojom::AccountIdPtr account_id,
                          mojom::ZCashTokenType from_token_type,
                          const std::string& addr,
                          GetTransactionTypeCallback callback) override;

  void AddObserver(
      mojo::PendingRemote<mojom::ZCashWalletServiceObserver> observer) override;

  virtual void GetUtxos(const mojom::AccountIdPtr& account_id,
                        GetUtxosCallback);

  virtual void CreateFullyTransparentTransaction(
      mojom::AccountIdPtr account_id,
      const std::string& address_to,
      uint64_t amount,
      CreateTransactionCallback callback);

  virtual void CreateOrchardToTransparentTransaction(
      mojom::AccountIdPtr account_id,
      const std::string& address_to,
      uint64_t amount,
      CreateTransactionCallback callback);

  virtual void CreateTransparentToIronwoodTransaction(
      mojom::AccountIdPtr account_id,
      const std::string& address_to,
      uint64_t amount,
      std::optional<OrchardMemo> memo,
      CreateTransactionCallback callback);
  virtual void CreateIronwoodToIronwoodTransaction(
      mojom::AccountIdPtr account_id,
      const std::string& address_to,
      uint64_t amount,
      std::optional<OrchardMemo> memo,
      CreateTransactionCallback callback);
  virtual void CreateOrchardToIronwoodTransaction(
      mojom::AccountIdPtr account_id,
      const std::string& address_to,
      uint64_t amount,
      std::optional<OrchardMemo> memo,
      CreateTransactionCallback callback);
  virtual void CreateIronwoodToTransparentTransaction(
      mojom::AccountIdPtr account_id,
      const std::string& address_to,
      uint64_t amount,
      CreateTransactionCallback callback);

  void GetTransactionStatus(const mojom::AccountIdPtr& account_id,
                            std::unique_ptr<ZCashTxMeta> tx_meta,
                            GetTransactionStatusCallback callback);

  void CompleteAndPostTransaction(ZCashTransaction zcash_transaction,
                                  SignAndPostTransactionCallback callback);

  void SignAndPostTransaction(const mojom::AccountIdPtr& account_id,
                              const ZCashTransaction& zcash_transaction,
                              SignAndPostTransactionCallback callback);

  void Reset();

  void ShutdownSyncStateForTesting();

 protected:
  OrchardSyncState::SequenceBound& sync_state();
  ZCashRpc& zcash_rpc();
  ZCashActionContext CreateActionContext(const mojom::AccountIdPtr& account_id);

 private:
  template <typename T>
  using TaskContainer = absl::flat_hash_set<std::unique_ptr<T>>;
  using AccountBirthdayCallback =
      base::OnceCallback<void(mojom::ZCashAccountShieldBirthdayPtr,
                              const std::optional<std::string>&)>;

  friend class ZCashCompleteTransactionTaskV5;
  friend class ZCashCompleteTransactionTaskV6;
  friend class ZCashCreateTransactionTask;
  friend class ZCashCreateTransparentTransactionTask;
  friend class ZCashDiscoverNextUnusedZCashAddressTask;
  friend class ZCashGetZCashChainTipStatusTask;
  friend class ZCashResolveBalanceTask;
  friend class ZCashResolveTransactionStatusTask;
  friend class ZCashShieldSyncService;
  friend class ZCashTxManager;

  friend class ZCashAutoSyncManagerTest;
  friend class ZCashShieldSyncServiceTest;
  friend class ZCashWalletServiceUnitTest;
  FRIEND_TEST_ALL_PREFIXES(ZCashWalletServiceUnitTest,
                           OnCompleteTransactionTaskDone_InvalidTransaction);
  FRIEND_TEST_ALL_PREFIXES(
      ZCashWalletServiceUnitTest,
      OnCompleteTransactionTaskDone_InvalidResultTransaction);

  /*KeyringServiceObserverBase*/
  void Unlocked() override;
  void Locked() override;

  void AccumulateRunDiscovery(
      base::OnceCallback<
          void(base::expected<mojom::ZCashAddressPtr, std::string>)> result,
      base::expected<mojom::ZCashAddressPtr, std::string> data);
  void OnRunDiscoveryDone(
      mojom::AccountIdPtr account_id,
      RunDiscoveryCallback callback,
      std::vector<base::expected<mojom::ZCashAddressPtr, std::string>> result);
  void OnGetUtxos(scoped_refptr<ZCashGetTransparentUtxosContext> context,
                  const std::string& current_address,
                  base::expected<zcash::mojom::GetAddressUtxosResponsePtr,
                                 std::string> result);
  void WorkOnGetUtxos(scoped_refptr<ZCashGetTransparentUtxosContext> context);

  void OnDiscoveryDoneForBalance(mojom::AccountIdPtr account_id,
                                 GetBalanceCallback callback,
                                 RunDiscoveryResult discovery_result);
  void OnUtxosResolvedForBalance(GetBalanceCallback initial_callback,
                                 base::expected<UtxoMap, std::string> result);

  void OnTransactionResolvedForStatus(
      ZCashResolveTransactionStatusTask* task,
      GetTransactionStatusCallback callback,
      base::expected<ResolveTransactionStatusResult, std::string> result);

  void OnSendTransactionResult(
      SignAndPostTransactionCallback callback,
      ZCashTransaction zcash_transaction,
      base::expected<zcash::mojom::SendResponsePtr, std::string> result);

  void OnResolveBalanceResult(
      ZCashResolveBalanceTask* task,
      GetBalanceCallback callback,
      base::expected<mojom::ZCashBalancePtr, std::string> result);

  void OnCreateTransparentTransactionTaskDone(
      ZCashCreateTransparentTransactionTask* task,
      CreateTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  void OnCompleteTransactionTaskV5Done(
      ZCashCompleteTransactionTaskV5* task,
      mojom::AccountIdPtr account_id,
      ZCashTransaction original_zcash_transaction,
      SignAndPostTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  void OnCompleteTransactionTaskV6Done(
      ZCashCompleteTransactionTaskV6* task,
      mojom::AccountIdPtr account_id,
      ZCashTransaction original_zcash_transaction,
      SignAndPostTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  void OnCompleteTransactionTaskDoneImpl(
      mojom::AccountIdPtr account_id,
      ZCashTransaction original_zcash_transaction,
      SignAndPostTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  // Creates a transaction with zcash_client_backend input selection.
  void StartCreateTransactionTask(
      mojom::AccountIdPtr account_id,
      orchard::ZCashProposalPool source_pool,
      const std::string& address_to,
      std::variant<std::string, OrchardAddrRawPart> recipient,
      uint64_t amount,
      std::optional<OrchardMemo> memo,
      CreateTransactionCallback callback);
  void OnCreateTransactionTaskDone(
      ZCashCreateTransactionTask* task,
      CreateTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  void OnCompleteTransactionTaskDone(
      ZCashCompleteTransactionTask* task,
      mojom::AccountIdPtr account_id,
      ZCashTransaction original_zcash_transaction,
      SignAndPostTransactionCallback callback,
      base::expected<ZCashSignedTransaction, std::string> result);
  void OnSendSignedTransactionResult(
      SignAndPostTransactionCallback callback,
      ZCashTransaction zcash_transaction,
      std::string tx_id,
      base::expected<zcash::mojom::SendResponsePtr, std::string> result);

  void MaybeInitAutoSyncManagers();
  void StartAutoSyncManagerForAccount(mojom::AccountIdPtr account_id);
  void StartShieldSyncInternal(mojom::AccountIdPtr account_id,
                               uint32_t to,
                               StartShieldSyncCallback callback);
  void ResetSyncStateToIronwoodActivationInternal(
      mojom::AccountIdPtr account_id,
      bool persist_flag_on_success,
      ResetSyncStateToIronwoodActivationCallback callback);
  void OnIronwoodRewindBeforeShieldSync(
      mojom::AccountIdPtr account_id,
      uint32_t to,
      const std::optional<std::string>& error);

  void OnCreateOrchardToTransparentTransactionTaskDone(
      ZCashCreateOrchardToTransparentTransactionTask* task,
      CreateTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  void OnCreateTransparentToIronwoodTransactionTaskDone(
      ZCashCreateTransparentToIronwoodTransactionTask* task,
      CreateTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  void OnCreateIronwoodToIronwoodTransactionTaskDone(
      ZCashCreateIronwoodToIronwoodTransactionTask* task,
      CreateTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  void OnCreateOrchardToIronwoodTransactionTaskDone(
      ZCashCreateOrchardToIronwoodTransactionTask* task,
      CreateTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  void OnCreateIronwoodToTransparentTransactionTaskDone(
      ZCashCreateIronwoodToTransparentTransactionTask* task,
      CreateTransactionCallback callback,
      base::expected<ZCashTransaction, std::string> result);

  virtual void OnSyncFinished(const mojom::AccountIdPtr& account_id);

  void OnGetChainTipStatusResult(
      ZCashGetZCashChainTipStatusTask* task,
      GetChainTipStatusCallback callback,
      base::expected<mojom::ZCashChainTipStatusPtr, std::string> result);

  void CreateShieldAllTransaction(mojom::AccountIdPtr account_id,
                                  CreateTransactionCallback callback);
  void CreateShieldAllTransactionTaskDone(
      mojom::AccountIdPtr account_id,
      ShieldAllFundsCallback callback,
      base::expected<ZCashTransaction, std::string> transaction);

  void OnPostShieldTransactionDone(ShieldAllFundsCallback callback,
                                   std::string tx_id,
                                   ZCashTransaction transaction,
                                   std::string error);

  // Methods for retrieving account birthday block
  void GetLatestBlockForAccountBirthday(mojom::AccountIdPtr account_id,
                                        AccountBirthdayCallback callback);
  void OnGetLatestBlockForAccountBirthday(
      mojom::AccountIdPtr account_id,
      AccountBirthdayCallback callback,
      base::expected<zcash::mojom::BlockIDPtr, std::string> result);
  void GetTreeStateForAccountBirthday(mojom::AccountIdPtr account_id,
                                      uint32_t block_id,
                                      AccountBirthdayCallback callback);
  void OnGetTreeStateForAccountBirthday(
      mojom::AccountIdPtr account_id,
      AccountBirthdayCallback callback,
      base::expected<zcash::mojom::TreeStatePtr, std::string> result);
  void OnMakeAccountShieldedAccountBirthday(
      mojom::AccountIdPtr account_id,
      MakeAccountShieldedCallback callback,
      mojom::ZCashAccountShieldBirthdayPtr account_birthday,
      const std::optional<std::string>& error_message);
  void OnGetAccountBirthdayForResetSyncState(
      mojom::AccountIdPtr account_id,
      ResetSyncStateCallback callback,
      mojom::ZCashAccountShieldBirthdayPtr account_birthday,
      const std::optional<std::string>& error_message);

  mojom::ZCashAccountShieldBirthdayPtr GetAccountShieldBirthday(
      const mojom::AccountIdPtr& account_id);

  bool IsOwnInternalShieldAddress(const mojom::AccountIdPtr& account_id,
                                  const std::string& addr);

  std::vector<mojom::AccountIdPtr> GetShieldedAccounts();

  void OnSyncStart(const mojom::AccountIdPtr& account_id) override;
  void OnSyncStop(const mojom::AccountIdPtr& account_id) override;
  void OnSyncError(const mojom::AccountIdPtr& account_id,
                   const std::string& error) override;
  void OnSyncStatusUpdate(
      const mojom::AccountIdPtr& account_id,
      const mojom::ZCashShieldSyncStatusPtr& status) override;

  void OnResetSyncState(
      mojom::AccountIdPtr account_id,
      mojom::ZCashAccountShieldBirthdayPtr account_birthday,
      ResetSyncStateCallback callback,
      base::expected<OrchardStorage::Result, OrchardStorage::Error> result);

  void OnGetAccountMetaForResetSyncStateToIronwoodActivation(
      mojom::AccountIdPtr account_id,
      bool persist_flag_on_success,
      ResetSyncStateToIronwoodActivationCallback callback,
      base::expected<std::optional<OrchardStorage::AccountMeta>,
                     OrchardStorage::Error> result);

  void OnGetTreeStateForResetSyncStateToIronwoodActivation(
      mojom::AccountIdPtr account_id,
      uint32_t rewind_height,
      bool persist_flag_on_success,
      ResetSyncStateToIronwoodActivationCallback callback,
      base::expected<zcash::mojom::TreeStatePtr, std::string> result);

  void OnRewindForResetSyncStateToIronwoodActivation(
      mojom::AccountIdPtr account_id,
      bool persist_flag_on_success,
      ResetSyncStateToIronwoodActivationCallback callback,
      base::expected<OrchardStorage::Result, OrchardStorage::Error> result);

  void UpdateNextUnusedAddressForAccount(const mojom::AccountIdPtr& account_id,
                                         const mojom::ZCashAddressPtr& address);

  KeyringService& keyring_service();

  base::PassKey<ZCashWalletService> CreatePassKeyForTesting();

  raw_ref<KeyringService> keyring_service_;
  std::unique_ptr<ZCashRpc> zcash_rpc_;
  std::unique_ptr<ZCashCoreClient> zcash_core_client_;

  TaskContainer<ZCashCompleteTransactionTaskV5> complete_transaction_tasks_v5_;
  TaskContainer<ZCashCompleteTransactionTaskV6> complete_transaction_tasks_v6_;
  TaskContainer<ZCashCompleteTransactionTask> complete_transaction_tasks_;
  TaskContainer<ZCashCreateTransactionTask> create_tasks_;
  TaskContainer<ZCashCreateTransparentTransactionTask>
      create_transaction_tasks_;
  TaskContainer<ZCashResolveBalanceTask> resolve_balance_tasks_;
  TaskContainer<ZCashResolveTransactionStatusTask>
      resolve_transaction_status_tasks_;

  OrchardSyncState::SequenceBound sync_state_;
  // Uses `zcash_core_client_` and `sync_state_`, so declared after both.
  std::unique_ptr<ZCashCoreTreeRunner> core_tree_runner_;
  TaskContainer<ZCashCreateOrchardToTransparentTransactionTask>
      create_orchard_to_transparent_transaction_tasks_;
  TaskContainer<ZCashCreateTransparentToIronwoodTransactionTask>
      create_transparent_to_ironwood_transaction_tasks_;
  TaskContainer<ZCashCreateIronwoodToIronwoodTransactionTask>
      create_ironwood_to_ironwood_transaction_tasks_;
  TaskContainer<ZCashCreateOrchardToIronwoodTransactionTask>
      create_orchard_to_ironwood_transaction_tasks_;
  TaskContainer<ZCashCreateIronwoodToTransparentTransactionTask>
      create_ironwood_to_transparent_transaction_tasks_;
  std::map<mojom::AccountIdPtr, std::unique_ptr<ZCashShieldSyncService>>
      shield_sync_services_;
  // StartShieldSync callback waiting on an in-flight Ironwood rewind.
  StartShieldSyncCallback pending_sync_callback_;
  std::map<mojom::AccountIdPtr, std::unique_ptr<ZCashAutoSyncManager>>
      auto_sync_managers_;
  TaskContainer<ZCashGetZCashChainTipStatusTask>
      get_zcash_chain_tip_status_tasks_;

  mojo::RemoteSet<mojom::ZCashWalletServiceObserver> observers_;
  mojo::ReceiverSet<mojom::ZCashWalletService> receivers_;
  mojo::Receiver<brave_wallet::mojom::KeyringServiceObserver>
      keyring_observer_receiver_{this};
  base::WeakPtrFactory<ZCashWalletService> ironwood_rewind_weak_ptr_factory_{
      this};
  base::WeakPtrFactory<ZCashWalletService> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_ZCASH_WALLET_SERVICE_H_
