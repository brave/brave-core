// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! `ShardStoreBackend` that forwards every operation to the host.
//!
//! The shard tree runs synchronously, while the storage lives in the browser
//! process behind an asynchronous mojo interface. The host Worker provides
//! `globalThis.zcashShardStoreCall(tree, request)`, which blocks the Worker
//! (`Atomics.wait`) until the page's main thread has the mojo reply.

use serde::de::DeserializeOwned;
use serde::{Deserialize, Serialize};
use wasm_bindgen::prelude::*;
use zcash_wallet_core::store::{
    BackendError, BackendResult, CheckpointRecord, ShardAddress, ShardRecord, ShardStoreBackend,
};

#[wasm_bindgen]
extern "C" {
    #[wasm_bindgen(js_name = zcashShardStoreCall, catch)]
    fn shard_store_call(tree: &JsValue, request: JsValue) -> Result<JsValue, JsValue>;
}

// JS shapes of the ZCashCoreShard* / ZCashCoreCheckpoint* mojom structs, also
// used by snapshot.rs.
#[derive(Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub(crate) struct Address {
    pub(crate) level: u8,
    pub(crate) index: u32,
}

#[derive(Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub(crate) struct Shard {
    pub(crate) address: Address,
    pub(crate) hash: Vec<u8>,
    pub(crate) data: Vec<u8>,
}

#[derive(Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub(crate) struct Checkpoint {
    pub(crate) empty: bool,
    pub(crate) position: u32,
    pub(crate) marks_removed: Vec<u32>,
}

#[derive(Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub(crate) struct CheckpointEntry {
    pub(crate) id: u32,
    pub(crate) checkpoint: Checkpoint,
}

/// One request per `ShardStoreBackend` method; `op` names the mojom method.
#[derive(Serialize)]
#[serde(tag = "op", rename_all = "camelCase", rename_all_fields = "camelCase")]
enum Request<'a> {
    LastShard { shard_level: u8 },
    GetShard { address: Address },
    PutShard { shard: Shard },
    GetShardRoots { shard_level: u8 },
    TruncateShards { address: Address },
    GetCap,
    PutCap { data: &'a [u8] },
    MinCheckpointId,
    MaxCheckpointId,
    AddCheckpoint { id: u32, checkpoint: Checkpoint },
    UpdateCheckpoint { id: u32, checkpoint: Checkpoint },
    CheckpointCount,
    CheckpointAtDepth { depth: u32 },
    GetCheckpoint { id: u32 },
    RemoveCheckpoint { id: u32 },
    TruncateCheckpoints { id: u32 },
    GetCheckpoints { limit: u32 },
    AddRetainedCheckpoint { id: u32 },
    RemoveRetainedCheckpoint { id: u32 },
    RetainedCheckpoints,
}

impl From<&ShardAddress> for Address {
    fn from(a: &ShardAddress) -> Self {
        Address { level: a.level, index: a.index }
    }
}

impl From<Address> for ShardAddress {
    fn from(a: Address) -> Self {
        ShardAddress { level: a.level, index: a.index }
    }
}

impl From<&CheckpointRecord> for Checkpoint {
    fn from(c: &CheckpointRecord) -> Self {
        Checkpoint { empty: c.empty, position: c.position, marks_removed: c.marks_removed.clone() }
    }
}

impl From<Checkpoint> for CheckpointRecord {
    fn from(c: Checkpoint) -> Self {
        CheckpointRecord { empty: c.empty, position: c.position, marks_removed: c.marks_removed }
    }
}

impl From<&ShardRecord> for Shard {
    fn from(s: &ShardRecord) -> Self {
        Shard { address: (&s.address).into(), hash: s.hash.clone(), data: s.data.clone() }
    }
}

impl From<Shard> for ShardRecord {
    fn from(s: Shard) -> Self {
        ShardRecord { address: s.address.into(), hash: s.hash, data: s.data }
    }
}

/// Backend for one tree; `tree` identifies account and pool to the host and
/// is passed back verbatim on every call.
pub struct JsShardStoreBackend {
    tree: JsValue,
}

impl JsShardStoreBackend {
    pub fn new(tree: JsValue) -> Self {
        Self { tree }
    }

    fn call<T: DeserializeOwned>(&self, request: Request<'_>) -> BackendResult<T> {
        let request = serde_wasm_bindgen::to_value(&request).map_err(|_| BackendError)?;
        let response = shard_store_call(&self.tree, request).map_err(|_| BackendError)?;
        serde_wasm_bindgen::from_value(response).map_err(|_| BackendError)
    }

    fn call_unit(&self, request: Request<'_>) -> BackendResult<()> {
        // Mutations reply with `true`; anything else is a storage failure.
        if self.call::<bool>(request)? {
            Ok(())
        } else {
            Err(BackendError)
        }
    }
}

fn to_u32(v: usize) -> BackendResult<u32> {
    u32::try_from(v).map_err(|_| BackendError)
}

impl ShardStoreBackend for JsShardStoreBackend {
    fn last_shard(&self, shard_level: u8) -> BackendResult<Option<ShardRecord>> {
        Ok(self.call::<Option<Shard>>(Request::LastShard { shard_level })?.map(Into::into))
    }

    fn get_shard(&self, address: &ShardAddress) -> BackendResult<Option<ShardRecord>> {
        Ok(self
            .call::<Option<Shard>>(Request::GetShard { address: address.into() })?
            .map(Into::into))
    }

    fn put_shard(&self, shard: &ShardRecord) -> BackendResult<()> {
        self.call_unit(Request::PutShard { shard: shard.into() })
    }

    fn get_shard_roots(&self, shard_level: u8) -> BackendResult<Vec<ShardAddress>> {
        Ok(self
            .call::<Vec<Address>>(Request::GetShardRoots { shard_level })?
            .into_iter()
            .map(Into::into)
            .collect())
    }

    fn truncate_shards(&self, address: &ShardAddress) -> BackendResult<()> {
        self.call_unit(Request::TruncateShards { address: address.into() })
    }

    fn get_cap(&self) -> BackendResult<Option<Vec<u8>>> {
        self.call(Request::GetCap)
    }

    fn put_cap(&self, data: &[u8]) -> BackendResult<()> {
        self.call_unit(Request::PutCap { data })
    }

    fn min_checkpoint_id(&self) -> BackendResult<Option<u32>> {
        self.call(Request::MinCheckpointId)
    }

    fn max_checkpoint_id(&self) -> BackendResult<Option<u32>> {
        self.call(Request::MaxCheckpointId)
    }

    fn add_checkpoint(&self, id: u32, checkpoint: &CheckpointRecord) -> BackendResult<()> {
        self.call_unit(Request::AddCheckpoint { id, checkpoint: checkpoint.into() })
    }

    fn update_checkpoint(&self, id: u32, checkpoint: &CheckpointRecord) -> BackendResult<bool> {
        self.call(Request::UpdateCheckpoint { id, checkpoint: checkpoint.into() })
    }

    fn checkpoint_count(&self) -> BackendResult<usize> {
        Ok(self.call::<u32>(Request::CheckpointCount)? as usize)
    }

    fn checkpoint_at_depth(&self, depth: usize) -> BackendResult<Option<(u32, CheckpointRecord)>> {
        Ok(self
            .call::<Option<CheckpointEntry>>(Request::CheckpointAtDepth { depth: to_u32(depth)? })?
            .map(|e| (e.id, e.checkpoint.into())))
    }

    fn get_checkpoint(&self, id: u32) -> BackendResult<Option<CheckpointRecord>> {
        Ok(self.call::<Option<Checkpoint>>(Request::GetCheckpoint { id })?.map(Into::into))
    }

    fn remove_checkpoint(&self, id: u32) -> BackendResult<()> {
        self.call_unit(Request::RemoveCheckpoint { id })
    }

    fn truncate_checkpoints(&self, id: u32) -> BackendResult<()> {
        self.call_unit(Request::TruncateCheckpoints { id })
    }

    fn get_checkpoints(&self, limit: usize) -> BackendResult<Vec<(u32, CheckpointRecord)>> {
        // shardtree passes `usize::MAX` for "all".
        let limit = u32::try_from(limit).unwrap_or(u32::MAX);
        Ok(self
            .call::<Vec<CheckpointEntry>>(Request::GetCheckpoints { limit })?
            .into_iter()
            .map(|e| (e.id, e.checkpoint.into()))
            .collect())
    }

    fn add_retained_checkpoint(&self, id: u32) -> BackendResult<()> {
        self.call_unit(Request::AddRetainedCheckpoint { id })
    }

    fn remove_retained_checkpoint(&self, id: u32) -> BackendResult<()> {
        self.call_unit(Request::RemoveRetainedCheckpoint { id })
    }

    fn retained_checkpoints(&self) -> BackendResult<Vec<u32>> {
        self.call(Request::RetainedCheckpoints)
    }
}
