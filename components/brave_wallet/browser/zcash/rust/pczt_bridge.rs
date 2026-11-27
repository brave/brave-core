// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! cxx glue for `zcash_wallet_core::tx_builder`.

use getrandom::SysRng;
use rand_core::UnwrapErr;
use zcash_protocol::consensus::Network;
use zcash_wallet_core::tx_builder::{
    self, PoolRequest, ProvenTransaction, ShieldedOutput, ShieldedSpend, TransparentInput,
    TransparentOutput, TxRequest, TxVersionRequest,
};

use crate::ffi::{
    CxxExtractedTransaction, CxxMerkleHash, CxxShieldedPoolRequest, CxxTransparentSignature,
    CxxTxRequest,
};
use crate::MockRng;

pub struct CxxProvenTransaction(ProvenTransaction);
pub struct CxxProvenTransactionResult(Result<ProvenTransaction, String>);
pub struct CxxSighashesResult(Result<Vec<CxxMerkleHash>, String>);
pub struct CxxExtractedTransactionResult(Result<CxxExtractedTransaction, String>);

fn to_pool(pool: &CxxShieldedPoolRequest) -> PoolRequest {
    PoolRequest {
        tree_state: pool.tree_state.clone(),
        spends: pool
            .spends
            .iter()
            .map(|s| ShieldedSpend {
                addr: s.addr,
                value: s.value,
                rho: s.rho,
                rseed: s.rseed,
                position: s.position,
                auth_path: s.auth_path.iter().map(|h| h.hash).collect(),
                note_version: s.note_version,
            })
            .collect(),
        outputs: pool
            .outputs
            .iter()
            .map(|o| ShieldedOutput {
                addr: o.addr,
                value: o.value,
                memo: o.use_memo.then_some(o.memo),
            })
            .collect(),
    }
}

fn to_request(request: &CxxTxRequest) -> TxRequest {
    TxRequest {
        network: if request.is_testnet { Network::TestNetwork } else { Network::MainNetwork },
        target_height: request.target_height,
        expiry_height: request.expiry_height,
        lock_time: request.lock_time,
        expected_branch_id: request.consensus_branch_id,
        tx_version: if request.is_v6 { TxVersionRequest::V6 } else { TxVersionRequest::V5 },
        fee: request.fee,
        fvk: request.fvk,
        transparent_inputs: request
            .transparent_inputs
            .iter()
            .map(|i| TransparentInput {
                txid: i.txid,
                index: i.index,
                value: i.value,
                script_pubkey: i.script_pubkey.clone(),
                pubkey: i.pubkey.clone(),
            })
            .collect(),
        transparent_outputs: request
            .transparent_outputs
            .iter()
            .map(|o| TransparentOutput { script_pubkey: o.script_pubkey.clone(), value: o.value })
            .collect(),
        orchard: to_pool(&request.orchard),
        ironwood: to_pool(&request.ironwood),
    }
}

pub fn calculate_zip317_fee(
    transparent_inputs: u32,
    transparent_outputs: u32,
    orchard_spends: u32,
    orchard_outputs: u32,
    ironwood_spends: u32,
    ironwood_outputs: u32,
    fee: &mut u64,
) -> bool {
    let shape = zcash_wallet_core::fees::FeeShape {
        transparent_inputs: transparent_inputs as usize,
        transparent_outputs: transparent_outputs as usize,
        orchard_spends: orchard_spends as usize,
        orchard_outputs: orchard_outputs as usize,
        ironwood_spends: ironwood_spends as usize,
        ironwood_outputs: ironwood_outputs as usize,
    };
    match zcash_wallet_core::fees::zip317_fee(&shape) {
        Ok(value) => {
            *fee = value;
            true
        }
        Err(_) => false,
    }
}

pub fn create_proven_transaction(request: &CxxTxRequest) -> Box<CxxProvenTransactionResult> {
    Box::new(CxxProvenTransactionResult(
        tx_builder::create_proven_transaction(&to_request(request), UnwrapErr(SysRng))
            .map_err(|e| e.to_string()),
    ))
}

// Must not be used in production: proofs and signatures use a predictable RNG.
pub fn create_testing_proven_transaction(
    request: &CxxTxRequest,
    rng_seed: u64,
) -> Box<CxxProvenTransactionResult> {
    Box::new(CxxProvenTransactionResult(
        tx_builder::create_proven_transaction(&to_request(request), MockRng(rng_seed))
            .map_err(|e| e.to_string()),
    ))
}

impl CxxProvenTransactionResult {
    pub fn is_ok(&self) -> bool {
        self.0.is_ok()
    }

    pub fn error_message(&self) -> String {
        self.0.as_ref().err().cloned().unwrap_or_default()
    }

    pub fn unwrap(self: &mut CxxProvenTransactionResult) -> Box<CxxProvenTransaction> {
        let result = std::mem::replace(&mut self.0, Err("already unwrapped".into()));
        Box::new(CxxProvenTransaction(result.expect("check is_ok() first")))
    }
}

impl CxxProvenTransaction {
    pub fn transparent_sighashes(&self) -> Box<CxxSighashesResult> {
        Box::new(CxxSighashesResult(
            self.0
                .transparent_sighashes()
                .map(|v| v.into_iter().map(|hash| CxxMerkleHash { hash }).collect())
                .map_err(|e| e.to_string()),
        ))
    }

    fn finalize_with<R: rand_core::Rng + rand_core::CryptoRng>(
        &self,
        transparent_signatures: Vec<CxxTransparentSignature>,
        orchard_sk: Option<&[u8; 32]>,
        rng: R,
    ) -> Box<CxxExtractedTransactionResult> {
        let signatures: Vec<Vec<u8>> = transparent_signatures.into_iter().map(|s| s.der).collect();
        Box::new(CxxExtractedTransactionResult(
            self.0
                .clone()
                .finalize(&signatures, orchard_sk, rng)
                .map(|tx| CxxExtractedTransaction { raw_tx: tx.raw_tx, txid: tx.txid })
                .map_err(|e| e.to_string()),
        ))
    }

    pub fn finalize(
        &self,
        transparent_signatures: Vec<CxxTransparentSignature>,
        orchard_sk: &[u8; 32],
        has_orchard_sk: bool,
    ) -> Box<CxxExtractedTransactionResult> {
        self.finalize_with(
            transparent_signatures,
            has_orchard_sk.then_some(orchard_sk),
            UnwrapErr(SysRng),
        )
    }

    // Must not be used in production.
    pub fn finalize_for_testing(
        &self,
        transparent_signatures: Vec<CxxTransparentSignature>,
        orchard_sk: &[u8; 32],
        has_orchard_sk: bool,
        rng_seed: u64,
    ) -> Box<CxxExtractedTransactionResult> {
        self.finalize_with(
            transparent_signatures,
            has_orchard_sk.then_some(orchard_sk),
            MockRng(rng_seed),
        )
    }
}

impl CxxSighashesResult {
    pub fn is_ok(&self) -> bool {
        self.0.is_ok()
    }

    pub fn error_message(&self) -> String {
        self.0.as_ref().err().cloned().unwrap_or_default()
    }

    pub fn value(&self) -> Vec<CxxMerkleHash> {
        self.0.as_ref().cloned().unwrap_or_default()
    }
}

impl CxxExtractedTransactionResult {
    pub fn is_ok(&self) -> bool {
        self.0.is_ok()
    }

    pub fn error_message(&self) -> String {
        self.0.as_ref().err().cloned().unwrap_or_default()
    }

    pub fn value(&self) -> CxxExtractedTransaction {
        self.0
            .as_ref()
            .cloned()
            .unwrap_or_else(|_| CxxExtractedTransaction { raw_tx: vec![], txid: [0; 32] })
    }
}
