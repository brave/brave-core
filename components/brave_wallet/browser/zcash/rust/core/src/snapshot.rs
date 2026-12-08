// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Tree operations on a snapshot of the records, for hosts that can't reach
//! storage while a call runs (WKWebView has no SharedArrayBuffer, so the
//! core can't block on the browser).
//!
//! The host loads the records the call is expected to touch. Reading a shard
//! that exists but wasn't loaded marks the snapshot incomplete: the call's
//! outcome is then discarded and the host retries with every shard, so a
//! partial snapshot never yields a result. Writes are journaled in order for
//! the host to replay on its storage, with the same effect as the live
//! backend calls.

use std::cell::{Cell, RefCell};
use std::collections::{BTreeMap, BTreeSet};
use std::fmt::Debug;

use shardtree::ShardTree;

use crate::store::{
    BackendError, BackendResult, BackendShardStore, CheckpointRecord, ShardAddress, ShardRecord,
    ShardStoreBackend,
};
use crate::{tree, Error};

/// Records of one tree as the host stored them.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct TreeSnapshot {
    /// Index of every stored shard.
    pub shard_indices: Vec<u32>,
    /// The loaded shards, a subset of `shard_indices`.
    pub shards: Vec<ShardRecord>,
    pub cap: Option<Vec<u8>>,
    /// Every checkpoint.
    pub checkpoints: Vec<(u32, CheckpointRecord)>,
    /// Every retained checkpoint id.
    pub retained: Vec<u32>,
    /// False where the host doesn't store retained checkpoints: adding one
    /// has no effect then, as with the host's live backend.
    pub persists_retained: bool,
}

/// One backend write, as the live backend would have received it.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum TreeWrite {
    PutShard(ShardRecord),
    TruncateShards(ShardAddress),
    PutCap(Vec<u8>),
    AddCheckpoint(u32, CheckpointRecord),
    /// Only for a checkpoint that existed.
    UpdateCheckpoint(u32, CheckpointRecord),
    RemoveCheckpoint(u32),
    TruncateCheckpoints(u32),
    AddRetainedCheckpoint(u32),
    RemoveRetainedCheckpoint(u32),
}

/// Outcome of a call on a snapshot. With `incomplete` set, `result` and
/// `writes` mean nothing and the call must be retried with all shards.
#[derive(Debug)]
pub struct SnapshotOutcome<T> {
    pub result: Result<T, Error>,
    pub writes: Vec<TreeWrite>,
    pub incomplete: bool,
}

pub struct SnapshotBackend {
    shard_level: u8,
    indices: RefCell<BTreeSet<u32>>,
    shards: RefCell<BTreeMap<u32, ShardRecord>>,
    cap: RefCell<Option<Vec<u8>>>,
    checkpoints: RefCell<BTreeMap<u32, CheckpointRecord>>,
    retained: RefCell<BTreeSet<u32>>,
    persists_retained: bool,
    writes: RefCell<Vec<TreeWrite>>,
    incomplete: Cell<bool>,
}

impl SnapshotBackend {
    /// Rejects snapshots whose loaded shards aren't at `shard_level`, aren't
    /// listed in `shard_indices` or repeat.
    pub fn new(shard_level: u8, snapshot: TreeSnapshot) -> Result<Self, Error> {
        let invalid = |what: &str| Error::InvalidRequest(format!("snapshot: {what}"));
        let indices: BTreeSet<u32> = snapshot.shard_indices.iter().copied().collect();
        if indices.len() != snapshot.shard_indices.len() {
            return Err(invalid("repeated shard index"));
        }
        let mut shards = BTreeMap::new();
        for shard in snapshot.shards {
            if shard.address.level != shard_level || !indices.contains(&shard.address.index) {
                return Err(invalid("unlisted shard"));
            }
            if shards.insert(shard.address.index, shard).is_some() {
                return Err(invalid("repeated shard"));
            }
        }
        let checkpoints: BTreeMap<u32, CheckpointRecord> =
            snapshot.checkpoints.iter().cloned().collect();
        if checkpoints.len() != snapshot.checkpoints.len() {
            return Err(invalid("repeated checkpoint"));
        }
        Ok(Self {
            shard_level,
            indices: RefCell::new(indices),
            shards: RefCell::new(shards),
            cap: RefCell::new(snapshot.cap),
            checkpoints: RefCell::new(checkpoints),
            retained: RefCell::new(snapshot.retained.into_iter().collect()),
            persists_retained: snapshot.persists_retained,
            writes: RefCell::new(vec![]),
            incomplete: Cell::new(false),
        })
    }

    pub fn is_incomplete(&self) -> bool {
        self.incomplete.get()
    }

    pub fn into_writes(self) -> Vec<TreeWrite> {
        self.writes.into_inner()
    }

    fn missing<T>(&self) -> BackendResult<T> {
        self.incomplete.set(true);
        Err(BackendError)
    }

    fn check_level(&self, level: u8) -> BackendResult<()> {
        if level == self.shard_level {
            Ok(())
        } else {
            self.missing()
        }
    }

    fn shard(&self, index: u32) -> BackendResult<Option<ShardRecord>> {
        if let Some(shard) = self.shards.borrow().get(&index) {
            return Ok(Some(shard.clone()));
        }
        if self.indices.borrow().contains(&index) {
            return self.missing();
        }
        Ok(None)
    }

    fn record(&self, write: TreeWrite) {
        self.writes.borrow_mut().push(write);
    }
}

impl ShardStoreBackend for SnapshotBackend {
    fn last_shard(&self, shard_level: u8) -> BackendResult<Option<ShardRecord>> {
        self.check_level(shard_level)?;
        let last = self.indices.borrow().last().copied();
        match last {
            Some(index) => self.shard(index),
            None => Ok(None),
        }
    }

    fn get_shard(&self, address: &ShardAddress) -> BackendResult<Option<ShardRecord>> {
        self.check_level(address.level)?;
        self.shard(address.index)
    }

    fn put_shard(&self, shard: &ShardRecord) -> BackendResult<()> {
        self.check_level(shard.address.level)?;
        self.indices.borrow_mut().insert(shard.address.index);
        self.shards.borrow_mut().insert(shard.address.index, shard.clone());
        self.record(TreeWrite::PutShard(shard.clone()));
        Ok(())
    }

    fn get_shard_roots(&self, shard_level: u8) -> BackendResult<Vec<ShardAddress>> {
        self.check_level(shard_level)?;
        Ok(self
            .indices
            .borrow()
            .iter()
            .map(|&index| ShardAddress { level: shard_level, index })
            .collect())
    }

    fn truncate_shards(&self, address: &ShardAddress) -> BackendResult<()> {
        self.check_level(address.level)?;
        self.indices.borrow_mut().retain(|&index| index < address.index);
        self.shards.borrow_mut().retain(|&index, _| index < address.index);
        self.record(TreeWrite::TruncateShards(*address));
        Ok(())
    }

    fn get_cap(&self) -> BackendResult<Option<Vec<u8>>> {
        Ok(self.cap.borrow().clone())
    }

    fn put_cap(&self, data: &[u8]) -> BackendResult<()> {
        *self.cap.borrow_mut() = Some(data.to_vec());
        self.record(TreeWrite::PutCap(data.to_vec()));
        Ok(())
    }

    fn min_checkpoint_id(&self) -> BackendResult<Option<u32>> {
        Ok(self.checkpoints.borrow().keys().next().copied())
    }

    fn max_checkpoint_id(&self) -> BackendResult<Option<u32>> {
        Ok(self.checkpoints.borrow().keys().next_back().copied())
    }

    fn add_checkpoint(&self, id: u32, checkpoint: &CheckpointRecord) -> BackendResult<()> {
        self.checkpoints.borrow_mut().insert(id, checkpoint.clone());
        self.record(TreeWrite::AddCheckpoint(id, checkpoint.clone()));
        Ok(())
    }

    fn update_checkpoint(&self, id: u32, checkpoint: &CheckpointRecord) -> BackendResult<bool> {
        let mut checkpoints = self.checkpoints.borrow_mut();
        let Some(stored) = checkpoints.get_mut(&id) else {
            return Ok(false);
        };
        *stored = checkpoint.clone();
        self.record(TreeWrite::UpdateCheckpoint(id, checkpoint.clone()));
        Ok(true)
    }

    fn checkpoint_count(&self) -> BackendResult<usize> {
        Ok(self.checkpoints.borrow().len())
    }

    fn checkpoint_at_depth(&self, depth: usize) -> BackendResult<Option<(u32, CheckpointRecord)>> {
        Ok(self.checkpoints.borrow().iter().rev().nth(depth).map(|(k, v)| (*k, v.clone())))
    }

    fn get_checkpoint(&self, id: u32) -> BackendResult<Option<CheckpointRecord>> {
        Ok(self.checkpoints.borrow().get(&id).cloned())
    }

    fn remove_checkpoint(&self, id: u32) -> BackendResult<()> {
        self.checkpoints.borrow_mut().remove(&id);
        self.record(TreeWrite::RemoveCheckpoint(id));
        Ok(())
    }

    fn truncate_checkpoints(&self, id: u32) -> BackendResult<()> {
        let mut checkpoints = self.checkpoints.borrow_mut();
        checkpoints.retain(|&k, _| k <= id);
        if let Some(checkpoint) = checkpoints.get_mut(&id) {
            checkpoint.marks_removed.clear();
        }
        self.record(TreeWrite::TruncateCheckpoints(id));
        Ok(())
    }

    fn get_checkpoints(&self, limit: usize) -> BackendResult<Vec<(u32, CheckpointRecord)>> {
        Ok(self.checkpoints.borrow().iter().take(limit).map(|(k, v)| (*k, v.clone())).collect())
    }

    fn add_retained_checkpoint(&self, id: u32) -> BackendResult<()> {
        if self.persists_retained {
            self.retained.borrow_mut().insert(id);
        }
        self.record(TreeWrite::AddRetainedCheckpoint(id));
        Ok(())
    }

    fn remove_retained_checkpoint(&self, id: u32) -> BackendResult<()> {
        self.retained.borrow_mut().remove(&id);
        self.record(TreeWrite::RemoveRetainedCheckpoint(id));
        Ok(())
    }

    fn retained_checkpoints(&self) -> BackendResult<Vec<u32>> {
        Ok(self.retained.borrow().iter().copied().collect())
    }
}

/// The production tree over a snapshot.
pub type SnapshotTree<'a> = ShardTree<
    BackendShardStore<&'a SnapshotBackend, { tree::SHARD_HEIGHT }>,
    { tree::TREE_HEIGHT },
    { tree::SHARD_HEIGHT },
>;

/// Runs `op` on a tree over `snapshot`.
pub fn with_snapshot<T, const DEPTH: u8, const SHARD: u8>(
    snapshot: TreeSnapshot,
    pruning_depth: u8,
    op: impl FnOnce(
        &mut ShardTree<BackendShardStore<&SnapshotBackend, SHARD>, DEPTH, SHARD>,
    ) -> Result<T, Error>,
) -> Result<SnapshotOutcome<T>, Error> {
    let backend = SnapshotBackend::new(SHARD, snapshot)?;
    let result = {
        let mut tree = ShardTree::<_, DEPTH, SHARD>::new(
            BackendShardStore::<_, SHARD>::new(&backend),
            pruning_depth.into(),
        );
        op(&mut tree)
    };
    let incomplete = backend.is_incomplete();
    Ok(SnapshotOutcome { result, writes: backend.into_writes(), incomplete })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::decode::{Commitment, CommitmentRetention};
    use crate::store::testing::MemoryBackend;
    use crate::tree::{self, TESTING_PRUNING_DEPTH, TESTING_SHARD_HEIGHT, TESTING_TREE_HEIGHT};

    type LiveTree<'a> = ShardTree<
        BackendShardStore<&'a MemoryBackend, TESTING_SHARD_HEIGHT>,
        TESTING_TREE_HEIGHT,
        TESTING_SHARD_HEIGHT,
    >;

    fn live(storage: &MemoryBackend) -> LiveTree<'_> {
        ShardTree::new(BackendShardStore::new(storage), TESTING_PRUNING_DEPTH.into())
    }

    fn commitments(from: u8, n: u8) -> Vec<Commitment> {
        (from..from + n)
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

    // Which shards a snapshot carries.
    enum Load {
        All,
        From(u32),
        Only(Vec<u32>),
    }

    fn snapshot(storage: &MemoryBackend, load: Load) -> TreeSnapshot {
        let level = TESTING_SHARD_HEIGHT;
        let indices: Vec<u32> =
            storage.get_shard_roots(level).unwrap().iter().map(|a| a.index).collect();
        let shards = indices
            .iter()
            .filter(|&&i| match &load {
                Load::All => true,
                Load::From(from) => i >= *from,
                Load::Only(only) => only.contains(&i),
            })
            .map(|&index| storage.get_shard(&ShardAddress { level, index }).unwrap().unwrap())
            .collect();
        TreeSnapshot {
            shard_indices: indices,
            shards,
            cap: storage.get_cap().unwrap(),
            checkpoints: storage.get_checkpoints(usize::MAX).unwrap(),
            retained: storage.retained_checkpoints().unwrap(),
            persists_retained: true,
        }
    }

    fn apply(storage: &MemoryBackend, writes: &[TreeWrite]) {
        for write in writes {
            match write {
                TreeWrite::PutShard(s) => storage.put_shard(s),
                TreeWrite::TruncateShards(a) => storage.truncate_shards(a),
                TreeWrite::PutCap(c) => storage.put_cap(c),
                TreeWrite::AddCheckpoint(id, c) => storage.add_checkpoint(*id, c),
                TreeWrite::UpdateCheckpoint(id, c) => {
                    assert!(storage.update_checkpoint(*id, c).unwrap());
                    Ok(())
                }
                TreeWrite::RemoveCheckpoint(id) => storage.remove_checkpoint(*id),
                TreeWrite::TruncateCheckpoints(id) => storage.truncate_checkpoints(*id),
                TreeWrite::AddRetainedCheckpoint(id) => storage.add_retained_checkpoint(*id),
                TreeWrite::RemoveRetainedCheckpoint(id) => storage.remove_retained_checkpoint(*id),
            }
            .unwrap();
        }
    }

    // Runs `op` on a snapshot of `storage` with `load`, retrying with every
    // shard when that was incomplete, and replays the writes if
    // `apply_writes`. Returns the result and whether a retry was needed.
    fn run<T: Debug>(
        storage: &MemoryBackend,
        load: Load,
        apply_writes: bool,
        op: impl Fn(
            &mut ShardTree<
                BackendShardStore<&SnapshotBackend, TESTING_SHARD_HEIGHT>,
                TESTING_TREE_HEIGHT,
                TESTING_SHARD_HEIGHT,
            >,
        ) -> Result<T, Error>,
    ) -> (Result<T, Error>, bool) {
        let first = with_snapshot::<_, TESTING_TREE_HEIGHT, TESTING_SHARD_HEIGHT>(
            snapshot(storage, load),
            TESTING_PRUNING_DEPTH,
            &op,
        )
        .unwrap();
        let (outcome, retried) = if first.incomplete {
            let full = with_snapshot::<_, TESTING_TREE_HEIGHT, TESTING_SHARD_HEIGHT>(
                snapshot(storage, Load::All),
                TESTING_PRUNING_DEPTH,
                &op,
            )
            .unwrap();
            assert!(!full.incomplete);
            (full, true)
        } else {
            (first, false)
        };
        if apply_writes && outcome.result.is_ok() {
            apply(storage, &outcome.writes);
        }
        (outcome.result, retried)
    }

    fn shard_of(position: u32) -> u32 {
        position >> TESTING_SHARD_HEIGHT
    }

    // Inserts, witnesses and truncation on snapshots (partial ones as the
    // host sends them, with the retry) give the same results and the same
    // stored tree as the live backend.
    #[test]
    fn matches_live_backend() {
        let reference = MemoryBackend::default();
        let storage = MemoryBackend::default();
        let mut retries = 0;
        let mut start = 0u32;
        for batch in 0..9u8 {
            let leaves = commitments(1 + batch * 7, 7);
            tree::insert_commitments(&mut live(&reference), &[], start.into(), &leaves).unwrap();
            let (result, retried) = run(&storage, Load::From(shard_of(start)), true, |t| {
                tree::insert_commitments(t, &[], start.into(), &leaves)
            });
            result.unwrap();
            retries += usize::from(retried);
            start += 7;
        }
        assert_eq!(snapshot(&storage, Load::All), snapshot(&reference, Load::All));

        let checkpoint = 57;
        let mut witnessed = 0;
        for position in 0..start {
            let expected = tree::witness(&mut live(&reference), position, checkpoint).ok();
            let last = shard_of(start - 1);
            // Read-only for the host: cache writes are dropped.
            let (result, _) =
                run(&storage, Load::Only(vec![shard_of(position), last]), false, |t| {
                    tree::witness(t, position, checkpoint)
                });
            witnessed += usize::from(expected.is_some());
            assert_eq!(result.ok(), expected, "position {position}");
        }
        assert!(witnessed > 20, "only {witnessed} witnesses");

        let expected = tree::truncate(&mut live(&reference), 30).unwrap();
        let (result, _) = run(&storage, Load::All, true, |t| tree::truncate(t, 30));
        assert_eq!(result.unwrap(), expected);
        // Shards may differ by the witness caches the reference kept.
        let (ours, theirs) = (snapshot(&storage, Load::All), snapshot(&reference, Load::All));
        assert_eq!(ours.checkpoints, theirs.checkpoints);
        assert_eq!(ours.retained, theirs.retained);
        assert_eq!(ours.shard_indices, theirs.shard_indices);
        assert_eq!(
            tree::witness(&mut live(&storage), 0, 30).ok(),
            tree::witness(&mut live(&reference), 0, 30).ok()
        );
        // Pruning reaches back into older shards now and then.
        assert!(retries < 9, "every insert needed a full snapshot");
    }

    #[test]
    fn missing_shard_marks_incomplete() {
        let storage = MemoryBackend::default();
        tree::insert_commitments(&mut live(&storage), &[], 0, &commitments(1, 40)).unwrap();
        // Witness of position 0 needs shard 0, which isn't loaded.
        let outcome = with_snapshot::<_, TESTING_TREE_HEIGHT, TESTING_SHARD_HEIGHT>(
            snapshot(&storage, Load::Only(vec![])),
            TESTING_PRUNING_DEPTH,
            |t| tree::witness(t, 1, 39),
        )
        .unwrap();
        assert!(outcome.incomplete);
    }

    #[test]
    fn rejects_inconsistent_snapshot() {
        let shard = ShardRecord {
            address: ShardAddress { level: TESTING_SHARD_HEIGHT, index: 3 },
            hash: vec![],
            data: vec![],
        };
        let unlisted = TreeSnapshot { shards: vec![shard.clone()], ..Default::default() };
        assert!(SnapshotBackend::new(TESTING_SHARD_HEIGHT, unlisted).is_err());
        let wrong_level =
            TreeSnapshot { shard_indices: vec![3], shards: vec![shard], ..Default::default() };
        assert!(SnapshotBackend::new(TESTING_SHARD_HEIGHT + 1, wrong_level).is_err());
    }
}
