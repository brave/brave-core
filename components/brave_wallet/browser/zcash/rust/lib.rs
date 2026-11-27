// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

use std::{
    collections::BTreeSet, convert::TryFrom, error, fmt, io::Cursor, marker::PhantomData, vec,
};

use orchard::{
    builder::{BuildError as OrchardBuildError, InProgress, Unauthorized, Unproven},
    bundle::{Bundle, BundleVersion, TxVersion as OrchardTxVersion},
    keys::SpendAuthorizingKey,
    keys::{
        FullViewingKey as OrchardFVK, PreparedIncomingViewingKey, Scope as OrchardScope,
        SpendingKey,
    },
    note::{ExtractedNoteCommitment, NoteVersion, Nullifier, RandomSeed, Rho},
    note_encryption::{CompactAction, IronwoodDomain, OrchardDomain},
    tree::{MerkleHashOrchard, MerklePath},
    value::NoteValue,
    zip32::{
        ChildIndex as OrchardChildIndex, Error as Zip32Error,
        ExtendedSpendingKey as OrchardExtendedSpendingKey,
    },
    Anchor,
};

use zcash_note_encryption::EphemeralKeyBytes;
use zcash_primitives::merkle_tree::{read_commitment_tree, HashSer};
use zcash_protocol::consensus::BlockHeight;
// In the zcash_primitives 0.28 / zcash_protocol 0.9 stack the transaction
// `Amount` type is replaced by `zcash_protocol::value::ZatBalance`.
use zcash_protocol::value::ZatBalance as Amount;

use incrementalmerkletree::{Address, Level, Marking, Position, Retention};

use getrandom::SysRng;
use rand_core::{TryCryptoRng, TryRng, UnwrapErr};
use std::convert::Infallible;

// `rand_core` 0.10 removed `OsRng`; the OS RNG now lives in `getrandom`.
type OsRng = UnwrapErr<SysRng>;

chromium::import! {
    "//brave/components/brave_wallet/common:rust_lib" as brave_wallet;
    "//brave/components/brave_wallet/browser/zcash/rust/core:zcash_wallet_core";
}

use brave_wallet::impl_error;
use std::sync::Arc;
use zcash_note_encryption::{batch, BatchDomain, Domain, ShieldedOutput};

use shardtree::{
    store::{Checkpoint, ShardStore, TreeState},
    LocatedPrunableTree, LocatedTree, PrunableTree, RetentionFlags, ShardTree,
};

use cxx::UniquePtr;
use zcash_client_backend::serialization::shardtree::{read_shard, write_shard};

use pasta_curves::{group::ff::Field, pallas};

use crate::ffi::{
    CxxOrchardCheckpoint, CxxOrchardCheckpointBundle, CxxOrchardCompactAction, CxxOrchardOutput,
    CxxOrchardShard, CxxOrchardShardAddress, CxxOrchardShardTreeCap, CxxOrchardShardTreeDelegate,
    CxxOrchardShardTreeLeafs, CxxOrchardShardTreeState, CxxOrchardSpend,
    CxxTransparentPrevoutForTesting,
};

mod pczt_bridge;
use pczt_bridge::{
    calculate_zip317_fee, create_proven_transaction, create_testing_proven_transaction,
    propose_transaction, CxxExtractedTransactionResult, CxxProposalResult, CxxProvenTransaction,
    CxxProvenTransactionResult, CxxSighashesResult,
};

// The rest of the wallet code should be updated to use this version of unwrap
// and then this code can be removed
#[macro_export]
macro_rules! impl_result {
    ($t:ident, $r:ident, $f:ident) => {
        impl $r {
            fn error_message(self: &$r) -> String {
                match &self.0 {
                    Err(e) => e.to_string(),
                    Ok(_) => "".to_string(),
                }
            }

            fn is_ok(self: &$r) -> bool {
                match &self.0 {
                    Err(_) => false,
                    Ok(_) => true,
                }
            }

            fn unwrap(self: &mut $r) -> Box<$t> {
                Box::new((self.0.as_mut().unwrap()).take().unwrap())
            }
        }

        impl From<Result<$f, Error>> for $r {
            fn from(result: Result<$f, Error>) -> Self {
                match result {
                    Ok(v) => Self(Ok(Some($t(v)))),
                    Err(e) => Self(Err(e)),
                }
            }
        }
    };
}

macro_rules! impl_result_option_wrapper {
    ($t:ty, $rt:ident, $wrap_l:ident, $wrap_l_error:ident, $wrap_l_none:ident) => {
        fn $wrap_l(item: $t) -> Box<$rt> {
            Box::new($rt(Ok(Some(item))))
        }

        fn $wrap_l_error() -> Box<$rt> {
            Box::new($rt(Err(Error::ShardStoreError)))
        }

        fn $wrap_l_none() -> Box<$rt> {
            Box::new($rt(Ok(None)))
        }
    };
}

macro_rules! impl_result_wrapper {
    ($t:ty, $rt:ident, $wrap_l:ident, $wrap_l_error:ident) => {
        fn $wrap_l(item: $t) -> Box<$rt> {
            Box::new($rt(Ok(item)))
        }

        fn $wrap_l_error() -> Box<$rt> {
            Box::new($rt(Err(Error::ShardStoreError)))
        }
    };
}

pub(crate) const PRUNING_DEPTH: u8 = 100;
pub(crate) const SHARD_HEIGHT: u8 = 16;
pub(crate) const TREE_HEIGHT: u8 = 32;
pub(crate) const CHUNK_SIZE: usize = 1024;

pub(crate) const TESTING_PRUNING_DEPTH: u8 = 10;
pub(crate) const TESTING_SHARD_HEIGHT: u8 = 4;
pub(crate) const TESTING_TREE_HEIGHT: u8 = 8;
pub(crate) const TESTING_CHUNK_SIZE: usize = 16;

#[derive(Clone)]
pub(crate) struct MockRng(u64);

impl TryCryptoRng for MockRng {}

// Used for determenistic zk-proof generation in the
// brave_wallet unittests.
// Must not be used in production see create_testing_orchard_bundle
impl TryRng for MockRng {
    type Error = Infallible;

    fn try_next_u32(&mut self) -> Result<u32, Infallible> {
        self.try_next_u64().map(|v| v as u32)
    }

    fn try_next_u64(&mut self) -> Result<u64, Infallible> {
        self.0 += 1;
        Ok(self.0)
    }

    fn try_fill_bytes(&mut self, dest: &mut [u8]) -> Result<(), Infallible> {
        // https://github.com/rust-random/rand/blob/master/rand_core/src/impls.rs#L38
        let mut left = dest;
        while left.len() >= 8 {
            let (l, r) = { left }.split_at_mut(8);
            left = r;
            let chunk: [u8; 8] = self.try_next_u64()?.to_le_bytes();
            l.copy_from_slice(&chunk);
        }
        let n = left.len();
        if n > 4 {
            let chunk: [u8; 8] = self.try_next_u64()?.to_le_bytes();
            left.copy_from_slice(&chunk[..n]);
        } else if n > 0 {
            let chunk: [u8; 4] = self.try_next_u32()?.to_le_bytes();
            left.copy_from_slice(&chunk[..n]);
        }
        Ok(())
    }
}

#[allow(unused)]
#[allow(unsafe_op_in_unsafe_fn)]
#[cxx::bridge(namespace = brave_wallet::orchard)]
mod ffi {
    // Represents output of the Orchard transaction.
    // https://github.com/zcash/orchard/blob/5c451beb05a10337a57a7fdf279c1dd6a533b805/src/pczt.rs#L210
    struct CxxOrchardOutput {
        // Amount of zatoshi being spent
        value: u64,
        // Recipient raw Orchard address.
        // Array size should match kOrchardRawBytesSize
        addr: [u8; 43],
        memo: [u8; 512],
        // Whether to use memo field in the transacition
        use_memo: bool,
    }

    #[derive(Clone)]
    struct CxxMerkleHash {
        hash: [u8; 32],
    }

    // Transaction building via zcash_wallet_core (librustzcash Builder + PCZT).
    struct CxxTransparentInput {
        txid: [u8; 32],
        index: u32,
        value: u64,
        script_pubkey: Vec<u8>,
        // Compressed secp256k1 public key.
        pubkey: Vec<u8>,
    }

    struct CxxTransparentOutput {
        script_pubkey: Vec<u8>,
        value: u64,
    }

    struct CxxShieldedSpend {
        addr: [u8; 43],
        value: u64,
        rho: [u8; 32],
        rseed: [u8; 32],
        // Witness position and authentication path.
        position: u32,
        auth_path: Vec<CxxMerkleHash>,
        // Note plaintext version (2 or 3), 0 for the pool default.
        note_version: u8,
    }

    struct CxxShieldedPoolRequest {
        // Commitment tree frontier at the anchor height.
        tree_state: Vec<u8>,
        spends: Vec<CxxShieldedSpend>,
        outputs: Vec<CxxOrchardOutput>,
    }

    struct CxxTxRequest {
        is_testnet: bool,
        target_height: u32,
        expiry_height: u32,
        lock_time: u32,
        consensus_branch_id: u32,
        is_v6: bool,
        fee: u64,
        fvk: [u8; 96],
        transparent_inputs: Vec<CxxTransparentInput>,
        transparent_outputs: Vec<CxxTransparentOutput>,
        orchard: CxxShieldedPoolRequest,
        ironwood: CxxShieldedPoolRequest,
    }

    struct CxxTransparentSignature {
        // DER-encoded ECDSA signature (without the sighash type byte).
        der: Vec<u8>,
    }

    // Input selection via zcash_client_backend. Pools: 0 transparent, 1
    // Orchard, 2 Ironwood.
    struct CxxSpendableNote {
        id: u32,
        pool: u8,
        addr: [u8; 43],
        value: u64,
        rho: [u8; 32],
        rseed: [u8; 32],
        note_version: u8,
        position: u32,
        mined_height: u32,
    }

    struct CxxSpendableUtxo {
        txid: [u8; 32],
        index: u32,
        value: u64,
        script_pubkey: Vec<u8>,
        mined_height: u32,
    }

    struct CxxProposeRequest {
        is_testnet: bool,
        target_height: u32,
        anchor_height: u32,
        fvk: [u8; 96],
        source_pool: u8,
        // Either a transparent script or a raw Orchard receiver.
        recipient_is_transparent: bool,
        recipient_script: Vec<u8>,
        recipient_addr: [u8; 43],
        // Spends all funds when false.
        has_amount: bool,
        amount: u64,
        has_memo: bool,
        memo: [u8; 512],
        notes: Vec<CxxSpendableNote>,
        utxos: Vec<CxxSpendableUtxo>,
    }

    #[derive(Clone)]
    struct CxxProposedChange {
        pool: u8,
        value: u64,
    }

    #[derive(Clone)]
    struct CxxProposal {
        fee: u64,
        note_ids: Vec<u32>,
        utxo_indices: Vec<u32>,
        payment_pool: u8,
        payment_value: u64,
        change: Vec<CxxProposedChange>,
        has_ironwood_min_actions: bool,
        ironwood_min_actions: u8,
    }

    #[derive(Clone)]
    struct CxxExtractedTransaction {
        raw_tx: Vec<u8>,
        // Internal (little-endian) byte order.
        txid: [u8; 32],
    }

    // Merkle path for the leaf in the merkle tree.
    // Used as the witness when signing transaction Orchard inputs.
    // https://github.com/zcash/incrementalmerkletree/blob/382d915c068a5691e900e129e58b3da215cba6f2/incrementalmerkletree/src/lib.rs#L606
    struct CxxMerklePath {
        position: u32,
        auth_path: Vec<CxxMerkleHash>,
        root: CxxMerkleHash,
    }

    // Previous output spent by a transparent input. Test-only: used to compute
    // the shielded signature hash when verifying a serialized transaction.
    struct CxxTransparentPrevoutForTesting {
        txid: [u8; 32],
        index: u32,
        amount: u64,
        script_pubkey: Vec<u8>,
    }

    // Represents spending for a single Orchard note.
    // https://github.com/zcash/orchard/blob/5c451beb05a10337a57a7fdf279c1dd6a533b805/src/pczt.rs#L129
    struct CxxOrchardSpend {
        fvk: [u8; 96],
        sk: [u8; 32],
        // Note value
        value: u64,
        addr: [u8; 43],
        rho: [u8; 32],
        r: [u8; 32],
        // Witness merkle path
        merkle_path: CxxMerklePath,
    }

    // Represents compact Orchard action which is a piece of transaction data
    // stored in the blockchain. Parts of this action are used for different
    // purposes. cmx is used to construct commitment tree, nullifier is used to
    // construct nullifier set. ephemeral_key add enc_cipher_text check whether
    // this action is related to the account. https://github.com/zcash/orchard/blob/5c451beb05a10337a57a7fdf279c1dd6a533b805/src/note_encryption.rs#L271
    struct CxxOrchardCompactAction {
        nullifier: [u8; 32],       // kOrchardNullifierSize
        ephemeral_key: [u8; 32],   // kOrchardEphemeralKeySize
        cmx: [u8; 32],             // kOrchardCmxSize
        enc_cipher_text: [u8; 52], // kOrchardCipherTextSize
        block_id: u32,
        is_block_last_action: bool,
    }

    // Represents information about tree state at the end of the block prior to
    // the scan range. Used in batch decoding to allow inserting leafs to the
    // tree. https://github.com/zcash/incrementalmerkletree/blob/382d915c068a5691e900e129e58b3da215cba6f2/incrementalmerkletree/src/frontier.rs#L35
    #[derive(Clone)]
    struct CxxOrchardShardTreeState {
        // Frontier is a compressed representation of merkle tree state at some
        // leaf position It allows to compute merkle path to the next leafs
        // without storing all the tree May be empty if no frontier inserted(In
        // case of append)
        frontier: Vec<u8>,
        // Block height of the previous block prior to the scan range
        // The height of the block
        block_height: u32,
        // Tree size of the tree at the end of the prior block, used to
        // calculate leafs indexes
        tree_size: u32,
    }

    // Retention of the leaf in the shard tree descibes lifetime of the leaf.
    // Leafs which are marked couldn't be pruned and checkpointed leafs also
    // keep tree state for the leaf. https://github.com/zcash/incrementalmerkletree/blob/382d915c068a5691e900e129e58b3da215cba6f2/incrementalmerkletree/src/lib.rs#L82
    #[derive(Clone)]
    struct CxxOrchardCheckpointRetention {
        checkpoint: bool,
        marked: bool,
        checkpoint_id: u32,
    }

    // Represents a leaf of the shard tree as a pair of
    // the hash value and leaf retention.
    #[derive(Clone)]
    struct CxxOrchardShardTreeLeaf {
        hash: [u8; 32],
        retention: CxxOrchardCheckpointRetention,
    }

    #[derive(Clone)]
    struct CxxOrchardShardTreeLeafs {
        commitments: Vec<CxxOrchardShardTreeLeaf>,
    }

    // Address of the shard in the shard tree
    // https://github.com/zcash/incrementalmerkletree/blob/db4ad58965f1870d2dac1d8e0d594cfaa0541e98/incrementalmerkletree/src/lib.rs#L356
    #[derive(Default)]
    struct CxxOrchardShardAddress {
        level: u8,
        index: u32,
    }

    // Serialized binary tree representation of the shard tree cap
    // To be inserted to the shard tree store
    // https://github.com/zcash/librustzcash/blob/205d4c930319b7b6d24aeb4efde69e9b4d1b6f7b/zcash_client_sqlite/src/wallet/commitment_tree.rs#L558
    #[derive(Default)]
    struct CxxOrchardShardTreeCap {
        data: Vec<u8>,
    }

    // Serialized binart representation of the shard tree shard
    // To be inserted to the shard tree store
    //https://github.com/zcash/librustzcash/blob/205d4c930319b7b6d24aeb4efde69e9b4d1b6f7b/zcash_client_sqlite/src/wallet/commitment_tree.rs#L478
    #[derive(Default)]
    struct CxxOrchardShard {
        address: CxxOrchardShardAddress,
        // Maybe empty on uncompleted shards
        hash: Vec<u8>,
        data: Vec<u8>,
    }

    // Represents checkpoint data to be stored in the shard tree
    // https://github.com/zcash/incrementalmerkletree/blob/db4ad58965f1870d2dac1d8e0d594cfaa0541e98/shardtree/src/store.rs#L271
    #[derive(Default)]
    struct CxxOrchardCheckpoint {
        empty: bool,
        position: u32,
        mark_removed: Vec<u32>,
    }

    // Checkpoint Id + Checkpoint value
    #[derive(Default)]
    struct CxxOrchardCheckpointBundle {
        checkpoint_id: u32,
        checkpoint: CxxOrchardCheckpoint,
    }

    extern "Rust" {
        type CxxProposalResult;
        // Selects inputs and computes fee and change with
        // zcash_client_backend's GreedyInputSelector.
        fn propose_transaction(request: &CxxProposeRequest) -> Box<CxxProposalResult>;
        fn is_ok(self: &CxxProposalResult) -> bool;
        fn error_message(self: &CxxProposalResult) -> String;
        fn value(self: &CxxProposalResult) -> CxxProposal;

        type CxxProvenTransaction;
        type CxxProvenTransactionResult;
        type CxxSighashesResult;
        type CxxExtractedTransactionResult;

        // ZIP 317 fee of a v6 transaction with the given P2PKH input/output
        // counts and Orchard/Ironwood spend/output counts. Returns false on
        // overflow.
        fn calculate_zip317_fee(
            transparent_inputs: u32,
            transparent_outputs: u32,
            orchard_spends: u32,
            orchard_outputs: u32,
            ironwood_spends: u32,
            ironwood_outputs: u32,
            fee: &mut u64,
        ) -> bool;

        // Builds the transaction, creates Orchard/Ironwood proofs. Heavy: call
        // on a background thread. OS RNG is used.
        fn create_proven_transaction(request: &CxxTxRequest) -> Box<CxxProvenTransactionResult>;
        // Deterministic RNG. Must not be used in production, only in tests.
        fn create_testing_proven_transaction(
            request: &CxxTxRequest,
            rng_seed: u64,
        ) -> Box<CxxProvenTransactionResult>;
        fn is_ok(self: &CxxProvenTransactionResult) -> bool;
        fn error_message(self: &CxxProvenTransactionResult) -> String;
        fn unwrap(self: &mut CxxProvenTransactionResult) -> Box<CxxProvenTransaction>;

        // Signature hashes of the transparent inputs, in input order.
        fn transparent_sighashes(self: &CxxProvenTransaction) -> Box<CxxSighashesResult>;
        fn is_ok(self: &CxxSighashesResult) -> bool;
        fn error_message(self: &CxxSighashesResult) -> String;
        fn value(self: &CxxSighashesResult) -> Vec<CxxMerkleHash>;

        // Applies transparent signatures (one per input, in order), signs
        // Orchard/Ironwood spends with `orchard_sk` and serializes the tx.
        fn finalize(
            self: &CxxProvenTransaction,
            transparent_signatures: Vec<CxxTransparentSignature>,
            orchard_sk: &[u8; 32],
            has_orchard_sk: bool,
        ) -> Box<CxxExtractedTransactionResult>;
        // Deterministic RNG. Must not be used in production, only in tests.
        fn finalize_for_testing(
            self: &CxxProvenTransaction,
            transparent_signatures: Vec<CxxTransparentSignature>,
            orchard_sk: &[u8; 32],
            has_orchard_sk: bool,
            rng_seed: u64,
        ) -> Box<CxxExtractedTransactionResult>;
        fn is_ok(self: &CxxExtractedTransactionResult) -> bool;
        fn error_message(self: &CxxExtractedTransactionResult) -> String;
        fn value(self: &CxxExtractedTransactionResult) -> CxxExtractedTransaction;

        // Extended spending key is a key used to derive new keys in the Orchard
        // protocol. https://zips.z.cash/zip-0032#orchard-extended-keys
        type CxxOrchardExtendedSpendingKey;
        // Orchard transation part in unsigned state.
        // https://github.com/zcash/orchard/blob/5c451beb05a10337a57a7fdf279c1dd6a533b805/src/bundle.rs#L152
        type CxxOrchardUnauthorizedBundle;
        // Signed and ready-to-use Orchard transaction part.
        type CxxOrchardAuthorizedBundle;
        // Result of the batch decoding.
        // Contains discovered notes and all nullifiers
        // along with the data needed to update the shard tree.
        type CxxOrchardDecodedBlocksBundle;
        // Original shard tree with size of 32.
        type CxxOrchardShardTree;
        // Testing shard tree with size of 8.
        type CxxOrchardTestingShardTree;
        // Merkle path in the shard tree for the provided leaf position.
        type CxxOrchardWitness;

        type CxxOrchardExtendedSpendingKeyResult;
        type CxxOrchardUnauthorizedBundleResult;
        type CxxOrchardAuthorizedBundleResult;
        type CxxOrchardWitnessResult;
        type CxxOrchardDecodedBlocksBundleResult;
        type CxxOrchardTestingShardTreeResult;
        type CxxOrchardShardTreeResult;

        type CxxOrchardShardResultWrapper;
        type CxxBoolResultWrapper;
        type CxxOrchardShardTreeCapResultWrapper;
        type CxxCheckpointIdResultWrapper;
        type CxxCheckpointBundleResultWrapper;
        type CxxCheckpointCountResultWrapper;
        type CxxCheckpointsResultWrapper;
        type CxxShardRootsResultWrapper;
        type CxxRetainedCheckpointsResultWrapper;

        // OsRng is used
        fn create_orchard_bundle(
            tree_state: &[u8],
            fvk: &[u8; 96],
            spends: Vec<CxxOrchardSpend>,
            outputs: Vec<CxxOrchardOutput>,
            ironwood: bool,
            is_v6_transaction: bool,
        ) -> Box<CxxOrchardUnauthorizedBundleResult>;

        // Creates orchard bundle with mocked rng using provided rng seed.
        // Must not be used in production, only in tests.
        fn create_testing_orchard_bundle(
            tree_state: &[u8],
            fvk: &[u8; 96],
            spends: Vec<CxxOrchardSpend>,
            outputs: Vec<CxxOrchardOutput>,
            rng_seed: u64,
            ironwood: bool,
            is_v6_transaction: bool,
        ) -> Box<CxxOrchardUnauthorizedBundleResult>;

        fn generate_orchard_extended_spending_key_from_seed(
            bytes: &[u8],
        ) -> Box<CxxOrchardExtendedSpendingKeyResult>;

        fn is_ok(self: &CxxOrchardExtendedSpendingKeyResult) -> bool;
        fn error_message(self: &CxxOrchardExtendedSpendingKeyResult) -> String;
        fn unwrap(
            self: &mut CxxOrchardExtendedSpendingKeyResult,
        ) -> Box<CxxOrchardExtendedSpendingKey>;

        fn batch_decode(
            fvk_bytes: &[u8; 96], // Array size should match kOrchardFullViewKeySize
            prior_tree_state: CxxOrchardShardTreeState,
            actions: Vec<CxxOrchardCompactAction>,
        ) -> Box<CxxOrchardDecodedBlocksBundleResult>;

        // Same as batch_decode but trial-decrypts the actions under the
        // Ironwood (v3 note plaintext) domain. The resulting bundle feeds a
        // separate Ironwood commitment tree. fvk array size should match
        // kOrchardFullViewKeySize.
        fn batch_decode_ironwood(
            fvk_bytes: &[u8; 96],
            prior_tree_state: CxxOrchardShardTreeState,
            actions: Vec<CxxOrchardCompactAction>,
        ) -> Box<CxxOrchardDecodedBlocksBundleResult>;

        fn derive(
            self: &CxxOrchardExtendedSpendingKey,
            index: u32,
        ) -> Box<CxxOrchardExtendedSpendingKeyResult>;
        // External addresses can be used for receiving funds from external
        // senders.
        fn external_address(
            self: &CxxOrchardExtendedSpendingKey,
            diversifier_index: u32,
        ) -> [u8; 43]; // Array size should match kOrchardRawBytesSize
                       // Internal addresses are used for change or internal
                       // shielding and shouldn't be exposed to public.
        fn internal_address(
            self: &CxxOrchardExtendedSpendingKey,
            diversifier_index: u32,
        ) -> [u8; 43]; // Array size should match kOrchardRawBytesSize
        fn full_view_key(self: &CxxOrchardExtendedSpendingKey) -> [u8; 96]; // Array size sohuld match kOrchardFullViewKeySize

        fn spending_key(self: &CxxOrchardExtendedSpendingKey) -> [u8; 32]; // Array size should match kSpendingKeySize

        fn is_ok(self: &CxxOrchardAuthorizedBundleResult) -> bool;
        fn error_message(self: &CxxOrchardAuthorizedBundleResult) -> String;
        fn unwrap(self: &mut CxxOrchardAuthorizedBundleResult) -> Box<CxxOrchardAuthorizedBundle>;

        fn is_ok(self: &CxxOrchardUnauthorizedBundleResult) -> bool;
        fn error_message(self: &CxxOrchardUnauthorizedBundleResult) -> String;
        fn unwrap(
            self: &mut CxxOrchardUnauthorizedBundleResult,
        ) -> Box<CxxOrchardUnauthorizedBundle>;

        fn is_ok(self: &CxxOrchardDecodedBlocksBundleResult) -> bool;
        fn error_message(self: &CxxOrchardDecodedBlocksBundleResult) -> String;
        fn unwrap(
            self: &mut CxxOrchardDecodedBlocksBundleResult,
        ) -> Box<CxxOrchardDecodedBlocksBundle>;

        fn size(self: &CxxOrchardDecodedBlocksBundle) -> usize;
        fn note_value(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> u64;
        // Result array size should match kOrchardNullifierSize
        // fvk array size should match kOrchardFullViewKeySize
        fn note_nullifier(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> [u8; 32];
        fn note_rho(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> [u8; 32];
        fn note_rseed(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> [u8; 32];
        fn note_addr(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> [u8; 43];
        fn note_block_height(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> u32;
        fn note_commitment_tree_position(self: &CxxOrchardDecodedBlocksBundle, index: usize)
            -> u32;

        fn is_ok(self: &CxxOrchardShardTreeResult) -> bool;
        fn error_message(self: &CxxOrchardShardTreeResult) -> String;
        fn unwrap(self: &mut CxxOrchardShardTreeResult) -> Box<CxxOrchardShardTree>;

        fn is_ok(self: &CxxOrchardTestingShardTreeResult) -> bool;
        fn error_message(self: &CxxOrchardTestingShardTreeResult) -> String;
        fn unwrap(self: &mut CxxOrchardTestingShardTreeResult) -> Box<CxxOrchardTestingShardTree>;

        // Orchard digest is desribed here https://zips.z.cash/zip-0244#t-4-orchard-digest
        // Used in constructing signature digest and tx id
        fn orchard_digest(self: &CxxOrchardUnauthorizedBundle) -> [u8; 32]; // Array size should match kZCashDigestSize
                                                                            // Completes unauthorized bundle to authorized state
                                                                            // Signature digest should be constructed as desribed in https://zips.z.cash/zip-0244#signature-digest
        fn complete(
            self: &CxxOrchardUnauthorizedBundle,
            sighash: [u8; 32],
        ) -> Box<CxxOrchardAuthorizedBundleResult>; // Array size should match
                                                    // kZCashDigestSize

        // Orchard part of v5 transaction as described in
        // https://zips.z.cash/zip-0225
        fn raw_tx(self: &CxxOrchardAuthorizedBundle) -> Vec<u8>;

        // Witness is used to construct zk-proof for the transaction
        fn is_ok(self: &CxxOrchardWitnessResult) -> bool;
        fn error_message(self: &CxxOrchardWitnessResult) -> String;
        fn unwrap(self: &mut CxxOrchardWitnessResult) -> Box<CxxOrchardWitness>;
        fn size(self: &CxxOrchardWitness) -> usize;
        fn item(self: &CxxOrchardWitness, index: usize) -> [u8; 32];

        // Creates shard tree of default orchard height
        fn create_orchard_shard_tree(
            delegate: UniquePtr<CxxOrchardShardTreeDelegate>,
        ) -> Box<CxxOrchardShardTreeResult>;
        // Creates shard tree of smaller size for testing purposes
        fn create_orchard_testing_shard_tree(
            delegate: UniquePtr<CxxOrchardShardTreeDelegate>,
        ) -> Box<CxxOrchardTestingShardTreeResult>;

        fn insert_commitments(
            self: &mut CxxOrchardShardTree,
            scan_result: &mut CxxOrchardDecodedBlocksBundle,
        ) -> bool;
        fn calculate_witness(
            self: &mut CxxOrchardShardTree,
            commitment_tree_position: u32,
            checkpoint: u32,
        ) -> Box<CxxOrchardWitnessResult>;
        fn truncate(self: &mut CxxOrchardShardTree, checkpoint_id: u32) -> bool;

        fn insert_commitments(
            self: &mut CxxOrchardTestingShardTree,
            scan_result: &mut CxxOrchardDecodedBlocksBundle,
        ) -> bool;
        fn calculate_witness(
            self: &mut CxxOrchardTestingShardTree,
            commitment_tree_position: u32,
            checkpoint: u32,
        ) -> Box<CxxOrchardWitnessResult>;
        fn truncate(self: &mut CxxOrchardTestingShardTree, checkpoint_id: u32) -> bool;

        // Size matches kOrchardCmxSize in zcash_utils
        fn create_mock_commitment(position: u32, seed: u32) -> [u8; 32];

        // Test-only. Parses a serialized Orchard/Ironwood bundle and verifies
        // its proof and signatures against `sighash`. Returns an empty string
        // on success, otherwise an error description.
        fn verify_orchard_bundle_for_testing(
            raw_bundle: &[u8],
            sighash: [u8; 32],
            ironwood: bool,
            is_v6_transaction: bool,
        ) -> String;

        // Test-only. Parses a serialized v5/v6 transaction with upstream
        // zcash_primitives, recomputes its shielded signature hash and verifies
        // the proofs and signatures of its Orchard/Ironwood bundles. Returns an
        // empty string on success, otherwise an error description.
        fn verify_transaction_for_testing(
            raw_tx: &[u8],
            prevouts: Vec<CxxTransparentPrevoutForTesting>,
        ) -> String;
        fn create_mock_decode_result(
            prior_tree_state: CxxOrchardShardTreeState,
            commitments: CxxOrchardShardTreeLeafs,
        ) -> Box<CxxOrchardDecodedBlocksBundleResult>;

        fn wrap_shard_tree_shard(item: CxxOrchardShard) -> Box<CxxOrchardShardResultWrapper>;
        fn wrap_shard_tree_shard_error() -> Box<CxxOrchardShardResultWrapper>;
        fn wrap_shard_tree_shard_none() -> Box<CxxOrchardShardResultWrapper>;

        fn wrap_bool(item: bool) -> Box<CxxBoolResultWrapper>;
        fn wrap_bool_error() -> Box<CxxBoolResultWrapper>;

        fn wrap_shard_tree_cap(
            item: CxxOrchardShardTreeCap,
        ) -> Box<CxxOrchardShardTreeCapResultWrapper>;
        fn wrap_shard_tree_cap_error() -> Box<CxxOrchardShardTreeCapResultWrapper>;
        fn wrap_shard_tree_cap_none() -> Box<CxxOrchardShardTreeCapResultWrapper>;

        fn wrap_checkpoint_id(item: u32) -> Box<CxxCheckpointIdResultWrapper>;
        fn wrap_checkpoint_id_error() -> Box<CxxCheckpointIdResultWrapper>;
        fn wrap_checkpoint_id_none() -> Box<CxxCheckpointIdResultWrapper>;

        fn wrap_checkpoint_bundle(
            item: CxxOrchardCheckpointBundle,
        ) -> Box<CxxCheckpointBundleResultWrapper>;
        fn wrap_checkpoint_bundle_error() -> Box<CxxCheckpointBundleResultWrapper>;
        fn wrap_checkpoint_bundle_none() -> Box<CxxCheckpointBundleResultWrapper>;

        fn wrap_checkpoint_count(item: usize) -> Box<CxxCheckpointCountResultWrapper>;
        fn wrap_checkpoint_count_error() -> Box<CxxCheckpointCountResultWrapper>;

        fn wrap_checkpoints(
            item: Vec<CxxOrchardCheckpointBundle>,
        ) -> Box<CxxCheckpointsResultWrapper>;
        fn wrap_checkpoints_error() -> Box<CxxCheckpointsResultWrapper>;

        fn wrap_shard_tree_roots(
            item: Vec<CxxOrchardShardAddress>,
        ) -> Box<CxxShardRootsResultWrapper>;
        fn wrap_shard_tree_roots_error() -> Box<CxxShardRootsResultWrapper>;

        fn wrap_retained_checkpoints(item: Vec<u32>) -> Box<CxxRetainedCheckpointsResultWrapper>;
        fn wrap_retained_checkpoints_error() -> Box<CxxRetainedCheckpointsResultWrapper>;
    }

    unsafe extern "C++" {
        include!(
            "brave/components/brave_wallet/browser/zcash/rust/cxx_orchard_shard_tree_delegate.h"
        );

        type CxxOrchardShardTreeDelegate;

        fn LastShard(&self, shard_level: u8) -> Box<CxxOrchardShardResultWrapper>;
        fn GetShard(&self, addr: &CxxOrchardShardAddress) -> Box<CxxOrchardShardResultWrapper>;
        fn PutShard(&self, tree: &CxxOrchardShard) -> Box<CxxBoolResultWrapper>;
        fn GetShardRoots(&self, shard_level: u8) -> Box<CxxShardRootsResultWrapper>;
        fn Truncate(&self, address: &CxxOrchardShardAddress) -> Box<CxxBoolResultWrapper>;
        fn GetCap(&self) -> Box<CxxOrchardShardTreeCapResultWrapper>;
        fn PutCap(&self, tree: &CxxOrchardShardTreeCap) -> Box<CxxBoolResultWrapper>;
        fn MinCheckpointId(&self) -> Box<CxxCheckpointIdResultWrapper>;
        fn MaxCheckpointId(&self) -> Box<CxxCheckpointIdResultWrapper>;
        fn AddCheckpoint(
            &self,
            checkpoint_id: u32,
            checkpoint: &CxxOrchardCheckpoint,
        ) -> Box<CxxBoolResultWrapper>;
        fn UpdateCheckpoint(
            &self,
            checkpoint_id: u32,
            checkpoint: &CxxOrchardCheckpoint,
        ) -> Box<CxxBoolResultWrapper>;
        fn CheckpointCount(&self) -> Box<CxxCheckpointCountResultWrapper>;
        fn CheckpointAtDepth(&self, depth: usize) -> Box<CxxCheckpointBundleResultWrapper>;
        fn GetCheckpoint(&self, checkpoint_id: u32) -> Box<CxxCheckpointBundleResultWrapper>;
        fn RemoveCheckpoint(&self, checkpoint_id: u32) -> Box<CxxBoolResultWrapper>;
        fn TruncateCheckpoint(&self, checkpoint_id: u32) -> Box<CxxBoolResultWrapper>;
        fn GetCheckpoints(&self, limit: usize) -> Box<CxxCheckpointsResultWrapper>;
        fn AddRetainedCheckpoint(&self, checkpoint_id: u32) -> Box<CxxBoolResultWrapper>;
        fn RemoveRetainedCheckpoint(&self, checkpoint_id: u32) -> Box<CxxBoolResultWrapper>;
        fn GetRetainedCheckpoints(&self) -> Box<CxxRetainedCheckpointsResultWrapper>;
    }
}

#[derive(Debug)]
pub enum Error {
    Zip32(Zip32Error),
    WrongInputError,
    WrongOutputError,
    BuildError,
    FvkError,
    OrchardActionFormatError,
    ShardStoreError,
    OrchardBuilder(OrchardBuildError),
    WitnessError,
    SpendError,
}

impl_error!(Zip32Error, Zip32);
impl_error!(OrchardBuildError, OrchardBuilder);

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match &self {
            Error::Zip32(e) => write!(f, "Zip32 Error: {e}"),
            Error::OrchardBuilder(e) => write!(f, "Error: {}", e.to_string()),
            Error::WrongOutputError => write!(f, "Error: Can't parse output"),
            Error::BuildError => write!(f, "Error, build error"),
            Error::OrchardActionFormatError => write!(f, "Error, orchard action format error"),
            Error::FvkError => write!(f, "Error, fvk format error"),
            Error::ShardStoreError => write!(f, "Shard store error"),
            Error::WrongInputError => write!(f, "Wrong input error"),
            Error::WitnessError => write!(f, "Witness error"),
            Error::SpendError => write!(f, "Spend error"),
        }
    }
}

impl error::Error for Error {
    fn source(&self) -> Option<&(dyn error::Error + 'static)> {
        Some(self)
    }
}

// Different random sources are used for testing and for release
// Since Orchard uses randomness we need to mock it to get
// deterministic resuluts in tests.
#[derive(Clone)]
enum OrchardRandomSource {
    OsRng(OsRng),
    MockRng(MockRng),
}

// Unauthorized bundle is a bundle without generated proof, but it
// contains Orchard digest needed to calculate tx signature digests.
#[derive(Clone)]
pub struct OrchardUnauthorizedBundleValue {
    unauthorized_bundle: Bundle<InProgress<Unproven, Unauthorized>, Amount>,
    rng: OrchardRandomSource,
    asks: Vec<SpendAuthorizingKey>,
    // Transaction version this bundle's commitment/digest should be computed
    // against. An Ironwood-pool bundle only exists in a v6 transaction (per
    // the orchard crate, computing its commitment under V5 is an error), and
    // an Orchard-pool bundle needs V6 too when it coexists with an Ironwood
    // bundle in the same v6 transaction.
    tx_version: OrchardTxVersion,
}

// Authorized bundle is a bundle where inputs are signed with signature digests
// and proof is generated.
#[derive(Clone)]
pub struct OrchardAuthorizedBundleValue {
    raw_tx: Vec<u8>,
}

#[derive(Clone)]
pub struct DecryptedOrchardOutput {
    note: <OrchardDomain as Domain>::Note,
    block_height: u32,
    commitment_tree_position: u32,
}

#[derive(Clone)]
pub struct OrchardDecodedBlocksBundleValue {
    fvk: [u8; 96],
    outputs: Vec<DecryptedOrchardOutput>,
    commitments: Vec<(MerkleHashOrchard, Retention<BlockHeight>)>,
    prior_tree_state: CxxOrchardShardTreeState,
}

pub struct OrchardWitnessValue {
    path: MarkleHashVec,
}

pub struct OrchardGenericShardTreeBundleValue<const T: u8, const S: u8, const P: u8> {
    tree: ShardTree<ShardStoreImpl<orchard::tree::MerkleHashOrchard, S>, T, S>,
}

type OrchardShardTreeValue =
    OrchardGenericShardTreeBundleValue<TREE_HEIGHT, SHARD_HEIGHT, PRUNING_DEPTH>;
type OrchardTestingShardTreeValue = OrchardGenericShardTreeBundleValue<
    TESTING_TREE_HEIGHT,
    TESTING_SHARD_HEIGHT,
    TESTING_PRUNING_DEPTH,
>;

#[derive(Clone)]
pub struct MarkleHashVec(Vec<MerkleHashOrchard>);

impl From<incrementalmerkletree::MerklePath<MerkleHashOrchard, 8>> for MarkleHashVec {
    fn from(item: incrementalmerkletree::MerklePath<MerkleHashOrchard, 8>) -> Self {
        let mut result: Vec<MerkleHashOrchard> = vec![];
        for elem in item.path_elems() {
            result.push(*elem);
        }
        MarkleHashVec(result)
    }
}

struct CxxOrchardExtendedSpendingKey(OrchardExtendedSpendingKey);
struct CxxOrchardAuthorizedBundle(OrchardAuthorizedBundleValue);
struct CxxOrchardUnauthorizedBundle(OrchardUnauthorizedBundleValue);
struct CxxOrchardDecodedBlocksBundle(OrchardDecodedBlocksBundleValue);
struct CxxOrchardShardTree(OrchardShardTreeValue);
struct CxxOrchardTestingShardTree(OrchardTestingShardTreeValue);
struct CxxOrchardWitness(OrchardWitnessValue);

struct CxxOrchardExtendedSpendingKeyResult(Result<Option<CxxOrchardExtendedSpendingKey>, Error>);
struct CxxOrchardAuthorizedBundleResult(Result<Option<CxxOrchardAuthorizedBundle>, Error>);
struct CxxOrchardUnauthorizedBundleResult(Result<Option<CxxOrchardUnauthorizedBundle>, Error>);
struct CxxOrchardDecodedBlocksBundleResult(Result<Option<CxxOrchardDecodedBlocksBundle>, Error>);
struct CxxOrchardShardTreeResult(Result<Option<CxxOrchardShardTree>, Error>);
struct CxxOrchardWitnessResult(Result<Option<CxxOrchardWitness>, Error>);
struct CxxOrchardTestingShardTreeResult(Result<Option<CxxOrchardTestingShardTree>, Error>);

impl_result!(
    CxxOrchardExtendedSpendingKey,
    CxxOrchardExtendedSpendingKeyResult,
    OrchardExtendedSpendingKey
);
impl_result!(
    CxxOrchardAuthorizedBundle,
    CxxOrchardAuthorizedBundleResult,
    OrchardAuthorizedBundleValue
);
impl_result!(
    CxxOrchardUnauthorizedBundle,
    CxxOrchardUnauthorizedBundleResult,
    OrchardUnauthorizedBundleValue
);
impl_result!(
    CxxOrchardDecodedBlocksBundle,
    CxxOrchardDecodedBlocksBundleResult,
    OrchardDecodedBlocksBundleValue
);
impl_result!(CxxOrchardShardTree, CxxOrchardShardTreeResult, OrchardShardTreeValue);
impl_result!(
    CxxOrchardTestingShardTree,
    CxxOrchardTestingShardTreeResult,
    OrchardTestingShardTreeValue
);
impl_result!(CxxOrchardWitness, CxxOrchardWitnessResult, OrchardWitnessValue);

// Shard store interface results
struct CxxOrchardShardResultWrapper(Result<Option<CxxOrchardShard>, Error>);
struct CxxBoolResultWrapper(Result<bool, Error>);
struct CxxOrchardShardTreeCapResultWrapper(Result<Option<CxxOrchardShardTreeCap>, Error>);
struct CxxCheckpointIdResultWrapper(Result<Option<u32>, Error>);
struct CxxCheckpointBundleResultWrapper(Result<Option<CxxOrchardCheckpointBundle>, Error>);
struct CxxCheckpointsResultWrapper(Result<Vec<CxxOrchardCheckpointBundle>, Error>);
struct CxxShardRootsResultWrapper(Result<Vec<CxxOrchardShardAddress>, Error>);
struct CxxCheckpointCountResultWrapper(Result<usize, Error>);
struct CxxRetainedCheckpointsResultWrapper(Result<Vec<u32>, Error>);

impl_result_option_wrapper!(
    CxxOrchardShard,
    CxxOrchardShardResultWrapper,
    wrap_shard_tree_shard,
    wrap_shard_tree_shard_error,
    wrap_shard_tree_shard_none
);
impl_result_option_wrapper!(
    CxxOrchardShardTreeCap,
    CxxOrchardShardTreeCapResultWrapper,
    wrap_shard_tree_cap,
    wrap_shard_tree_cap_error,
    wrap_shard_tree_cap_none
);
impl_result_option_wrapper!(
    u32,
    CxxCheckpointIdResultWrapper,
    wrap_checkpoint_id,
    wrap_checkpoint_id_error,
    wrap_checkpoint_id_none
);
impl_result_option_wrapper!(
    CxxOrchardCheckpointBundle,
    CxxCheckpointBundleResultWrapper,
    wrap_checkpoint_bundle,
    wrap_checkpoint_bundle_error,
    wrap_checkpoint_bundle_none
);
impl_result_wrapper!(bool, CxxBoolResultWrapper, wrap_bool, wrap_bool_error);
impl_result_wrapper!(
    usize,
    CxxCheckpointCountResultWrapper,
    wrap_checkpoint_count,
    wrap_checkpoint_count_error
);
impl_result_wrapper!(
    Vec<CxxOrchardCheckpointBundle>,
    CxxCheckpointsResultWrapper,
    wrap_checkpoints,
    wrap_checkpoints_error
);
impl_result_wrapper!(
    Vec<CxxOrchardShardAddress>,
    CxxShardRootsResultWrapper,
    wrap_shard_tree_roots,
    wrap_shard_tree_roots_error
);
impl_result_wrapper!(
    Vec<u32>,
    CxxRetainedCheckpointsResultWrapper,
    wrap_retained_checkpoints,
    wrap_retained_checkpoints_error
);

fn generate_orchard_extended_spending_key_from_seed(
    bytes: &[u8],
) -> Box<CxxOrchardExtendedSpendingKeyResult> {
    Box::new(CxxOrchardExtendedSpendingKeyResult::from(
        OrchardExtendedSpendingKey::master(bytes).map_err(Error::from),
    ))
}

impl CxxOrchardExtendedSpendingKey {
    fn derive(
        self: &CxxOrchardExtendedSpendingKey,
        index: u32,
    ) -> Box<CxxOrchardExtendedSpendingKeyResult> {
        Box::new(CxxOrchardExtendedSpendingKeyResult::from(
            self.0.derive_child(OrchardChildIndex::hardened(index)).map_err(Error::from),
        ))
    }

    fn external_address(self: &CxxOrchardExtendedSpendingKey, diversifier_index: u32) -> [u8; 43] {
        let address =
            OrchardFVK::from(&self.0).address_at(diversifier_index, OrchardScope::External);
        address.to_raw_address_bytes()
    }

    fn internal_address(self: &CxxOrchardExtendedSpendingKey, diversifier_index: u32) -> [u8; 43] {
        let address =
            OrchardFVK::from(&self.0).address_at(diversifier_index, OrchardScope::Internal);
        address.to_raw_address_bytes()
    }

    fn full_view_key(self: &CxxOrchardExtendedSpendingKey) -> [u8; 96] {
        OrchardFVK::from(&self.0).to_bytes()
    }

    fn spending_key(self: &CxxOrchardExtendedSpendingKey) -> [u8; 32] {
        *self.0.sk().to_bytes()
    }
}

impl CxxOrchardAuthorizedBundle {
    fn raw_tx(self: &CxxOrchardAuthorizedBundle) -> Vec<u8> {
        self.0.raw_tx.clone()
    }
}

fn create_orchard_builder_internal(
    orchard_tree_bytes: &[u8],
    fvk: &[u8; 96],
    spends: Vec<CxxOrchardSpend>,
    outputs: Vec<CxxOrchardOutput>,
    random_source: OrchardRandomSource,
    ironwood: bool,
    is_v6_transaction: bool,
) -> Box<CxxOrchardUnauthorizedBundleResult> {
    let tx_version = if is_v6_transaction { OrchardTxVersion::V6 } else { OrchardTxVersion::V5 };
    // To construct transaction orchard tree state of some block should be
    // provided But in tests we can use empty anchor.
    let anchor = if orchard_tree_bytes.len() > 0 {
        match read_commitment_tree::<
            MerkleHashOrchard,
            _,
            { orchard::NOTE_COMMITMENT_TREE_DEPTH as u8 },
        >(&orchard_tree_bytes[..])
        {
            Ok(tree) => Anchor::from(tree.root()),
            Err(_e) => {
                return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(Error::from(
                    OrchardBuildError::AnchorMismatch,
                ))))
            }
        }
    } else {
        orchard::Anchor::empty_tree()
    };

    // A legacy-Orchard bundle inside a v6 transaction must use the post-NU6.3
    // protocol (`orchard_v3`), matching Ironwood's circuit; `orchard_v2` is
    // only for a v5-only transaction, i.e. before NU6.3 activation. Using the
    // wrong one builds a proof with the wrong circuit version, which is
    // rejected by the network at verification.
    let bundle_version = if ironwood {
        BundleVersion::ironwood_v3()
    } else if is_v6_transaction {
        BundleVersion::orchard_v3()
    } else {
        BundleVersion::orchard_v2()
    };

    let mut builder = match orchard::builder::Builder::new(
        orchard::builder::BundleType::DEFAULT,
        bundle_version,
        // `default_flags` picks the only representable `cross_address_enabled`
        // value for this bundle version (e.g. post-NU6.3 Orchard forbids
        // `true`, unlike `OrchardFlags::ENABLED`, which would make
        // `Builder::new` fail).
        bundle_version.default_flags(),
        anchor,
    ) {
        Ok(builder) => builder,
        Err(e) => return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(Error::from(e)))),
    };

    let mut asks: Vec<SpendAuthorizingKey> = vec![];

    for spend in spends {
        let fvk = OrchardFVK::from_bytes(&spend.fvk);
        if fvk.is_none().into() {
            return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(Error::FvkError)));
        }

        let auth_path = spend
            .merkle_path
            .auth_path
            .iter()
            .map(|v| {
                let hash = MerkleHashOrchard::from_bytes(&v.hash);
                if hash.is_some().into() {
                    Ok(hash.unwrap())
                } else {
                    Err(Error::WitnessError)
                }
            })
            .collect::<Result<Vec<MerkleHashOrchard>, _>>();

        if auth_path.is_err() {
            return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(Error::WitnessError)));
        }

        let auth_path_sized: Result<[MerkleHashOrchard; orchard::NOTE_COMMITMENT_TREE_DEPTH], _> =
            auth_path.unwrap().try_into();
        if auth_path_sized.is_err() {
            return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(Error::WitnessError)));
        }

        let merkle_path =
            MerklePath::from_parts(spend.merkle_path.position, auth_path_sized.unwrap());

        let rho = Rho::from_bytes(&spend.rho);
        if rho.is_none().into() {
            return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(
                Error::OrchardActionFormatError,
            )));
        }
        let rseed = RandomSeed::from_bytes(spend.r, &rho.unwrap());
        if rseed.is_none().into() {
            return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(
                Error::OrchardActionFormatError,
            )));
        }
        let addr = orchard::Address::from_raw_address_bytes(&spend.addr);
        if addr.is_none().into() {
            return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(Error::WrongInputError)));
        }

        let note = orchard::Note::from_parts(
            addr.unwrap(),
            NoteValue::from_raw(spend.value),
            rho.unwrap().clone(),
            rseed.unwrap(),
            if ironwood { NoteVersion::V3 } else { NoteVersion::V2 },
        );

        if note.is_none().into() {
            return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(
                Error::OrchardActionFormatError,
            )));
        }

        let add_spend_result = builder.add_spend(fvk.unwrap(), note.unwrap(), merkle_path);
        if add_spend_result.is_err() {
            return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(Error::SpendError)));
        }
        asks.push(SpendAuthorizingKey::from(&SpendingKey::from_bytes(spend.sk).unwrap()));
    }

    // A caller with no outputs to add (spend-only bundle) may not have a real
    // fvk to provide (e.g. existing tests pass an all-zero placeholder), so
    // only require it to parse when an output actually depends on it. Where
    // cross-address transfers are disabled every output must go through
    // `add_change_output`, so without a parseable fvk there is no way to add
    // one; report that as an fvk error rather than letting it surface from
    // `add_output` below as a misleading `WrongOutputError`.
    let wallet_fvk = OrchardFVK::from_bytes(fvk);
    if wallet_fvk.is_none()
        && !outputs.is_empty()
        && !bundle_version.default_flags().cross_address_enabled()
    {
        return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(Error::FvkError)));
    }

    for out in outputs {
        let addr = match Option::from(orchard::Address::from_raw_address_bytes(&out.addr)) {
            Some(addr) => addr,
            None => {
                return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(
                    Error::WrongOutputError,
                )))
            }
        };
        // orchard 0.14's output APIs always take a 512-byte memo (previously
        // an `Option`). Use the provided memo, or an empty (all-zero) memo
        // when none was requested.
        let memo = if out.use_memo { out.memo } else { [0u8; 512] };
        // `add_change_output` additionally checks that `wallet_fvk` owns the
        // recipient, so it must only be used for the wallet's own change
        // output. An external recipient's address isn't owned by this
        // wallet's fvk, so route it through the ownership-agnostic
        // `add_output` instead.
        let owned_by_wallet =
            wallet_fvk.as_ref().is_some_and(|fvk| fvk.scope_for_address(&addr).is_some());
        let add_output_result = if owned_by_wallet {
            let fvk = wallet_fvk.clone().unwrap();
            builder.add_change_output(
                fvk.clone(),
                Some(fvk.to_ovk(OrchardScope::Internal)),
                addr,
                orchard::value::NoteValue::from_raw(out.value),
                memo,
            )
        } else {
            builder.add_output(None, addr, orchard::value::NoteValue::from_raw(out.value), memo)
        };
        if add_output_result.is_err() {
            return Box::new(CxxOrchardUnauthorizedBundleResult::from(Err(
                Error::WrongOutputError,
            )));
        }
    }

    Box::new(CxxOrchardUnauthorizedBundleResult::from(match random_source {
        OrchardRandomSource::OsRng(mut rng) => {
            builder.build(&mut rng).map_err(Error::from).and_then(|builder| {
                builder
                    .map(|bundle| OrchardUnauthorizedBundleValue {
                        unauthorized_bundle: bundle.0,
                        rng: OrchardRandomSource::OsRng(rng),
                        asks: asks,
                        tx_version,
                    })
                    .ok_or(Error::BuildError)
            })
        }
        OrchardRandomSource::MockRng(mut rng) => {
            builder.build(&mut rng).map_err(Error::from).and_then(|builder| {
                builder
                    .map(|bundle| OrchardUnauthorizedBundleValue {
                        unauthorized_bundle: bundle.0,
                        rng: OrchardRandomSource::MockRng(rng),
                        asks: asks,
                        tx_version,
                    })
                    .ok_or(Error::BuildError)
            })
        }
    }))
}

fn create_orchard_bundle(
    orchard_tree_bytes: &[u8],
    fvk: &[u8; 96],
    spends: Vec<CxxOrchardSpend>,
    outputs: Vec<CxxOrchardOutput>,
    ironwood: bool,
    is_v6_transaction: bool,
) -> Box<CxxOrchardUnauthorizedBundleResult> {
    create_orchard_builder_internal(
        orchard_tree_bytes,
        fvk,
        spends,
        outputs,
        OrchardRandomSource::OsRng(UnwrapErr(SysRng)),
        ironwood,
        is_v6_transaction,
    )
}

fn create_testing_orchard_bundle(
    orchard_tree_bytes: &[u8],
    fvk: &[u8; 96],
    spends: Vec<CxxOrchardSpend>,
    outputs: Vec<CxxOrchardOutput>,
    rng_seed: u64,
    ironwood: bool,
    is_v6_transaction: bool,
) -> Box<CxxOrchardUnauthorizedBundleResult> {
    create_orchard_builder_internal(
        orchard_tree_bytes,
        fvk,
        spends,
        outputs,
        OrchardRandomSource::MockRng(MockRng(rng_seed)),
        ironwood,
        is_v6_transaction,
    )
}

impl CxxOrchardUnauthorizedBundle {
    fn orchard_digest(self: &CxxOrchardUnauthorizedBundle) -> [u8; 32] {
        self.0
            .unauthorized_bundle
            .commitment(self.0.tx_version)
            .expect("orchard bundle commitment")
            .into()
    }

    fn complete(
        self: &CxxOrchardUnauthorizedBundle,
        sighash: [u8; 32],
    ) -> Box<CxxOrchardAuthorizedBundleResult> {
        use zcash_primitives::transaction::components::orchard::write_v5_bundle;
        // The proving key must match the circuit version this bundle's actions
        // were built for: the legacy Orchard pool (pre-NU6.2) uses
        // InsecurePreNu6_2, while the Ironwood pool (and Orchard post-NU6.3)
        // uses PostNu6_3. Using the wrong key makes `create_proof` fail with a
        // circuit-version mismatch.
        let circuit_version = self.0.unauthorized_bundle.circuit_version();
        Box::new(CxxOrchardAuthorizedBundleResult::from(
            match self.0.rng.clone() {
                OrchardRandomSource::OsRng(mut rng) => self
                    .0
                    .unauthorized_bundle
                    .clone()
                    .create_proof(
                        zcash_primitives::transaction::builder::cached_orchard_proving_key(
                            circuit_version,
                        ),
                        &mut rng,
                    )
                    .and_then(|b| b.apply_signatures(&mut rng, sighash, &self.0.asks)),
                OrchardRandomSource::MockRng(mut rng) => self
                    .0
                    .unauthorized_bundle
                    .clone()
                    .create_proof(
                        zcash_primitives::transaction::builder::cached_orchard_proving_key(
                            circuit_version,
                        ),
                        &mut rng,
                    )
                    .and_then(|b| b.apply_signatures(&mut rng, sighash, &self.0.asks)),
            }
            .map_err(Error::from)
            .and_then(|authorized_bundle| {
                let mut result = OrchardAuthorizedBundleValue { raw_tx: vec![] };
                let _ = write_v5_bundle(Some(&authorized_bundle), &mut result.raw_tx);
                Ok(result)
            }),
        ))
    }
}

// Decrypts a range of Orchard-shaped compact actions under a single
// note-encryption domain `D` (either `OrchardDomain` for v2 notes or
// `IronwoodDomain` for v3 notes). The account's Orchard incoming viewing keys
// are used for both domains; only the accepted note-plaintext version differs.
// Every action's cmx is added to the returned commitment list (so the caller's
// commitment tree stays position-correct), while only actions that
// trial-decrypt under `D` become discovered notes.
fn decode_actions<D>(
    fvk_bytes: &[u8; 96],
    prior_tree_state: CxxOrchardShardTreeState,
    actions: Vec<CxxOrchardCompactAction>,
    for_action: impl Fn(&CompactAction) -> D,
) -> Box<CxxOrchardDecodedBlocksBundleResult>
where
    D: BatchDomain
        + Domain<Note = orchard::note::Note, IncomingViewingKey = PreparedIncomingViewingKey>,
    CompactAction: ShieldedOutput<D>,
{
    let fvk = match OrchardFVK::from_bytes(fvk_bytes) {
        Some(fvk) => fvk,
        None => return Box::new(CxxOrchardDecodedBlocksBundleResult::from(Err(Error::FvkError))),
    };

    let ivks = [
        PreparedIncomingViewingKey::new(&fvk.to_ivk(OrchardScope::External)),
        PreparedIncomingViewingKey::new(&fvk.to_ivk(OrchardScope::Internal)),
    ];

    let input_actions: Result<Vec<(D, CompactAction)>, Error> = actions
        .iter()
        .map(|v| {
            let nullifier_ctopt = Nullifier::from_bytes(&v.nullifier);
            let nullifier = if nullifier_ctopt.is_none().into() {
                Err(Error::OrchardActionFormatError)
            } else {
                Ok(nullifier_ctopt.unwrap())
            }?;

            let cmx_ctopt = ExtractedNoteCommitment::from_bytes(&v.cmx);
            let cmx = if cmx_ctopt.is_none().into() {
                Err(Error::OrchardActionFormatError)
            } else {
                Ok(cmx_ctopt.unwrap())
            }?;

            let ephemeral_key = EphemeralKeyBytes(v.ephemeral_key);
            let enc_cipher_text = v.enc_cipher_text;

            let compact_action =
                CompactAction::from_parts(nullifier, cmx, ephemeral_key, enc_cipher_text);
            let domain = for_action(&compact_action);

            Ok((domain, compact_action))
        })
        .collect();

    let input_actions = match input_actions {
        Ok(actions) => actions,
        Err(e) => return Box::new(CxxOrchardDecodedBlocksBundleResult::from(Err(e.into()))),
    };

    let mut decrypted_len = 0;
    let (decrypted_opts, _decrypted_len) = (
        batch::try_compact_note_decryption(&ivks, &input_actions)
            .into_iter()
            .map(|v| {
                v.map(|((note, _), ivk_idx)| {
                    decrypted_len += 1;
                    (ivks[ivk_idx].clone(), note)
                })
            })
            .collect::<Vec<_>>(),
        decrypted_len,
    );

    let mut found_notes: Vec<DecryptedOrchardOutput> = vec![];
    let mut note_commitments: Vec<(MerkleHashOrchard, Retention<BlockHeight>)> = vec![];

    for (output_idx, (output, decrypted_note)) in actions.iter().zip(decrypted_opts).enumerate() {
        // If the commitment is the last in the block, ensure that is is
        // retained as a checkpoint
        let is_checkpoint = &output.is_block_last_action;
        let block_id = &output.block_id;
        let retention: Retention<BlockHeight> = match (decrypted_note.is_some(), is_checkpoint) {
            (is_marked, true) => {
                // incrementalmerkletree 0.8 replaced the `is_marked: bool`
                // field of `Retention::Checkpoint` with a `marking: Marking`.
                let marking = if is_marked { Marking::Marked } else { Marking::None };
                Retention::Checkpoint { id: BlockHeight::from_u32(*block_id), marking }
            }
            (true, false) => Retention::Marked,
            (false, false) => Retention::Ephemeral,
        };
        let commitment = MerkleHashOrchard::from_bytes(&output.cmx);
        if commitment.is_none().into() {
            return Box::new(CxxOrchardDecodedBlocksBundleResult::from(Err(
                Error::OrchardActionFormatError,
            )));
        }
        note_commitments.push((commitment.unwrap(), retention));

        if let Some((_key_id, note)) = decrypted_note {
            found_notes.push(DecryptedOrchardOutput {
                note: note,
                block_height: output.block_id,
                commitment_tree_position: (output_idx as u32) + prior_tree_state.tree_size,
            });
        }
    }

    Box::new(CxxOrchardDecodedBlocksBundleResult::from(Ok(OrchardDecodedBlocksBundleValue {
        fvk: *fvk_bytes,
        outputs: found_notes,
        commitments: note_commitments,
        prior_tree_state: prior_tree_state,
    })))
}

// Scans Orchard (v2) compact actions. Behaviour is unchanged from before the
// Ironwood refactor.
fn batch_decode(
    fvk_bytes: &[u8; 96],
    prior_tree_state: CxxOrchardShardTreeState,
    actions: Vec<CxxOrchardCompactAction>,
) -> Box<CxxOrchardDecodedBlocksBundleResult> {
    decode_actions(fvk_bytes, prior_tree_state, actions, OrchardDomain::for_compact_action)
}

// Scans Ironwood (v3) compact actions with the account's Orchard viewing keys.
// The returned bundle is meant to feed a SEPARATE Ironwood commitment tree;
// callers must pass only Ironwood actions and the Ironwood prior tree state
// here.
fn batch_decode_ironwood(
    fvk_bytes: &[u8; 96],
    prior_tree_state: CxxOrchardShardTreeState,
    actions: Vec<CxxOrchardCompactAction>,
) -> Box<CxxOrchardDecodedBlocksBundleResult> {
    decode_actions(fvk_bytes, prior_tree_state, actions, IronwoodDomain::for_compact_action)
}

impl CxxOrchardDecodedBlocksBundle {
    fn size(self: &CxxOrchardDecodedBlocksBundle) -> usize {
        self.0.outputs.len()
    }

    fn note_value(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> u64 {
        self.0.outputs[index].note.value().inner()
    }

    fn note_nullifier(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> [u8; 32] {
        self.0.outputs[index]
            .note
            .nullifier(&OrchardFVK::from_bytes(&self.0.fvk).unwrap())
            .to_bytes()
    }

    fn note_block_height(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> u32 {
        self.0.outputs[index].block_height
    }

    fn note_rho(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> [u8; 32] {
        self.0.outputs[index].note.rho().to_bytes()
    }

    fn note_rseed(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> [u8; 32] {
        *self.0.outputs[index].note.rseed().as_bytes()
    }

    fn note_addr(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> [u8; 43] {
        self.0.outputs[index].note.recipient().to_raw_address_bytes()
    }

    fn note_commitment_tree_position(self: &CxxOrchardDecodedBlocksBundle, index: usize) -> u32 {
        self.0.outputs[index].commitment_tree_position
    }
}

fn insert_frontier<const COMMITMENT_TREE_DEPTH: u8, const SHARD_HEIGHT: u8>(
    tree: &mut ShardTree<
        ShardStoreImpl<orchard::tree::MerkleHashOrchard, SHARD_HEIGHT>,
        COMMITMENT_TREE_DEPTH,
        SHARD_HEIGHT,
    >,
    frontier: &Vec<u8>,
) -> bool {
    let frontier_commitment_tree =
        read_commitment_tree::<MerkleHashOrchard, _, COMMITMENT_TREE_DEPTH>(&frontier[..]);

    if frontier_commitment_tree.is_err() {
        return false;
    }

    let frontier_result =
        tree.insert_frontier(frontier_commitment_tree.unwrap().to_frontier(), Retention::Marked);

    frontier_result.is_ok()
}

fn insert_commitments<
    const COMMITMENT_TREE_DEPTH: u8,
    const CHUNK_SIZE: usize,
    const SHARD_HEIGHT: u8,
>(
    shard_tree: &mut ShardTree<
        ShardStoreImpl<orchard::tree::MerkleHashOrchard, SHARD_HEIGHT>,
        COMMITMENT_TREE_DEPTH,
        SHARD_HEIGHT,
    >,
    scan_result: &mut CxxOrchardDecodedBlocksBundle,
) -> bool {
    let start_position: u64 = scan_result.0.prior_tree_state.tree_size.into();

    if !scan_result.0.prior_tree_state.frontier.is_empty() {
        let frontier_result = insert_frontier::<COMMITMENT_TREE_DEPTH, SHARD_HEIGHT>(
            shard_tree,
            &scan_result.0.prior_tree_state.frontier,
        );
        if !frontier_result {
            return false;
        }
    }

    let batch_insert_result = shard_tree.batch_insert(
        Position::from(start_position),
        scan_result.0.commitments.clone().into_iter(),
    );

    if batch_insert_result.is_err() {
        return false;
    }

    true
}

impl From<&[MerkleHashOrchard]> for MarkleHashVec {
    fn from(item: &[MerkleHashOrchard]) -> Self {
        let mut result: Vec<MerkleHashOrchard> = vec![];
        for elem in item {
            result.push(*elem);
        }
        MarkleHashVec(result)
    }
}

impl CxxOrchardShardTree {
    fn insert_commitments(
        self: &mut CxxOrchardShardTree,
        scan_result: &mut CxxOrchardDecodedBlocksBundle,
    ) -> bool {
        insert_commitments::<TREE_HEIGHT, CHUNK_SIZE, SHARD_HEIGHT>(&mut self.0.tree, scan_result)
    }

    fn calculate_witness(
        self: &mut CxxOrchardShardTree,
        commitment_tree_position: u32,
        checkpoint: u32,
    ) -> Box<CxxOrchardWitnessResult> {
        // shardtree 0.6 returns `Ok(None)` when no witness exists at the
        // requested checkpoint (previously this was folded into the error
        // case).
        match self.0.tree.witness_at_checkpoint_id_caching(
            (commitment_tree_position as u64).into(),
            &checkpoint.into(),
        ) {
            Ok(Some(witness)) => Box::new(CxxOrchardWitnessResult::from(Ok(OrchardWitnessValue {
                path: witness.path_elems().into(),
            }))),
            Ok(None) | Err(_) => Box::new(CxxOrchardWitnessResult::from(Err(Error::WitnessError))),
        }
    }

    fn truncate(self: &mut CxxOrchardShardTree, checkpoint: u32) -> bool {
        self.0.tree.truncate_to_checkpoint(&BlockHeight::from_u32(checkpoint)).is_ok()
    }
}

impl CxxOrchardTestingShardTree {
    fn insert_commitments(
        self: &mut CxxOrchardTestingShardTree,
        scan_result: &mut CxxOrchardDecodedBlocksBundle,
    ) -> bool {
        insert_commitments::<TESTING_TREE_HEIGHT, TESTING_CHUNK_SIZE, TESTING_SHARD_HEIGHT>(
            &mut self.0.tree,
            scan_result,
        )
    }

    fn calculate_witness(
        self: &mut CxxOrchardTestingShardTree,
        commitment_tree_position: u32,
        checkpoint: u32,
    ) -> Box<CxxOrchardWitnessResult> {
        match self.0.tree.witness_at_checkpoint_id_caching(
            (commitment_tree_position as u64).into(),
            &checkpoint.into(),
        ) {
            Ok(Some(witness)) => Box::new(CxxOrchardWitnessResult::from(Ok(OrchardWitnessValue {
                path: witness.into(),
            }))),
            Ok(None) | Err(_) => Box::new(CxxOrchardWitnessResult::from(Err(Error::WitnessError))),
        }
    }

    fn truncate(self: &mut CxxOrchardTestingShardTree, checkpoint: u32) -> bool {
        let result = self.0.tree.truncate_to_checkpoint(&BlockHeight::from_u32(checkpoint));
        return result.is_ok() && result.unwrap();
    }
}

impl CxxOrchardWitness {
    fn size(self: &CxxOrchardWitness) -> usize {
        self.0.path.0.len()
    }

    fn item(self: &CxxOrchardWitness, index: usize) -> [u8; 32] {
        self.0.path.0[index].to_bytes()
    }
}

pub struct ShardStoreImpl<H, const SHARD_HEIGHT: u8> {
    delegate: UniquePtr<CxxOrchardShardTreeDelegate>,
    _hash_type: PhantomData<H>,
}

impl From<&CxxOrchardCheckpoint> for Checkpoint {
    fn from(item: &CxxOrchardCheckpoint) -> Self {
        let tree_state: TreeState = if item.empty {
            TreeState::Empty
        } else {
            TreeState::AtPosition((item.position as u64).into())
        };
        let marks_removed: BTreeSet<Position> =
            item.mark_removed.iter().map(|x| Position::from(*x as u64)).collect();
        Checkpoint::from_parts(tree_state, marks_removed)
    }
}

impl TryFrom<&Checkpoint> for CxxOrchardCheckpoint {
    type Error = Error;
    fn try_from(item: &Checkpoint) -> Result<Self, Self::Error> {
        let position: u32 = match item.tree_state() {
            TreeState::Empty => 0,
            TreeState::AtPosition(pos) => {
                (u64::from(pos)).try_into().map_err(|_| Error::ShardStoreError)?
            }
        };
        let marks_removed: Result<Vec<u32>, Error> = item
            .marks_removed()
            .into_iter()
            .map(|x| u32::try_from(u64::from(*x)).map_err(|_| Error::ShardStoreError))
            .collect();
        Ok(CxxOrchardCheckpoint {
            empty: item.is_tree_empty(),
            position: position,
            mark_removed: marks_removed?,
        })
    }
}

impl TryFrom<&Address> for CxxOrchardShardAddress {
    type Error = Error;

    fn try_from(item: &Address) -> Result<Self, Self::Error> {
        let index: u32 = item.index().try_into().map_err(|_| Error::ShardStoreError)?;
        Ok(CxxOrchardShardAddress { level: item.level().into(), index: index })
    }
}

impl From<&CxxOrchardShardAddress> for Address {
    fn from(item: &CxxOrchardShardAddress) -> Self {
        Address::from_parts(item.level.into(), item.index.into())
    }
}

impl<H: HashSer> TryFrom<&CxxOrchardShard> for LocatedPrunableTree<H> {
    type Error = Error;

    fn try_from(item: &CxxOrchardShard) -> Result<Self, Self::Error> {
        let shard_tree =
            read_shard(&mut Cursor::new(&item.data)).map_err(|_| Error::ShardStoreError)?;
        // shardtree 0.6 made `LocatedTree::from_parts` fallible (it validates
        // the tree shape against the address).
        let located_tree: LocatedTree<_, (_, RetentionFlags)> =
            LocatedPrunableTree::from_parts(Address::from(&item.address), shard_tree)
                .map_err(|_| Error::ShardStoreError)?;
        if !item.hash.is_empty() {
            let root_hash =
                H::read(Cursor::new(item.hash.clone())).map_err(|_| Error::ShardStoreError)?;
            Ok(located_tree.reannotate_root(Some(Arc::new(root_hash))))
        } else {
            Ok(located_tree)
        }
    }
}

impl<H: HashSer> TryFrom<&CxxOrchardShardTreeCap> for PrunableTree<H> {
    type Error = Error;

    fn try_from(item: &CxxOrchardShardTreeCap) -> Result<Self, Self::Error> {
        read_shard(&mut Cursor::new(&item.data)).map_err(|_| Error::ShardStoreError)
    }
}

impl<H: HashSer> TryFrom<&PrunableTree<H>> for CxxOrchardShardTreeCap {
    type Error = Error;

    fn try_from(item: &PrunableTree<H>) -> Result<Self, Self::Error> {
        let mut data = vec![];
        write_shard(&mut data, item).map_err(|_| Error::ShardStoreError)?;
        Ok(CxxOrchardShardTreeCap { data: data })
    }
}

impl<H: HashSer> TryFrom<&LocatedPrunableTree<H>> for CxxOrchardShard {
    type Error = Error;

    fn try_from(item: &LocatedPrunableTree<H>) -> Result<Self, Self::Error> {
        let subtree_root_hash: Option<Vec<u8>> = item
            .root()
            .annotation()
            .and_then(|ann| {
                ann.as_ref().map(|rc| {
                    let mut root_hash = vec![];
                    rc.write(&mut root_hash)?;
                    Ok(root_hash)
                })
            })
            .transpose()
            .map_err(|_err: std::io::Error| Error::ShardStoreError)?;

        let mut result = CxxOrchardShard {
            address: CxxOrchardShardAddress::try_from(&item.root_addr())
                .map_err(|_| Error::ShardStoreError)?,
            hash: subtree_root_hash
                .unwrap_or_else(|| vec![])
                .try_into()
                .map_err(|_| Error::ShardStoreError)?,
            data: vec![],
        };

        write_shard(&mut result.data, &item.root()).map_err(|_| Error::ShardStoreError)?;
        Ok(result)
    }
}

type OrchardShardStoreImpl = ShardStoreImpl<orchard::tree::MerkleHashOrchard, SHARD_HEIGHT>;
type TestingShardStoreImpl = ShardStoreImpl<orchard::tree::MerkleHashOrchard, TESTING_SHARD_HEIGHT>;

impl<H: HashSer, const SHARD_HEIGHT: u8> ShardStore for ShardStoreImpl<H, SHARD_HEIGHT> {
    type H = H;
    type CheckpointId = BlockHeight;
    type Error = Error;

    fn get_shard(
        &self,
        addr: Address,
    ) -> Result<Option<LocatedPrunableTree<Self::H>>, Self::Error> {
        let result = *self.delegate.GetShard(
            &CxxOrchardShardAddress::try_from(&addr).map_err(|_| Error::ShardStoreError)?,
        );
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        match result.0.unwrap() {
            Some(shard) => {
                let tree = LocatedPrunableTree::<H>::try_from(&shard)?;
                return Ok(Some(tree));
            }
            None => {
                return Ok(Option::None);
            }
        }
    }

    fn last_shard(&self) -> Result<Option<LocatedPrunableTree<Self::H>>, Self::Error> {
        let result: CxxOrchardShardResultWrapper = *self.delegate.LastShard(SHARD_HEIGHT);
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        match result.0.unwrap() {
            Some(shard) => {
                let tree = LocatedPrunableTree::<H>::try_from(&shard)?;
                return Ok(Some(tree));
            }
            None => {
                return Ok(Option::None);
            }
        }
    }

    fn put_shard(&mut self, subtree: LocatedPrunableTree<Self::H>) -> Result<(), Self::Error> {
        let shard = CxxOrchardShard::try_from(&subtree).map_err(|_| Error::ShardStoreError)?;
        let result = *self.delegate.PutShard(&shard);
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(())
    }

    fn get_shard_roots(&self) -> Result<Vec<Address>, Self::Error> {
        let result = *self.delegate.GetShardRoots(SHARD_HEIGHT);
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        return Ok(result
            .0
            .unwrap()
            .into_iter()
            .map(|addr| Address::from_parts(addr.level.into(), addr.index.into()))
            .collect());
    }

    fn truncate_shards(&mut self, shard_index: u64) -> Result<(), Self::Error> {
        // shardtree 0.6 renamed `truncate(Address)` to `truncate_shards(u64)`,
        // where the argument is the index of the first shard to remove at the
        // shard root level (`SHARD_HEIGHT`). Reconstruct the shard address for
        // the existing C++ delegate, which still takes an address.
        let from = Address::from_parts(Level::from(SHARD_HEIGHT), shard_index);
        let result = *self.delegate.Truncate(
            &CxxOrchardShardAddress::try_from(&from).map_err(|_| Error::ShardStoreError)?,
        );
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(())
    }

    fn get_cap(&self) -> Result<PrunableTree<Self::H>, Self::Error> {
        let result = *self.delegate.GetCap();

        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }

        match result.0.unwrap() {
            Some(cap) => {
                let tree = PrunableTree::<H>::try_from(&cap)?;
                return Ok(tree);
            }
            None => {
                return Ok(PrunableTree::empty());
            }
        }
    }

    fn put_cap(&mut self, cap: PrunableTree<Self::H>) -> Result<(), Self::Error> {
        let mut result_cap = CxxOrchardShardTreeCap::default();
        write_shard(&mut result_cap.data, &cap).map_err(|_| Error::ShardStoreError)?;

        let result = *self.delegate.PutCap(&result_cap);
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(())
    }

    fn min_checkpoint_id(&self) -> Result<Option<Self::CheckpointId>, Self::Error> {
        let result = *self.delegate.MinCheckpointId();
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        match result.0.unwrap() {
            Some(checkpoint_id) => {
                return Ok(Some(checkpoint_id.into()));
            }
            None => {
                return Ok(Option::None);
            }
        }
    }

    fn max_checkpoint_id(&self) -> Result<Option<Self::CheckpointId>, Self::Error> {
        let result = *self.delegate.MaxCheckpointId();
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        match result.0.unwrap() {
            Some(checkpoint_id) => {
                return Ok(Some(checkpoint_id.into()));
            }
            None => {
                return Ok(Option::None);
            }
        }
    }

    fn add_checkpoint(
        &mut self,
        checkpoint_id: Self::CheckpointId,
        checkpoint: Checkpoint,
    ) -> Result<(), Self::Error> {
        let ffi_checkpoint_id: u32 =
            checkpoint_id.try_into().map_err(|_| Error::ShardStoreError)?;
        let result = *self
            .delegate
            .AddCheckpoint(ffi_checkpoint_id, &CxxOrchardCheckpoint::try_from(&checkpoint)?);
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(())
    }

    fn checkpoint_count(&self) -> Result<usize, Self::Error> {
        let result = *self.delegate.CheckpointCount();
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(result.0.unwrap())
    }

    fn get_checkpoint_at_depth(
        &self,
        checkpoint_depth: usize,
    ) -> Result<Option<(Self::CheckpointId, Checkpoint)>, Self::Error> {
        let result = *self.delegate.CheckpointAtDepth(checkpoint_depth);

        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }

        match result.0.unwrap() {
            Some(checkpoint_bundle) => {
                return Ok(Some((
                    BlockHeight::from(checkpoint_bundle.checkpoint_id),
                    Checkpoint::from(&checkpoint_bundle.checkpoint),
                )));
            }
            None => {
                return Ok(Option::None);
            }
        }
    }

    fn get_checkpoint(
        &self,
        checkpoint_id: &Self::CheckpointId,
    ) -> Result<Option<Checkpoint>, Self::Error> {
        let result = *self.delegate.GetCheckpoint((*checkpoint_id).into());

        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }

        match result.0.unwrap() {
            Some(checkpoint) => {
                return Ok(Some(Checkpoint::from(&checkpoint.checkpoint)));
            }
            None => {
                return Ok(Option::None);
            }
        }
    }

    fn with_checkpoints<F>(&mut self, limit: usize, mut callback: F) -> Result<(), Self::Error>
    where
        F: FnMut(&Self::CheckpointId, &Checkpoint) -> Result<(), Self::Error>,
    {
        let result = *self.delegate.GetCheckpoints(limit);
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }

        for item in result.0.unwrap() {
            let checkpoint = Checkpoint::from(&item.checkpoint);
            callback(&BlockHeight::from(item.checkpoint_id), &checkpoint)
                .map_err(|_| Error::ShardStoreError)?;
        }
        return Ok(());
    }

    fn update_checkpoint_with<F>(
        &mut self,
        checkpoint_id: &Self::CheckpointId,
        update: F,
    ) -> Result<bool, Self::Error>
    where
        F: Fn(&mut Checkpoint) -> Result<(), Self::Error>,
    {
        let result_get_checkpoint = self.delegate.GetCheckpoint((*checkpoint_id).into());
        if result_get_checkpoint.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        if result_get_checkpoint.0.as_ref().unwrap().is_none() {
            return Ok(false);
        }

        let mut checkpoint =
            Checkpoint::from(&result_get_checkpoint.0.unwrap().unwrap().checkpoint);

        update(&mut checkpoint).map_err(|_| Error::ShardStoreError)?;
        let result_update_checkpoint = *self.delegate.UpdateCheckpoint(
            (*checkpoint_id).into(),
            &CxxOrchardCheckpoint::try_from(&checkpoint)?,
        );
        if result_update_checkpoint.0.is_err() {
            return Err(Error::ShardStoreError);
        }

        Ok(result_update_checkpoint.0.unwrap())
    }

    fn remove_checkpoint(&mut self, checkpoint_id: &Self::CheckpointId) -> Result<(), Self::Error> {
        let result = *self.delegate.RemoveCheckpoint((*checkpoint_id).into());
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(())
    }

    // shardtree 0.7 added an explicit checkpoint-retention set, consulted by
    // `ShardTree::prune_excess_checkpoints` to exempt pinned checkpoints from
    // the `max_checkpoints` budget. Populated only via
    // `ShardTree::ensure_retained`. The delegate persists this only for the
    // Orchard pool (`OrchardStorage`'s `*OrchardRetainedCheckpoint*` methods);
    // for the Ironwood pool it no-ops / returns empty, since no equivalent
    // storage exists yet for that pool.
    fn add_retained_checkpoint(
        &mut self,
        checkpoint_id: Self::CheckpointId,
    ) -> Result<(), Self::Error> {
        let ffi_checkpoint_id: u32 =
            checkpoint_id.try_into().map_err(|_| Error::ShardStoreError)?;
        let result = *self.delegate.AddRetainedCheckpoint(ffi_checkpoint_id);
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(())
    }

    fn remove_retained_checkpoint(
        &mut self,
        checkpoint_id: &Self::CheckpointId,
    ) -> Result<(), Self::Error> {
        let result = *self.delegate.RemoveRetainedCheckpoint((*checkpoint_id).into());
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(())
    }

    fn retained_checkpoints(&self) -> Result<BTreeSet<Self::CheckpointId>, Self::Error> {
        let result = *self.delegate.GetRetainedCheckpoints();
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(result.0.unwrap().into_iter().map(BlockHeight::from).collect())
    }

    fn truncate_checkpoints_retaining(
        &mut self,
        checkpoint_id: &Self::CheckpointId,
    ) -> Result<(), Self::Error> {
        let result = *self.delegate.TruncateCheckpoint((*checkpoint_id).into());
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }
        Ok(())
    }

    // shardtree 0.6 added a read-only `for_each_checkpoint`. It mirrors
    // `with_checkpoints` but borrows `&self` and iterates the most recent
    // `limit` checkpoints.
    fn for_each_checkpoint<F>(&self, limit: usize, mut callback: F) -> Result<(), Self::Error>
    where
        F: FnMut(&Self::CheckpointId, &Checkpoint) -> Result<(), Self::Error>,
    {
        let result = *self.delegate.GetCheckpoints(limit);
        if result.0.is_err() {
            return Err(Error::ShardStoreError);
        }

        for item in result.0.unwrap() {
            let checkpoint = Checkpoint::from(&item.checkpoint);
            callback(&BlockHeight::from(item.checkpoint_id), &checkpoint)
                .map_err(|_| Error::ShardStoreError)?;
        }
        Ok(())
    }
}

fn create_orchard_shard_tree(
    delegate: UniquePtr<CxxOrchardShardTreeDelegate>,
) -> Box<CxxOrchardShardTreeResult> {
    let shard_store = OrchardShardStoreImpl { delegate: delegate, _hash_type: Default::default() };
    let shardtree = ShardTree::new(shard_store, PRUNING_DEPTH.try_into().unwrap());
    Box::new(CxxOrchardShardTreeResult::from(Ok(OrchardShardTreeValue { tree: shardtree })))
}

fn convert_ffi_commitments(
    shard_tree_leafs: &CxxOrchardShardTreeLeafs,
) -> Vec<(MerkleHashOrchard, Retention<BlockHeight>)> {
    shard_tree_leafs
        .commitments
        .iter()
        .map(|c| {
            let retention: Retention<BlockHeight> = {
                if c.retention.checkpoint {
                    Retention::Checkpoint {
                        id: c.retention.checkpoint_id.into(),
                        marking: if c.retention.marked { Marking::Marked } else { Marking::None },
                    }
                } else if c.retention.marked {
                    Retention::Marked
                } else {
                    Retention::Ephemeral
                }
            };
            let mh = MerkleHashOrchard::from_bytes(&c.hash);
            (mh.unwrap(), retention)
        })
        .collect()
}

fn create_mock_decode_result(
    prior_tree_state: CxxOrchardShardTreeState,
    commitments: CxxOrchardShardTreeLeafs,
) -> Box<CxxOrchardDecodedBlocksBundleResult> {
    Box::new(CxxOrchardDecodedBlocksBundleResult::from(Ok(OrchardDecodedBlocksBundleValue {
        fvk: [0; 96],
        outputs: vec![],
        commitments: convert_ffi_commitments(&commitments),
        prior_tree_state: prior_tree_state,
    })))
}

fn create_orchard_testing_shard_tree(
    delegate: UniquePtr<CxxOrchardShardTreeDelegate>,
) -> Box<CxxOrchardTestingShardTreeResult> {
    let shard_store: ShardStoreImpl<MerkleHashOrchard, 4> =
        TestingShardStoreImpl { delegate: delegate, _hash_type: Default::default() };
    let shardtree = ShardTree::new(shard_store, TESTING_PRUNING_DEPTH.try_into().unwrap());
    Box::new(CxxOrchardTestingShardTreeResult::from(Ok(OrchardTestingShardTreeValue {
        tree: shardtree,
    })))
}

fn create_mock_commitment(position: u32, seed: u32) -> [u8; 32] {
    MerkleHashOrchard::from_bytes(
        &(pallas::Base::random(&mut MockRng((position * seed).into())).into()),
    )
    .unwrap()
    .to_bytes()
}

fn verify_authorized_orchard_bundle(
    bundle: &Bundle<orchard::bundle::Authorized, Amount>,
    sighash: &[u8; 32],
) -> Result<(), String> {
    let vk = orchard::circuit::VerifyingKey::build(bundle.bundle_version().circuit_version());
    bundle.verify_proof(&vk).map_err(|e| format!("invalid proof: {e:?}"))?;
    bundle
        .binding_validating_key()
        .verify(sighash, bundle.authorization().binding_signature())
        .map_err(|e| format!("invalid binding signature: {e:?}"))?;
    for (i, action) in bundle.actions().iter().enumerate() {
        action
            .rk()
            .verify(sighash, action.authorization())
            .map_err(|e| format!("invalid spend auth signature {i}: {e:?}"))?;
    }
    Ok(())
}

fn verify_orchard_bundle_for_testing(
    raw_bundle: &[u8],
    sighash: [u8; 32],
    ironwood: bool,
    is_v6_transaction: bool,
) -> String {
    use orchard::ValuePool;
    use zcash_primitives::transaction::components::orchard::{read_v5_bundle, read_v6_bundle};
    use zcash_protocol::consensus::BranchId;

    let reader = Cursor::new(raw_bundle);
    let bundle = if is_v6_transaction {
        let pool = if ironwood { ValuePool::Ironwood } else { ValuePool::Orchard };
        read_v6_bundle(reader, BranchId::Nu6_3, pool)
    } else {
        read_v5_bundle(reader, BranchId::Nu6_2)
    };
    match bundle {
        Err(e) => format!("can't parse bundle: {e}"),
        Ok(None) => "empty bundle".to_string(),
        Ok(Some(bundle)) => {
            verify_authorized_orchard_bundle(&bundle, &sighash).err().unwrap_or_default()
        }
    }
}

// Transparent authorization carrying the spent outputs, needed for ZIP 244
// signature hashes of transactions with transparent inputs.
#[derive(Debug)]
struct TestingPrevouts(Vec<(u64, Vec<u8>)>);

impl zcash_transparent::bundle::Authorization for TestingPrevouts {
    type ScriptSig = zcash_transparent::address::Script;
}

impl zcash_transparent::sighash::TransparentAuthorizingContext for TestingPrevouts {
    fn input_amounts(&self) -> Vec<zcash_protocol::value::Zatoshis> {
        self.0
            .iter()
            .map(|(amount, _)| zcash_protocol::value::Zatoshis::from_u64(*amount).unwrap())
            .collect()
    }

    fn input_scriptpubkeys(&self) -> Vec<zcash_transparent::address::Script> {
        self.0
            .iter()
            .map(|(_, script)| {
                zcash_transparent::address::Script(zcash_script::script::Code(script.clone()))
            })
            .collect()
    }
}

struct TestingAuthorization;

impl zcash_primitives::transaction::Authorization for TestingAuthorization {
    type TransparentAuth = TestingPrevouts;
    type SaplingAuth = <zcash_primitives::transaction::Authorized as zcash_primitives::transaction::Authorization>::SaplingAuth;
    type OrchardAuth = orchard::bundle::Authorized;
}

fn verify_transaction_for_testing(
    raw_tx: &[u8],
    prevouts: Vec<CxxTransparentPrevoutForTesting>,
) -> String {
    use zcash_primitives::transaction::{
        sighash::{PrecomputedSighashData, SignableInput},
        Transaction,
    };
    use zcash_protocol::consensus::BranchId;

    // v5/v6 headers: version (4) | version group id (4) | consensus branch id
    // (4).
    let Some(branch_id) = raw_tx
        .get(8..12)
        .and_then(|b| BranchId::try_from(u32::from_le_bytes(b.try_into().unwrap())).ok())
    else {
        return "can't read consensus branch id".to_string();
    };
    let tx = match Transaction::read(raw_tx, branch_id) {
        Ok(tx) => tx,
        Err(e) => return format!("can't parse transaction: {e}"),
    };
    let mut reserialized = vec![];
    if tx.write(&mut reserialized).is_err() || reserialized != raw_tx {
        return "transaction doesn't round-trip".to_string();
    }

    // Match every transparent input to its spent output by outpoint.
    let mut spent = vec![];
    if let Some(bundle) = tx.transparent_bundle() {
        for txin in &bundle.vin {
            let prevout = txin.prevout();
            match prevouts.iter().find(|p| &p.txid == prevout.hash() && p.index == prevout.n()) {
                Some(p) => spent.push((p.amount, p.script_pubkey.clone())),
                None => return "missing prevout for a transparent input".to_string(),
            }
        }
    }
    let prevouts = TestingPrevouts(spent);
    let tx_data = tx.into_data().map_bundles::<TestingAuthorization>(
        |transparent| {
            transparent.map(|b| zcash_transparent::bundle::Bundle {
                vin: b
                    .vin
                    .into_iter()
                    .map(|txin| {
                        zcash_transparent::bundle::TxIn::from_parts(
                            txin.prevout().clone(),
                            txin.script_sig().clone(),
                            txin.sequence(),
                        )
                    })
                    .collect(),
                vout: b.vout,
                authorization: prevouts,
            })
        },
        |sapling| sapling,
        |orchard| orchard,
    );
    let orchard_bundle = tx_data.orchard_bundle().cloned();
    let ironwood_bundle = tx_data.ironwood_bundle().cloned();
    let sighash_data = match PrecomputedSighashData::new_zip244(tx_data) {
        Ok(data) => data,
        Err(_) => return "not a ZIP 244 transaction".to_string(),
    };
    let sighash: [u8; 32] = *sighash_data.signature_hash(&SignableInput::Shielded).as_ref();

    for (name, bundle) in [("orchard", orchard_bundle), ("ironwood", ironwood_bundle)] {
        if let Some(bundle) = bundle {
            if let Err(e) = verify_authorized_orchard_bundle(&bundle, &sighash) {
                return format!("{name}: {e}");
            }
        }
    }
    String::new()
}
