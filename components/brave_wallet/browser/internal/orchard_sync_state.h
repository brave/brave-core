/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ORCHARD_SYNC_STATE_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ORCHARD_SYNC_STATE_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/function_ref.h"
#include "base/sequence_checker.h"
#include "base/threading/sequence_bound.h"
#include "brave/components/brave_wallet/browser/internal/orchard_block_scanner.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_shard_tree_types.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_storage.h"
#include "brave/components/brave_wallet/browser/internal/zcash_shard_store_impl.h"
#include "brave/components/brave_wallet/browser/zcash/rust/orchard_shard_tree.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"

namespace brave_wallet {

inline constexpr uint32_t kZCashInternalAddressMinConfirmations = 3u;
inline constexpr uint32_t kZCashPublicAddressMinConfirmations = 10u;

// Represents the persisted synchronization state for the Zcash blockchain.
// The synchronization state includes account-specific information regarding
// spendable and spent notes, sync progress, and the state of the Orchard
// commitment tree, which is used to sign notes for spending.
class OrchardSyncState {
 public:
  using SequenceBound = base::SequenceBound<std::unique_ptr<OrchardSyncState>>;

  // Creates a new sequence for an instance of OrchardSyncState to be bound to.
  static scoped_refptr<base::SequencedTaskRunner> CreateSyncStateSequence();

  // Creates a new sync state with the given data path.
  static std::unique_ptr<OrchardSyncState> CreateSyncState(
      const base::FilePath& zcash_data_path);

  struct SpendableNotesBundle {
    SpendableNotesBundle();
    SpendableNotesBundle(const SpendableNotesBundle&) = delete;
    SpendableNotesBundle(SpendableNotesBundle&&);
    SpendableNotesBundle& operator=(const SpendableNotesBundle&) = delete;
    SpendableNotesBundle& operator=(SpendableNotesBundle&&);
    ~SpendableNotesBundle();
    std::vector<OrchardNote> all_notes;
    std::vector<OrchardNote> spendable_notes;
    std::optional<uint32_t> anchor_block_id;
  };

  explicit OrchardSyncState(const base::FilePath& path_to_database_folder);
  virtual ~OrchardSyncState();

  base::expected<OrchardStorage::Result, OrchardStorage::Error> RegisterAccount(
      const mojom::AccountIdPtr& account_id,
      uint64_t account_birthday_block);

  virtual base::expected<std::optional<OrchardStorage::AccountMeta>,
                         OrchardStorage::Error>
  GetAccountMeta(const mojom::AccountIdPtr& account_id);

  virtual base::expected<OrchardStorage::Result, OrchardStorage::Error> Rewind(
      const mojom::AccountIdPtr& account_id,
      uint32_t rewind_block_height,
      const std::string& rewind_block_hash);

  base::expected<std::vector<OrchardNoteSpend>, OrchardStorage::Error>
  GetNullifiers(OrchardPool pool, const mojom::AccountIdPtr& account_id);

  base::expected<OrchardStorage::Result, OrchardStorage::Error>
  ApplyScanResults(const mojom::AccountIdPtr& account_id,
                   // Value is used here to allow moving scanned_blocks which
                   // wraps rust object.
                   OrchardBlockScanner::Result block_scanner_results);

  base::expected<std::optional<uint32_t>, OrchardStorage::Error>
  GetLatestShardIndex(OrchardPool pool, const mojom::AccountIdPtr& account_id);

  virtual base::expected<std::optional<uint32_t>, OrchardStorage::Error>
  GetMinCheckpointId(OrchardPool pool, const mojom::AccountIdPtr& account_id);

  virtual base::expected<std::optional<SpendableNotesBundle>,
                         OrchardStorage::Error>
  GetSpendableNotes(OrchardPool pool,
                    const mojom::AccountIdPtr& account_id,
                    const OrchardAddrRawPart& change_address);

  // Clears sync data related to the account. Updates account birthday if
  // `account_birthday_block` is provided.
  base::expected<OrchardStorage::Result, OrchardStorage::Error>
  ResetAccountSyncState(const mojom::AccountIdPtr& account_id,
                        std::optional<uint32_t> account_birthday_block);

  // Drops underlying database.
  void ResetDatabase();

  virtual base::expected<std::vector<OrchardInput>, OrchardStorage::Error>
  CalculateWitnessForCheckpoint(OrchardPool pool,
                                const mojom::AccountIdPtr& account_id,
                                const std::vector<OrchardInput>& notes,
                                uint32_t checkpoint_position);

  // Shard tree operations of the wasm ZCash core (kBraveWalletZCashWasmCore).
  // The core reaches the trees through `shard_store` while an operation is
  // active; its writes are applied by the Commit* methods, in one database
  // transaction with the rest of the update.
  void BindShardStore(mojo::PendingReceiver<mojom::ZCashShardStore> receiver);
  bool BeginTreeOperation(const mojom::AccountIdPtr& account_id,
                          const std::vector<OrchardPool>& pools);
  // Drops the operation's uncommitted tree writes.
  void EndTreeOperation();
  // Snapshot mode (the core can't reach `shard_store` mid-call): the
  // operation's tree for a snapshot call, and that call's writes to apply.
  mojom::ZCashCoreTreeSnapshotPtr SnapshotTree(
      OrchardPool pool,
      ZCashShardStoreImpl::ShardSelection shards);
  bool ApplyTreeWrites(OrchardPool pool,
                       std::vector<mojom::ZCashCoreTreeWritePtr> writes);
  // As ApplyScanResults, with the core's writes as the tree update. Ends the
  // operation.
  base::expected<OrchardStorage::Result, OrchardStorage::Error>
  CommitScanResults(const mojom::AccountIdPtr& account_id,
                    OrchardBlockScanner::Result block_scanner_results);
  // As Rewind, with the core's truncation as the tree update. Ends the
  // operation.
  base::expected<OrchardStorage::Result, OrchardStorage::Error> CommitRewind(
      const mojom::AccountIdPtr& account_id,
      uint32_t rewind_block_height,
      const std::string& rewind_block_hash);

 private:
  friend class OrchardSyncStateTest;

  // Testing
  void OverrideShardTreeForTesting(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      std::unique_ptr<orchard::OrchardShardTree> shard_tree);
  OrchardStorage& orchard_storage();

  static std::string ShardTreeKey(OrchardPool pool,
                                  const mojom::AccountIdPtr& account_id);

  orchard::OrchardShardTree& GetOrCreateShardTree(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id) LIFETIME_BOUND;

  // Applies the tree part of an update for `pool`.
  using TreeUpdate =
      base::FunctionRef<bool(OrchardPool pool,
                             OrchardBlockScanner::PoolResult& pool_result)>;
  base::expected<OrchardStorage::Result, OrchardStorage::Error>
  ApplyScanResultsImpl(const mojom::AccountIdPtr& account_id,
                       OrchardBlockScanner::Result block_scanner_results,
                       TreeUpdate update_tree);
  using TreeRewind = base::FunctionRef<bool(OrchardPool pool)>;
  base::expected<OrchardStorage::Result, OrchardStorage::Error> RewindImpl(
      const mojom::AccountIdPtr& account_id,
      uint32_t rewind_block_height,
      const std::string& rewind_block_hash,
      TreeRewind rewind_tree);

  OrchardStorage storage_;
  ZCashShardStoreImpl shard_store_{storage_};
  std::map<std::string, std::unique_ptr<orchard::OrchardShardTree>>
      shard_trees_;

  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ORCHARD_SYNC_STATE_H_
