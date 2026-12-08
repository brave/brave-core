// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! JS shapes of ZCashCoreTreeSnapshot and ZCashCoreTreeWrite, for the tree
//! calls of hosts without the synchronous storage channel (iOS).

use serde::{Deserialize, Serialize};
use zcash_wallet_core::snapshot;

use crate::shard_store::{Address, CheckpointEntry, Shard};

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct TreeSnapshot {
    shard_indices: Vec<u32>,
    shards: Vec<Shard>,
    cap: Option<Vec<u8>>,
    checkpoints: Vec<CheckpointEntry>,
    retained: Vec<u32>,
    persists_retained: bool,
}

impl From<TreeSnapshot> for snapshot::TreeSnapshot {
    fn from(s: TreeSnapshot) -> Self {
        snapshot::TreeSnapshot {
            shard_indices: s.shard_indices,
            shards: s.shards.into_iter().map(Into::into).collect(),
            cap: s.cap,
            checkpoints: s.checkpoints.into_iter().map(|e| (e.id, e.checkpoint.into())).collect(),
            retained: s.retained,
            persists_retained: s.persists_retained,
        }
    }
}

/// A mojom union: serialized as `{ <variant>: value }`.
#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub enum TreeWrite {
    PutShard(Shard),
    TruncateShards(Address),
    PutCap(Vec<u8>),
    AddCheckpoint(CheckpointEntry),
    UpdateCheckpoint(CheckpointEntry),
    RemoveCheckpoint(u32),
    TruncateCheckpoints(u32),
    AddRetainedCheckpoint(u32),
    RemoveRetainedCheckpoint(u32),
}

fn entry(id: u32, checkpoint: &zcash_wallet_core::store::CheckpointRecord) -> CheckpointEntry {
    CheckpointEntry { id, checkpoint: checkpoint.into() }
}

impl From<&snapshot::TreeWrite> for TreeWrite {
    fn from(w: &snapshot::TreeWrite) -> Self {
        use snapshot::TreeWrite as W;
        match w {
            W::PutShard(s) => TreeWrite::PutShard(s.into()),
            W::TruncateShards(a) => TreeWrite::TruncateShards(a.into()),
            W::PutCap(c) => TreeWrite::PutCap(c.clone()),
            W::AddCheckpoint(id, c) => TreeWrite::AddCheckpoint(entry(*id, c)),
            W::UpdateCheckpoint(id, c) => TreeWrite::UpdateCheckpoint(entry(*id, c)),
            W::RemoveCheckpoint(id) => TreeWrite::RemoveCheckpoint(*id),
            W::TruncateCheckpoints(id) => TreeWrite::TruncateCheckpoints(*id),
            W::AddRetainedCheckpoint(id) => TreeWrite::AddRetainedCheckpoint(*id),
            W::RemoveRetainedCheckpoint(id) => TreeWrite::RemoveRetainedCheckpoint(*id),
        }
    }
}

/// Reply of a tree call on a snapshot; `writes` and `value` are null when
/// the snapshot was incomplete.
#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct SnapshotReply<T> {
    pub value: Option<T>,
    pub writes: Option<Vec<TreeWrite>>,
    pub incomplete_snapshot: bool,
}
