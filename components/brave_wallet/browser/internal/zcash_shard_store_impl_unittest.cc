// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/internal/zcash_shard_store_impl.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/files/scoped_temp_dir.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_storage.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/test_support/test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

constexpr uint8_t kLevel = 16;

mojom::ZCashCoreShardPtr Shard(uint32_t index, uint8_t fill) {
  return mojom::ZCashCoreShard::New(
      mojom::ZCashCoreShardAddress::New(kLevel, index), std::vector<uint8_t>(),
      std::vector<uint8_t>(8, fill));
}

mojom::ZCashCoreCheckpointPtr Checkpoint(uint32_t position) {
  return mojom::ZCashCoreCheckpoint::New(false, position,
                                         std::vector<uint32_t>());
}

mojom::ZCashCoreCheckpointEntryPtr Entry(uint32_t id, uint32_t position) {
  return mojom::ZCashCoreCheckpointEntry::New(id, Checkpoint(position));
}

std::vector<uint32_t> LoadedIndices(const mojom::ZCashCoreTreeSnapshot& s) {
  std::vector<uint32_t> result;
  for (const auto& shard : s.shards) {
    result.push_back(shard->address->index);
  }
  return result;
}

}  // namespace

class ZCashShardStoreImplTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    storage_ = std::make_unique<OrchardStorage>(
        temp_dir_.GetPath().AppendASCII("orchard.db"));
    ASSERT_TRUE(storage_->EnsureDbInit());
    account_id_ = MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                          mojom::KeyringId::kZCashMainnet,
                                          mojom::AccountKind::kDerived, 0);
    ASSERT_TRUE(storage_->RegisterAccount(account_id_, 100).has_value());
    store_ = std::make_unique<ZCashShardStoreImpl>(*storage_);
    store_->Bind(remote_.BindNewPipeAndPassReceiver());
  }

  void TearDown() override {
    remote_.reset();
    store_.reset();
    storage_.reset();
  }

  mojom::ZCashCoreTreeIdPtr Tree() {
    return ZCashShardStoreImpl::TreeId(account_id_, OrchardPool::kOrchard);
  }

  void Commit() {
    auto tx = storage_->Transactionally();
    ASSERT_TRUE(tx.has_value());
    ASSERT_TRUE(store_->Commit(OrchardPool::kOrchard).has_value());
    ASSERT_TRUE(tx->Commit().has_value());
    store_->End();
  }

  std::vector<uint32_t> StoredShardIndices() {
    std::vector<uint32_t> result;
    for (const auto& address :
         storage_->GetShardRoots(OrchardPool::kOrchard, account_id_, kLevel)
             .value()) {
      result.push_back(address.index);
    }
    return result;
  }

  // Shards 0-3, checkpoints 10-12 and a cap in storage.
  void StoreTree() {
    for (uint32_t i = 0; i < 4; ++i) {
      ASSERT_TRUE(
          storage_
              ->PutShard(OrchardPool::kOrchard, account_id_,
                         OrchardShard(OrchardShardAddress{kLevel, i},
                                      std::nullopt, {static_cast<uint8_t>(i)}))
              .has_value());
    }
    for (uint32_t id : {10u, 11u, 12u}) {
      ASSERT_TRUE(storage_
                      ->AddCheckpoint(OrchardPool::kOrchard, account_id_, id,
                                      OrchardCheckpoint(id, {}))
                      .has_value());
    }
    ASSERT_TRUE(storage_->PutCap(OrchardPool::kOrchard, account_id_, {1, 2, 3})
                    .has_value());
  }

  std::vector<uint32_t> StoredCheckpointIds() {
    std::vector<uint32_t> result;
    for (const auto& bundle :
         storage_->GetCheckpoints(OrchardPool::kOrchard, account_id_, 100)
             .value()) {
      result.push_back(bundle.checkpoint_id);
    }
    return result;
  }

  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir temp_dir_;
  std::unique_ptr<OrchardStorage> storage_;
  mojom::AccountIdPtr account_id_;
  std::unique_ptr<ZCashShardStoreImpl> store_;
  mojo::Remote<mojom::ZCashShardStore> remote_;
};

// Writes stay in memory until Commit(); reads see them.
TEST_F(ZCashShardStoreImplTest, WritesAreBufferedUntilCommit) {
  ASSERT_TRUE(store_->Begin(account_id_, {OrchardPool::kOrchard}));

  base::test::TestFuture<bool> put;
  remote_->PutShard(Tree(), Shard(0, 1), put.GetCallback());
  ASSERT_TRUE(put.Get());
  base::test::TestFuture<bool> add;
  remote_->AddCheckpoint(Tree(), 10, Checkpoint(5), add.GetCallback());
  ASSERT_TRUE(add.Get());

  base::test::TestFuture<bool, mojom::ZCashCoreShardPtr> shard;
  remote_->GetShard(Tree(), mojom::ZCashCoreShardAddress::New(kLevel, 0),
                    shard.GetCallback());
  ASSERT_TRUE(shard.Get<0>());
  ASSERT_TRUE(shard.Get<1>());
  EXPECT_EQ(shard.Get<1>()->data, std::vector<uint8_t>(8, 1));
  EXPECT_TRUE(StoredShardIndices().empty());
  EXPECT_TRUE(StoredCheckpointIds().empty());

  Commit();
  EXPECT_EQ(StoredShardIndices(), std::vector<uint32_t>({0}));
  EXPECT_EQ(StoredCheckpointIds(), std::vector<uint32_t>({10}));
}

TEST_F(ZCashShardStoreImplTest, EndDropsWrites) {
  ASSERT_TRUE(store_->Begin(account_id_, {OrchardPool::kOrchard}));
  base::test::TestFuture<bool> put;
  remote_->PutShard(Tree(), Shard(0, 1), put.GetCallback());
  ASSERT_TRUE(put.Get());
  store_->End();
  EXPECT_TRUE(StoredShardIndices().empty());
  EXPECT_FALSE(store_->Commit(OrchardPool::kOrchard).has_value());
}

// Truncation hides stored shards and checkpoints the way the storage would
// remove them (index/id >= the given one), and is applied on commit.
TEST_F(ZCashShardStoreImplTest, TruncationMatchesStorage) {
  for (uint32_t i = 0; i < 3; ++i) {
    ASSERT_TRUE(
        storage_
            ->PutShard(OrchardPool::kOrchard, account_id_,
                       OrchardShard(OrchardShardAddress{kLevel, i},
                                    std::nullopt, {static_cast<uint8_t>(i)}))
            .has_value());
  }
  for (uint32_t id : {10u, 11u, 12u}) {
    ASSERT_TRUE(storage_
                    ->AddCheckpoint(OrchardPool::kOrchard, account_id_, id,
                                    OrchardCheckpoint(id, {}))
                    .has_value());
  }
  ASSERT_TRUE(store_->Begin(account_id_, {OrchardPool::kOrchard}));

  base::test::TestFuture<bool> truncate;
  remote_->TruncateShards(Tree(), mojom::ZCashCoreShardAddress::New(kLevel, 1),
                          truncate.GetCallback());
  ASSERT_TRUE(truncate.Get());
  base::test::TestFuture<bool> put;
  remote_->PutShard(Tree(), Shard(1, 9), put.GetCallback());
  ASSERT_TRUE(put.Get());

  base::test::TestFuture<bool, std::vector<mojom::ZCashCoreShardAddressPtr>>
      roots;
  remote_->GetShardRoots(Tree(), kLevel, roots.GetCallback());
  ASSERT_TRUE(roots.Get<0>());
  ASSERT_EQ(roots.Get<1>().size(), 2u);
  EXPECT_EQ(roots.Get<1>()[1]->index, 1u);

  base::test::TestFuture<bool, mojom::ZCashCoreShardPtr> last;
  remote_->LastShard(Tree(), kLevel, last.GetCallback());
  ASSERT_TRUE(last.Get<1>());
  EXPECT_EQ(last.Get<1>()->data, std::vector<uint8_t>(8, 9));

  base::test::TestFuture<bool> truncate_checkpoints;
  remote_->TruncateCheckpoints(Tree(), 11, truncate_checkpoints.GetCallback());
  ASSERT_TRUE(truncate_checkpoints.Get());
  base::test::TestFuture<bool, mojom::ZCashCoreCheckpointEntryPtr> at_depth;
  remote_->CheckpointAtDepth(Tree(), 0, at_depth.GetCallback());
  ASSERT_TRUE(at_depth.Get<1>());
  EXPECT_EQ(at_depth.Get<1>()->id, 11u);
  base::test::TestFuture<bool, uint32_t> count;
  remote_->CheckpointCount(Tree(), count.GetCallback());
  EXPECT_EQ(count.Get<1>(), 2u);

  Commit();
  EXPECT_EQ(StoredShardIndices(), std::vector<uint32_t>({0, 1}));
  EXPECT_EQ(storage_
                ->GetShard(OrchardPool::kOrchard, account_id_,
                           OrchardShardAddress{kLevel, 1})
                .value()
                ->shard_data,
            std::vector<uint8_t>(8, 9));
  EXPECT_EQ(StoredCheckpointIds(), std::vector<uint32_t>({10, 11}));
}

// The truncation checkpoint is kept with its removed marks cleared, in the
// overlay and after commit.
TEST_F(ZCashShardStoreImplTest, TruncateCheckpointsKeepsTarget) {
  ASSERT_TRUE(storage_
                  ->AddCheckpoint(OrchardPool::kOrchard, account_id_, 10,
                                  OrchardCheckpoint(3, {1, 2}))
                  .has_value());
  ASSERT_TRUE(storage_
                  ->AddCheckpoint(OrchardPool::kOrchard, account_id_, 11,
                                  OrchardCheckpoint(4, {}))
                  .has_value());
  ASSERT_TRUE(store_->Begin(account_id_, {OrchardPool::kOrchard}));

  base::test::TestFuture<bool> truncate;
  remote_->TruncateCheckpoints(Tree(), 10, truncate.GetCallback());
  ASSERT_TRUE(truncate.Get());
  base::test::TestFuture<bool, mojom::ZCashCoreCheckpointPtr> checkpoint;
  remote_->GetCheckpoint(Tree(), 10, checkpoint.GetCallback());
  ASSERT_TRUE(checkpoint.Get<1>());
  EXPECT_TRUE(checkpoint.Get<1>()->marks_removed.empty());

  Commit();
  EXPECT_EQ(StoredCheckpointIds(), std::vector<uint32_t>({10}));
  auto stored =
      storage_->GetCheckpoint(OrchardPool::kOrchard, account_id_, 10).value();
  ASSERT_TRUE(stored);
  EXPECT_TRUE(stored->checkpoint.marks_removed.empty());
}

TEST_F(ZCashShardStoreImplTest, UpdateCheckpoint) {
  ASSERT_TRUE(storage_
                  ->AddCheckpoint(OrchardPool::kOrchard, account_id_, 10,
                                  OrchardCheckpoint(3, {}))
                  .has_value());
  ASSERT_TRUE(store_->Begin(account_id_, {OrchardPool::kOrchard}));

  auto updated =
      mojom::ZCashCoreCheckpoint::New(false, 3, std::vector<uint32_t>({1, 2}));
  base::test::TestFuture<bool, bool> update;
  remote_->UpdateCheckpoint(Tree(), 10, std::move(updated),
                            update.GetCallback());
  EXPECT_TRUE(update.Get<1>());
  base::test::TestFuture<bool, bool> missing;
  remote_->UpdateCheckpoint(Tree(), 99, Checkpoint(1), missing.GetCallback());
  EXPECT_TRUE(missing.Get<0>());
  EXPECT_FALSE(missing.Get<1>());

  Commit();
  auto stored =
      storage_->GetCheckpoint(OrchardPool::kOrchard, account_id_, 10).value();
  ASSERT_TRUE(stored);
  EXPECT_EQ(stored->checkpoint.marks_removed, std::vector<uint32_t>({1, 2}));
}

// Only the operation's trees are served; anything else is a bad message.
TEST_F(ZCashShardStoreImplTest, RejectsOtherTrees) {
  ASSERT_TRUE(store_->Begin(account_id_, {OrchardPool::kOrchard}));
  EXPECT_FALSE(store_->Begin(account_id_, {OrchardPool::kIronwood}));

  mojo::test::BadMessageObserver bad_message;
  remote_->GetCap(
      ZCashShardStoreImpl::TreeId(account_id_, OrchardPool::kIronwood),
      base::DoNothing());
  EXPECT_EQ(bad_message.WaitForBadMessage(), "unexpected shard tree");
}

// A snapshot lists every shard (stored or pending), loads the selected ones
// plus the last, and carries cap, checkpoints and retained checkpoints.
TEST_F(ZCashShardStoreImplTest, Snapshot) {
  StoreTree();
  ASSERT_TRUE(storage_->AddOrchardRetainedCheckpoint(11).has_value());
  ASSERT_TRUE(store_->Begin(account_id_, {OrchardPool::kOrchard}));

  ZCashShardStoreImpl::ShardSelection from;
  from.from_index = 2;
  auto snapshot = store_->Snapshot(OrchardPool::kOrchard, from);
  ASSERT_TRUE(snapshot);
  EXPECT_EQ(snapshot->shard_indices, std::vector<uint32_t>({0, 1, 2, 3}));
  EXPECT_EQ(LoadedIndices(*snapshot), std::vector<uint32_t>({2, 3}));
  EXPECT_EQ(snapshot->shards[0]->data, std::vector<uint8_t>({2}));
  EXPECT_EQ(snapshot->cap, std::vector<uint8_t>({1, 2, 3}));
  ASSERT_EQ(snapshot->checkpoints.size(), 3u);
  EXPECT_EQ(snapshot->checkpoints[2]->id, 12u);
  EXPECT_EQ(snapshot->retained, std::vector<uint32_t>({11}));
  EXPECT_TRUE(snapshot->persists_retained);

  ZCashShardStoreImpl::ShardSelection one;
  one.index = 0;
  EXPECT_EQ(LoadedIndices(*store_->Snapshot(OrchardPool::kOrchard, one)),
            std::vector<uint32_t>({0, 3}));
  ZCashShardStoreImpl::ShardSelection all;
  all.all = true;
  EXPECT_EQ(LoadedIndices(*store_->Snapshot(OrchardPool::kOrchard, all)),
            std::vector<uint32_t>({0, 1, 2, 3}));

  // Pending writes of the operation are part of it.
  base::test::TestFuture<bool> put;
  remote_->PutShard(Tree(), Shard(5, 7), put.GetCallback());
  ASSERT_TRUE(put.Get());
  snapshot = store_->Snapshot(OrchardPool::kOrchard, one);
  EXPECT_EQ(snapshot->shard_indices, std::vector<uint32_t>({0, 1, 2, 3, 5}));
  EXPECT_EQ(LoadedIndices(*snapshot), std::vector<uint32_t>({0, 5}));

  // Only for the operation's pools.
  EXPECT_FALSE(store_->Snapshot(OrchardPool::kIronwood, one));
}

// Writes of a snapshot call land in storage as the ZCashShardStore calls do
// (compare TruncationMatchesStorage).
TEST_F(ZCashShardStoreImplTest, ApplyWrites) {
  StoreTree();
  ASSERT_TRUE(store_->Begin(account_id_, {OrchardPool::kOrchard}));
  std::vector<mojom::ZCashCoreTreeWritePtr> writes;
  writes.push_back(mojom::ZCashCoreTreeWrite::NewTruncateShards(
      mojom::ZCashCoreShardAddress::New(kLevel, 1)));
  writes.push_back(mojom::ZCashCoreTreeWrite::NewPutShard(Shard(1, 9)));
  writes.push_back(mojom::ZCashCoreTreeWrite::NewPutCap({4, 5}));
  writes.push_back(mojom::ZCashCoreTreeWrite::NewTruncateCheckpoints(11));
  writes.push_back(mojom::ZCashCoreTreeWrite::NewAddCheckpoint(Entry(20, 7)));
  writes.push_back(
      mojom::ZCashCoreTreeWrite::NewUpdateCheckpoint(Entry(10, 3)));
  writes.push_back(mojom::ZCashCoreTreeWrite::NewRemoveCheckpoint(11));
  writes.push_back(mojom::ZCashCoreTreeWrite::NewAddRetainedCheckpoint(20));
  ASSERT_TRUE(store_->ApplyWrites(OrchardPool::kOrchard, writes));
  Commit();

  EXPECT_EQ(StoredShardIndices(), std::vector<uint32_t>({0, 1}));
  EXPECT_EQ(storage_
                ->GetShard(OrchardPool::kOrchard, account_id_,
                           OrchardShardAddress{kLevel, 1})
                .value()
                ->shard_data,
            std::vector<uint8_t>(8, 9));
  EXPECT_EQ(storage_->GetCap(OrchardPool::kOrchard, account_id_).value(),
            std::vector<uint8_t>({4, 5}));
  EXPECT_EQ(StoredCheckpointIds(), std::vector<uint32_t>({10, 20}));
  auto checkpoints =
      storage_->GetCheckpoints(OrchardPool::kOrchard, account_id_, 100).value();
  EXPECT_EQ(checkpoints[0].checkpoint.tree_state_position, 3u);
  EXPECT_EQ(storage_->GetOrchardRetainedCheckpoints().value(),
            std::vector<uint32_t>({20}));
}

// A write the store can't have asked for fails the whole call.
TEST_F(ZCashShardStoreImplTest, ApplyWritesRejectsInvalid) {
  StoreTree();
  ASSERT_TRUE(store_->Begin(account_id_, {OrchardPool::kOrchard}));
  auto apply = [&](mojom::ZCashCoreTreeWritePtr write) {
    std::vector<mojom::ZCashCoreTreeWritePtr> writes;
    writes.push_back(std::move(write));
    return store_->ApplyWrites(OrchardPool::kOrchard, writes);
  };
  auto wrong_level = Shard(0, 1);
  wrong_level->address->level = kLevel - 1;
  EXPECT_FALSE(
      apply(mojom::ZCashCoreTreeWrite::NewPutShard(std::move(wrong_level))));
  EXPECT_FALSE(apply(mojom::ZCashCoreTreeWrite::NewTruncateShards(
      mojom::ZCashCoreShardAddress::New(kLevel + 1, 0))));
  // UpdateCheckpoint is only recorded for an existing checkpoint.
  EXPECT_FALSE(
      apply(mojom::ZCashCoreTreeWrite::NewUpdateCheckpoint(Entry(99, 1))));
  auto bad_hash = Shard(0, 1);
  bad_hash->hash = {1, 2};
  EXPECT_FALSE(
      apply(mojom::ZCashCoreTreeWrite::NewPutShard(std::move(bad_hash))));
  EXPECT_FALSE(store_->ApplyWrites(OrchardPool::kIronwood, {}));
}

}  // namespace brave_wallet
