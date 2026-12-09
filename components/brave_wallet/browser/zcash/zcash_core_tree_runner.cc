// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_core_tree_runner.h"

#include <optional>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "brave/components/brave_wallet/browser/internal/zcash_shard_store_impl.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/common/common_utils.h"

namespace brave_wallet {

namespace {

OrchardStorage::Error CoreError(const std::string& message) {
  return OrchardStorage::Error{OrchardStorage::ErrorCode::kInternalError,
                               message};
}

constexpr char kSnapshotFailed[] = "tree snapshot failed";
constexpr char kSnapshotIncomplete[] = "tree snapshot incomplete";
constexpr char kInvalidWrites[] = "invalid tree writes";

uint32_t ShardOf(uint32_t position) {
  return position >> ZCashShardStoreImpl::kShardLevel;
}

constexpr char kLogPrefix[] = "ZCash wasm core tree: ";

const char* PoolName(OrchardPool pool) {
  return pool == OrchardPool::kIronwood ? "ironwood" : "orchard";
}

// What a snapshot carries, for logging.
std::string Describe(const mojom::ZCashCoreTreeSnapshot& snapshot) {
  size_t bytes = snapshot.cap ? snapshot.cap->size() : 0;
  for (const auto& shard : snapshot.shards) {
    bytes += shard->data.size() + shard->hash.size();
  }
  return base::StrCat(
      {base::NumberToString(snapshot.shards.size()), "/",
       base::NumberToString(snapshot.shard_indices.size()), " shards, ",
       base::NumberToString(snapshot.checkpoints.size()), " checkpoints, ",
       base::NumberToString(bytes), " bytes"});
}

void LogReply(
    const char* op,
    OrchardPool pool,
    const std::optional<std::vector<mojom::ZCashCoreTreeWritePtr>>& writes,
    bool incomplete_snapshot,
    const std::optional<std::string>& error) {
  LOG(ERROR) << kLogPrefix << op << " " << PoolName(pool) << ": "
             << (incomplete_snapshot ? "snapshot incomplete"
                 : error ? "error " + *error
                         : base::NumberToString(writes ? writes->size() : 0) +
                               " writes");
}

}  // namespace

struct ZCashCoreTreeRunner::Apply {
  mojom::AccountIdPtr account_id;
  OrchardBlockScanner::Result results;
  std::vector<OrchardPool> pools;
  size_t next_pool = 0;
  ResultCallback callback;

  void Fail(OrchardStorage::Error error) {
    std::move(callback).Run(base::unexpected(std::move(error)));
  }
};

struct ZCashCoreTreeRunner::RewindOp {
  mojom::AccountIdPtr account_id;
  uint32_t height = 0;
  std::string hash;
  std::vector<OrchardPool> pools;
  size_t next_pool = 0;
  ResultCallback callback;

  void Fail(OrchardStorage::Error error) {
    std::move(callback).Run(base::unexpected(std::move(error)));
  }
};

struct ZCashCoreTreeRunner::Witness {
  OrchardPool pool = OrchardPool::kOrchard;
  mojom::AccountIdPtr account_id;
  std::vector<OrchardInput> notes;
  uint32_t checkpoint = 0;
  size_t next_note = 0;
  WitnessCallback callback;

  void Fail(OrchardStorage::Error error) {
    std::move(callback).Run(base::unexpected(std::move(error)));
  }
};

ZCashCoreTreeRunner::ZCashCoreTreeRunner(
    ZCashCoreClient& core,
    OrchardSyncState::SequenceBound& sync_state)
    : core_(core), sync_state_(sync_state) {}

ZCashCoreTreeRunner::~ZCashCoreTreeRunner() = default;

void ZCashCoreTreeRunner::Enqueue(base::OnceClosure operation) {
  queue_.push_back(std::move(operation));
  if (!running_) {
    RunNext();
  }
}

void ZCashCoreTreeRunner::RunNext() {
  if (queue_.empty()) {
    running_ = false;
    return;
  }
  running_ = true;
  auto operation = std::move(queue_.front());
  queue_.pop_front();
  std::move(operation).Run();
}

void ZCashCoreTreeRunner::Done() {
  RunNext();
}

bool ZCashCoreTreeRunner::UseSnapshots() const {
  return snapshot_mode_for_testing_ || !core_->SupportsSyncStorage();
}

template <typename Op>
void ZCashCoreTreeRunner::Fail(std::unique_ptr<Op> op,
                               const std::string& message) {
  LOG(ERROR) << "ZCash core tree operation failed: " << message;
  sync_state_->AsyncCall(&OrchardSyncState::EndTreeOperation);
  op->Fail(CoreError(message));
  Done();
}

// ---- ApplyScanResults -------------------------------------------------------

void ZCashCoreTreeRunner::ApplyScanResults(mojom::AccountIdPtr account_id,
                                           OrchardBlockScanner::Result results,
                                           ResultCallback callback) {
  auto op = std::make_unique<Apply>();
  op->account_id = std::move(account_id);
  op->pools.push_back(OrchardPool::kOrchard);
  if (results.ironwood) {
    op->pools.push_back(OrchardPool::kIronwood);
  }
  op->results = std::move(results);
  op->callback = std::move(callback);
  Enqueue(base::BindOnce(&ZCashCoreTreeRunner::StartApply,
                         weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::StartApply(std::unique_ptr<Apply> op) {
  auto account_id = op->account_id.Clone();
  auto pools = op->pools;
  sync_state_->AsyncCall(&OrchardSyncState::BeginTreeOperation)
      .WithArgs(std::move(account_id), std::move(pools))
      .Then(base::BindOnce(&ZCashCoreTreeRunner::ApplyNextPool,
                           weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::ApplyNextPool(std::unique_ptr<Apply> op, bool begun) {
  if (!begun) {
    op->Fail(CoreError("tree operation already in progress"));
    Done();
    return;
  }
  if (op->next_pool == op->pools.size()) {
    auto account_id = op->account_id.Clone();
    sync_state_->AsyncCall(&OrchardSyncState::CommitScanResults)
        .WithArgs(std::move(account_id), std::move(op->results))
        .Then(base::BindOnce(
            [](base::WeakPtr<ZCashCoreTreeRunner> runner,
               ResultCallback callback,
               base::expected<OrchardStorage::Result, OrchardStorage::Error>
                   result) {
              std::move(callback).Run(std::move(result));
              if (runner) {
                runner->Done();
              }
            },
            weak_ptr_factory_.GetWeakPtr(), std::move(op->callback)));
    return;
  }
  const OrchardPool pool = op->pools[op->next_pool++];
  auto& pool_result = pool == OrchardPool::kIronwood ? *op->results.ironwood
                                                     : op->results.orchard;
  if (!pool_result.core_insert_request) {
    Fail(std::move(op), "scan results not decoded by the core");
    return;
  }
  auto request = std::move(pool_result.core_insert_request);
  LOG(ERROR) << kLogPrefix << "insert " << PoolName(pool) << " at "
             << request->start_position << ", " << request->commitments.size()
             << " commitments, " << (UseSnapshots() ? "snapshot" : "live");
  if (UseSnapshots()) {
    InsertWithSnapshot(std::move(op), pool, std::move(request),
                       /*all_shards=*/false);
    return;
  }
  core_->TreeInsert(
      ZCashShardStoreImpl::TreeId(op->account_id, pool), std::move(request),
      base::BindOnce(&ZCashCoreTreeRunner::OnTreeInserted,
                     weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::OnTreeInserted(
    std::unique_ptr<Apply> op,
    const std::optional<std::string>& error) {
  if (error) {
    Fail(std::move(op), *error);
    return;
  }
  ApplyNextPool(std::move(op), /*begun=*/true);
}

// Loads the shards from the insertion point on; pruning can reach further
// back, in which case the core asks for all of them.
void ZCashCoreTreeRunner::InsertWithSnapshot(
    std::unique_ptr<Apply> op,
    OrchardPool pool,
    mojom::ZCashCoreTreeInsertRequestPtr request,
    bool all_shards) {
  ZCashShardStoreImpl::ShardSelection shards;
  shards.all = all_shards;
  shards.from_index = ShardOf(request->start_position);
  sync_state_->AsyncCall(&OrchardSyncState::SnapshotTree)
      .WithArgs(pool, shards)
      .Then(base::BindOnce(&ZCashCoreTreeRunner::OnInsertSnapshot,
                           weak_ptr_factory_.GetWeakPtr(), std::move(op), pool,
                           std::move(request), all_shards));
}

void ZCashCoreTreeRunner::OnInsertSnapshot(
    std::unique_ptr<Apply> op,
    OrchardPool pool,
    mojom::ZCashCoreTreeInsertRequestPtr request,
    bool all_shards,
    mojom::ZCashCoreTreeSnapshotPtr snapshot) {
  if (!snapshot) {
    Fail(std::move(op), kSnapshotFailed);
    return;
  }
  LOG(ERROR) << kLogPrefix << "insert " << PoolName(pool) << " sends "
             << Describe(*snapshot);
  auto call_request = request.Clone();
  core_->TreeInsertWithSnapshot(
      std::move(snapshot), std::move(call_request),
      base::BindOnce(&ZCashCoreTreeRunner::OnInsertedWithSnapshot,
                     weak_ptr_factory_.GetWeakPtr(), std::move(op), pool,
                     std::move(request), all_shards));
}

void ZCashCoreTreeRunner::OnInsertedWithSnapshot(
    std::unique_ptr<Apply> op,
    OrchardPool pool,
    mojom::ZCashCoreTreeInsertRequestPtr request,
    bool all_shards,
    std::optional<std::vector<mojom::ZCashCoreTreeWritePtr>> writes,
    bool incomplete_snapshot,
    const std::optional<std::string>& error) {
  LogReply("insert", pool, writes, incomplete_snapshot, error);
  if (incomplete_snapshot && !all_shards) {
    LOG(ERROR) << kLogPrefix << "insert retries with all shards";
    InsertWithSnapshot(std::move(op), pool, std::move(request),
                       /*all_shards=*/true);
    return;
  }
  if (error || incomplete_snapshot || !writes) {
    Fail(std::move(op), error.value_or(kSnapshotIncomplete));
    return;
  }
  sync_state_->AsyncCall(&OrchardSyncState::ApplyTreeWrites)
      .WithArgs(pool, std::move(*writes))
      .Then(base::BindOnce(&ZCashCoreTreeRunner::OnInsertWritesApplied,
                           weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::OnInsertWritesApplied(std::unique_ptr<Apply> op,
                                                bool applied) {
  if (!applied) {
    Fail(std::move(op), kInvalidWrites);
    return;
  }
  ApplyNextPool(std::move(op), /*begun=*/true);
}

// ---- Rewind ----------------------------------------------------------------

void ZCashCoreTreeRunner::Rewind(mojom::AccountIdPtr account_id,
                                 uint32_t rewind_block_height,
                                 std::string rewind_block_hash,
                                 ResultCallback callback) {
  auto op = std::make_unique<RewindOp>();
  op->account_id = std::move(account_id);
  op->height = rewind_block_height;
  op->hash = std::move(rewind_block_hash);
  op->pools.push_back(OrchardPool::kOrchard);
  if (IsZCashIronwoodEnabled()) {
    op->pools.push_back(OrchardPool::kIronwood);
  }
  op->callback = std::move(callback);
  Enqueue(base::BindOnce(&ZCashCoreTreeRunner::StartRewind,
                         weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::StartRewind(std::unique_ptr<RewindOp> op) {
  auto account_id = op->account_id.Clone();
  auto pools = op->pools;
  sync_state_->AsyncCall(&OrchardSyncState::BeginTreeOperation)
      .WithArgs(std::move(account_id), std::move(pools))
      .Then(base::BindOnce(&ZCashCoreTreeRunner::RewindNextPool,
                           weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::RewindNextPool(std::unique_ptr<RewindOp> op,
                                         bool begun) {
  if (!begun) {
    op->Fail(CoreError("tree operation already in progress"));
    Done();
    return;
  }
  if (op->next_pool == op->pools.size()) {
    auto account_id = op->account_id.Clone();
    sync_state_->AsyncCall(&OrchardSyncState::CommitRewind)
        .WithArgs(std::move(account_id), op->height, op->hash)
        .Then(base::BindOnce(
            [](base::WeakPtr<ZCashCoreTreeRunner> runner,
               ResultCallback callback,
               base::expected<OrchardStorage::Result, OrchardStorage::Error>
                   result) {
              std::move(callback).Run(std::move(result));
              if (runner) {
                runner->Done();
              }
            },
            weak_ptr_factory_.GetWeakPtr(), std::move(op->callback)));
    return;
  }
  const OrchardPool pool = op->pools[op->next_pool++];
  const uint32_t height = op->height;
  LOG(ERROR) << kLogPrefix << "truncate " << PoolName(pool) << " to " << height
             << ", " << (UseSnapshots() ? "snapshot" : "live");
  if (UseSnapshots()) {
    // Truncation rewrites the tree's tail; load everything.
    ZCashShardStoreImpl::ShardSelection shards;
    shards.all = true;
    sync_state_->AsyncCall(&OrchardSyncState::SnapshotTree)
        .WithArgs(pool, shards)
        .Then(base::BindOnce(&ZCashCoreTreeRunner::OnTruncateSnapshot,
                             weak_ptr_factory_.GetWeakPtr(), std::move(op),
                             pool));
    return;
  }
  core_->TreeTruncate(
      ZCashShardStoreImpl::TreeId(op->account_id, pool), height,
      base::BindOnce(&ZCashCoreTreeRunner::OnTreeTruncated,
                     weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::OnTreeTruncated(
    std::unique_ptr<RewindOp> op,
    bool existed,
    const std::optional<std::string>& error) {
  // As the in-process tree: only a failure matters, not whether the
  // checkpoint existed.
  if (error) {
    Fail(std::move(op), *error);
    return;
  }
  RewindNextPool(std::move(op), /*begun=*/true);
}

void ZCashCoreTreeRunner::OnTruncateSnapshot(
    std::unique_ptr<RewindOp> op,
    OrchardPool pool,
    mojom::ZCashCoreTreeSnapshotPtr snapshot) {
  if (!snapshot) {
    Fail(std::move(op), kSnapshotFailed);
    return;
  }
  LOG(ERROR) << kLogPrefix << "truncate " << PoolName(pool) << " sends "
             << Describe(*snapshot);
  const uint32_t height = op->height;
  core_->TreeTruncateWithSnapshot(
      std::move(snapshot), height,
      base::BindOnce(&ZCashCoreTreeRunner::OnTruncatedWithSnapshot,
                     weak_ptr_factory_.GetWeakPtr(), std::move(op), pool));
}

void ZCashCoreTreeRunner::OnTruncatedWithSnapshot(
    std::unique_ptr<RewindOp> op,
    OrchardPool pool,
    bool existed,
    std::optional<std::vector<mojom::ZCashCoreTreeWritePtr>> writes,
    bool incomplete_snapshot,
    const std::optional<std::string>& error) {
  LogReply("truncate", pool, writes, incomplete_snapshot, error);
  if (error || incomplete_snapshot || !writes) {
    Fail(std::move(op), error.value_or(kSnapshotIncomplete));
    return;
  }
  sync_state_->AsyncCall(&OrchardSyncState::ApplyTreeWrites)
      .WithArgs(pool, std::move(*writes))
      .Then(base::BindOnce(&ZCashCoreTreeRunner::OnTruncateWritesApplied,
                           weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::OnTruncateWritesApplied(std::unique_ptr<RewindOp> op,
                                                  bool applied) {
  if (!applied) {
    Fail(std::move(op), kInvalidWrites);
    return;
  }
  RewindNextPool(std::move(op), /*begun=*/true);
}

// ---- Witness ---------------------------------------------------------------

void ZCashCoreTreeRunner::CalculateWitness(OrchardPool pool,
                                           mojom::AccountIdPtr account_id,
                                           std::vector<OrchardInput> notes,
                                           uint32_t checkpoint,
                                           WitnessCallback callback) {
  if (pool == OrchardPool::kIronwood && !IsZCashIronwoodEnabled()) {
    std::move(callback).Run(std::vector<OrchardInput>());
    return;
  }
  auto op = std::make_unique<Witness>();
  op->pool = pool;
  op->account_id = std::move(account_id);
  op->notes = std::move(notes);
  op->checkpoint = checkpoint;
  op->callback = std::move(callback);
  Enqueue(base::BindOnce(&ZCashCoreTreeRunner::StartWitness,
                         weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::StartWitness(std::unique_ptr<Witness> op) {
  auto account_id = op->account_id.Clone();
  std::vector<OrchardPool> pools = {op->pool};
  sync_state_->AsyncCall(&OrchardSyncState::BeginTreeOperation)
      .WithArgs(std::move(account_id), std::move(pools))
      .Then(base::BindOnce(&ZCashCoreTreeRunner::WitnessNextNote,
                           weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::WitnessNextNote(std::unique_ptr<Witness> op,
                                          bool begun) {
  if (!begun) {
    op->Fail(CoreError("tree operation already in progress"));
    Done();
    return;
  }
  if (op->next_note == op->notes.size()) {
    // Read-only: drop whatever the core cached in the tree.
    sync_state_->AsyncCall(&OrchardSyncState::EndTreeOperation);
    std::move(op->callback).Run(std::move(op->notes));
    Done();
    return;
  }
  LOG(ERROR) << kLogPrefix << "witness " << PoolName(op->pool) << " note "
             << op->next_note + 1 << "/" << op->notes.size()
             << " at checkpoint " << op->checkpoint << ", "
             << (UseSnapshots() ? "snapshot" : "live");
  if (UseSnapshots()) {
    WitnessWithSnapshot(std::move(op), /*all_shards=*/false);
    return;
  }
  const auto& note = op->notes[op->next_note].note;
  const uint32_t position = note.orchard_commitment_tree_position;
  const uint32_t checkpoint = op->checkpoint;
  core_->TreeWitness(
      ZCashShardStoreImpl::TreeId(op->account_id, op->pool), position,
      checkpoint,
      base::BindOnce(&ZCashCoreTreeRunner::OnWitness,
                     weak_ptr_factory_.GetWeakPtr(), std::move(op)));
}

void ZCashCoreTreeRunner::OnWitness(
    std::unique_ptr<Witness> op,
    const std::optional<std::vector<std::vector<uint8_t>>>& path,
    const std::optional<std::string>& error) {
  if (!path) {
    Fail(std::move(op), error.value_or("Failed to calculate wittness"));
    return;
  }
  auto& input = op->notes[op->next_note++];
  OrchardNoteWitness witness;
  witness.position = input.note.orchard_commitment_tree_position;
  for (const auto& hash : *path) {
    if (hash.size() != kOrchardShardTreeHashSize) {
      Fail(std::move(op), "malformed witness");
      return;
    }
    auto& node = witness.merkle_path.emplace_back();
    base::span(node).copy_from(hash);
  }
  input.witness = std::move(witness);
  WitnessNextNote(std::move(op), /*begun=*/true);
}

// Loads the note's shard (and the last one, see ShardSelection); a witness
// reaching other shards gets them all on the retry.
void ZCashCoreTreeRunner::WitnessWithSnapshot(std::unique_ptr<Witness> op,
                                              bool all_shards) {
  const uint32_t position =
      op->notes[op->next_note].note.orchard_commitment_tree_position;
  ZCashShardStoreImpl::ShardSelection shards;
  shards.all = all_shards;
  shards.index = ShardOf(position);
  const OrchardPool pool = op->pool;
  sync_state_->AsyncCall(&OrchardSyncState::SnapshotTree)
      .WithArgs(pool, shards)
      .Then(base::BindOnce(&ZCashCoreTreeRunner::OnWitnessSnapshot,
                           weak_ptr_factory_.GetWeakPtr(), std::move(op),
                           all_shards));
}

void ZCashCoreTreeRunner::OnWitnessSnapshot(
    std::unique_ptr<Witness> op,
    bool all_shards,
    mojom::ZCashCoreTreeSnapshotPtr snapshot) {
  if (!snapshot) {
    Fail(std::move(op), kSnapshotFailed);
    return;
  }
  LOG(ERROR) << kLogPrefix << "witness " << PoolName(op->pool) << " sends "
             << Describe(*snapshot);
  const uint32_t position =
      op->notes[op->next_note].note.orchard_commitment_tree_position;
  const uint32_t checkpoint = op->checkpoint;
  core_->TreeWitnessWithSnapshot(
      std::move(snapshot), position, checkpoint,
      base::BindOnce(&ZCashCoreTreeRunner::OnWitnessWithSnapshot,
                     weak_ptr_factory_.GetWeakPtr(), std::move(op),
                     all_shards));
}

void ZCashCoreTreeRunner::OnWitnessWithSnapshot(
    std::unique_ptr<Witness> op,
    bool all_shards,
    const std::optional<std::vector<std::vector<uint8_t>>>& path,
    bool incomplete_snapshot,
    const std::optional<std::string>& error) {
  LOG(ERROR) << kLogPrefix << "witness " << PoolName(op->pool) << ": "
             << (incomplete_snapshot ? "snapshot incomplete"
                 : path              ? "path received"
                                     : "error " + error.value_or("?"));
  if (incomplete_snapshot && !all_shards) {
    LOG(ERROR) << kLogPrefix << "witness retries with all shards";
    WitnessWithSnapshot(std::move(op), /*all_shards=*/true);
    return;
  }
  if (incomplete_snapshot) {
    Fail(std::move(op), kSnapshotIncomplete);
    return;
  }
  OnWitness(std::move(op), path, error);
}

}  // namespace brave_wallet
