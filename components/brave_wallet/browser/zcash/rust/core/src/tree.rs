// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Orchard / Ironwood note commitment tree operations over any `ShardStore`.

use std::fmt::Debug;

use incrementalmerkletree::{Position, Retention};
use orchard::tree::MerkleHashOrchard;
use shardtree::{store::ShardStore, ShardTree};
use zcash_primitives::merkle_tree::read_commitment_tree;
use zcash_protocol::consensus::BlockHeight;

use crate::decode::Commitment;
use crate::Error;

pub const TREE_HEIGHT: u8 = 32;
pub const SHARD_HEIGHT: u8 = 16;
pub const PRUNING_DEPTH: u8 = 100;

pub const TESTING_TREE_HEIGHT: u8 = 8;
pub const TESTING_SHARD_HEIGHT: u8 = 4;
pub const TESTING_PRUNING_DEPTH: u8 = 10;

pub type OrchardTree<S> = ShardTree<S, TREE_HEIGHT, SHARD_HEIGHT>;
pub type TestingOrchardTree<S> = ShardTree<S, TESTING_TREE_HEIGHT, TESTING_SHARD_HEIGHT>;

pub fn new_tree<S, const DEPTH: u8, const SHARD: u8>(
    store: S,
    pruning_depth: u8,
) -> ShardTree<S, DEPTH, SHARD>
where
    S: ShardStore<H = MerkleHashOrchard, CheckpointId = BlockHeight>,
{
    ShardTree::new(store, pruning_depth.into())
}

/// Appends `commitments` at `start_position`. A non-empty `frontier` (a
/// serialized `CommitmentTree` of the state before `start_position`) is
/// inserted first so the tree can compute witnesses from that point on.
pub fn insert_commitments<S, const DEPTH: u8, const SHARD: u8>(
    tree: &mut ShardTree<S, DEPTH, SHARD>,
    frontier: &[u8],
    start_position: u64,
    commitments: &[Commitment],
) -> Result<(), Error>
where
    S: ShardStore<H = MerkleHashOrchard, CheckpointId = BlockHeight>,
    S::Error: Debug,
{
    let tree_err = |e: &dyn Debug| Error::Tree(format!("{e:?}"));

    if !frontier.is_empty() {
        let frontier_tree = read_commitment_tree::<MerkleHashOrchard, _, DEPTH>(frontier)
            .map_err(|e| tree_err(&e))?;
        tree.insert_frontier(frontier_tree.to_frontier(), Retention::Marked)
            .map_err(|e| tree_err(&e))?;
    }

    let leaves = commitments.iter().map(Commitment::to_leaf).collect::<Result<Vec<_>, _>>()?;
    tree.batch_insert(Position::from(start_position), leaves.into_iter())
        .map_err(|e| tree_err(&e))?;
    Ok(())
}

/// Authentication path (leaf to root) of the note at `position` as of
/// `checkpoint`.
pub fn witness<S, const DEPTH: u8, const SHARD: u8>(
    tree: &mut ShardTree<S, DEPTH, SHARD>,
    position: u32,
    checkpoint: u32,
) -> Result<Vec<[u8; 32]>, Error>
where
    S: ShardStore<H = MerkleHashOrchard, CheckpointId = BlockHeight>,
    S::Error: Debug,
{
    match tree.witness_at_checkpoint_id_caching(
        Position::from(u64::from(position)),
        &BlockHeight::from_u32(checkpoint),
    ) {
        Ok(Some(path)) => Ok(path.path_elems().iter().map(|h| h.to_bytes()).collect()),
        Ok(None) => Err(Error::Tree("no witness at checkpoint".into())),
        Err(e) => Err(Error::Tree(format!("{e:?}"))),
    }
}

/// Removes everything after `checkpoint`. Returns whether the checkpoint
/// existed.
pub fn truncate<S, const DEPTH: u8, const SHARD: u8>(
    tree: &mut ShardTree<S, DEPTH, SHARD>,
    checkpoint: u32,
) -> Result<bool, Error>
where
    S: ShardStore<H = MerkleHashOrchard, CheckpointId = BlockHeight>,
    S::Error: Debug,
{
    tree.truncate_to_checkpoint(&BlockHeight::from_u32(checkpoint))
        .map_err(|e| Error::Tree(format!("{e:?}")))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::decode::CommitmentRetention;
    use shardtree::store::memory::MemoryShardStore;

    type Store = MemoryShardStore<MerkleHashOrchard, BlockHeight>;

    fn leaf(i: u8, retention: CommitmentRetention) -> Commitment {
        // Small field elements are valid Pallas base encodings.
        let mut cmx = [0u8; 32];
        cmx[0] = i;
        Commitment { cmx, retention }
    }

    fn testing_tree() -> TestingOrchardTree<Store> {
        new_tree(MemoryShardStore::empty(), TESTING_PRUNING_DEPTH)
    }

    #[test]
    fn witness_for_marked_leaf() {
        let mut tree = testing_tree();
        let leaves = [
            leaf(1, CommitmentRetention::Ephemeral),
            leaf(2, CommitmentRetention::Marked),
            leaf(3, CommitmentRetention::Checkpoint { id: 10, marked: false }),
        ];
        insert_commitments(&mut tree, &[], 0, &leaves).unwrap();

        let path = witness(&mut tree, 1, 10).unwrap();
        assert_eq!(path.len(), TESTING_TREE_HEIGHT as usize);
        // Sibling of leaf 1 is leaf 0.
        assert_eq!(path[0], leaves[0].cmx);
    }

    #[test]
    fn truncate_and_missing_witness() {
        let mut tree = testing_tree();
        insert_commitments(
            &mut tree,
            &[],
            0,
            &[
                leaf(1, CommitmentRetention::Checkpoint { id: 1, marked: true }),
                leaf(2, CommitmentRetention::Checkpoint { id: 2, marked: true }),
            ],
        )
        .unwrap();
        assert!(truncate(&mut tree, 1).unwrap());
        assert!(witness(&mut tree, 1, 2).is_err());
        assert!(witness(&mut tree, 0, 1).is_ok());
    }

    #[test]
    fn rejects_invalid_commitment() {
        let mut tree = testing_tree();
        let bad = Commitment { cmx: [0xff; 32], retention: CommitmentRetention::Ephemeral };
        assert!(insert_commitments(&mut tree, &[], 0, &[bad]).is_err());
    }
}
