/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ORCHARD_STORAGE_ORCHARD_STORAGE_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ORCHARD_STORAGE_ORCHARD_STORAGE_H_

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/sequence_checker.h"
#include "base/thread_annotations.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_shard_tree_types.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "brave/components/services/brave_wallet/public/mojom/zcash_decoder.mojom.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "sql/transaction.h"

namespace brave_wallet {

// Implements SQLite database to store found incoming notes,
// nullifiers, wallet zcash accounts and commitment trees.
class OrchardStorage {
 public:
  struct AccountMeta {
    AccountMeta();
    ~AccountMeta();
    AccountMeta(const AccountMeta&);
    AccountMeta& operator=(const AccountMeta&);
    uint32_t account_birthday = 0;
    std::optional<uint32_t> latest_scanned_block_id;
    std::optional<std::string> latest_scanned_block_hash;
  };

  enum class ErrorCode {
    kDbInitError,
    kFailedToExecuteStatement,
    kFailedToCreateTransaction,
    kFailedToCommitTransaction,
    kInternalError,
    kConsistencyError
  };

  enum class Result { kSuccess, kNone };

  struct Error {
    ErrorCode error_code;
    std::string message;
  };

  class TransactionScope {
   public:
    explicit TransactionScope(sql::Database& database);
    ~TransactionScope();
    TransactionScope(const TransactionScope&) = delete;
    TransactionScope& operator=(const TransactionScope&) = delete;
    TransactionScope(TransactionScope&&);
    TransactionScope& operator=(TransactionScope&&);

    base::expected<Result, Error> Commit();
    base::expected<void, Error> Begin(
        base::PassKey<class OrchardStorage> pass_key);

   private:
    raw_ref<sql::Database> database_ GUARDED_BY_CONTEXT(sequence_checker_);
    // Transaction doesn't have move constructor so wrap it with unique_tr
    std::unique_ptr<sql::Transaction> transaction_;
    SEQUENCE_CHECKER(sequence_checker_);
  };

  explicit OrchardStorage(const base::FilePath& path_to_database);
  ~OrchardStorage();

  base::expected<Result, Error> RegisterAccount(
      const mojom::AccountIdPtr& account_id,
      uint32_t account_birthday_block);
  base::expected<std::optional<AccountMeta>, Error> GetAccountMeta(
      const mojom::AccountIdPtr& account_id);
  base::expected<Result, Error> ResetAccountSyncState(
      const mojom::AccountIdPtr& account_id,
      std::optional<uint32_t> account_birthday_block);

  // Removes database records which are under effect of chain reorg for both
  // pools.
  // Removes spendable notes and nullifiers with block_height > reorg_block
  // Updates account's last scanned block to chain reorg block
  base::expected<Result, Error> HandleChainReorg(
      const mojom::AccountIdPtr& account_id,
      uint32_t reorg_block_id,
      const std::string& reorg_block_hash);
  // Calculates a list of discovered spendable notes that don't have nullifiers
  // in the blockchain
  base::expected<std::vector<OrchardNote>, OrchardStorage::Error>
  GetSpendableNotes(OrchardPool pool, const mojom::AccountIdPtr& account_id);
  // Returns a list of discovered nullifiers
  base::expected<std::vector<OrchardNoteSpend>, Error> GetNullifiers(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id);
  // Updates database with discovered spendable notes and nullifiers
  // Also updates account info with latest scanned block info
  base::expected<Result, Error> UpdateNotes(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      base::span<const OrchardNote> notes_to_add,
      base::span<const OrchardNoteSpend> found_nullifiers,
      const uint32_t latest_scanned_block,
      const std::string& latest_scanned_block_hash);
  void ResetDatabase();

  // Shard tree
  base::expected<std::optional<OrchardShardTreeCap>, Error> GetCap(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id);
  base::expected<Result, Error> PutCap(OrchardPool pool,
                                       const mojom::AccountIdPtr& account_id,
                                       const OrchardShardTreeCap& cap);

  base::expected<Result, Error> TruncateShards(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t shard_index);
  base::expected<std::optional<uint32_t>, Error> GetLatestShardIndex(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id);
  base::expected<Result, Error> PutShard(OrchardPool pool,
                                         const mojom::AccountIdPtr& account_id,
                                         const OrchardShard& shard);
  base::expected<std::optional<OrchardShard>, Error> GetShard(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      const OrchardShardAddress& address);
  base::expected<std::optional<OrchardShard>, Error> LastShard(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint8_t shard_height);

  base::expected<size_t, Error> CheckpointCount(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id);
  base::expected<std::optional<uint32_t>, Error> MinCheckpointId(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id);
  base::expected<std::optional<uint32_t>, Error> MaxCheckpointId(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id);
  base::expected<std::optional<uint32_t>, Error> GetCheckpointAtDepth(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t depth);
  base::expected<std::optional<uint32_t>, Error> GetMaxCheckpointedHeight(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t chain_tip_height,
      uint32_t min_confirmations);
  base::expected<Result, Error> RemoveCheckpoint(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t checkpoint_id);
  // Removes checkpoints after `checkpoint_id` and clears the removed marks of
  // `checkpoint_id` (shardtree's `truncate_checkpoints_retaining`).
  base::expected<Result, Error> TruncateCheckpoints(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t checkpoint_id);
  base::expected<Result, Error> AddCheckpoint(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t checkpoint_id,
      const OrchardCheckpoint& checkpoint);
  base::expected<Result, Error> UpdateCheckpoint(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t checkpoint_id,
      const OrchardCheckpoint& checkpoint);
  base::expected<std::vector<OrchardCheckpointBundle>, Error> GetCheckpoints(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      size_t limit);
  base::expected<std::optional<OrchardCheckpointBundle>, Error> GetCheckpoint(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t checkpoint_id);
  base::expected<std::vector<uint32_t>, Error> GetMarksRemoved(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t checkpoint_id);

  // Explicitly retained orchard shardtree checkpoints ("anchors"). Retained
  // checkpoints are exempt from automatic pruning of excess checkpoints.
  base::expected<Result, Error> AddOrchardRetainedCheckpoint(
      uint32_t checkpoint_id);
  base::expected<Result, Error> RemoveOrchardRetainedCheckpoint(
      uint32_t checkpoint_id);
  base::expected<std::vector<uint32_t>, Error> GetOrchardRetainedCheckpoints();

  base::expected<Result, Error> UpdateSubtreeRoots(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint32_t start_index,
      const std::vector<zcash::mojom::SubtreeRootPtr>& roots);
  base::expected<std::vector<OrchardShardAddress>, Error> GetShardRoots(
      OrchardPool pool,
      const mojom::AccountIdPtr& account_id,
      uint8_t shard_level);

  base::expected<TransactionScope, Error> Transactionally();
  bool EnsureDbInit();

 private:
  bool CreateOrUpdateDatabase();
  bool CreateSchema();
  bool UpdateSchema();

  base::FilePath db_file_path_;
  sql::Database database_ GUARDED_BY_CONTEXT(sequence_checker_);

  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ORCHARD_STORAGE_ORCHARD_STORAGE_H_
