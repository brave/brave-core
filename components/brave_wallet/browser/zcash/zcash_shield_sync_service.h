/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_SHIELD_SYNC_SERVICE_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_SHIELD_SYNC_SERVICE_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/gtest_prod_util.h"
#include "base/memory/raw_ptr.h"
#include "base/numerics/checked_math.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/internal/orchard_block_scanner.h"
#include "brave/components/brave_wallet/browser/internal/orchard_sync_state.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_action_context.h"

namespace brave_wallet {

class ZCashCoreClient;

class OrchardStorage;
class ZCashScanBlocksTask;
class ZCashVerifyChainStateTask;
class ZCashWalletService;

// ZCashShieldSyncService downloads and scans blockchain blocks to find
// spendable notes related to the account.
// Provided full view key allows to decode orchard compact actions
// related to the account.
class ZCashShieldSyncService {
 public:
  enum ErrorCode {
    kFailedToDownloadBlocks,
    kFailedToUpdateDatabase,
    kFailedToUpdateChainTip,
    kFailedToRetrieveSpendableNotes,
    kFailedToReceiveTreeState,
    kFailedToInitAccount,
    kFailedToRetrieveAccount,
    kFailedToVerifyChainState,
    kFailedToUpdateSubtreeRoots,
    kDatabaseError,
    kScannerError,
  };

  struct Error {
    ErrorCode code;
    std::string message;
  };

  struct ScanRangeResult {
    uint32_t start_block = 0;
    uint32_t end_block = 0;
    size_t total_ranges = 0;
    size_t ready_ranges = 0;

    bool IsFinished() { return total_ranges == ready_ranges; }
  };

  class Observer {
   public:
    virtual ~Observer() {}
    virtual void OnSyncStart(const mojom::AccountIdPtr& account_id) = 0;
    virtual void OnSyncStop(const mojom::AccountIdPtr& account_id) = 0;
    virtual void OnSyncError(const mojom::AccountIdPtr& account_id,
                             const std::string& error) = 0;
    virtual void OnSyncStatusUpdate(
        const mojom::AccountIdPtr& account_id,
        const mojom::ZCashShieldSyncStatusPtr& status) = 0;
  };

  class OrchardBlockScannerProxy {
   public:
    // With `core_client` blocks are decoded by the wasm core.
    explicit OrchardBlockScannerProxy(OrchardFullViewKey full_view_key,
                                      ZCashCoreClient* core_client = nullptr);
    virtual ~OrchardBlockScannerProxy();
    virtual void ScanBlocks(
        OrchardTreeState tree_state,
        std::optional<OrchardTreeState> ironwood_tree_state,
        std::vector<zcash::mojom::CompactBlockPtr> blocks,
        base::OnceCallback<void(base::expected<OrchardBlockScanner::Result,
                                               OrchardBlockScanner::ErrorCode>)>
            callback);

   private:
    static base::expected<OrchardBlockScanner::Result,
                          OrchardBlockScanner::ErrorCode>
    ScanBlocksInBackground(OrchardFullViewKey full_view_key,
                           OrchardTreeState tree_state,
                           std::optional<OrchardTreeState> ironwood_tree_state,
                           std::vector<zcash::mojom::CompactBlockPtr> blocks);
    struct CoreScan;
    void DecodeWithCore(std::unique_ptr<CoreScan> scan, OrchardPool pool);
    void OnCoreDecoded(std::unique_ptr<CoreScan> scan,
                       OrchardPool pool,
                       mojom::ZCashCoreDecodeResultPtr result,
                       const std::optional<std::string>& error);

    OrchardFullViewKey full_view_key_;
    raw_ptr<ZCashCoreClient> core_client_;
    scoped_refptr<base::TaskRunner> task_runner_;

    base::WeakPtrFactory<OrchardBlockScannerProxy> weak_ptr_factory_{this};
  };

  ZCashShieldSyncService(
      ZCashWalletService& zcash_wallet_service,
      ZCashActionContext context,
      const mojom::ZCashAccountShieldBirthdayPtr& account_birthday,
      const OrchardFullViewKey& fvk,
      base::WeakPtr<Observer> observer);
  virtual ~ZCashShieldSyncService();

  bool IsStarted();

  void StartSyncing(std::optional<uint32_t> to);

  mojom::ZCashShieldSyncStatusPtr GetSyncStatus();

 private:
  FRIEND_TEST_ALL_PREFIXES(ZCashShieldSyncServiceTest, ScanBlocks);
  FRIEND_TEST_ALL_PREFIXES(ZCashShieldSyncServiceTest,
                           ScanBlocks_IronwoodEnabled);
  FRIEND_TEST_ALL_PREFIXES(ZCashShieldSyncServiceTest,
                           ScanBlocks_IronwoodDisabled);
  FRIEND_TEST_ALL_PREFIXES(ZCashShieldSyncServiceTest,
                           GetSpendableBalance_IncludesIronwoodNotes);
  FRIEND_TEST_ALL_PREFIXES(ZCashShieldSyncServiceTest,
                           GetSpendableBalance_IronwoodDisabled);
  FRIEND_TEST_ALL_PREFIXES(ZCashShieldSyncServiceDeathTest,
                           GetSpendableBalance_IronwoodMissingBundle);

  void SetOrchardBlockScannerProxyForTesting(
      std::unique_ptr<OrchardBlockScannerProxy> block_scanner);

  void ScheduleWorkOnTask();
  void WorkOnTask();

  // Setup account info
  void GetOrCreateAccount();
  void OnGetAccountMeta(
      base::expected<std::optional<OrchardStorage::AccountMeta>,
                     OrchardStorage::Error> result);
  void InitAccount();
  void OnAccountInit(
      base::expected<OrchardStorage::Result, OrchardStorage::Error> error);

  // Chain reorg flow
  // Chain reorg happens when latest blocks are removed from the blockchain
  // We assume that there is a limit of reorg depth - kChainReorgBlockDelta
  void VerifyChainState();
  void OnChainStateVerified(
      base::expected<bool, ZCashShieldSyncService::Error> result);

  base::CheckedNumeric<uint64_t> GetSpendableBalance();

  // Update spendable notes state
  void UpdateSpendableNotes(const ScanRangeResult& scan_range_result);
  void OnGetSpendableNotes(
      OrchardPool pool,
      const ScanRangeResult& scan_range_result,
      base::expected<std::optional<OrchardSyncState::SpendableNotesBundle>,
                     OrchardStorage::Error> result);

  void StartBlockScanning();
  void OnScanRangeResult(
      base::expected<ScanRangeResult, ZCashShieldSyncService::Error> result);

  ZCashRpc& zcash_rpc();
  OrchardSyncState::SequenceBound& sync_state();

  std::optional<Error> error() { return error_; }

  // Params
  raw_ref<ZCashWalletService> zcash_wallet_service_;
  ZCashActionContext context_;
  // Birthday of the account will be used to resolve initial scan range.
  mojom::ZCashAccountShieldBirthdayPtr account_birthday_;
  base::WeakPtr<Observer> observer_;
  std::optional<uint32_t> to_;

  std::unique_ptr<OrchardBlockScannerProxy> block_scanner_;

  std::optional<OrchardStorage::AccountMeta> account_meta_;
  // Latest scanned block
  std::optional<uint32_t> latest_scanned_block_;

  std::unique_ptr<ZCashVerifyChainStateTask> verify_chain_state_task_;
  bool chain_state_verified_ = false;

  std::unique_ptr<ZCashScanBlocksTask> scan_blocks_task_;
  std::optional<ScanRangeResult> latest_scanned_block_result_;

  // Local cache of spendable notes to fast check on discovered nullifiers.
  // Always populated for the Orchard pool; additionally populated for the
  // Ironwood pool when IsZCashIronwoodEnabled() is true.
  std::optional<OrchardSyncState::SpendableNotesBundle>
      orchard_spendable_notes_bundle_;
  std::optional<OrchardSyncState::SpendableNotesBundle>
      ironwood_spendable_notes_bundle_;
  std::optional<Error> error_;

  mojom::ZCashShieldSyncStatusPtr current_sync_status_;

  base::WeakPtrFactory<ZCashShieldSyncService> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_SHIELD_SYNC_SERVICE_H_
