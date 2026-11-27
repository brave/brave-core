// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Input selection, fee and change computation via `zcash_client_backend`.
//!
//! The wallet's spendable notes and UTXOs are passed in as a snapshot and
//! exposed to the upstream `GreedyInputSelector` through an in-memory
//! `InputSource`. The resulting `Proposal` is flattened into a
//! [`ProposalSummary`] that the caller turns into its own transaction model.

use std::convert::Infallible;

use incrementalmerkletree::Position;
use orchard::keys::{FullViewingKey, Scope};
use orchard::note::{NoteVersion, RandomSeed, Rho};
use orchard::value::NoteValue;
use zcash_address::{ToAddress, ZcashAddress};
use zcash_client_backend::data_api::wallet::input_selection::{
    GreedyInputSelector, InputSelector, LockFilter, SpendPolicy, TransparentSpendPolicy,
};
use zcash_client_backend::data_api::wallet::{ConfirmationsPolicy, TargetHeight};
use zcash_client_backend::data_api::{
    AccountMeta, ChangeReceivers, CoinbaseFilter, InputSource, NoteFilter, PoolMeta, ReceivedNotes,
    TargetValue, TransparentChangeKind,
};
use zcash_client_backend::fees::{
    zip317::SingleOutputChangeStrategy, DustOutputPolicy, StandardFeeRule, TransparentChangePolicy,
};
use zcash_client_backend::wallet::{Note, ReceivedNote, WalletTransparentOutput};
use zcash_primitives::transaction::TxVersion;
use zcash_protocol::consensus::{BlockHeight, Network, NetworkType, Parameters};
use zcash_protocol::memo::MemoBytes;
use zcash_protocol::value::Zatoshis;
use zcash_protocol::{PoolType, ShieldedPool, TxId};
use zcash_transparent::address::{Script, TransparentAddress};
use zcash_transparent::bundle::{OutPoint, TxOut};
use zcash_transparent::keys::TransparentKeyScope;

use crate::Error;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Pool {
    Transparent,
    Orchard,
    Ironwood,
}

#[derive(Clone, Debug)]
pub struct SpendableNote {
    /// Caller's identifier of the note, echoed back in the summary.
    pub id: u32,
    pub pool: Pool,
    pub addr: [u8; 43],
    pub value: u64,
    pub rho: [u8; 32],
    pub rseed: [u8; 32],
    /// 2 or 3; 0 for the pool default.
    pub note_version: u8,
    pub position: u32,
    pub mined_height: u32,
}

#[derive(Clone, Debug)]
pub struct SpendableUtxo {
    pub txid: [u8; 32],
    pub index: u32,
    pub value: u64,
    pub script_pubkey: Vec<u8>,
    pub mined_height: u32,
}

#[derive(Clone, Debug)]
pub enum Recipient {
    /// P2PKH or P2SH script.
    Transparent(Vec<u8>),
    /// Raw Orchard receiver (also used for Ironwood).
    Shielded([u8; 43]),
}

#[derive(Clone, Debug)]
pub struct ProposeRequest {
    pub network: Network,
    pub target_height: u32,
    pub anchor_height: u32,
    pub fvk: [u8; 96],
    /// The only pool funds are spent from.
    pub source: Pool,
    pub recipient: Recipient,
    /// `None` spends all funds of `source`.
    pub amount: Option<u64>,
    pub memo: Option<[u8; 512]>,
    pub notes: Vec<SpendableNote>,
    pub utxos: Vec<SpendableUtxo>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ProposedChange {
    pub pool: Pool,
    pub value: u64,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ProposalSummary {
    pub fee: u64,
    /// `SpendableNote::id`s of the selected notes.
    pub note_ids: Vec<u32>,
    /// Indices into `ProposeRequest::utxos` of the selected coins.
    pub utxo_indices: Vec<u32>,
    pub payment_pool: Pool,
    pub payment_value: u64,
    pub change: Vec<ProposedChange>,
    /// Minimum Ironwood action count the fee was computed for (bundle
    /// padding the builder must use), if any.
    pub ironwood_min_actions: Option<u8>,
}

const ACCOUNT: u32 = 0;

fn invalid(what: &str) -> Error {
    Error::InvalidRequest(what.to_string())
}

fn note_txid(id: u32) -> TxId {
    // Notes are only identified by `NoteRef` here; derive a unique fake txid.
    let mut txid = [0u8; 32];
    txid[..4].copy_from_slice(&id.to_le_bytes());
    TxId::from_bytes(txid)
}

/// In-memory `InputSource` over the wallet's spendable funds.
struct SnapshotInputSource {
    orchard: Vec<ReceivedNote<u32, orchard::note::Note>>,
    ironwood: Vec<ReceivedNote<u32, orchard::note::Note>>,
    utxos: Vec<WalletTransparentOutput<u32>>,
}

impl SnapshotInputSource {
    fn new(request: &ProposeRequest) -> Result<Self, Error> {
        let fvk = FullViewingKey::from_bytes(&request.fvk).ok_or_else(|| invalid("fvk"))?;
        let mut orchard = vec![];
        let mut ironwood = vec![];
        for note in &request.notes {
            let (target, default_version) = match note.pool {
                Pool::Orchard => (&mut orchard, NoteVersion::V2),
                Pool::Ironwood => (&mut ironwood, NoteVersion::V3),
                Pool::Transparent => return Err(invalid("note pool")),
            };
            let version = match note.note_version {
                0 => default_version,
                2 => NoteVersion::V2,
                3 => NoteVersion::V3,
                _ => return Err(invalid("note version")),
            };
            let addr = Option::from(orchard::Address::from_raw_address_bytes(&note.addr))
                .ok_or_else(|| invalid("note address"))?;
            let rho: Rho =
                Option::from(Rho::from_bytes(&note.rho)).ok_or_else(|| invalid("rho"))?;
            let rseed = Option::from(RandomSeed::from_bytes(note.rseed, &rho))
                .ok_or_else(|| invalid("rseed"))?;
            let orchard_note = Option::from(orchard::Note::from_parts(
                addr,
                NoteValue::from_raw(note.value),
                rho,
                rseed,
                version,
            ))
            .ok_or_else(|| invalid("note"))?;
            let scope = fvk.scope_for_address(&addr).unwrap_or(Scope::External);
            target.push(ReceivedNote::from_parts(
                note.id,
                note_txid(note.id),
                0,
                orchard_note,
                scope,
                Position::from(u64::from(note.position)),
                Some(BlockHeight::from_u32(note.mined_height)),
                None,
            ));
        }
        let utxos = request
            .utxos
            .iter()
            .map(|utxo| {
                let txout = TxOut::new(
                    Zatoshis::from_u64(utxo.value).map_err(|_| invalid("utxo value"))?,
                    Script(zcash_script::script::Code(utxo.script_pubkey.clone())),
                );
                WalletTransparentOutput::from_parts(
                    OutPoint::new(utxo.txid, utxo.index),
                    txout,
                    Some(BlockHeight::from_u32(utxo.mined_height)),
                    Some(ACCOUNT),
                    Some(TransparentKeyScope::EXTERNAL),
                    None,
                )
                .ok_or_else(|| invalid("utxo script"))
            })
            .collect::<Result<Vec<_>, _>>()?;
        Ok(Self { orchard, ironwood, utxos })
    }

    fn pool_notes(&self, pool: ShieldedPool) -> &[ReceivedNote<u32, orchard::note::Note>] {
        match pool {
            ShieldedPool::Orchard => &self.orchard,
            ShieldedPool::Ironwood => &self.ironwood,
            ShieldedPool::Sapling => &[],
        }
    }
}

/// Picks notes in ascending value order until `target` is covered.
fn accumulate<T: Clone>(
    mut items: Vec<T>,
    value_of: impl Fn(&T) -> u64,
    target: TargetValue,
) -> Vec<T> {
    let TargetValue::AtLeast(target) = target else {
        return items;
    };
    items.sort_by_key(|i| value_of(i));
    let mut total = 0u64;
    let mut selected = vec![];
    for item in items {
        if total >= u64::from(target) {
            break;
        }
        total = total.saturating_add(value_of(&item));
        selected.push(item);
    }
    selected
}

impl InputSource for SnapshotInputSource {
    type Error = Infallible;
    type AccountId = u32;
    type NoteRef = u32;

    fn get_spendable_note(
        &self,
        txid: &TxId,
        protocol: ShieldedPool,
        _index: u32,
        _target_height: TargetHeight,
        _lock_filter: LockFilter<'_>,
    ) -> Result<Option<ReceivedNote<u32, Note>>, Self::Error> {
        Ok(self.pool_notes(protocol).iter().find(|n| n.txid() == txid).map(|n| {
            n.clone().map_note(|note| Note::Orchard {
                note,
                pool: match protocol {
                    ShieldedPool::Ironwood => orchard::ValuePool::Ironwood,
                    _ => orchard::ValuePool::Orchard,
                },
            })
        }))
    }

    fn anchor_computable(
        &self,
        _protocol: ShieldedPool,
        _height: BlockHeight,
    ) -> Result<bool, Self::Error> {
        // The caller only provides notes witnessable at the chosen anchor.
        Ok(true)
    }

    fn select_spendable_notes(
        &self,
        account: u32,
        target_value: TargetValue,
        sources: &[ShieldedPool],
        _target_height: TargetHeight,
        _confirmations_policy: ConfirmationsPolicy,
        exclude: &[u32],
        _lock_filter: LockFilter<'_>,
    ) -> Result<ReceivedNotes<u32>, Self::Error> {
        if account != ACCOUNT {
            return Ok(ReceivedNotes::empty());
        }
        let candidates = |pool| {
            if !sources.contains(&pool) {
                return vec![];
            }
            self.pool_notes(pool)
                .iter()
                .filter(|n| !exclude.contains(n.internal_note_id()))
                .cloned()
                .collect::<Vec<_>>()
        };
        let value = |n: &ReceivedNote<u32, orchard::note::Note>| n.note().value().inner();
        Ok(ReceivedNotes::new(
            vec![],
            accumulate(candidates(ShieldedPool::Orchard), value, target_value),
            accumulate(candidates(ShieldedPool::Ironwood), value, target_value),
        ))
    }

    fn select_unspent_notes(
        &self,
        account: u32,
        sources: &[ShieldedPool],
        target_height: TargetHeight,
        exclude: &[u32],
        lock_filter: LockFilter<'_>,
    ) -> Result<ReceivedNotes<u32>, Self::Error> {
        self.select_spendable_notes(
            account,
            TargetValue::AllFunds(zcash_client_backend::data_api::MaxSpendMode::MaxSpendable),
            sources,
            target_height,
            ConfirmationsPolicy::MIN,
            exclude,
            lock_filter,
        )
    }

    fn get_change_receivers(&self, _account: u32) -> Result<ChangeReceivers, Self::Error> {
        Ok(ChangeReceivers::new(false, true, Some(TransparentChangeKind::P2pkh)))
    }

    fn get_account_metadata(
        &self,
        _account: u32,
        _selector: &NoteFilter,
        _target_height: TargetHeight,
        exclude: &[u32],
        _lock_filter: LockFilter<'_>,
    ) -> Result<AccountMeta, Self::Error> {
        let meta = |notes: &[ReceivedNote<u32, orchard::note::Note>]| {
            let notes: Vec<_> =
                notes.iter().filter(|n| !exclude.contains(n.internal_note_id())).collect();
            let value = notes.iter().map(|n| n.note().value().inner()).sum::<u64>();
            Some(PoolMeta::new(notes.len(), Zatoshis::from_u64(value).unwrap_or(Zatoshis::ZERO)))
        };
        Ok(AccountMeta::new(
            None,
            meta(&self.orchard),
            meta(&self.ironwood),
            self.get_change_receivers(ACCOUNT)?,
        ))
    }

    fn get_unspent_transparent_output(
        &self,
        outpoint: &OutPoint,
        _target_height: TargetHeight,
    ) -> Result<Option<WalletTransparentOutput<u32>>, Self::Error> {
        Ok(self.utxos.iter().find(|u| u.outpoint() == outpoint).cloned())
    }

    fn get_spendable_transparent_outputs(
        &self,
        address: &TransparentAddress,
        _target_height: TargetHeight,
        _confirmations_policy: ConfirmationsPolicy,
        _output_filter: CoinbaseFilter,
        _lock_filter: LockFilter<'_>,
    ) -> Result<Vec<WalletTransparentOutput<u32>>, Self::Error> {
        Ok(self.utxos.iter().filter(|u| u.recipient_address() == address).cloned().collect())
    }

    fn select_spendable_transparent_outputs(
        &self,
        account: u32,
        _target_height: TargetHeight,
        _confirmations_policy: ConfirmationsPolicy,
        _output_filter: CoinbaseFilter,
        address_allow_list: Option<&[TransparentAddress]>,
        target_value: TargetValue,
        max_inputs: usize,
        _fee_rule: &StandardFeeRule,
        _lock_filter: LockFilter<'_>,
    ) -> Result<Vec<WalletTransparentOutput<u32>>, Self::Error> {
        if account != ACCOUNT {
            return Ok(vec![]);
        }
        let candidates: Vec<_> = self
            .utxos
            .iter()
            .filter(|u| address_allow_list.is_none_or(|l| l.contains(u.recipient_address())))
            .cloned()
            .collect();
        let mut selected = accumulate(
            candidates,
            |u: &WalletTransparentOutput<u32>| u.value().into(),
            target_value,
        );
        selected.truncate(max_inputs);
        Ok(selected)
    }
}

fn recipient_address(network: &Network, recipient: &Recipient) -> Result<ZcashAddress, Error> {
    let network_type: NetworkType = network.network_type();
    match recipient {
        Recipient::Transparent(script) => match script.as_slice() {
            [0x76, 0xa9, 0x14, hash @ .., 0x88, 0xac] if hash.len() == 20 => {
                Ok(ZcashAddress::from_transparent_p2pkh(network_type, hash.try_into().unwrap()))
            }
            [0xa9, 0x14, hash @ .., 0x87] if hash.len() == 20 => {
                Ok(ZcashAddress::from_transparent_p2sh(network_type, hash.try_into().unwrap()))
            }
            _ => Err(invalid("recipient script")),
        },
        Recipient::Shielded(addr) => {
            let addr = Option::from(orchard::Address::from_raw_address_bytes(addr))
                .ok_or_else(|| invalid("recipient address"))?;
            zcash_keys::address::UnifiedAddress::from_receivers(Some(addr), None, None, None, None)
                .map(|ua| ua.to_zcash_address(network_type))
                .ok_or_else(|| invalid("recipient address"))
        }
    }
}

fn to_pool(pool: PoolType) -> Pool {
    match pool {
        PoolType::Transparent => Pool::Transparent,
        PoolType::Shielded(ShieldedPool::Ironwood) => Pool::Ironwood,
        PoolType::Shielded(_) => Pool::Orchard,
    }
}

/// Selects inputs and computes fee and change for paying `request.amount` (or
/// everything) from `request.source` to `request.recipient`.
pub fn propose(request: &ProposeRequest) -> Result<ProposalSummary, Error> {
    let Some(_) = request.amount else {
        return propose_send_max(request);
    };
    propose_amount(request)
}

/// Spends every input of the source pool. `zcash_client_backend`'s send-max
/// support is crate-private and shielded-only, so the amount is derived from
/// the ZIP 317 fee of a change-free transaction and then proposed normally.
fn propose_send_max(request: &ProposeRequest) -> Result<ProposalSummary, Error> {
    let (inputs, total) = match request.source {
        Pool::Transparent => {
            (request.utxos.len(), request.utxos.iter().map(|u| u.value).sum::<u64>())
        }
        pool => {
            let notes: Vec<_> = request.notes.iter().filter(|n| n.pool == pool).collect();
            (notes.len(), notes.iter().map(|n| n.value).sum::<u64>())
        }
    };
    let mut shape = crate::fees::FeeShape::default();
    match request.source {
        Pool::Transparent => shape.transparent_inputs = inputs,
        Pool::Orchard => shape.orchard_spends = inputs,
        Pool::Ironwood => shape.ironwood_spends = inputs,
    }
    match request.recipient {
        Recipient::Transparent(_) => shape.transparent_outputs = 1,
        // Orchard-receiver payments are made in the Ironwood pool after NU6.3.
        Recipient::Shielded(_) => shape.ironwood_outputs = 1,
    }
    let fee = crate::fees::zip317_fee(&shape)?;
    let mut amount = total
        .checked_sub(fee)
        .filter(|a| *a > 0)
        .ok_or_else(|| Error::Build("insufficient funds".into()))?;
    let mut best: Option<ProposalSummary> = None;
    // If the estimate overshoots, the leftover comes back as change; move it
    // into the payment until no change remains.
    for _ in 0..3 {
        let mut fixed = request.clone();
        fixed.amount = Some(amount);
        let proposal = match propose_amount(&fixed) {
            Ok(proposal) => proposal,
            Err(e) => return best.ok_or(e),
        };
        let change: u64 = proposal.change.iter().map(|c| c.value).sum();
        if change == 0 {
            return Ok(proposal);
        }
        amount = amount.saturating_add(change);
        best = Some(proposal);
    }
    best.ok_or_else(|| Error::Build("can't spend all funds".into()))
}

fn propose_amount(request: &ProposeRequest) -> Result<ProposalSummary, Error> {
    let params = request.network;
    let source = SnapshotInputSource::new(request)?;

    let memo =
        request.memo.map(|m| MemoBytes::from_bytes(&m).map_err(|_| invalid("memo"))).transpose()?;
    let amount =
        request.amount.map(|a| Zatoshis::from_u64(a).map_err(|_| invalid("amount"))).transpose()?;
    let payment = zip321::Payment::new(
        recipient_address(&params, &request.recipient)?,
        amount,
        memo,
        None,
        None,
        vec![],
    )
    .map_err(|e| Error::Build(format!("{e:?}")))?;
    let transaction_request = zip321::TransactionRequest::new(vec![payment])
        .map_err(|e| Error::Build(format!("{e:?}")))?;

    let spend_policy = match request.source {
        Pool::Transparent => SpendPolicy::shielded_pools([])
            .with_transparent(TransparentSpendPolicy::any_account_addr()),
        Pool::Orchard => SpendPolicy::shielded_pools([ShieldedPool::Orchard]),
        Pool::Ironwood => SpendPolicy::shielded_pools([ShieldedPool::Ironwood]),
    };
    let change_strategy = SingleOutputChangeStrategy::<StandardFeeRule, SnapshotInputSource>::new(
        StandardFeeRule::Zip317,
        None,
        ShieldedPool::Ironwood,
        DustOutputPolicy::default(),
    )
    // Fully transparent flows keep their change transparent.
    .with_transparent_change_policy(TransparentChangePolicy::TransparentChangeAllowed);

    let target_height = TargetHeight::from(request.target_height);
    let zip318 = zcash_client_backend::data_api::anchor_retention::PoolMigrationParams::new(
        zcash_protocol::zip318::BlockSpacing::for_network(&params),
        zcash_client_backend::data_api::anchor_retention::AnchorRetentionInterval::ZIP_318,
    );
    let proposal = GreedyInputSelector::<SnapshotInputSource>::new()
        .propose_transaction(
            &params,
            &source,
            target_height,
            BlockHeight::from_u32(request.anchor_height),
            &zip318,
            ConfirmationsPolicy::MIN,
            ACCOUNT,
            transaction_request,
            &change_strategy,
            &spend_policy,
            None::<TxVersion>,
        )
        .map_err(|e| Error::Build(format!("{e}")))?;

    if proposal.steps().len() != 1 {
        return Err(Error::Build("multi-step proposals are not supported".into()));
    }
    let step = proposal.steps().first();

    let mut note_ids = vec![];
    if let Some(inputs) = step.shielded_inputs() {
        for note in inputs.notes().iter() {
            note_ids.push(*note.internal_note_id());
        }
    }
    let utxo_indices = step
        .transparent_inputs()
        .iter()
        .map(|input| {
            source
                .utxos
                .iter()
                .position(|u| u.outpoint() == input.outpoint())
                .map(|i| i as u32)
                .ok_or_else(|| Error::Build("unknown transparent input".into()))
        })
        .collect::<Result<Vec<_>, _>>()?;

    let payment_pool = step
        .payment_pools()
        .get(&0)
        .copied()
        .map(to_pool)
        .ok_or_else(|| Error::Build("missing payment pool".into()))?;
    let payment_value = step
        .transaction_request()
        .payments()
        .get(&0)
        .and_then(|p| p.amount())
        .map(u64::from)
        .ok_or_else(|| Error::Build("missing payment amount".into()))?;
    let change = step
        .balance()
        .proposed_change()
        .iter()
        .map(|c| ProposedChange { pool: to_pool(c.output_pool()), value: c.value().into() })
        .collect();
    let padding = step.ironwood_bundle_padding();

    Ok(ProposalSummary {
        fee: step.balance().fee_required().into(),
        note_ids,
        utxo_indices,
        payment_pool,
        payment_value,
        change,
        ironwood_min_actions: padding.pad_to_minimum,
    })
}
