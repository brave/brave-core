// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! `ShardStore` on top of an external record storage.
//!
//! The wallet keeps shards and checkpoints in its own database. A
//! `ShardStoreBackend` exposes that database with plain records (serialized
//! shards, checkpoint positions); `BackendShardStore` does the conversion to
//! the `shardtree` types. Backends: the C++ delegate (cxx) and the browser
//! process reached over mojo (wasm).

use std::collections::BTreeSet;
use std::io::Cursor;
use std::sync::Arc;

use incrementalmerkletree::{Address, Level, Position};
use orchard::tree::MerkleHashOrchard;
use shardtree::store::{Checkpoint, ShardStore, TreeState};
use shardtree::{LocatedPrunableTree, LocatedTree, PrunableTree, RetentionFlags};
use zcash_client_backend::serialization::shardtree::{read_shard, write_shard};
use zcash_primitives::merkle_tree::HashSer;
use zcash_protocol::consensus::BlockHeight;

use crate::Error;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct ShardAddress {
    pub level: u8,
    pub index: u32,
}

/// A serialized shard: `data` is the `write_shard` encoding, `hash` the
/// (possibly empty) serialized root annotation.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct ShardRecord {
    pub address: ShardAddress,
    pub hash: Vec<u8>,
    pub data: Vec<u8>,
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct CheckpointRecord {
    pub empty: bool,
    pub position: u32,
    pub marks_removed: Vec<u32>,
}

/// Failure reported by the backend (storage error, transport error).
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct BackendError;

pub type BackendResult<T> = Result<T, BackendError>;

/// Record-level storage for one account and pool. Mirrors the operations of
/// `shardtree::store::ShardStore`.
pub trait ShardStoreBackend {
    fn last_shard(&self, shard_level: u8) -> BackendResult<Option<ShardRecord>>;
    fn get_shard(&self, address: &ShardAddress) -> BackendResult<Option<ShardRecord>>;
    fn put_shard(&self, shard: &ShardRecord) -> BackendResult<()>;
    fn get_shard_roots(&self, shard_level: u8) -> BackendResult<Vec<ShardAddress>>;
    /// Removes the shard at `address` and every shard after it.
    fn truncate_shards(&self, address: &ShardAddress) -> BackendResult<()>;
    fn get_cap(&self) -> BackendResult<Option<Vec<u8>>>;
    fn put_cap(&self, data: &[u8]) -> BackendResult<()>;
    fn min_checkpoint_id(&self) -> BackendResult<Option<u32>>;
    fn max_checkpoint_id(&self) -> BackendResult<Option<u32>>;
    fn add_checkpoint(&self, id: u32, checkpoint: &CheckpointRecord) -> BackendResult<()>;
    /// Returns whether the checkpoint existed.
    fn update_checkpoint(&self, id: u32, checkpoint: &CheckpointRecord) -> BackendResult<bool>;
    fn checkpoint_count(&self) -> BackendResult<usize>;
    fn checkpoint_at_depth(&self, depth: usize) -> BackendResult<Option<(u32, CheckpointRecord)>>;
    fn get_checkpoint(&self, id: u32) -> BackendResult<Option<CheckpointRecord>>;
    fn remove_checkpoint(&self, id: u32) -> BackendResult<()>;
    /// Removes checkpoints with id > `id` and clears `marks_removed` of the
    /// checkpoint `id`.
    fn truncate_checkpoints(&self, id: u32) -> BackendResult<()>;
    /// The `limit` oldest checkpoints, in ascending id order.
    fn get_checkpoints(&self, limit: usize) -> BackendResult<Vec<(u32, CheckpointRecord)>>;
    fn add_retained_checkpoint(&self, id: u32) -> BackendResult<()>;
    fn remove_retained_checkpoint(&self, id: u32) -> BackendResult<()>;
    fn retained_checkpoints(&self) -> BackendResult<Vec<u32>>;
}

/// Lets a store borrow its backend, so the caller keeps it (e.g. to collect
/// the writes of a snapshot backend afterwards).
impl<B: ShardStoreBackend + ?Sized> ShardStoreBackend for &B {
    fn last_shard(&self, shard_level: u8) -> BackendResult<Option<ShardRecord>> {
        (**self).last_shard(shard_level)
    }
    fn get_shard(&self, address: &ShardAddress) -> BackendResult<Option<ShardRecord>> {
        (**self).get_shard(address)
    }
    fn put_shard(&self, shard: &ShardRecord) -> BackendResult<()> {
        (**self).put_shard(shard)
    }
    fn get_shard_roots(&self, shard_level: u8) -> BackendResult<Vec<ShardAddress>> {
        (**self).get_shard_roots(shard_level)
    }
    fn truncate_shards(&self, address: &ShardAddress) -> BackendResult<()> {
        (**self).truncate_shards(address)
    }
    fn get_cap(&self) -> BackendResult<Option<Vec<u8>>> {
        (**self).get_cap()
    }
    fn put_cap(&self, data: &[u8]) -> BackendResult<()> {
        (**self).put_cap(data)
    }
    fn min_checkpoint_id(&self) -> BackendResult<Option<u32>> {
        (**self).min_checkpoint_id()
    }
    fn max_checkpoint_id(&self) -> BackendResult<Option<u32>> {
        (**self).max_checkpoint_id()
    }
    fn add_checkpoint(&self, id: u32, checkpoint: &CheckpointRecord) -> BackendResult<()> {
        (**self).add_checkpoint(id, checkpoint)
    }
    fn update_checkpoint(&self, id: u32, checkpoint: &CheckpointRecord) -> BackendResult<bool> {
        (**self).update_checkpoint(id, checkpoint)
    }
    fn checkpoint_count(&self) -> BackendResult<usize> {
        (**self).checkpoint_count()
    }
    fn checkpoint_at_depth(&self, depth: usize) -> BackendResult<Option<(u32, CheckpointRecord)>> {
        (**self).checkpoint_at_depth(depth)
    }
    fn get_checkpoint(&self, id: u32) -> BackendResult<Option<CheckpointRecord>> {
        (**self).get_checkpoint(id)
    }
    fn remove_checkpoint(&self, id: u32) -> BackendResult<()> {
        (**self).remove_checkpoint(id)
    }
    fn truncate_checkpoints(&self, id: u32) -> BackendResult<()> {
        (**self).truncate_checkpoints(id)
    }
    fn get_checkpoints(&self, limit: usize) -> BackendResult<Vec<(u32, CheckpointRecord)>> {
        (**self).get_checkpoints(limit)
    }
    fn add_retained_checkpoint(&self, id: u32) -> BackendResult<()> {
        (**self).add_retained_checkpoint(id)
    }
    fn remove_retained_checkpoint(&self, id: u32) -> BackendResult<()> {
        (**self).remove_retained_checkpoint(id)
    }
    fn retained_checkpoints(&self) -> BackendResult<Vec<u32>> {
        (**self).retained_checkpoints()
    }
}

pub struct BackendShardStore<B, const SHARD_HEIGHT: u8> {
    backend: B,
}

impl<B: ShardStoreBackend, const SHARD_HEIGHT: u8> BackendShardStore<B, SHARD_HEIGHT> {
    pub fn new(backend: B) -> Self {
        Self { backend }
    }
}

fn store_err<E>(_: E) -> Error {
    Error::Tree("shard store error".into())
}

fn to_u32(value: u64) -> Result<u32, Error> {
    u32::try_from(value).map_err(store_err)
}

impl TryFrom<&Address> for ShardAddress {
    type Error = Error;
    fn try_from(addr: &Address) -> Result<Self, Error> {
        Ok(ShardAddress { level: addr.level().into(), index: to_u32(addr.index())? })
    }
}

impl From<&ShardAddress> for Address {
    fn from(addr: &ShardAddress) -> Self {
        Address::from_parts(addr.level.into(), addr.index.into())
    }
}

impl From<&CheckpointRecord> for Checkpoint {
    fn from(record: &CheckpointRecord) -> Self {
        let tree_state = if record.empty {
            TreeState::Empty
        } else {
            TreeState::AtPosition(u64::from(record.position).into())
        };
        let marks_removed: BTreeSet<Position> =
            record.marks_removed.iter().map(|p| Position::from(u64::from(*p))).collect();
        Checkpoint::from_parts(tree_state, marks_removed)
    }
}

impl TryFrom<&Checkpoint> for CheckpointRecord {
    type Error = Error;
    fn try_from(checkpoint: &Checkpoint) -> Result<Self, Error> {
        let position = match checkpoint.tree_state() {
            TreeState::Empty => 0,
            TreeState::AtPosition(pos) => to_u32(pos.into())?,
        };
        let marks_removed = checkpoint
            .marks_removed()
            .iter()
            .map(|p| to_u32(u64::from(*p)))
            .collect::<Result<Vec<_>, _>>()?;
        Ok(CheckpointRecord { empty: checkpoint.is_tree_empty(), position, marks_removed })
    }
}

fn shard_from_record(
    record: &ShardRecord,
) -> Result<LocatedPrunableTree<MerkleHashOrchard>, Error> {
    let tree = read_shard(&mut Cursor::new(&record.data)).map_err(store_err)?;
    let located: LocatedTree<_, (_, RetentionFlags)> =
        LocatedPrunableTree::from_parts(Address::from(&record.address), tree).map_err(store_err)?;
    if record.hash.is_empty() {
        return Ok(located);
    }
    let root = MerkleHashOrchard::read(Cursor::new(&record.hash)).map_err(store_err)?;
    Ok(located.reannotate_root(Some(Arc::new(root))))
}

fn shard_to_record(shard: &LocatedPrunableTree<MerkleHashOrchard>) -> Result<ShardRecord, Error> {
    let mut hash = vec![];
    if let Some(root) = shard.root().annotation().and_then(|a| a.as_ref()) {
        root.write(&mut hash).map_err(store_err)?;
    }
    let mut data = vec![];
    write_shard(&mut data, shard.root()).map_err(store_err)?;
    Ok(ShardRecord { address: ShardAddress::try_from(&shard.root_addr())?, hash, data })
}

impl<B: ShardStoreBackend, const SHARD_HEIGHT: u8> ShardStore
    for BackendShardStore<B, SHARD_HEIGHT>
{
    type H = MerkleHashOrchard;
    type CheckpointId = BlockHeight;
    type Error = Error;

    fn get_shard(&self, addr: Address) -> Result<Option<LocatedPrunableTree<Self::H>>, Error> {
        self.backend
            .get_shard(&ShardAddress::try_from(&addr)?)
            .map_err(store_err)?
            .map(|r| shard_from_record(&r))
            .transpose()
    }

    fn last_shard(&self) -> Result<Option<LocatedPrunableTree<Self::H>>, Error> {
        self.backend
            .last_shard(SHARD_HEIGHT)
            .map_err(store_err)?
            .map(|r| shard_from_record(&r))
            .transpose()
    }

    fn put_shard(&mut self, subtree: LocatedPrunableTree<Self::H>) -> Result<(), Error> {
        self.backend.put_shard(&shard_to_record(&subtree)?).map_err(store_err)
    }

    fn get_shard_roots(&self) -> Result<Vec<Address>, Error> {
        Ok(self
            .backend
            .get_shard_roots(SHARD_HEIGHT)
            .map_err(store_err)?
            .iter()
            .map(Address::from)
            .collect())
    }

    fn truncate_shards(&mut self, shard_index: u64) -> Result<(), Error> {
        // `shard_index` is the index of the first removed shard at the shard
        // root level.
        let from = Address::from_parts(Level::from(SHARD_HEIGHT), shard_index);
        self.backend.truncate_shards(&ShardAddress::try_from(&from)?).map_err(store_err)
    }

    fn get_cap(&self) -> Result<PrunableTree<Self::H>, Error> {
        match self.backend.get_cap().map_err(store_err)? {
            Some(data) => read_shard(&mut Cursor::new(&data)).map_err(store_err),
            None => Ok(PrunableTree::empty()),
        }
    }

    fn put_cap(&mut self, cap: PrunableTree<Self::H>) -> Result<(), Error> {
        let mut data = vec![];
        write_shard(&mut data, &cap).map_err(store_err)?;
        self.backend.put_cap(&data).map_err(store_err)
    }

    fn min_checkpoint_id(&self) -> Result<Option<BlockHeight>, Error> {
        Ok(self.backend.min_checkpoint_id().map_err(store_err)?.map(BlockHeight::from))
    }

    fn max_checkpoint_id(&self) -> Result<Option<BlockHeight>, Error> {
        Ok(self.backend.max_checkpoint_id().map_err(store_err)?.map(BlockHeight::from))
    }

    fn add_checkpoint(&mut self, id: BlockHeight, checkpoint: Checkpoint) -> Result<(), Error> {
        self.backend
            .add_checkpoint(id.into(), &CheckpointRecord::try_from(&checkpoint)?)
            .map_err(store_err)
    }

    fn checkpoint_count(&self) -> Result<usize, Error> {
        self.backend.checkpoint_count().map_err(store_err)
    }

    fn get_checkpoint_at_depth(
        &self,
        depth: usize,
    ) -> Result<Option<(BlockHeight, Checkpoint)>, Error> {
        Ok(self
            .backend
            .checkpoint_at_depth(depth)
            .map_err(store_err)?
            .map(|(id, r)| (BlockHeight::from(id), Checkpoint::from(&r))))
    }

    fn get_checkpoint(&self, id: &BlockHeight) -> Result<Option<Checkpoint>, Error> {
        Ok(self
            .backend
            .get_checkpoint((*id).into())
            .map_err(store_err)?
            .map(|r| Checkpoint::from(&r)))
    }

    fn with_checkpoints<F>(&mut self, limit: usize, callback: F) -> Result<(), Error>
    where
        F: FnMut(&BlockHeight, &Checkpoint) -> Result<(), Error>,
    {
        self.for_each_checkpoint(limit, callback)
    }

    fn for_each_checkpoint<F>(&self, limit: usize, mut callback: F) -> Result<(), Error>
    where
        F: FnMut(&BlockHeight, &Checkpoint) -> Result<(), Error>,
    {
        for (id, record) in self.backend.get_checkpoints(limit).map_err(store_err)? {
            callback(&BlockHeight::from(id), &Checkpoint::from(&record))?;
        }
        Ok(())
    }

    fn update_checkpoint_with<F>(&mut self, id: &BlockHeight, update: F) -> Result<bool, Error>
    where
        F: Fn(&mut Checkpoint) -> Result<(), Error>,
    {
        let id: u32 = (*id).into();
        let Some(record) = self.backend.get_checkpoint(id).map_err(store_err)? else {
            return Ok(false);
        };
        let mut checkpoint = Checkpoint::from(&record);
        update(&mut checkpoint)?;
        self.backend
            .update_checkpoint(id, &CheckpointRecord::try_from(&checkpoint)?)
            .map_err(store_err)
    }

    fn remove_checkpoint(&mut self, id: &BlockHeight) -> Result<(), Error> {
        self.backend.remove_checkpoint((*id).into()).map_err(store_err)
    }

    fn truncate_checkpoints_retaining(&mut self, id: &BlockHeight) -> Result<(), Error> {
        self.backend.truncate_checkpoints((*id).into()).map_err(store_err)
    }

    fn add_retained_checkpoint(&mut self, id: BlockHeight) -> Result<(), Error> {
        self.backend.add_retained_checkpoint(id.into()).map_err(store_err)
    }

    fn remove_retained_checkpoint(&mut self, id: &BlockHeight) -> Result<(), Error> {
        self.backend.remove_retained_checkpoint((*id).into()).map_err(store_err)
    }

    fn retained_checkpoints(&self) -> Result<BTreeSet<BlockHeight>, Error> {
        Ok(self
            .backend
            .retained_checkpoints()
            .map_err(store_err)?
            .into_iter()
            .map(BlockHeight::from)
            .collect())
    }
}

#[cfg(test)]
pub mod testing {
    //! In-memory `ShardStoreBackend`, used to test `BackendShardStore`
    //! against upstream `MemoryShardStore`.

    use super::*;
    use std::cell::RefCell;
    use std::collections::BTreeMap;

    #[derive(Default)]
    pub struct MemoryBackend {
        shards: RefCell<BTreeMap<(u8, u32), ShardRecord>>,
        cap: RefCell<Option<Vec<u8>>>,
        checkpoints: RefCell<BTreeMap<u32, CheckpointRecord>>,
        retained: RefCell<BTreeSet<u32>>,
    }

    impl ShardStoreBackend for MemoryBackend {
        fn last_shard(&self, level: u8) -> BackendResult<Option<ShardRecord>> {
            Ok(self
                .shards
                .borrow()
                .range((level, 0)..=(level, u32::MAX))
                .last()
                .map(|(_, s)| s.clone()))
        }
        fn get_shard(&self, a: &ShardAddress) -> BackendResult<Option<ShardRecord>> {
            Ok(self.shards.borrow().get(&(a.level, a.index)).cloned())
        }
        fn put_shard(&self, s: &ShardRecord) -> BackendResult<()> {
            self.shards.borrow_mut().insert((s.address.level, s.address.index), s.clone());
            Ok(())
        }
        fn get_shard_roots(&self, level: u8) -> BackendResult<Vec<ShardAddress>> {
            Ok(self
                .shards
                .borrow()
                .keys()
                .filter(|k| k.0 == level)
                .map(|k| ShardAddress { level: k.0, index: k.1 })
                .collect())
        }
        fn truncate_shards(&self, a: &ShardAddress) -> BackendResult<()> {
            self.shards.borrow_mut().retain(|k, _| !(k.0 == a.level && k.1 >= a.index));
            Ok(())
        }
        fn get_cap(&self) -> BackendResult<Option<Vec<u8>>> {
            Ok(self.cap.borrow().clone())
        }
        fn put_cap(&self, data: &[u8]) -> BackendResult<()> {
            *self.cap.borrow_mut() = Some(data.to_vec());
            Ok(())
        }
        fn min_checkpoint_id(&self) -> BackendResult<Option<u32>> {
            Ok(self.checkpoints.borrow().keys().next().copied())
        }
        fn max_checkpoint_id(&self) -> BackendResult<Option<u32>> {
            Ok(self.checkpoints.borrow().keys().next_back().copied())
        }
        fn add_checkpoint(&self, id: u32, c: &CheckpointRecord) -> BackendResult<()> {
            self.checkpoints.borrow_mut().insert(id, c.clone());
            Ok(())
        }
        fn update_checkpoint(&self, id: u32, c: &CheckpointRecord) -> BackendResult<bool> {
            Ok(self.checkpoints.borrow_mut().insert(id, c.clone()).is_some())
        }
        fn checkpoint_count(&self) -> BackendResult<usize> {
            Ok(self.checkpoints.borrow().len())
        }
        fn checkpoint_at_depth(
            &self,
            depth: usize,
        ) -> BackendResult<Option<(u32, CheckpointRecord)>> {
            Ok(self.checkpoints.borrow().iter().rev().nth(depth).map(|(k, v)| (*k, v.clone())))
        }
        fn get_checkpoint(&self, id: u32) -> BackendResult<Option<CheckpointRecord>> {
            Ok(self.checkpoints.borrow().get(&id).cloned())
        }
        fn remove_checkpoint(&self, id: u32) -> BackendResult<()> {
            self.checkpoints.borrow_mut().remove(&id);
            Ok(())
        }
        fn truncate_checkpoints(&self, id: u32) -> BackendResult<()> {
            let mut checkpoints = self.checkpoints.borrow_mut();
            checkpoints.retain(|k, _| *k <= id);
            if let Some(c) = checkpoints.get_mut(&id) {
                c.marks_removed.clear();
            }
            Ok(())
        }
        fn get_checkpoints(&self, limit: usize) -> BackendResult<Vec<(u32, CheckpointRecord)>> {
            Ok(self.checkpoints.borrow().iter().take(limit).map(|(k, v)| (*k, v.clone())).collect())
        }
        fn add_retained_checkpoint(&self, id: u32) -> BackendResult<()> {
            self.retained.borrow_mut().insert(id);
            Ok(())
        }
        fn remove_retained_checkpoint(&self, id: u32) -> BackendResult<()> {
            self.retained.borrow_mut().remove(&id);
            Ok(())
        }
        fn retained_checkpoints(&self) -> BackendResult<Vec<u32>> {
            Ok(self.retained.borrow().iter().copied().collect())
        }
    }
}

#[cfg(test)]
mod tests {
    use super::testing::MemoryBackend;
    use super::*;
    use crate::decode::{Commitment, CommitmentRetention};
    use crate::tree::{self, TESTING_PRUNING_DEPTH, TESTING_SHARD_HEIGHT, TESTING_TREE_HEIGHT};
    use shardtree::store::memory::MemoryShardStore;

    fn commitments(n: u8) -> Vec<Commitment> {
        (1..=n)
            .map(|i| {
                let mut cmx = [0u8; 32];
                cmx[0] = i;
                let retention = match i % 3 {
                    0 => CommitmentRetention::Checkpoint { id: u32::from(i), marked: i % 2 == 0 },
                    1 => CommitmentRetention::Marked,
                    _ => CommitmentRetention::Ephemeral,
                };
                Commitment { cmx, retention }
            })
            .collect()
    }

    // The backend-backed tree must give the same witnesses as upstream's
    // in-memory store, across several shards and with pruning.
    #[test]
    fn matches_memory_shard_store() {
        let leaves = commitments(60);
        let mut ours = tree::new_tree::<_, TESTING_TREE_HEIGHT, TESTING_SHARD_HEIGHT>(
            BackendShardStore::<_, TESTING_SHARD_HEIGHT>::new(MemoryBackend::default()),
            TESTING_PRUNING_DEPTH,
        );
        let mut reference = tree::new_tree::<_, TESTING_TREE_HEIGHT, TESTING_SHARD_HEIGHT>(
            MemoryShardStore::<MerkleHashOrchard, BlockHeight>::empty(),
            TESTING_PRUNING_DEPTH,
        );
        for chunk in leaves.chunks(7).enumerate() {
            let start = (chunk.0 * 7) as u64;
            tree::insert_commitments(&mut ours, &[], start, chunk.1).unwrap();
            tree::insert_commitments(&mut reference, &[], start, chunk.1).unwrap();
        }
        let checkpoint = 57;
        let mut witnessed = 0;
        for (pos, c) in leaves.iter().enumerate() {
            if c.retention == CommitmentRetention::Ephemeral {
                continue;
            }
            let expected = tree::witness(&mut reference, pos as u32, checkpoint).ok();
            witnessed += usize::from(expected.is_some());
            assert_eq!(
                tree::witness(&mut ours, pos as u32, checkpoint).ok(),
                expected,
                "position {pos}"
            );
        }
        assert!(witnessed > 20, "only {witnessed} witnesses");
        assert_eq!(
            tree::truncate(&mut ours, 30).unwrap(),
            tree::truncate(&mut reference, 30).unwrap()
        );
        assert_eq!(tree::witness(&mut ours, 0, 30).ok(), tree::witness(&mut reference, 0, 30).ok());
    }

    #[test]
    fn checkpoint_record_round_trip() {
        let record = CheckpointRecord { empty: false, position: 42, marks_removed: vec![3, 7] };
        assert_eq!(CheckpointRecord::try_from(&Checkpoint::from(&record)).unwrap(), record);
        let empty = CheckpointRecord { empty: true, position: 0, marks_removed: vec![] };
        assert_eq!(CheckpointRecord::try_from(&Checkpoint::from(&empty)).unwrap(), empty);
    }
}
