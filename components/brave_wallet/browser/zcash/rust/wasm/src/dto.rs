// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! JS-facing request/response types. Field names and shapes follow the
//! mojom-generated TypeScript structs (camelCase, `array<uint8>` as number
//! arrays, `uint64` as bigint, enums as numbers), so the host page can pass
//! mojom objects through unchanged. Every byte array is length-checked here.

use serde::{Deserialize, Serialize};
use zcash_protocol::consensus::Network;
use zcash_wallet_core::{decode, fees, propose, tx_builder, Error};

fn bytes<const N: usize>(v: &[u8], what: &str) -> Result<[u8; N], Error> {
    v.try_into().map_err(|_| Error::InvalidRequest(format!("{what}: expected {N} bytes")))
}

fn opt_bytes<const N: usize>(v: &Option<Vec<u8>>, what: &str) -> Result<Option<[u8; N]>, Error> {
    v.as_deref().map(|v| bytes(v, what)).transpose()
}

fn network(testnet: bool) -> Network {
    if testnet {
        Network::TestNetwork
    } else {
        Network::MainNetwork
    }
}

// Mirrors mojom `ZCashCorePool` (`OrchardPool` + transparent).
const POOL_TRANSPARENT: u32 = 0;
const POOL_ORCHARD: u32 = 1;
const POOL_IRONWOOD: u32 = 2;

fn propose_pool(pool: u32) -> Result<propose::Pool, Error> {
    match pool {
        POOL_TRANSPARENT => Ok(propose::Pool::Transparent),
        POOL_ORCHARD => Ok(propose::Pool::Orchard),
        POOL_IRONWOOD => Ok(propose::Pool::Ironwood),
        _ => Err(Error::InvalidRequest("pool".into())),
    }
}

fn pool_id(pool: propose::Pool) -> u32 {
    match pool {
        propose::Pool::Transparent => POOL_TRANSPARENT,
        propose::Pool::Orchard => POOL_ORCHARD,
        propose::Pool::Ironwood => POOL_IRONWOOD,
    }
}

pub fn shielded_pool(pool: u32) -> Result<decode::ShieldedPool, Error> {
    match pool {
        POOL_ORCHARD => Ok(decode::ShieldedPool::Orchard),
        POOL_IRONWOOD => Ok(decode::ShieldedPool::Ironwood),
        _ => Err(Error::InvalidRequest("shielded pool".into())),
    }
}

// ---- Fees -------------------------------------------------------------------

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct FeeShape {
    pub transparent_inputs: u32,
    pub transparent_outputs: u32,
    pub orchard_spends: u32,
    pub orchard_outputs: u32,
    pub ironwood_spends: u32,
    pub ironwood_outputs: u32,
}

impl From<&FeeShape> for fees::FeeShape {
    fn from(s: &FeeShape) -> Self {
        fees::FeeShape {
            transparent_inputs: s.transparent_inputs as usize,
            transparent_outputs: s.transparent_outputs as usize,
            orchard_spends: s.orchard_spends as usize,
            orchard_outputs: s.orchard_outputs as usize,
            ironwood_spends: s.ironwood_spends as usize,
            ironwood_outputs: s.ironwood_outputs as usize,
        }
    }
}

// ---- Propose ----------------------------------------------------------------

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct SpendableNote {
    pub id: u32,
    pub pool: u32,
    pub addr: Vec<u8>,
    pub value: u64,
    pub rho: Vec<u8>,
    pub rseed: Vec<u8>,
    pub note_version: u8,
    pub position: u32,
    pub mined_height: u32,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct SpendableUtxo {
    pub txid: Vec<u8>,
    pub index: u32,
    pub value: u64,
    pub script_pubkey: Vec<u8>,
    pub mined_height: u32,
}

/// Mojom union: exactly one field is set.
#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Recipient {
    pub transparent_script: Option<Vec<u8>>,
    pub shielded_address: Option<Vec<u8>>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ProposeRequest {
    pub testnet: bool,
    pub target_height: u32,
    pub anchor_height: u32,
    pub fvk: Vec<u8>,
    pub source_pool: u32,
    pub recipient: Recipient,
    /// Absent means send max.
    pub amount: Option<u64>,
    pub memo: Option<Vec<u8>>,
    pub notes: Vec<SpendableNote>,
    pub utxos: Vec<SpendableUtxo>,
}

impl TryFrom<&ProposeRequest> for propose::ProposeRequest {
    type Error = Error;
    fn try_from(r: &ProposeRequest) -> Result<Self, Error> {
        let recipient = match (&r.recipient.transparent_script, &r.recipient.shielded_address) {
            (Some(script), None) => propose::Recipient::Transparent(script.clone()),
            (None, Some(addr)) => propose::Recipient::Shielded(bytes(addr, "recipient")?),
            _ => return Err(Error::InvalidRequest("recipient".into())),
        };
        Ok(propose::ProposeRequest {
            network: network(r.testnet),
            target_height: r.target_height,
            anchor_height: r.anchor_height,
            fvk: bytes(&r.fvk, "fvk")?,
            source: propose_pool(r.source_pool)?,
            recipient,
            amount: r.amount,
            memo: opt_bytes(&r.memo, "memo")?,
            notes: r
                .notes
                .iter()
                .map(|n| {
                    Ok(propose::SpendableNote {
                        id: n.id,
                        pool: propose_pool(n.pool)?,
                        addr: bytes(&n.addr, "note addr")?,
                        value: n.value,
                        rho: bytes(&n.rho, "note rho")?,
                        rseed: bytes(&n.rseed, "note rseed")?,
                        note_version: n.note_version,
                        position: n.position,
                        mined_height: n.mined_height,
                    })
                })
                .collect::<Result<_, Error>>()?,
            utxos: r
                .utxos
                .iter()
                .map(|u| {
                    Ok(propose::SpendableUtxo {
                        txid: bytes(&u.txid, "utxo txid")?,
                        index: u.index,
                        value: u.value,
                        script_pubkey: u.script_pubkey.clone(),
                        mined_height: u.mined_height,
                    })
                })
                .collect::<Result<_, Error>>()?,
        })
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ProposedChange {
    pub pool: u32,
    pub value: u64,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct Proposal {
    pub fee: u64,
    pub note_ids: Vec<u32>,
    pub utxo_indices: Vec<u32>,
    pub payment_pool: u32,
    pub payment_value: u64,
    pub change: Vec<ProposedChange>,
    pub ironwood_min_actions: Option<u8>,
}

impl From<propose::ProposalSummary> for Proposal {
    fn from(p: propose::ProposalSummary) -> Self {
        Proposal {
            fee: p.fee,
            note_ids: p.note_ids,
            utxo_indices: p.utxo_indices,
            payment_pool: pool_id(p.payment_pool),
            payment_value: p.payment_value,
            change: p
                .change
                .iter()
                .map(|c| ProposedChange { pool: pool_id(c.pool), value: c.value })
                .collect(),
            ironwood_min_actions: p.ironwood_min_actions,
        }
    }
}

// ---- Transaction building ---------------------------------------------------

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct TransparentInput {
    pub txid: Vec<u8>,
    pub index: u32,
    pub value: u64,
    pub script_pubkey: Vec<u8>,
    pub pubkey: Vec<u8>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct TransparentOutput {
    pub script_pubkey: Vec<u8>,
    pub value: u64,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ShieldedSpend {
    pub addr: Vec<u8>,
    pub value: u64,
    pub rho: Vec<u8>,
    pub rseed: Vec<u8>,
    pub position: u32,
    pub auth_path: Vec<Vec<u8>>,
    pub note_version: u8,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ShieldedOutput {
    pub addr: Vec<u8>,
    pub value: u64,
    pub memo: Option<Vec<u8>>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct PoolRequest {
    pub tree_state: Vec<u8>,
    pub spends: Vec<ShieldedSpend>,
    pub outputs: Vec<ShieldedOutput>,
}

impl TryFrom<&PoolRequest> for tx_builder::PoolRequest {
    type Error = Error;
    fn try_from(p: &PoolRequest) -> Result<Self, Error> {
        Ok(tx_builder::PoolRequest {
            tree_state: p.tree_state.clone(),
            spends: p
                .spends
                .iter()
                .map(|s| {
                    Ok(tx_builder::ShieldedSpend {
                        addr: bytes(&s.addr, "spend addr")?,
                        value: s.value,
                        rho: bytes(&s.rho, "spend rho")?,
                        rseed: bytes(&s.rseed, "spend rseed")?,
                        position: s.position,
                        auth_path: s
                            .auth_path
                            .iter()
                            .map(|h| bytes(h, "auth path"))
                            .collect::<Result<_, _>>()?,
                        note_version: s.note_version,
                    })
                })
                .collect::<Result<_, Error>>()?,
            outputs: p
                .outputs
                .iter()
                .map(|o| {
                    Ok(tx_builder::ShieldedOutput {
                        addr: bytes(&o.addr, "output addr")?,
                        value: o.value,
                        memo: opt_bytes(&o.memo, "memo")?,
                    })
                })
                .collect::<Result<_, Error>>()?,
        })
    }
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct TxRequest {
    pub testnet: bool,
    pub target_height: u32,
    pub expiry_height: u32,
    pub lock_time: u32,
    pub expected_branch_id: u32,
    /// 5 or 6.
    pub tx_version: u32,
    pub fee: u64,
    pub fvk: Vec<u8>,
    pub transparent_inputs: Vec<TransparentInput>,
    pub transparent_outputs: Vec<TransparentOutput>,
    pub orchard: PoolRequest,
    pub ironwood: PoolRequest,
}

impl TryFrom<&TxRequest> for tx_builder::TxRequest {
    type Error = Error;
    fn try_from(r: &TxRequest) -> Result<Self, Error> {
        Ok(tx_builder::TxRequest {
            network: network(r.testnet),
            target_height: r.target_height,
            expiry_height: r.expiry_height,
            lock_time: r.lock_time,
            expected_branch_id: r.expected_branch_id,
            tx_version: match r.tx_version {
                5 => tx_builder::TxVersionRequest::V5,
                6 => tx_builder::TxVersionRequest::V6,
                _ => return Err(Error::InvalidRequest("tx version".into())),
            },
            fee: r.fee,
            fvk: bytes(&r.fvk, "fvk")?,
            transparent_inputs: r
                .transparent_inputs
                .iter()
                .map(|i| {
                    Ok(tx_builder::TransparentInput {
                        txid: bytes(&i.txid, "input txid")?,
                        index: i.index,
                        value: i.value,
                        script_pubkey: i.script_pubkey.clone(),
                        pubkey: i.pubkey.clone(),
                    })
                })
                .collect::<Result<_, Error>>()?,
            transparent_outputs: r
                .transparent_outputs
                .iter()
                .map(|o| tx_builder::TransparentOutput {
                    script_pubkey: o.script_pubkey.clone(),
                    value: o.value,
                })
                .collect(),
            orchard: (&r.orchard).try_into()?,
            ironwood: (&r.ironwood).try_into()?,
        })
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ProvenTransaction {
    /// Opaque, passed back to `finalize`.
    pub proven_tx: Vec<u8>,
    pub transparent_sighashes: Vec<Vec<u8>>,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ExtractedTransaction {
    pub raw_tx: Vec<u8>,
    pub txid: Vec<u8>,
}

// ---- Scanning ---------------------------------------------------------------

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct CompactAction {
    pub nullifier: Vec<u8>,
    pub ephemeral_key: Vec<u8>,
    pub cmx: Vec<u8>,
    pub enc_cipher_text: Vec<u8>,
    pub block_id: u32,
    pub is_block_last_action: bool,
}

impl TryFrom<&CompactAction> for decode::CompactActionInput {
    type Error = Error;
    fn try_from(a: &CompactAction) -> Result<Self, Error> {
        Ok(decode::CompactActionInput {
            nullifier: bytes(&a.nullifier, "nullifier")?,
            ephemeral_key: bytes(&a.ephemeral_key, "ephemeral key")?,
            cmx: bytes(&a.cmx, "cmx")?,
            enc_cipher_text: bytes(&a.enc_cipher_text, "ciphertext")?,
            block_id: a.block_id,
            is_block_last_action: a.is_block_last_action,
        })
    }
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct DecodeRequest {
    pub pool: u32,
    pub fvk: Vec<u8>,
    pub tree_size: u32,
    pub actions: Vec<CompactAction>,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DecodedNote {
    pub value: u64,
    pub nullifier: Vec<u8>,
    pub rho: Vec<u8>,
    pub rseed: Vec<u8>,
    pub addr: Vec<u8>,
    pub block_height: u32,
    pub commitment_tree_position: u32,
}

impl From<&decode::DecodedNote> for DecodedNote {
    fn from(n: &decode::DecodedNote) -> Self {
        DecodedNote {
            value: n.note.value().inner(),
            nullifier: n.nullifier.to_vec(),
            rho: n.note.rho().to_bytes().to_vec(),
            rseed: n.note.rseed().as_bytes().to_vec(),
            addr: n.note.recipient().to_raw_address_bytes().to_vec(),
            block_height: n.block_height,
            commitment_tree_position: n.commitment_tree_position,
        }
    }
}

/// Retention of a tree leaf, as in mojom `ZCashCommitmentRetention`.
#[derive(Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Commitment {
    pub cmx: Vec<u8>,
    pub marked: bool,
    pub checkpoint: bool,
    pub checkpoint_id: u32,
}

impl From<&decode::Commitment> for Commitment {
    fn from(c: &decode::Commitment) -> Self {
        let (marked, checkpoint, checkpoint_id) = match c.retention {
            decode::CommitmentRetention::Ephemeral => (false, false, 0),
            decode::CommitmentRetention::Marked => (true, false, 0),
            decode::CommitmentRetention::Checkpoint { id, marked } => (marked, true, id),
        };
        Commitment { cmx: c.cmx.to_vec(), marked, checkpoint, checkpoint_id }
    }
}

impl TryFrom<&Commitment> for decode::Commitment {
    type Error = Error;
    fn try_from(c: &Commitment) -> Result<Self, Error> {
        let retention = match (c.checkpoint, c.marked) {
            (true, marked) => {
                decode::CommitmentRetention::Checkpoint { id: c.checkpoint_id, marked }
            }
            (false, true) => decode::CommitmentRetention::Marked,
            (false, false) => decode::CommitmentRetention::Ephemeral,
        };
        Ok(decode::Commitment { cmx: bytes(&c.cmx, "cmx")?, retention })
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DecodeResult {
    pub notes: Vec<DecodedNote>,
    pub commitments: Vec<Commitment>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct TreeInsertRequest {
    /// Serialized `CommitmentTree` before `start_position`; may be empty.
    pub frontier: Vec<u8>,
    pub start_position: u32,
    pub commitments: Vec<Commitment>,
}

// ---- Keys -------------------------------------------------------------------

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct OrchardAccountKeys {
    pub account: u32,
    pub fvk: Vec<u8>,
    pub spending_key: Vec<u8>,
    /// Orchard receivers at diversifier index 0.
    pub external_address: Vec<u8>,
    pub internal_address: Vec<u8>,
}
