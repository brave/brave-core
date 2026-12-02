// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Trial decryption of Orchard / Ironwood compact actions.

use incrementalmerkletree::{Marking, Retention};
use orchard::keys::{FullViewingKey, PreparedIncomingViewingKey, Scope};
use orchard::note::{ExtractedNoteCommitment, Note, Nullifier};
use orchard::note_encryption::{CompactAction, IronwoodDomain, OrchardDomain};
use orchard::tree::MerkleHashOrchard;
use zcash_note_encryption::{batch, BatchDomain, Domain, EphemeralKeyBytes, ShieldedOutput};
use zcash_protocol::consensus::BlockHeight;

use crate::Error;

/// Shielded pool whose compact actions are scanned.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ShieldedPool {
    Orchard,
    Ironwood,
}

/// A compact action as received from lightwalletd.
#[derive(Clone, Debug)]
pub struct CompactActionInput {
    pub nullifier: [u8; 32],
    pub ephemeral_key: [u8; 32],
    pub cmx: [u8; 32],
    pub enc_cipher_text: [u8; 52],
    pub block_id: u32,
    pub is_block_last_action: bool,
}

/// How a commitment is kept in the shard tree.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CommitmentRetention {
    Ephemeral,
    Marked,
    Checkpoint { id: u32, marked: bool },
}

impl From<CommitmentRetention> for Retention<BlockHeight> {
    fn from(r: CommitmentRetention) -> Self {
        match r {
            CommitmentRetention::Ephemeral => Retention::Ephemeral,
            CommitmentRetention::Marked => Retention::Marked,
            CommitmentRetention::Checkpoint { id, marked } => Retention::Checkpoint {
                id: BlockHeight::from_u32(id),
                marking: if marked { Marking::Marked } else { Marking::None },
            },
        }
    }
}

/// Note commitment of one action, to be appended to the shard tree.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Commitment {
    pub cmx: [u8; 32],
    pub retention: CommitmentRetention,
}

impl Commitment {
    pub fn to_leaf(&self) -> Result<(MerkleHashOrchard, Retention<BlockHeight>), Error> {
        let hash = Option::from(MerkleHashOrchard::from_bytes(&self.cmx))
            .ok_or_else(|| Error::InvalidRequest("invalid commitment".into()))?;
        Ok((hash, self.retention.into()))
    }
}

/// A note that trial-decrypted with the account's viewing key.
#[derive(Clone, Debug)]
pub struct DecodedNote {
    pub note: Note,
    pub nullifier: [u8; 32],
    pub block_height: u32,
    pub commitment_tree_position: u32,
}

#[derive(Clone, Debug)]
pub struct DecodeResult {
    pub notes: Vec<DecodedNote>,
    /// One entry per input action, in input order.
    pub commitments: Vec<Commitment>,
}

/// Trial-decrypts `actions` of `pool` with both scopes of `fvk_bytes`.
/// `tree_size` is the commitment tree size before the first action.
pub fn decode_actions(
    pool: ShieldedPool,
    fvk_bytes: &[u8; 96],
    tree_size: u32,
    actions: &[CompactActionInput],
) -> Result<DecodeResult, Error> {
    match pool {
        ShieldedPool::Orchard => {
            decode_with_domain(fvk_bytes, tree_size, actions, OrchardDomain::for_compact_action)
        }
        ShieldedPool::Ironwood => {
            decode_with_domain(fvk_bytes, tree_size, actions, IronwoodDomain::for_compact_action)
        }
    }
}

// Orchard and Ironwood share the compact action format; only the accepted
// note-plaintext version differs, which the domain encodes.
fn decode_with_domain<D>(
    fvk_bytes: &[u8; 96],
    tree_size: u32,
    actions: &[CompactActionInput],
    for_action: impl Fn(&CompactAction) -> D,
) -> Result<DecodeResult, Error>
where
    D: BatchDomain + Domain<Note = Note, IncomingViewingKey = PreparedIncomingViewingKey>,
    CompactAction: ShieldedOutput<D>,
{
    let fvk = FullViewingKey::from_bytes(fvk_bytes)
        .ok_or_else(|| Error::InvalidRequest("invalid full viewing key".into()))?;
    let ivks = [
        PreparedIncomingViewingKey::new(&fvk.to_ivk(Scope::External)),
        PreparedIncomingViewingKey::new(&fvk.to_ivk(Scope::Internal)),
    ];

    let bad_action = || Error::InvalidRequest("malformed compact action".into());
    let inputs = actions
        .iter()
        .map(|a| {
            let nullifier =
                Option::from(Nullifier::from_bytes(&a.nullifier)).ok_or_else(bad_action)?;
            let cmx =
                Option::from(ExtractedNoteCommitment::from_bytes(&a.cmx)).ok_or_else(bad_action)?;
            let action = CompactAction::from_parts(
                nullifier,
                cmx,
                EphemeralKeyBytes(a.ephemeral_key),
                a.enc_cipher_text,
            );
            Ok((for_action(&action), action))
        })
        .collect::<Result<Vec<_>, Error>>()?;

    let decrypted = batch::try_compact_note_decryption(&ivks, &inputs);

    let mut notes = vec![];
    let mut commitments = Vec::with_capacity(actions.len());
    for (index, (action, decrypted)) in actions.iter().zip(decrypted).enumerate() {
        let is_marked = decrypted.is_some();
        let retention = match (is_marked, action.is_block_last_action) {
            // The last commitment of a block is always a checkpoint.
            (marked, true) => CommitmentRetention::Checkpoint { id: action.block_id, marked },
            (true, false) => CommitmentRetention::Marked,
            (false, false) => CommitmentRetention::Ephemeral,
        };
        let commitment = Commitment { cmx: action.cmx, retention };
        // Validates the commitment bytes up front.
        commitment.to_leaf()?;
        commitments.push(commitment);

        if let Some(((note, _), _ivk_index)) = decrypted {
            let position = u32::try_from(index)
                .ok()
                .and_then(|i| i.checked_add(tree_size))
                .ok_or_else(|| Error::InvalidRequest("commitment tree position overflow".into()))?;
            notes.push(DecodedNote {
                nullifier: note.nullifier(&fvk).to_bytes(),
                note,
                block_height: action.block_id,
                commitment_tree_position: position,
            });
        }
    }

    Ok(DecodeResult { notes, commitments })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::keys::OrchardExtendedSpendingKey;

    fn fvk() -> [u8; 96] {
        OrchardExtendedSpendingKey::master(&[1u8; 32]).unwrap().full_viewing_key().to_bytes()
    }

    #[test]
    fn rejects_invalid_fvk() {
        assert!(decode_actions(ShieldedPool::Orchard, &[0xffu8; 96], 0, &[]).is_err());
    }

    #[test]
    fn empty_input() {
        let result = decode_actions(ShieldedPool::Ironwood, &fvk(), 10, &[]).unwrap();
        assert!(result.notes.is_empty());
        assert!(result.commitments.is_empty());
    }

    #[test]
    fn rejects_malformed_action() {
        let action = CompactActionInput {
            nullifier: [0xff; 32],
            ephemeral_key: [0; 32],
            cmx: [0xff; 32],
            enc_cipher_text: [0; 52],
            block_id: 1,
            is_block_last_action: true,
        };
        assert!(decode_actions(ShieldedPool::Orchard, &fvk(), 0, &[action]).is_err());
    }
}
