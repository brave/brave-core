// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/internal/zcash_shard_store_impl.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/containers/to_vector.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/types/expected_macros.h"
#include "mojo/public/cpp/bindings/message.h"

namespace brave_wallet {

namespace {

// Far above any real shard (a full 2^16-leaf shard is ~2MB).
constexpr size_t kMaxShardDataSize = 16 * 1024 * 1024;
constexpr size_t kMaxMarksRemoved = 1 << 20;
// Checkpoints are pruned to a few hundred; load them all.
constexpr size_t kAllCheckpoints = 1 << 30;

mojom::ZCashCorePool ToMojomPool(OrchardPool pool) {
  return pool == OrchardPool::kIronwood ? mojom::ZCashCorePool::kIronwood
                                        : mojom::ZCashCorePool::kOrchard;
}

std::string TreeKey(const std::string& account_key, mojom::ZCashCorePool pool) {
  return base::StrCat(
      {account_key, ":", base::NumberToString(static_cast<int>(pool))});
}

OrchardCheckpoint CopyCheckpoint(const OrchardCheckpoint& checkpoint) {
  return OrchardCheckpoint(checkpoint.tree_state_position,
                           checkpoint.marks_removed);
}

mojom::ZCashCoreShardPtr ToMojom(const OrchardShard& shard) {
  auto result = mojom::ZCashCoreShard::New();
  result->address = mojom::ZCashCoreShardAddress::New(shard.address.level,
                                                      shard.address.index);
  if (shard.root_hash) {
    result->hash = base::ToVector(*shard.root_hash);
  }
  result->data = shard.shard_data;
  return result;
}

std::optional<OrchardShard> FromMojom(const mojom::ZCashCoreShard& shard) {
  if (shard.data.size() > kMaxShardDataSize ||
      (!shard.hash.empty() && shard.hash.size() != kOrchardShardTreeHashSize)) {
    return std::nullopt;
  }
  std::optional<OrchardShardRootHash> hash;
  if (!shard.hash.empty()) {
    hash.emplace();
    base::span(*hash).copy_from(shard.hash);
  }
  return OrchardShard(
      OrchardShardAddress{shard.address->level, shard.address->index}, hash,
      shard.data);
}

mojom::ZCashCoreCheckpointPtr ToMojom(const OrchardCheckpoint& checkpoint) {
  return mojom::ZCashCoreCheckpoint::New(
      !checkpoint.tree_state_position.has_value(),
      checkpoint.tree_state_position.value_or(0), checkpoint.marks_removed);
}

std::optional<OrchardCheckpoint> FromMojom(
    const mojom::ZCashCoreCheckpoint& checkpoint) {
  if (checkpoint.marks_removed.size() > kMaxMarksRemoved) {
    return std::nullopt;
  }
  return OrchardCheckpoint(
      checkpoint.empty ? CheckpointTreeState() : checkpoint.position,
      checkpoint.marks_removed);
}

}  // namespace

ZCashShardStoreImpl::Tree::Tree() = default;
ZCashShardStoreImpl::Tree::~Tree() = default;
ZCashShardStoreImpl::Tree::Tree(Tree&&) = default;
ZCashShardStoreImpl::Tree& ZCashShardStoreImpl::Tree::operator=(Tree&&) =
    default;

ZCashShardStoreImpl::ZCashShardStoreImpl(OrchardStorage& storage)
    : storage_(storage) {
  DETACH_FROM_SEQUENCE(sequence_checker_);
}

ZCashShardStoreImpl::~ZCashShardStoreImpl() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

void ZCashShardStoreImpl::Bind(
    mojo::PendingReceiver<mojom::ZCashShardStore> receiver) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

// static
mojom::ZCashCoreTreeIdPtr ZCashShardStoreImpl::TreeId(
    const mojom::AccountIdPtr& account_id,
    OrchardPool pool) {
  return mojom::ZCashCoreTreeId::New(account_id->unique_key, ToMojomPool(pool));
}

bool ZCashShardStoreImpl::Begin(const mojom::AccountIdPtr& account_id,
                                const std::vector<OrchardPool>& pools) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (HasOperation() || pools.empty()) {
    return false;
  }
  for (OrchardPool pool : pools) {
    Tree tree;
    tree.account_id = account_id.Clone();
    tree.pool = pool;
    trees_.emplace(TreeKey(account_id->unique_key, ToMojomPool(pool)),
                   std::move(tree));
  }
  return true;
}

void ZCashShardStoreImpl::End() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  trees_.clear();
}

ZCashShardStoreImpl::Tree* ZCashShardStoreImpl::FindTree(
    const mojom::ZCashCoreTreeIdPtr& id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto it = trees_.find(TreeKey(id->account_key, id->pool));
  if (it == trees_.end()) {
    // The core only touches the tree of the call it is serving.
    receiver_.ReportBadMessage("unexpected shard tree");
    return nullptr;
  }
  return &it->second;
}

bool ZCashShardStoreImpl::LoadCheckpoints(Tree& tree) {
  if (tree.checkpoints) {
    return true;
  }
  auto stored =
      storage_->GetCheckpoints(tree.pool, tree.account_id, kAllCheckpoints);
  if (!stored.has_value()) {
    return false;
  }
  Checkpoints checkpoints;
  for (auto& bundle : *stored) {
    tree.stored_checkpoints.emplace(bundle.checkpoint_id,
                                    CopyCheckpoint(bundle.checkpoint));
    checkpoints.emplace(bundle.checkpoint_id, std::move(bundle.checkpoint));
  }
  tree.checkpoints = std::move(checkpoints);
  return true;
}

bool ZCashShardStoreImpl::LoadRetained(Tree& tree) {
  if (tree.retained) {
    return true;
  }
  tree.retained.emplace();
  // Only persisted for the Orchard pool.
  if (tree.pool != OrchardPool::kOrchard) {
    return true;
  }
  auto stored = storage_->GetOrchardRetainedCheckpoints();
  if (!stored.has_value()) {
    tree.retained.reset();
    return false;
  }
  tree.stored_retained.insert(stored->begin(), stored->end());
  tree.retained = tree.stored_retained;
  return true;
}

base::expected<std::optional<OrchardShard>, OrchardStorage::Error>
ZCashShardStoreImpl::ReadShard(Tree& tree, const OrchardShardAddress& address) {
  if (auto it = tree.shards.find(address.index); it != tree.shards.end()) {
    return OrchardShard(it->second.address, it->second.root_hash,
                        it->second.shard_data);
  }
  if (tree.truncated_from && address.index >= *tree.truncated_from) {
    return std::nullopt;
  }
  return storage_->GetShard(tree.pool, tree.account_id, address);
}

base::expected<std::set<uint32_t>, OrchardStorage::Error>
ZCashShardStoreImpl::ShardIndices(Tree& tree, uint8_t shard_level) {
  ASSIGN_OR_RETURN(auto stored, storage_->GetShardRoots(
                                    tree.pool, tree.account_id, shard_level));
  std::set<uint32_t> indices;
  for (const auto& address : stored) {
    if (!tree.truncated_from || address.index < *tree.truncated_from) {
      indices.insert(address.index);
    }
  }
  for (const auto& [index, shard] : tree.shards) {
    indices.insert(index);
  }
  return indices;
}

ZCashShardStoreImpl::Tree* ZCashShardStoreImpl::FindPoolTree(OrchardPool pool) {
  for (auto& [key, tree] : trees_) {
    if (tree.pool == pool) {
      return &tree;
    }
  }
  return nullptr;
}

mojom::ZCashCoreTreeSnapshotPtr ZCashShardStoreImpl::Snapshot(
    OrchardPool pool,
    const ShardSelection& selection) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Tree* tree = FindPoolTree(pool);
  if (!tree || !LoadCheckpoints(*tree) || !LoadRetained(*tree)) {
    return nullptr;
  }
  auto indices = ShardIndices(*tree, kShardLevel);
  if (!indices.has_value()) {
    return nullptr;
  }
  auto snapshot = mojom::ZCashCoreTreeSnapshot::New();
  snapshot->shard_indices.assign(indices->begin(), indices->end());
  const std::optional<uint32_t> last =
      indices->empty() ? std::nullopt : std::optional(*indices->rbegin());
  for (uint32_t index : *indices) {
    const bool load = selection.all || index == last ||
                      index == selection.index ||
                      (selection.from_index && index >= *selection.from_index);
    if (!load) {
      continue;
    }
    auto shard = ReadShard(*tree, OrchardShardAddress{kShardLevel, index});
    if (!shard.has_value() || !*shard) {
      // Listed but unreadable.
      return nullptr;
    }
    snapshot->shards.push_back(ToMojom(**shard));
  }
  if (tree->cap) {
    snapshot->cap = *tree->cap;
  } else {
    auto cap = storage_->GetCap(tree->pool, tree->account_id);
    if (!cap.has_value()) {
      return nullptr;
    }
    snapshot->cap = std::move(*cap);
  }
  for (const auto& [id, checkpoint] : *tree->checkpoints) {
    snapshot->checkpoints.push_back(
        mojom::ZCashCoreCheckpointEntry::New(id, ToMojom(checkpoint)));
  }
  snapshot->retained.assign(tree->retained->begin(), tree->retained->end());
  snapshot->persists_retained = tree->pool == OrchardPool::kOrchard;
  return snapshot;
}

bool ZCashShardStoreImpl::ApplyWrites(
    OrchardPool pool,
    const std::vector<mojom::ZCashCoreTreeWritePtr>& writes) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Tree* tree = FindPoolTree(pool);
  if (!tree || !LoadCheckpoints(*tree) || !LoadRetained(*tree)) {
    return false;
  }
  for (const auto& write : writes) {
    if (!ApplyWrite(*tree, *write)) {
      return false;
    }
  }
  return true;
}

// Same effect as the ZCashShardStore method of the same name.
bool ZCashShardStoreImpl::ApplyWrite(Tree& tree,
                                     const mojom::ZCashCoreTreeWrite& write) {
  using Tag = mojom::ZCashCoreTreeWrite::Tag;
  switch (write.which()) {
    case Tag::kPutShard: {
      const auto& shard = *write.get_put_shard();
      auto value = FromMojom(shard);
      if (!value || shard.address->level != kShardLevel) {
        return false;
      }
      const uint32_t index = value->address.index;
      tree.shards.insert_or_assign(index, std::move(*value));
      return true;
    }
    case Tag::kTruncateShards: {
      const auto& address = *write.get_truncate_shards();
      if (address.level != kShardLevel) {
        return false;
      }
      tree.truncated_from = tree.truncated_from
                                ? std::min(*tree.truncated_from, address.index)
                                : address.index;
      tree.shards.erase(tree.shards.lower_bound(address.index),
                        tree.shards.end());
      return true;
    }
    case Tag::kPutCap:
      if (write.get_put_cap().size() > kMaxShardDataSize) {
        return false;
      }
      tree.cap = write.get_put_cap();
      return true;
    case Tag::kAddCheckpoint: {
      const auto& entry = *write.get_add_checkpoint();
      auto value = FromMojom(*entry.checkpoint);
      if (!value) {
        return false;
      }
      tree.checkpoints->insert_or_assign(entry.id, std::move(*value));
      return true;
    }
    case Tag::kUpdateCheckpoint: {
      const auto& entry = *write.get_update_checkpoint();
      auto value = FromMojom(*entry.checkpoint);
      auto it = tree.checkpoints->find(entry.id);
      if (!value || it == tree.checkpoints->end()) {
        return false;
      }
      it->second = std::move(*value);
      return true;
    }
    case Tag::kRemoveCheckpoint:
      tree.checkpoints->erase(write.get_remove_checkpoint());
      return true;
    case Tag::kTruncateCheckpoints: {
      const uint32_t id = write.get_truncate_checkpoints();
      tree.checkpoints->erase(tree.checkpoints->upper_bound(id),
                              tree.checkpoints->end());
      if (auto it = tree.checkpoints->find(id); it != tree.checkpoints->end()) {
        it->second.marks_removed.clear();
      }
      return true;
    }
    case Tag::kAddRetainedCheckpoint:
      if (tree.pool == OrchardPool::kOrchard) {
        tree.retained->insert(write.get_add_retained_checkpoint());
      }
      return true;
    case Tag::kRemoveRetainedCheckpoint:
      tree.retained->erase(write.get_remove_retained_checkpoint());
      return true;
  }
  return false;
}

base::expected<OrchardStorage::Result, OrchardStorage::Error>
ZCashShardStoreImpl::Commit(OrchardPool pool) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Tree* tree = FindPoolTree(pool);
  if (!tree) {
    return base::unexpected(OrchardStorage::Error{
        OrchardStorage::ErrorCode::kInternalError, "no tree operation"});
  }

  auto check =
      [](base::expected<OrchardStorage::Result, OrchardStorage::Error> result)
      -> base::expected<OrchardStorage::Result, OrchardStorage::Error> {
    if (!result.has_value()) {
      return result;
    }
    if (result.value() != OrchardStorage::Result::kSuccess) {
      return base::unexpected(OrchardStorage::Error{
          OrchardStorage::ErrorCode::kInternalError, "shard tree write"});
    }
    return result;
  };

  if (tree->truncated_from) {
    RETURN_IF_ERROR(check(storage_->TruncateShards(tree->pool, tree->account_id,
                                                   *tree->truncated_from)));
  }
  for (const auto& [index, shard] : tree->shards) {
    RETURN_IF_ERROR(check(storage_->PutShard(
        tree->pool, tree->account_id,
        OrchardShard(shard.address, shard.root_hash, shard.shard_data))));
  }
  if (tree->cap) {
    RETURN_IF_ERROR(
        check(storage_->PutCap(tree->pool, tree->account_id, *tree->cap)));
  }
  if (tree->checkpoints) {
    for (const auto& [id, checkpoint] : tree->stored_checkpoints) {
      if (!tree->checkpoints->contains(id)) {
        RETURN_IF_ERROR(check(
            storage_->RemoveCheckpoint(tree->pool, tree->account_id, id)));
      }
    }
    for (const auto& [id, checkpoint] : *tree->checkpoints) {
      auto stored = tree->stored_checkpoints.find(id);
      if (stored == tree->stored_checkpoints.end()) {
        RETURN_IF_ERROR(check(storage_->AddCheckpoint(
            tree->pool, tree->account_id, id, CopyCheckpoint(checkpoint))));
      } else if (!(stored->second == checkpoint)) {
        RETURN_IF_ERROR(check(storage_->UpdateCheckpoint(
            tree->pool, tree->account_id, id, CopyCheckpoint(checkpoint))));
      }
    }
  }
  if (tree->retained && tree->pool == OrchardPool::kOrchard) {
    for (uint32_t id : tree->stored_retained) {
      if (!tree->retained->contains(id)) {
        RETURN_IF_ERROR(check(storage_->RemoveOrchardRetainedCheckpoint(id)));
      }
    }
    for (uint32_t id : *tree->retained) {
      if (!tree->stored_retained.contains(id)) {
        RETURN_IF_ERROR(check(storage_->AddOrchardRetainedCheckpoint(id)));
      }
    }
  }
  return base::ok(OrchardStorage::Result::kSuccess);
}

void ZCashShardStoreImpl::LastShard(mojom::ZCashCoreTreeIdPtr id,
                                    uint8_t shard_level,
                                    LastShardCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  auto indices = ShardIndices(*tree, shard_level);
  if (!indices.has_value()) {
    std::move(callback).Run(false, nullptr);
    return;
  }
  if (indices->empty()) {
    std::move(callback).Run(true, nullptr);
    return;
  }
  auto shard =
      ReadShard(*tree, OrchardShardAddress{shard_level, *indices->rbegin()});
  if (!shard.has_value()) {
    std::move(callback).Run(false, nullptr);
    return;
  }
  std::move(callback).Run(true, *shard ? ToMojom(**shard) : nullptr);
}

void ZCashShardStoreImpl::GetShard(mojom::ZCashCoreTreeIdPtr id,
                                   mojom::ZCashCoreShardAddressPtr address,
                                   GetShardCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  auto shard =
      ReadShard(*tree, OrchardShardAddress{address->level, address->index});
  if (!shard.has_value()) {
    std::move(callback).Run(false, nullptr);
    return;
  }
  std::move(callback).Run(true, *shard ? ToMojom(**shard) : nullptr);
}

void ZCashShardStoreImpl::PutShard(mojom::ZCashCoreTreeIdPtr id,
                                   mojom::ZCashCoreShardPtr shard,
                                   PutShardCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  auto value = FromMojom(*shard);
  if (!value) {
    receiver_.ReportBadMessage("invalid shard");
    return;
  }
  const uint32_t index = value->address.index;
  tree->shards.insert_or_assign(index, std::move(*value));
  std::move(callback).Run(true);
}

void ZCashShardStoreImpl::GetShardRoots(mojom::ZCashCoreTreeIdPtr id,
                                        uint8_t shard_level,
                                        GetShardRootsCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  auto indices = ShardIndices(*tree, shard_level);
  std::vector<mojom::ZCashCoreShardAddressPtr> roots;
  if (!indices.has_value()) {
    std::move(callback).Run(false, std::move(roots));
    return;
  }
  for (uint32_t index : *indices) {
    roots.push_back(mojom::ZCashCoreShardAddress::New(shard_level, index));
  }
  std::move(callback).Run(true, std::move(roots));
}

void ZCashShardStoreImpl::TruncateShards(
    mojom::ZCashCoreTreeIdPtr id,
    mojom::ZCashCoreShardAddressPtr address,
    TruncateShardsCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  const uint32_t from = address->index;
  tree->truncated_from =
      tree->truncated_from ? std::min(*tree->truncated_from, from) : from;
  tree->shards.erase(tree->shards.lower_bound(from), tree->shards.end());
  std::move(callback).Run(true);
}

void ZCashShardStoreImpl::GetCap(mojom::ZCashCoreTreeIdPtr id,
                                 GetCapCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (tree->cap) {
    std::move(callback).Run(true, *tree->cap);
    return;
  }
  auto cap = storage_->GetCap(tree->pool, tree->account_id);
  if (!cap.has_value()) {
    std::move(callback).Run(false, std::nullopt);
    return;
  }
  std::move(callback).Run(true, std::move(*cap));
}

void ZCashShardStoreImpl::PutCap(mojom::ZCashCoreTreeIdPtr id,
                                 const std::vector<uint8_t>& cap,
                                 PutCapCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (cap.size() > kMaxShardDataSize) {
    receiver_.ReportBadMessage("invalid cap");
    return;
  }
  tree->cap = cap;
  std::move(callback).Run(true);
}

void ZCashShardStoreImpl::MinCheckpointId(mojom::ZCashCoreTreeIdPtr id,
                                          MinCheckpointIdCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false, std::nullopt);
    return;
  }
  std::move(callback).Run(
      true, tree->checkpoints->empty()
                ? std::nullopt
                : std::optional<uint32_t>(tree->checkpoints->begin()->first));
}

void ZCashShardStoreImpl::MaxCheckpointId(mojom::ZCashCoreTreeIdPtr id,
                                          MaxCheckpointIdCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false, std::nullopt);
    return;
  }
  std::move(callback).Run(
      true, tree->checkpoints->empty()
                ? std::nullopt
                : std::optional<uint32_t>(tree->checkpoints->rbegin()->first));
}

void ZCashShardStoreImpl::AddCheckpoint(
    mojom::ZCashCoreTreeIdPtr id,
    uint32_t checkpoint_id,
    mojom::ZCashCoreCheckpointPtr checkpoint,
    AddCheckpointCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  auto value = FromMojom(*checkpoint);
  if (!value) {
    receiver_.ReportBadMessage("invalid checkpoint");
    return;
  }
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false);
    return;
  }
  tree->checkpoints->insert_or_assign(checkpoint_id, std::move(*value));
  std::move(callback).Run(true);
}

void ZCashShardStoreImpl::UpdateCheckpoint(
    mojom::ZCashCoreTreeIdPtr id,
    uint32_t checkpoint_id,
    mojom::ZCashCoreCheckpointPtr checkpoint,
    UpdateCheckpointCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  auto value = FromMojom(*checkpoint);
  if (!value) {
    receiver_.ReportBadMessage("invalid checkpoint");
    return;
  }
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false, false);
    return;
  }
  auto it = tree->checkpoints->find(checkpoint_id);
  if (it == tree->checkpoints->end()) {
    std::move(callback).Run(true, false);
    return;
  }
  it->second = std::move(*value);
  std::move(callback).Run(true, true);
}

void ZCashShardStoreImpl::CheckpointCount(mojom::ZCashCoreTreeIdPtr id,
                                          CheckpointCountCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false, 0);
    return;
  }
  std::move(callback).Run(
      true, base::checked_cast<uint32_t>(tree->checkpoints->size()));
}

void ZCashShardStoreImpl::CheckpointAtDepth(
    mojom::ZCashCoreTreeIdPtr id,
    uint32_t depth,
    CheckpointAtDepthCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false, nullptr);
    return;
  }
  // Depth 0 is the most recent checkpoint.
  if (depth >= tree->checkpoints->size()) {
    std::move(callback).Run(true, nullptr);
    return;
  }
  auto it = std::next(tree->checkpoints->rbegin(), depth);
  std::move(callback).Run(true, mojom::ZCashCoreCheckpointEntry::New(
                                    it->first, ToMojom(it->second)));
}

void ZCashShardStoreImpl::GetCheckpoint(mojom::ZCashCoreTreeIdPtr id,
                                        uint32_t checkpoint_id,
                                        GetCheckpointCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false, nullptr);
    return;
  }
  auto it = tree->checkpoints->find(checkpoint_id);
  std::move(callback).Run(
      true, it == tree->checkpoints->end() ? nullptr : ToMojom(it->second));
}

void ZCashShardStoreImpl::RemoveCheckpoint(mojom::ZCashCoreTreeIdPtr id,
                                           uint32_t checkpoint_id,
                                           RemoveCheckpointCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false);
    return;
  }
  tree->checkpoints->erase(checkpoint_id);
  std::move(callback).Run(true);
}

void ZCashShardStoreImpl::TruncateCheckpoints(
    mojom::ZCashCoreTreeIdPtr id,
    uint32_t checkpoint_id,
    TruncateCheckpointsCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false);
    return;
  }
  // As OrchardStorage::TruncateCheckpoints: removes ids > `checkpoint_id`
  // and clears the removed marks of `checkpoint_id`.
  tree->checkpoints->erase(tree->checkpoints->upper_bound(checkpoint_id),
                           tree->checkpoints->end());
  if (auto it = tree->checkpoints->find(checkpoint_id);
      it != tree->checkpoints->end()) {
    it->second.marks_removed.clear();
  }
  std::move(callback).Run(true);
}

void ZCashShardStoreImpl::GetCheckpoints(mojom::ZCashCoreTreeIdPtr id,
                                         uint32_t limit,
                                         GetCheckpointsCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  std::vector<mojom::ZCashCoreCheckpointEntryPtr> result;
  if (!LoadCheckpoints(*tree)) {
    std::move(callback).Run(false, std::move(result));
    return;
  }
  for (const auto& [checkpoint_id, checkpoint] : *tree->checkpoints) {
    if (result.size() >= limit) {
      break;
    }
    result.push_back(mojom::ZCashCoreCheckpointEntry::New(checkpoint_id,
                                                          ToMojom(checkpoint)));
  }
  std::move(callback).Run(true, std::move(result));
}

void ZCashShardStoreImpl::AddRetainedCheckpoint(
    mojom::ZCashCoreTreeIdPtr id,
    uint32_t checkpoint_id,
    AddRetainedCheckpointCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadRetained(*tree)) {
    std::move(callback).Run(false);
    return;
  }
  if (tree->pool == OrchardPool::kOrchard) {
    tree->retained->insert(checkpoint_id);
  }
  std::move(callback).Run(true);
}

void ZCashShardStoreImpl::RemoveRetainedCheckpoint(
    mojom::ZCashCoreTreeIdPtr id,
    uint32_t checkpoint_id,
    RemoveRetainedCheckpointCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadRetained(*tree)) {
    std::move(callback).Run(false);
    return;
  }
  tree->retained->erase(checkpoint_id);
  std::move(callback).Run(true);
}

void ZCashShardStoreImpl::RetainedCheckpoints(
    mojom::ZCashCoreTreeIdPtr id,
    RetainedCheckpointsCallback callback) {
  auto* tree = FindTree(id);
  if (!tree) {
    return;
  }
  if (!LoadRetained(*tree)) {
    std::move(callback).Run(false, {});
    return;
  }
  std::move(callback).Run(true, std::vector<uint32_t>(tree->retained->begin(),
                                                      tree->retained->end()));
}

}  // namespace brave_wallet
