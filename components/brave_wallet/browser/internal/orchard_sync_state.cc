/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/internal/orchard_sync_state.h"

#include <algorithm>
#include <utility>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/containers/extend.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "base/types/expected_macros.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"

namespace brave_wallet {

namespace {
constexpr char kOrchardDatabaseName[] = "orchard.db";
}

// static
scoped_refptr<base::SequencedTaskRunner>
OrchardSyncState::CreateSyncStateSequence() {
  return base::ThreadPool::CreateSequencedTaskRunner({base::MayBlock()});
}

// static
std::unique_ptr<OrchardSyncState> OrchardSyncState::CreateSyncState(
    const base::FilePath& zcash_data_path) {
  return std::make_unique<OrchardSyncState>(zcash_data_path);
}

OrchardSyncState::SpendableNotesBundle::SpendableNotesBundle() = default;
OrchardSyncState::SpendableNotesBundle::~SpendableNotesBundle() = default;
OrchardSyncState::SpendableNotesBundle::SpendableNotesBundle(
    OrchardSyncState::SpendableNotesBundle&&) = default;
OrchardSyncState::SpendableNotesBundle&
OrchardSyncState::SpendableNotesBundle::operator=(
    OrchardSyncState::SpendableNotesBundle&&) = default;

OrchardSyncState::OrchardSyncState(
    const base::FilePath& path_to_database_folder)
    : storage_(OrchardStorage(
          path_to_database_folder.AppendASCII(kOrchardDatabaseName))) {
  // Instantiated on default sequence. Operates on dedicated sequence.
  DETACH_FROM_SEQUENCE(sequence_checker_);
}

OrchardSyncState::~OrchardSyncState() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

// static
std::string OrchardSyncState::ShardTreeKey(
    OrchardPool pool,
    const mojom::AccountIdPtr& account_id) {
  return base::StrCat({account_id->unique_key, ":",
                       base::NumberToString(static_cast<int>(pool))});
}

orchard::OrchardShardTree& OrchardSyncState::GetOrCreateShardTree(
    OrchardPool pool,
    const mojom::AccountIdPtr& account_id) LIFETIME_BOUND {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto key = ShardTreeKey(pool, account_id);
  if (shard_trees_.find(key) == shard_trees_.end()) {
    shard_trees_[key] =
        orchard::OrchardShardTree::Create(storage_, account_id, pool);
  }
  auto* manager = shard_trees_[key].get();
  CHECK(manager);
  return *manager;
}

base::expected<OrchardStorage::Result, OrchardStorage::Error>
OrchardSyncState::RegisterAccount(const mojom::AccountIdPtr& account_id,
                                  uint64_t account_birthday_block) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  {
    auto tx = storage_.Transactionally();
    if (!tx.has_value()) {
      return base::unexpected(tx.error());
    }
    auto register_account_result =
        storage_.RegisterAccount(account_id, account_birthday_block);
    if (!register_account_result.has_value() ||
        register_account_result.value() != OrchardStorage::Result::kSuccess) {
      return register_account_result;
    }
    return tx->Commit();
  }
}

base::expected<std::optional<OrchardStorage::AccountMeta>,
               OrchardStorage::Error>
OrchardSyncState::GetAccountMeta(const mojom::AccountIdPtr& account_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return storage_.GetAccountMeta(account_id);
}

base::expected<OrchardStorage::Result, OrchardStorage::Error>
OrchardSyncState::Rewind(const mojom::AccountIdPtr& account_id,
                         uint32_t rewind_block_height,
                         const std::string& rewind_block_hash) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return RewindImpl(account_id, rewind_block_height, rewind_block_hash,
                    [&](OrchardPool pool) {
                      return GetOrCreateShardTree(pool, account_id)
                          .TruncateToCheckpoint(rewind_block_height);
                    });
}

base::expected<OrchardStorage::Result, OrchardStorage::Error>
OrchardSyncState::CommitRewind(const mojom::AccountIdPtr& account_id,
                               uint32_t rewind_block_height,
                               const std::string& rewind_block_hash) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto result = RewindImpl(
      account_id, rewind_block_height, rewind_block_hash,
      [&](OrchardPool pool) { return shard_store_.Commit(pool).has_value(); });
  shard_store_.End();
  return result;
}

base::expected<OrchardStorage::Result, OrchardStorage::Error>
OrchardSyncState::RewindImpl(const mojom::AccountIdPtr& account_id,
                             uint32_t rewind_block_height,
                             const std::string& rewind_block_hash,
                             TreeRewind rewind_tree) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  {
    auto tx = storage_.Transactionally();
    if (!tx.has_value()) {
      return base::unexpected(tx.error());
    }
    if (!rewind_tree(OrchardPool::kOrchard)) {
      return base::unexpected(
          OrchardStorage::Error{OrchardStorage::ErrorCode::kInternalError,
                                "Failed to truncate orchard tree"});
    }
    if (IsZCashIronwoodEnabled()) {
      if (!rewind_tree(OrchardPool::kIronwood)) {
        return base::unexpected(
            OrchardStorage::Error{OrchardStorage::ErrorCode::kInternalError,
                                  "Failed to truncate ironwood tree"});
      }
    }
    auto chain_reorg_result = storage_.HandleChainReorg(
        account_id, rewind_block_height, rewind_block_hash);
    if (!chain_reorg_result.has_value() ||
        chain_reorg_result.value() != OrchardStorage::Result::kSuccess) {
      return chain_reorg_result;
    }
    return tx->Commit();
  }
}

base::expected<std::optional<OrchardSyncState::SpendableNotesBundle>,
               OrchardStorage::Error>
OrchardSyncState::GetSpendableNotes(OrchardPool pool,
                                    const mojom::AccountIdPtr& account_id,
                                    const OrchardAddrRawPart& change_address) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (pool == OrchardPool::kIronwood && !IsZCashIronwoodEnabled()) {
    return std::nullopt;
  }
  ASSIGN_OR_RETURN(auto account_meta, storage_.GetAccountMeta(account_id));
  if (!account_meta.has_value()) {
    return base::ok(std::nullopt);
  }
  auto latest_scanned_block_id = account_meta->latest_scanned_block_id;
  if (!latest_scanned_block_id) {
    return OrchardSyncState::SpendableNotesBundle();
  }
  ASSIGN_OR_RETURN(auto notes, storage_.GetSpendableNotes(pool, account_id));
  ASSIGN_OR_RETURN(auto anchor,
                   storage_.GetMaxCheckpointedHeight(
                       pool, account_id, latest_scanned_block_id.value(),
                       kZCashInternalAddressMinConfirmations));

  SpendableNotesBundle result;
  result.anchor_block_id = anchor;
  result.all_notes = notes;

  // Anchor may not exist due chain reorg
  if (anchor) {
    result.spendable_notes = notes;
    auto to_remove = std::ranges::remove_if(
        result.spendable_notes,
        [&change_address, &anchor,
         &latest_scanned_block_id](const OrchardNote& note) {
          if (note.block_id > latest_scanned_block_id ||
              note.block_id > anchor.value()) {
            return true;
          }

          bool is_internal = note.addr == change_address;
          auto diff = latest_scanned_block_id.value() - note.block_id;
          return (is_internal &&
                  diff < kZCashInternalAddressMinConfirmations) ||
                 (!is_internal && diff < kZCashPublicAddressMinConfirmations);
        });
    result.spendable_notes.erase(to_remove.begin(), to_remove.end());
  }
  return std::move(result);
}

base::expected<std::vector<OrchardNoteSpend>, OrchardStorage::Error>
OrchardSyncState::GetNullifiers(OrchardPool pool,
                                const mojom::AccountIdPtr& account_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (pool == OrchardPool::kIronwood && !IsZCashIronwoodEnabled()) {
    return std::vector<OrchardNoteSpend>();
  }
  return storage_.GetNullifiers(pool, account_id);
}

base::expected<OrchardStorage::Result, OrchardStorage::Error>
OrchardSyncState::ApplyScanResults(
    const mojom::AccountIdPtr& account_id,
    OrchardBlockScanner::Result block_scanner_results) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return ApplyScanResultsImpl(
      account_id, std::move(block_scanner_results),
      [&](OrchardPool pool, OrchardBlockScanner::PoolResult& pool_result) {
        return GetOrCreateShardTree(pool, account_id)
            .ApplyScanResults(std::move(pool_result.scanned_blocks));
      });
}

base::expected<OrchardStorage::Result, OrchardStorage::Error>
OrchardSyncState::CommitScanResults(
    const mojom::AccountIdPtr& account_id,
    OrchardBlockScanner::Result block_scanner_results) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto result = ApplyScanResultsImpl(
      account_id, std::move(block_scanner_results),
      [&](OrchardPool pool, OrchardBlockScanner::PoolResult&) {
        return shard_store_.Commit(pool).has_value();
      });
  shard_store_.End();
  return result;
}

void OrchardSyncState::BindShardStore(
    mojo::PendingReceiver<mojom::ZCashShardStore> receiver) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  shard_store_.Bind(std::move(receiver));
}

bool OrchardSyncState::BeginTreeOperation(
    const mojom::AccountIdPtr& account_id,
    const std::vector<OrchardPool>& pools) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return shard_store_.Begin(account_id, pools);
}

void OrchardSyncState::EndTreeOperation() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  shard_store_.End();
}

mojom::ZCashCoreTreeSnapshotPtr OrchardSyncState::SnapshotTree(
    OrchardPool pool,
    ZCashShardStoreImpl::ShardSelection shards) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return shard_store_.Snapshot(pool, shards);
}

bool OrchardSyncState::ApplyTreeWrites(
    OrchardPool pool,
    std::vector<mojom::ZCashCoreTreeWritePtr> writes) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return shard_store_.ApplyWrites(pool, writes);
}

base::expected<OrchardStorage::Result, OrchardStorage::Error>
OrchardSyncState::ApplyScanResultsImpl(
    const mojom::AccountIdPtr& account_id,
    OrchardBlockScanner::Result block_scanner_results,
    TreeUpdate update_tree) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto existing_notes =
      storage_.GetSpendableNotes(OrchardPool::kOrchard, account_id);
  RETURN_IF_ERROR(existing_notes);

  std::vector<OrchardNote> notes_to_add =
      block_scanner_results.orchard.discovered_notes;
  base::Extend(existing_notes.value(), notes_to_add);

  std::vector<OrchardNoteSpend> nf_to_add;

  for (const auto& nf : block_scanner_results.orchard.found_spends) {
    if (std::ranges::find_if(existing_notes.value(), [&nf](const auto& v) {
          return v.nullifier == nf.nullifier;
        }) != existing_notes.value().end()) {
      nf_to_add.push_back(nf);
    }
  }

  {
    auto tx = storage_.Transactionally();
    if (!tx.has_value()) {
      return base::unexpected(tx.error());
    }

    if (!update_tree(OrchardPool::kOrchard, block_scanner_results.orchard)) {
      return base::unexpected(
          OrchardStorage::Error{OrchardStorage::ErrorCode::kInternalError,
                                "Failed to insert commitments"});
    }

    auto update_notes_result = storage_.UpdateNotes(
        OrchardPool::kOrchard, account_id, notes_to_add, std::move(nf_to_add),
        block_scanner_results.orchard.latest_scanned_block_id,
        block_scanner_results.orchard.latest_scanned_block_hash);

    if (!update_notes_result.has_value() ||
        update_notes_result.value() != OrchardStorage::Result::kSuccess) {
      return update_notes_result;
    }

    if (block_scanner_results.ironwood.has_value()) {
      auto& ironwood = block_scanner_results.ironwood.value();

      auto existing_ironwood_notes =
          storage_.GetSpendableNotes(OrchardPool::kIronwood, account_id);
      RETURN_IF_ERROR(existing_ironwood_notes);

      std::vector<OrchardNote> ironwood_notes_to_add =
          ironwood.discovered_notes;
      base::Extend(existing_ironwood_notes.value(), ironwood_notes_to_add);

      std::vector<OrchardNoteSpend> ironwood_nf_to_add;
      for (const auto& nf : ironwood.found_spends) {
        if (std::ranges::find_if(existing_ironwood_notes.value(),
                                 [&nf](const auto& v) {
                                   return v.nullifier == nf.nullifier;
                                 }) != existing_ironwood_notes.value().end()) {
          ironwood_nf_to_add.push_back(nf);
        }
      }

      if (!update_tree(OrchardPool::kIronwood, ironwood)) {
        return base::unexpected(
            OrchardStorage::Error{OrchardStorage::ErrorCode::kInternalError,
                                  "Failed to insert ironwood commitments"});
      }

      auto update_ironwood_result = storage_.UpdateNotes(
          OrchardPool::kIronwood, account_id, ironwood_notes_to_add,
          std::move(ironwood_nf_to_add), ironwood.latest_scanned_block_id,
          ironwood.latest_scanned_block_hash);

      if (!update_ironwood_result.has_value() ||
          update_ironwood_result.value() != OrchardStorage::Result::kSuccess) {
        return update_ironwood_result;
      }
    }

    return tx->Commit();
  }
}

base::expected<OrchardStorage::Result, OrchardStorage::Error>
OrchardSyncState::ResetAccountSyncState(
    const mojom::AccountIdPtr& account_id,
    std::optional<uint32_t> account_birthday_block) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // A pending core operation would write stale tree state on commit.
  shard_store_.End();
  {
    auto tx = storage_.Transactionally();
    if (!tx.has_value()) {
      return base::unexpected(tx.error());
    }
    auto reset_account_sync_state_result =
        storage_.ResetAccountSyncState(account_id, account_birthday_block);
    if (!reset_account_sync_state_result.has_value()) {
      return base::unexpected(reset_account_sync_state_result.error());
    }
    if (reset_account_sync_state_result.value() !=
        OrchardStorage::Result::kSuccess) {
      return base::unexpected(
          OrchardStorage::Error{OrchardStorage::ErrorCode::kInternalError,
                                "Failed to reset account sync state"});
    }
    return tx->Commit();
  }
}

base::expected<std::vector<OrchardInput>, OrchardStorage::Error>
OrchardSyncState::CalculateWitnessForCheckpoint(
    OrchardPool pool,
    const mojom::AccountIdPtr& account_id,
    const std::vector<OrchardInput>& notes,
    uint32_t checkpoint_position) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (pool == OrchardPool::kIronwood && !IsZCashIronwoodEnabled()) {
    return std::vector<OrchardInput>();
  }
  auto& shard_tree = GetOrCreateShardTree(pool, account_id);

  std::vector<OrchardInput> result;
  result.reserve(notes.size());
  for (auto& input : notes) {
    auto witness = shard_tree.CalculateWitness(
        input.note.orchard_commitment_tree_position, checkpoint_position);
    if (!witness.has_value()) {
      return base::unexpected(
          OrchardStorage::Error{OrchardStorage::ErrorCode::kInternalError,
                                "Failed to calculate wittness"});
    }
    result.push_back(input);
    result.back().witness = std::move(witness.value());
  }
  return base::ok(std::move(result));
}

base::expected<std::optional<uint32_t>, OrchardStorage::Error>
OrchardSyncState::GetLatestShardIndex(OrchardPool pool,
                                      const mojom::AccountIdPtr& account_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (pool == OrchardPool::kIronwood && !IsZCashIronwoodEnabled()) {
    return std::nullopt;
  }
  return storage_.GetLatestShardIndex(pool, account_id);
}

base::expected<std::optional<uint32_t>, OrchardStorage::Error>
OrchardSyncState::GetMinCheckpointId(OrchardPool pool,
                                     const mojom::AccountIdPtr& account_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (pool == OrchardPool::kIronwood && !IsZCashIronwoodEnabled()) {
    return std::nullopt;
  }
  return storage_.MinCheckpointId(pool, account_id);
}

void OrchardSyncState::ResetDatabase() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  shard_store_.End();
  storage_.ResetDatabase();
}

void OrchardSyncState::OverrideShardTreeForTesting(  // IN_TEST
    OrchardPool pool,
    const mojom::AccountIdPtr& account_id,
    std::unique_ptr<orchard::OrchardShardTree> shard_tree) {
  CHECK_IS_TEST();
  shard_trees_[ShardTreeKey(pool, account_id)] = std::move(shard_tree);
}

OrchardStorage& OrchardSyncState::orchard_storage() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return storage_;
}

}  // namespace brave_wallet
