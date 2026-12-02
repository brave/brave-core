// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Builds, proves, signs and serializes Zcash transactions using the
//! librustzcash `Builder` and the PCZT roles.
//!
//! Transparent keys stay with the caller: [`ProvenTransaction`] exposes the
//! transparent signature hashes and accepts DER signatures produced
//! elsewhere. The Orchard spending key is passed to
//! [`ProvenTransaction::finalize`].

use orchard::keys::{FullViewingKey, OutgoingViewingKey, Scope, SpendAuthorizingKey, SpendingKey};
use orchard::note::{NoteVersion, RandomSeed, Rho};
use orchard::tree::{MerkleHashOrchard, MerklePath};
use orchard::value::NoteValue;
use pczt::roles::{
    creator::Creator, io_finalizer::IoFinalizer, prover::Prover, signer::Signer,
    spend_finalizer::SpendFinalizer, tx_extractor::TransactionExtractor, updater::Updater,
};
use pczt::Pczt;
use rand_core::{CryptoRng, Rng};
use zcash_primitives::merkle_tree::read_commitment_tree;
use zcash_primitives::transaction::builder::{
    cached_orchard_proving_key, BuildConfig, Builder, BundlePadding,
};
use zcash_primitives::transaction::fees::{transparent::InputSize, zip317, FeeRule};
use zcash_primitives::transaction::TxVersion;
use zcash_protocol::consensus::{self, BlockHeight, BranchId, Network};
use zcash_protocol::memo::MemoBytes;
use zcash_protocol::value::Zatoshis;
use zcash_transparent::address::{Script, TransparentAddress};
use zcash_transparent::bundle::{OutPoint, TxOut};

use crate::Error;

pub const MEMO_SIZE: usize = 512;
pub const ORCHARD_ADDRESS_SIZE: usize = 43;

/// A transparent P2PKH coin to spend.
#[derive(Clone, Debug)]
pub struct TransparentInput {
    pub txid: [u8; 32],
    pub index: u32,
    pub value: u64,
    pub script_pubkey: Vec<u8>,
    /// Compressed secp256k1 public key controlling the coin.
    pub pubkey: Vec<u8>,
}

#[derive(Clone, Debug)]
pub struct TransparentOutput {
    pub script_pubkey: Vec<u8>,
    pub value: u64,
}

/// An Orchard-family note to spend together with its witness.
#[derive(Clone, Debug)]
pub struct ShieldedSpend {
    pub addr: [u8; ORCHARD_ADDRESS_SIZE],
    pub value: u64,
    pub rho: [u8; 32],
    pub rseed: [u8; 32],
    pub position: u32,
    pub auth_path: Vec<[u8; 32]>,
    /// Note plaintext version (2 or 3). 0 selects the pool default.
    pub note_version: u8,
}

#[derive(Clone, Debug)]
pub struct ShieldedOutput {
    pub addr: [u8; ORCHARD_ADDRESS_SIZE],
    pub value: u64,
    pub memo: Option<[u8; MEMO_SIZE]>,
}

/// Spends and outputs of a single Orchard-family pool.
#[derive(Clone, Debug, Default)]
pub struct PoolRequest {
    /// Serialized commitment tree frontier (lightwalletd `TreeState`) at the
    /// anchor height. Spend witnesses must be rooted at the same anchor.
    pub tree_state: Vec<u8>,
    pub spends: Vec<ShieldedSpend>,
    pub outputs: Vec<ShieldedOutput>,
}

impl PoolRequest {
    fn is_empty(&self) -> bool {
        self.spends.is_empty() && self.outputs.is_empty()
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TxVersionRequest {
    V5,
    V6,
}

#[derive(Clone, Debug)]
pub struct TxRequest {
    pub network: Network,
    /// Height of the block the transaction is expected to be mined in.
    pub target_height: u32,
    pub expiry_height: u32,
    pub lock_time: u32,
    /// Branch id reported by the server; must match the one derived from
    /// `target_height`.
    pub expected_branch_id: u32,
    pub tx_version: TxVersionRequest,
    /// Fee to pay. Must be at least the ZIP 317 conventional fee.
    pub fee: u64,
    /// Account Orchard full viewing key (used for both Orchard pools).
    pub fvk: [u8; 96],
    pub transparent_inputs: Vec<TransparentInput>,
    pub transparent_outputs: Vec<TransparentOutput>,
    pub orchard: PoolRequest,
    pub ironwood: PoolRequest,
}

/// The serialized, fully authorized transaction.
#[derive(Clone, Debug)]
pub struct ExtractedTransaction {
    pub raw_tx: Vec<u8>,
    /// Transaction id in internal (little-endian) byte order.
    pub txid: [u8; 32],
}

/// A proven, not yet signed transaction.
#[derive(Clone, Debug)]
pub struct ProvenTransaction {
    pczt: Pczt,
    orchard_action_count: usize,
    ironwood_action_count: usize,
    has_shielded_spends: bool,
    transparent_input_count: usize,
}

/// Pays exactly the fee chosen by the wallet, but never less than ZIP 317
/// requires. This keeps the fee shown to the user and the fee paid equal.
struct PinnedFeeRule(u64);

impl FeeRule for PinnedFeeRule {
    type Error = Error;

    fn fee_required<P: consensus::Parameters>(
        &self,
        params: &P,
        target_height: BlockHeight,
        transparent_input_sizes: impl IntoIterator<Item = InputSize>,
        transparent_output_sizes: impl IntoIterator<Item = usize>,
        sapling_input_count: usize,
        sapling_output_count: usize,
        orchard_action_count: usize,
        ironwood_action_count: usize,
    ) -> Result<Zatoshis, Self::Error> {
        let required = zip317::FeeRule::standard()
            .fee_required(
                params,
                target_height,
                transparent_input_sizes,
                transparent_output_sizes,
                sapling_input_count,
                sapling_output_count,
                orchard_action_count,
                ironwood_action_count,
            )
            .map_err(|e| Error::Build(e.to_string()))?;
        if self.0 < u64::from(required) {
            return Err(Error::FeeTooLow { requested: self.0, required: required.into() });
        }
        zatoshis(self.0)
    }
}

fn zatoshis(value: u64) -> Result<Zatoshis, Error> {
    Zatoshis::from_u64(value).map_err(|_| Error::InvalidRequest("invalid amount".into()))
}

fn invalid(what: &str) -> Error {
    Error::InvalidRequest(what.to_string())
}

fn read_anchor(tree_state: &[u8]) -> Result<orchard::Anchor, Error> {
    let tree = read_commitment_tree::<
        MerkleHashOrchard,
        _,
        { orchard::NOTE_COMMITMENT_TREE_DEPTH as u8 },
    >(tree_state)
    .map_err(|_| invalid("tree state"))?;
    Ok(orchard::Anchor::from(tree.root()))
}

fn pool_anchor(pool: &PoolRequest) -> Result<Option<orchard::Anchor>, Error> {
    if pool.is_empty() {
        return Ok(None);
    }
    read_anchor(&pool.tree_state).map(Some)
}

fn to_note(spend: &ShieldedSpend, pool_default: NoteVersion) -> Result<orchard::Note, Error> {
    let version = match spend.note_version {
        0 => pool_default,
        2 => NoteVersion::V2,
        3 => NoteVersion::V3,
        _ => return Err(invalid("note version")),
    };
    let addr = Option::from(orchard::Address::from_raw_address_bytes(&spend.addr))
        .ok_or_else(|| invalid("spend address"))?;
    let rho: Rho = Option::from(Rho::from_bytes(&spend.rho)).ok_or_else(|| invalid("rho"))?;
    let rseed =
        Option::from(RandomSeed::from_bytes(spend.rseed, &rho)).ok_or_else(|| invalid("rseed"))?;
    Option::from(orchard::Note::from_parts(
        addr,
        NoteValue::from_raw(spend.value),
        rho,
        rseed,
        version,
    ))
    .ok_or_else(|| invalid("note"))
}

fn to_merkle_path(spend: &ShieldedSpend) -> Result<MerklePath, Error> {
    let auth_path = spend
        .auth_path
        .iter()
        .map(|h| Option::from(MerkleHashOrchard::from_bytes(h)).ok_or_else(|| invalid("witness")))
        .collect::<Result<Vec<_>, _>>()?;
    let auth_path: [MerkleHashOrchard; orchard::NOTE_COMMITMENT_TREE_DEPTH] =
        auth_path.try_into().map_err(|_| invalid("witness length"))?;
    Ok(MerklePath::from_parts(spend.position, auth_path))
}

fn to_memo(memo: &Option<[u8; MEMO_SIZE]>) -> Result<MemoBytes, Error> {
    match memo {
        Some(memo) => MemoBytes::from_bytes(memo).map_err(|_| invalid("memo")),
        None => Ok(MemoBytes::empty()),
    }
}

fn transparent_address(script_pubkey: &[u8]) -> Result<TransparentAddress, Error> {
    match script_pubkey {
        // OP_DUP OP_HASH160 <20 bytes> OP_EQUALVERIFY OP_CHECKSIG
        [0x76, 0xa9, 0x14, hash @ .., 0x88, 0xac] if hash.len() == 20 => {
            Ok(TransparentAddress::PublicKeyHash(hash.try_into().unwrap()))
        }
        // OP_HASH160 <20 bytes> OP_EQUAL
        [0xa9, 0x14, hash @ .., 0x87] if hash.len() == 20 => {
            Ok(TransparentAddress::ScriptHash(hash.try_into().unwrap()))
        }
        _ => Err(invalid("transparent output script")),
    }
}

fn build_error<E: std::fmt::Display>(e: E) -> Error {
    Error::Build(e.to_string())
}

/// Builds the transaction described by `request`, creates the Orchard and
/// Ironwood proofs and returns it ready for signing.
pub fn create_proven_transaction<R: Rng + CryptoRng>(
    request: &TxRequest,
    mut rng: R,
) -> Result<ProvenTransaction, Error> {
    let params = request.network;
    let target_height = BlockHeight::from_u32(request.target_height);

    let branch_id = BranchId::for_height(&params, target_height);
    if u32::from(branch_id) != request.expected_branch_id {
        return Err(Error::BranchIdMismatch {
            expected: request.expected_branch_id,
            actual: branch_id.into(),
        });
    }

    let fvk = FullViewingKey::from_bytes(&request.fvk).ok_or_else(|| invalid("fvk"))?;

    let mut builder = Builder::new(
        params,
        target_height,
        BuildConfig::Standard {
            sapling_anchor: None,
            orchard_anchor: pool_anchor(&request.orchard)?,
            ironwood_anchor: pool_anchor(&request.ironwood)?,
            orchard_padding: BundlePadding::DEFAULT,
            ironwood_padding: BundlePadding::DEFAULT,
        },
    )
    .with_expiry_height(BlockHeight::from_u32(request.expiry_height));
    builder
        .propose_version::<Error>(match request.tx_version {
            TxVersionRequest::V5 => TxVersion::V5,
            TxVersionRequest::V6 => TxVersion::V6,
        })
        .map_err(build_error)?;

    for input in &request.transparent_inputs {
        let pubkey = secp256k1::PublicKey::from_slice(&input.pubkey)
            .map_err(|_| invalid("transparent pubkey"))?;
        let coin = TxOut::new(
            zatoshis(input.value)?,
            Script(zcash_script::script::Code(input.script_pubkey.clone())),
        );
        builder
            .add_transparent_p2pkh_input(pubkey, OutPoint::new(input.txid, input.index), coin)
            .map_err(build_error)?;
    }
    for output in &request.transparent_outputs {
        let address = transparent_address(&output.script_pubkey)?;
        builder.add_transparent_output(&address, zatoshis(output.value)?).map_err(build_error)?;
    }

    // Legacy Orchard notes are spent as v2 notes.
    for spend in &request.orchard.spends {
        builder
            .add_orchard_spend::<Error>(
                fvk.clone(),
                to_note(spend, NoteVersion::V2)?,
                to_merkle_path(spend)?,
            )
            .map_err(build_error)?;
    }
    for output in &request.orchard.outputs {
        let addr = Option::from(orchard::Address::from_raw_address_bytes(&output.addr))
            .ok_or_else(|| invalid("output address"))?;
        let memo = to_memo(&output.memo)?;
        let value = zatoshis(output.value)?;
        // Post-NU6.3 legacy Orchard bundles can only pay back to the wallet,
        // so the wallet's own addresses are added as change.
        if fvk.scope_for_address(&addr).is_some() {
            let ovk = Some(fvk.to_ovk(Scope::Internal));
            builder
                .add_orchard_change_output::<Error>(fvk.clone(), ovk, addr, value, memo)
                .map_err(build_error)?;
        } else {
            builder
                .add_orchard_output::<Error>(None::<OutgoingViewingKey>, addr, value, memo)
                .map_err(build_error)?;
        }
    }

    for spend in &request.ironwood.spends {
        builder
            .add_ironwood_spend::<Error>(
                fvk.clone(),
                to_note(spend, NoteVersion::V3)?,
                to_merkle_path(spend)?,
            )
            .map_err(build_error)?;
    }
    for output in &request.ironwood.outputs {
        let addr = Option::from(orchard::Address::from_raw_address_bytes(&output.addr))
            .ok_or_else(|| invalid("output address"))?;
        let ovk = fvk.scope_for_address(&addr).map(|_| fvk.to_ovk(Scope::Internal));
        builder
            .add_ironwood_output::<Error>(
                ovk,
                addr,
                zatoshis(output.value)?,
                to_memo(&output.memo)?,
            )
            .map_err(build_error)?;
    }

    let mut result =
        builder.build_for_pczt(&mut rng, &PinnedFeeRule(request.fee)).map_err(|e| match e {
            zcash_primitives::transaction::builder::Error::Fee(
                zcash_primitives::transaction::builder::FeeError::FeeRule(e),
            ) => e,
            e => build_error(e),
        })?;
    // The builder always uses a zero lock time; keep the wallet's choice.
    result.pczt_parts.lock_time = request.lock_time;

    let pczt = Creator::build_from_parts(result.pczt_parts)
        .ok_or_else(|| Error::Build("unsupported transaction version".into()))?;
    // P2PKH signing needs the public key behind each input's key hash.
    let pczt = Updater::new(pczt)
        .update_transparent_with(|mut updater| {
            for (index, input) in request.transparent_inputs.iter().enumerate() {
                updater.update_input_with(index, |mut input_updater| {
                    input_updater.set_hash160_preimage(input.pubkey.clone());
                    Ok(())
                })?;
            }
            Ok(())
        })
        .map_err(|e| Error::Build(format!("{e:?}")))?
        .finish();
    let pczt =
        IoFinalizer::new(pczt).finalize_io(&mut rng).map_err(|e| Error::Build(format!("{e:?}")))?;

    let mut prover = Prover::new(pczt);
    if prover.requires_orchard_proof() {
        prover = prover
            .create_orchard_proof(
                &mut rng,
                cached_orchard_proving_key(orchard_circuit_version(request)?),
            )
            .map_err(|e| Error::Prove(format!("{e:?}")))?;
    }
    if prover.requires_ironwood_proof() {
        prover = prover
            .create_ironwood_proof(
                &mut rng,
                cached_orchard_proving_key(
                    orchard::bundle::BundleVersion::ironwood_v3().circuit_version(),
                ),
            )
            .map_err(|e| Error::Prove(format!("{e:?}")))?;
    }

    let pczt = prover.finish();
    Ok(ProvenTransaction {
        orchard_action_count: pczt.orchard().actions().len(),
        ironwood_action_count: pczt.ironwood().actions().len(),
        has_shielded_spends: !request.orchard.spends.is_empty()
            || !request.ironwood.spends.is_empty(),
        transparent_input_count: request.transparent_inputs.len(),
        pczt,
    })
}

fn orchard_circuit_version(
    request: &TxRequest,
) -> Result<orchard::circuit::OrchardCircuitVersion, Error> {
    let branch_id =
        BranchId::for_height(&request.network, BlockHeight::from_u32(request.target_height));
    zcash_primitives::transaction::components::orchard::bundle_version_for_branch(
        branch_id,
        orchard::ValuePool::Orchard,
    )
    .map(|v| v.circuit_version())
    .ok_or_else(|| Error::Prove("orchard is not active".into()))
}

/// Builds the proving key of the current Orchard circuit ahead of the first
/// transaction (seconds of work, cached for the process lifetime).
pub fn warm_up_proving_key() {
    cached_orchard_proving_key(orchard::circuit::OrchardCircuitVersion::PostNu6_3);
}

// `ProvenTransaction::to_bytes` layout: magic, then the action/input counts
// (little-endian u32) and the shielded-spends flag, then the PCZT encoding.
const PROVEN_TX_MAGIC: &[u8; 4] = b"BZP1";
const PROVEN_TX_HEADER_SIZE: usize = 4 + 4 * 3 + 1;

impl ProvenTransaction {
    /// Serializes the proven transaction so it can be held by the caller
    /// until it is signed.
    pub fn to_bytes(&self) -> Result<Vec<u8>, Error> {
        let count = |n: usize| u32::try_from(n).map(u32::to_le_bytes).map_err(|_| invalid("count"));
        let mut out = Vec::with_capacity(PROVEN_TX_HEADER_SIZE);
        out.extend_from_slice(PROVEN_TX_MAGIC);
        out.extend_from_slice(&count(self.orchard_action_count)?);
        out.extend_from_slice(&count(self.ironwood_action_count)?);
        out.extend_from_slice(&count(self.transparent_input_count)?);
        out.push(u8::from(self.has_shielded_spends));
        let pczt = self.pczt.clone().serialize().map_err(|e| Error::Extract(format!("{e:?}")))?;
        out.extend_from_slice(&pczt);
        Ok(out)
    }

    pub fn from_bytes(bytes: &[u8]) -> Result<Self, Error> {
        if bytes.len() < PROVEN_TX_HEADER_SIZE || &bytes[..4] != PROVEN_TX_MAGIC {
            return Err(invalid("proven transaction encoding"));
        }
        let count = |at: usize| -> usize {
            let mut le = [0u8; 4];
            le.copy_from_slice(&bytes[at..at + 4]);
            u32::from_le_bytes(le) as usize
        };
        let has_shielded_spends = match bytes[PROVEN_TX_HEADER_SIZE - 1] {
            0 => false,
            1 => true,
            _ => return Err(invalid("proven transaction encoding")),
        };
        let pczt = Pczt::parse(&bytes[PROVEN_TX_HEADER_SIZE..])
            .map_err(|_| invalid("proven transaction encoding"))?;
        let tx = Self {
            orchard_action_count: count(4),
            ironwood_action_count: count(8),
            transparent_input_count: count(12),
            has_shielded_spends,
            pczt,
        };
        // The counts must describe the PCZT; signing iterates over them.
        if tx.orchard_action_count != tx.pczt.orchard().actions().len()
            || tx.ironwood_action_count != tx.pczt.ironwood().actions().len()
            || tx.transparent_input_count != tx.pczt.transparent().inputs().len()
        {
            return Err(invalid("proven transaction encoding"));
        }
        Ok(tx)
    }

    /// Signature hashes of the transparent inputs, in input order.
    pub fn transparent_sighashes(&self) -> Result<Vec<[u8; 32]>, Error> {
        let signer = Signer::new(self.pczt.clone()).map_err(|e| Error::Sign(format!("{e:?}")))?;
        (0..self.transparent_input_count)
            .map(|i| signer.transparent_sighash(i).map_err(|e| Error::Sign(format!("{e:?}"))))
            .collect()
    }

    /// Applies transparent DER signatures (one per input, in order), signs
    /// the Orchard-family spends with `orchard_sk` and extracts the final
    /// transaction.
    pub fn finalize<R: Rng + CryptoRng>(
        self,
        transparent_signatures: &[Vec<u8>],
        orchard_sk: Option<&[u8; 32]>,
        mut rng: R,
    ) -> Result<ExtractedTransaction, Error> {
        if transparent_signatures.len() != self.transparent_input_count {
            return Err(invalid("transparent signature count"));
        }
        let sign_error = |e| Error::Sign(format!("{e:?}"));
        let mut signer = Signer::new(self.pczt).map_err(sign_error)?;
        for (i, der) in transparent_signatures.iter().enumerate() {
            let signature = secp256k1::ecdsa::Signature::from_der(der)
                .map_err(|_| invalid("transparent signature"))?;
            signer.append_transparent_signature(i, signature).map_err(sign_error)?;
        }

        if self.has_shielded_spends && orchard_sk.is_none() {
            return Err(invalid("missing orchard spending key"));
        }
        if let Some(sk) = orchard_sk {
            let sk = Option::from(SpendingKey::from_bytes(*sk)).ok_or_else(|| invalid("sk"))?;
            let ask = SpendAuthorizingKey::from(&sk);
            // Besides real spends, post-NU6.3 Orchard bundles pad output
            // actions with zero-value spends of the wallet's own notes, which
            // also need the wallet's signature. Sign every action the key
            // controls; anything left unsigned is caught by the extractor.
            for index in 0..self.orchard_action_count {
                match signer.sign_orchard(&mut rng, index, &ask) {
                    Ok(())
                    | Err(pczt::roles::signer::Error::OrchardSign(
                        orchard::pczt::SignerError::WrongSpendAuthorizingKey,
                    )) => {}
                    Err(e) => return Err(sign_error(e)),
                }
            }
            for index in 0..self.ironwood_action_count {
                match signer.sign_ironwood(&mut rng, index, &ask) {
                    Ok(())
                    | Err(pczt::roles::signer::Error::IronwoodSign(
                        orchard::pczt::SignerError::WrongSpendAuthorizingKey,
                    )) => {}
                    Err(e) => return Err(sign_error(e)),
                }
            }
        }

        let signed = signer.finish();
        let pczt = SpendFinalizer::new(signed)
            .finalize_spends()
            .map_err(|e| Error::Extract(format!("{e:?}")))?;
        let tx = TransactionExtractor::new(pczt)
            .extract(&mut rng)
            .map_err(|e| Error::Extract(format!("{e:?}")))?;
        let mut raw_tx = vec![];
        tx.write(&mut raw_tx).map_err(|e| Error::Extract(e.to_string()))?;
        let txid: [u8; 32] = *tx.txid().as_ref();
        Ok(ExtractedTransaction { raw_tx, txid })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn proven_transaction_rejects_bad_encoding() {
        assert!(ProvenTransaction::from_bytes(&[]).is_err());
        assert!(ProvenTransaction::from_bytes(b"XXXX0000000000000").is_err());
        let mut header = PROVEN_TX_MAGIC.to_vec();
        header.extend_from_slice(&[0; 12]);
        header.push(2);
        assert!(ProvenTransaction::from_bytes(&header).is_err());
        header.pop();
        header.push(0);
        header.extend_from_slice(b"not a pczt");
        assert!(ProvenTransaction::from_bytes(&header).is_err());
    }
}
