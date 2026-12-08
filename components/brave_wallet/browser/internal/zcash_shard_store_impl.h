// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ZCASH_SHARD_STORE_IMPL_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ZCASH_SHARD_STORE_IMPL_H_

#include <map>
#include <optional>
#include <set>
#include <string>

#include "base/memory/raw_ref.h"
#include "base/sequence_checker.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_shard_tree_types.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_storage.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "mojo/public/cpp/bindings/receiver.h"

namespace brave_wallet {

// Serves the wasm ZCash core's shard tree storage requests from
// OrchardStorage, on the OrchardSyncState sequence.
//
// Requests are only accepted for the trees of the operation started with
// Begin(). Reads go through to the database; writes are kept in memory until
// Commit(), which the caller runs inside the same database transaction as the
// rest of the operation (notes, nullifiers, reorg handling), or dropped with
// Abort(). No database transaction is held open while the core works.
class ZCashShardStoreImpl : public mojom::ZCashShardStore {
 public:
  explicit ZCashShardStoreImpl(OrchardStorage& storage);
  ZCashShardStoreImpl(const ZCashShardStoreImpl&) = delete;
  ZCashShardStoreImpl& operator=(const ZCashShardStoreImpl&) = delete;
  ~ZCashShardStoreImpl() override;

  void Bind(mojo::PendingReceiver<mojom::ZCashShardStore> receiver);

  // Starts an operation on `pools` of `account_id`. Fails if one is active.
  bool Begin(const mojom::AccountIdPtr& account_id,
             const std::vector<OrchardPool>& pools);
  bool HasOperation() const { return !trees_.empty(); }
  // Writes the pending changes of `pool` to storage. Call within a storage
  // transaction.
  base::expected<OrchardStorage::Result, OrchardStorage::Error> Commit(
      OrchardPool pool);
  // Ends the operation, dropping uncommitted changes.
  void End();

  static mojom::ZCashCoreTreeIdPtr TreeId(const mojom::AccountIdPtr& account_id,
                                          OrchardPool pool);

  // Snapshot mode, for a core that can't reach ZCashShardStore mid-call.

  // Shard root level of the core's trees (SHARD_HEIGHT in
  // zcash/rust/core/src/tree.rs).
  static constexpr uint8_t kShardLevel = 16;

  // The shards a snapshot loads besides the last one. Every shard's index is
  // listed regardless.
  struct ShardSelection {
    bool all = false;
    // Shards from this index on.
    std::optional<uint32_t> from_index;
    std::optional<uint32_t> index;
  };
  // The operation's `pool` tree as ZCashShardStore would serve it now.
  // nullptr without such an operation or on storage failure.
  mojom::ZCashCoreTreeSnapshotPtr Snapshot(OrchardPool pool,
                                           const ShardSelection& shards);
  // Applies a snapshot call's writes to the operation's `pool` tree, with the
  // effect the ZCashShardStore calls would have had. Returns false on an
  // invalid write, leaving the operation to be ended.
  bool ApplyWrites(OrchardPool pool,
                   const std::vector<mojom::ZCashCoreTreeWritePtr>& writes);

  // mojom::ZCashShardStore:
  void LastShard(mojom::ZCashCoreTreeIdPtr tree,
                 uint8_t shard_level,
                 LastShardCallback callback) override;
  void GetShard(mojom::ZCashCoreTreeIdPtr tree,
                mojom::ZCashCoreShardAddressPtr address,
                GetShardCallback callback) override;
  void PutShard(mojom::ZCashCoreTreeIdPtr tree,
                mojom::ZCashCoreShardPtr shard,
                PutShardCallback callback) override;
  void GetShardRoots(mojom::ZCashCoreTreeIdPtr tree,
                     uint8_t shard_level,
                     GetShardRootsCallback callback) override;
  void TruncateShards(mojom::ZCashCoreTreeIdPtr tree,
                      mojom::ZCashCoreShardAddressPtr address,
                      TruncateShardsCallback callback) override;
  void GetCap(mojom::ZCashCoreTreeIdPtr tree, GetCapCallback callback) override;
  void PutCap(mojom::ZCashCoreTreeIdPtr tree,
              const std::vector<uint8_t>& cap,
              PutCapCallback callback) override;
  void MinCheckpointId(mojom::ZCashCoreTreeIdPtr tree,
                       MinCheckpointIdCallback callback) override;
  void MaxCheckpointId(mojom::ZCashCoreTreeIdPtr tree,
                       MaxCheckpointIdCallback callback) override;
  void AddCheckpoint(mojom::ZCashCoreTreeIdPtr tree,
                     uint32_t id,
                     mojom::ZCashCoreCheckpointPtr checkpoint,
                     AddCheckpointCallback callback) override;
  void UpdateCheckpoint(mojom::ZCashCoreTreeIdPtr tree,
                        uint32_t id,
                        mojom::ZCashCoreCheckpointPtr checkpoint,
                        UpdateCheckpointCallback callback) override;
  void CheckpointCount(mojom::ZCashCoreTreeIdPtr tree,
                       CheckpointCountCallback callback) override;
  void CheckpointAtDepth(mojom::ZCashCoreTreeIdPtr tree,
                         uint32_t depth,
                         CheckpointAtDepthCallback callback) override;
  void GetCheckpoint(mojom::ZCashCoreTreeIdPtr tree,
                     uint32_t id,
                     GetCheckpointCallback callback) override;
  void RemoveCheckpoint(mojom::ZCashCoreTreeIdPtr tree,
                        uint32_t id,
                        RemoveCheckpointCallback callback) override;
  void TruncateCheckpoints(mojom::ZCashCoreTreeIdPtr tree,
                           uint32_t id,
                           TruncateCheckpointsCallback callback) override;
  void GetCheckpoints(mojom::ZCashCoreTreeIdPtr tree,
                      uint32_t limit,
                      GetCheckpointsCallback callback) override;
  void AddRetainedCheckpoint(mojom::ZCashCoreTreeIdPtr tree,
                             uint32_t id,
                             AddRetainedCheckpointCallback callback) override;
  void RemoveRetainedCheckpoint(
      mojom::ZCashCoreTreeIdPtr tree,
      uint32_t id,
      RemoveRetainedCheckpointCallback callback) override;
  void RetainedCheckpoints(mojom::ZCashCoreTreeIdPtr tree,
                           RetainedCheckpointsCallback callback) override;

 private:
  using Checkpoints = std::map<uint32_t, OrchardCheckpoint>;

  // Pending state of one tree during an operation.
  struct Tree {
    Tree();
    ~Tree();
    Tree(Tree&&);
    Tree& operator=(Tree&&);

    mojom::AccountIdPtr account_id;
    OrchardPool pool = OrchardPool::kOrchard;
    // Shards written during the operation, by index.
    std::map<uint32_t, OrchardShard> shards;
    // Stored shards with an index >= this are removed.
    std::optional<uint32_t> truncated_from;
    std::optional<OrchardShardTreeCap> cap;
    // All checkpoints, loaded on first use, and as stored.
    std::optional<Checkpoints> checkpoints;
    Checkpoints stored_checkpoints;
    std::optional<std::set<uint32_t>> retained;
    std::set<uint32_t> stored_retained;
  };

  // The operation's tree for `id`; reports a bad message otherwise.
  Tree* FindTree(const mojom::ZCashCoreTreeIdPtr& id);
  Tree* FindPoolTree(OrchardPool pool);
  bool ApplyWrite(Tree& tree, const mojom::ZCashCoreTreeWrite& write);
  bool LoadCheckpoints(Tree& tree);
  bool LoadRetained(Tree& tree);
  base::expected<std::optional<OrchardShard>, OrchardStorage::Error> ReadShard(
      Tree& tree,
      const OrchardShardAddress& address);
  base::expected<std::set<uint32_t>, OrchardStorage::Error> ShardIndices(
      Tree& tree,
      uint8_t shard_level);

  raw_ref<OrchardStorage> storage_;
  std::map<std::string, Tree> trees_;
  mojo::Receiver<mojom::ZCashShardStore> receiver_{this};

  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ZCASH_SHARD_STORE_IMPL_H_
