// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! wasm-bindgen entry points of the Zcash wallet core.
//!
//! Requests and results are plain JS objects shaped like the mojom structs of
//! `zcash_core.mojom` (see `dto.rs`). Secrets (seed, Orchard spending key) are
//! not passed as arguments: the host copies them into `secret_buf_ptr()` and
//! the call wipes that buffer before returning.

mod dto;
mod secret;
mod shard_store;
mod snapshot;

// Dependencies only for their `wasm_js` feature (browser RNG backend).
use getrandom_02 as _;
use getrandom_03 as _;

use getrandom_04::SysRng;
use rand_core::UnwrapErr;
use serde::de::DeserializeOwned;
use serde::Serialize;
use wasm_bindgen::prelude::*;
use zcash_wallet_core::keys::{OrchardExtendedSpendingKey, Scope};
use zcash_wallet_core::snapshot::{with_snapshot, SnapshotTree};
use zcash_wallet_core::store::BackendShardStore;
use zcash_wallet_core::{decode, fees, propose, tree, tx_builder, Error};
use zeroize::Zeroize;

use crate::shard_store::JsShardStoreBackend;
use crate::snapshot::SnapshotReply;

type OsRng = UnwrapErr<SysRng>;

fn js_error(e: Error) -> JsError {
    JsError::new(&e.to_string())
}

fn from_js<T: DeserializeOwned>(value: JsValue) -> Result<T, JsError> {
    serde_wasm_bindgen::from_value(value).map_err(|e| JsError::new(&format!("bad request: {e}")))
}

fn to_js<T: Serialize>(value: &T) -> Result<JsValue, JsError> {
    let serializer = serde_wasm_bindgen::Serializer::new()
        .serialize_large_number_types_as_bigints(true)
        .serialize_missing_as_null(true);
    value.serialize(&serializer).map_err(|e| JsError::new(&e.to_string()))
}

/// Liveness check used by the host page.
#[wasm_bindgen]
pub fn ping() -> u32 {
    1
}

/// Builds the Orchard proving key so the first transaction does not pay for
/// it.
#[wasm_bindgen]
pub fn warmup() {
    tx_builder::warm_up_proving_key();
}

/// Address of the buffer the host writes a secret into before calling a
/// `*_with_secret` function.
#[wasm_bindgen]
pub fn secret_buf_ptr() -> *mut u8 {
    secret::buffer_ptr()
}

#[wasm_bindgen]
pub fn secret_buf_size() -> usize {
    secret::BUFFER_SIZE
}

/// The instance's linear memory, for writing into `secret_buf_ptr()`.
#[wasm_bindgen]
pub fn wasm_memory() -> JsValue {
    wasm_bindgen::memory()
}

#[wasm_bindgen]
pub fn calculate_fee(shape: JsValue) -> Result<JsValue, JsError> {
    let shape: dto::FeeShape = from_js(shape)?;
    let fee = fees::zip317_fee(&fees::FeeShape::from(&shape)).map_err(js_error)?;
    to_js(&fee)
}

#[wasm_bindgen]
pub fn propose(request: JsValue) -> Result<JsValue, JsError> {
    let request: dto::ProposeRequest = from_js(request)?;
    let request = propose::ProposeRequest::try_from(&request).map_err(js_error)?;
    let proposal = propose::propose(&request).map_err(js_error)?;
    to_js(&dto::Proposal::from(proposal))
}

#[wasm_bindgen]
pub fn create_proven_transaction(request: JsValue) -> Result<JsValue, JsError> {
    let request: dto::TxRequest = from_js(request)?;
    let request = tx_builder::TxRequest::try_from(&request).map_err(js_error)?;
    let proven =
        tx_builder::create_proven_transaction(&request, OsRng::default()).map_err(js_error)?;
    to_js(&dto::ProvenTransaction {
        transparent_sighashes: proven
            .transparent_sighashes()
            .map_err(js_error)?
            .iter()
            .map(|h| h.to_vec())
            .collect(),
        proven_tx: proven.to_bytes().map_err(js_error)?,
    })
}

/// Signs and extracts `proven_tx`. The Orchard spending key, when the
/// transaction spends shielded notes, is read from the secret buffer
/// (`sk_len` 32, or 0 for none).
#[wasm_bindgen]
pub fn finalize_with_secret(
    proven_tx: &[u8],
    transparent_signatures: JsValue,
    sk_len: usize,
) -> Result<JsValue, JsError> {
    let secret = secret::take(sk_len).map_err(js_error)?;
    let result = (|| {
        let signatures: Vec<Vec<u8>> = from_js(transparent_signatures)?;
        let sk: Option<[u8; 32]> = match sk_len {
            0 => None,
            32 => Some(secret.as_slice().try_into().map_err(|_| JsError::new("sk"))?),
            _ => return Err(JsError::new("invalid spending key size")),
        };
        let sk = zeroize::Zeroizing::new(sk);
        let proven = tx_builder::ProvenTransaction::from_bytes(proven_tx).map_err(js_error)?;
        let tx =
            proven.finalize(&signatures, (*sk).as_ref(), OsRng::default()).map_err(js_error)?;
        Ok(dto::ExtractedTransaction { raw_tx: tx.raw_tx, txid: tx.txid.to_vec() })
    })();
    drop(secret);
    to_js(&secret::WithWipe { value: result?, secret_wiped: secret::is_wiped() })
}

/// Derives Orchard account keys m/32'/coin'/account' from the seed in the
/// secret buffer.
#[wasm_bindgen]
pub fn derive_orchard_accounts_with_secret(
    seed_len: usize,
    testnet: bool,
    accounts: Vec<u32>,
) -> Result<JsValue, JsError> {
    let seed = secret::take(seed_len).map_err(js_error)?;
    let result = (|| {
        let coin_type = if testnet { 1 } else { 133 };
        let root = OrchardExtendedSpendingKey::master(&seed)
            .and_then(|k| k.derive_hardened_child(32))
            .and_then(|k| k.derive_hardened_child(coin_type))
            .map_err(js_error)?;
        accounts
            .iter()
            .map(|&account| {
                let key = root.derive_hardened_child(account).map_err(js_error)?;
                Ok(dto::OrchardAccountKeys {
                    account,
                    fvk: key.full_viewing_key().to_bytes().to_vec(),
                    spending_key: key.spending_key().to_bytes().to_vec(),
                    external_address: key.address(0, Scope::External).to_vec(),
                    internal_address: key.address(0, Scope::Internal).to_vec(),
                })
            })
            .collect::<Result<Vec<_>, JsError>>()
    })();
    drop(seed);
    let mut keys = result?;
    let js = to_js(&secret::WithWipe { value: &keys, secret_wiped: secret::is_wiped() });
    // The spending keys now live in the JS reply only.
    for key in &mut keys {
        key.spending_key.zeroize();
    }
    js
}

#[wasm_bindgen]
pub fn decode_actions(request: JsValue) -> Result<JsValue, JsError> {
    let request: dto::DecodeRequest = from_js(request)?;
    let pool = dto::shielded_pool(request.pool).map_err(js_error)?;
    let fvk: [u8; 96] = request.fvk.as_slice().try_into().map_err(|_| JsError::new("fvk"))?;
    let actions = request
        .actions
        .iter()
        .map(decode::CompactActionInput::try_from)
        .collect::<Result<Vec<_>, _>>()
        .map_err(js_error)?;
    let result =
        decode::decode_actions(pool, &fvk, request.tree_size, &actions).map_err(js_error)?;
    to_js(&dto::DecodeResult {
        notes: result.notes.iter().map(Into::into).collect(),
        commitments: result.commitments.iter().map(Into::into).collect(),
    })
}

fn open_tree(
    tree_id: JsValue,
) -> tree::OrchardTree<BackendShardStore<JsShardStoreBackend, { tree::SHARD_HEIGHT }>> {
    tree::new_tree(BackendShardStore::new(JsShardStoreBackend::new(tree_id)), tree::PRUNING_DEPTH)
}

/// Appends commitments to the tree identified by `tree_id` (opaque to the
/// core, handed back to the host on every storage call).
#[wasm_bindgen]
pub fn tree_insert(tree_id: JsValue, request: JsValue) -> Result<(), JsError> {
    let request: dto::TreeInsertRequest = from_js(request)?;
    let commitments = request
        .commitments
        .iter()
        .map(decode::Commitment::try_from)
        .collect::<Result<Vec<_>, _>>()
        .map_err(js_error)?;
    tree::insert_commitments(
        &mut open_tree(tree_id),
        &request.frontier,
        request.start_position.into(),
        &commitments,
    )
    .map_err(js_error)
}

#[wasm_bindgen]
pub fn tree_witness(tree_id: JsValue, position: u32, checkpoint: u32) -> Result<JsValue, JsError> {
    let path = tree::witness(&mut open_tree(tree_id), position, checkpoint).map_err(js_error)?;
    to_js(&path.iter().map(|h| h.to_vec()).collect::<Vec<_>>())
}

#[wasm_bindgen]
pub fn tree_truncate(tree_id: JsValue, checkpoint: u32) -> Result<bool, JsError> {
    tree::truncate(&mut open_tree(tree_id), checkpoint).map_err(js_error)
}

// ---- Snapshot mode -----------------------------------------------------------
// For hosts that can't serve storage mid-call (no SharedArrayBuffer): the call
// runs on a snapshot of the tree's records and returns the writes to apply
// instead of storing them. An incomplete snapshot (a needed shard wasn't
// loaded) returns no value and no writes; the host retries with every shard.

fn run_on_snapshot<T: Serialize>(
    snapshot: JsValue,
    op: impl for<'a> FnOnce(&mut SnapshotTree<'a>) -> Result<T, Error>,
) -> Result<JsValue, JsError> {
    let snapshot: snapshot::TreeSnapshot = from_js(snapshot)?;
    let outcome = with_snapshot::<_, { tree::TREE_HEIGHT }, { tree::SHARD_HEIGHT }>(
        snapshot.into(),
        tree::PRUNING_DEPTH,
        op,
    )
    .map_err(js_error)?;
    if outcome.incomplete {
        return to_js(&SnapshotReply::<T> { value: None, writes: None, incomplete_snapshot: true });
    }
    let value = outcome.result.map_err(js_error)?;
    to_js(&SnapshotReply {
        value: Some(value),
        writes: Some(outcome.writes.iter().map(Into::into).collect()),
        incomplete_snapshot: false,
    })
}

#[wasm_bindgen]
pub fn tree_insert_with_snapshot(snapshot: JsValue, request: JsValue) -> Result<JsValue, JsError> {
    let request: dto::TreeInsertRequest = from_js(request)?;
    let commitments = request
        .commitments
        .iter()
        .map(decode::Commitment::try_from)
        .collect::<Result<Vec<_>, _>>()
        .map_err(js_error)?;
    run_on_snapshot(snapshot, |t| {
        tree::insert_commitments(t, &request.frontier, request.start_position.into(), &commitments)
    })
}

/// The host drops the writes: witnesses only cache in the tree.
#[wasm_bindgen]
pub fn tree_witness_with_snapshot(
    snapshot: JsValue,
    position: u32,
    checkpoint: u32,
) -> Result<JsValue, JsError> {
    run_on_snapshot(snapshot, |t| {
        Ok(tree::witness(t, position, checkpoint)?.iter().map(|h| h.to_vec()).collect::<Vec<_>>())
    })
}

#[wasm_bindgen]
pub fn tree_truncate_with_snapshot(snapshot: JsValue, checkpoint: u32) -> Result<JsValue, JsError> {
    run_on_snapshot(snapshot, |t| tree::truncate(t, checkpoint))
}
