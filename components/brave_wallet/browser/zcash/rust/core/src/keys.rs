// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! ZIP 32 Orchard hardened key derivation.
//!
//! `orchard::zip32::ExtendedSpendingKey::{master, derive_child}` are not public
//! upstream, so the extended key is rebuilt from the public `zip32`
//! hardened-only primitives with the Orchard domain separators. The derivation
//! is identical to orchard's (see `orchard/src/zip32.rs`).

use orchard::keys::{FullViewingKey, Scope, SpendingKey};
use zcash_spec::PrfExpand;
use zip32::hardened_only::{Context, HardenedOnlyKey};
use zip32::ChildIndex;

use crate::Error;

/// Accepted seed sizes per ZIP 32 master key generation.
const MIN_SEED_LEN: usize = 32;
const MAX_SEED_LEN: usize = 252;

#[derive(Clone, Copy, Debug)]
struct OrchardContext;

impl Context for OrchardContext {
    const MKG_DOMAIN: [u8; 16] = *b"ZcashIP32Orchard";
    const CKD_DOMAIN: PrfExpand<([u8; 32], [u8; 4], [u8; 1], zcash_spec::VariableLengthSlice)> =
        PrfExpand::ORCHARD_ZIP32_CHILD;
}

/// Orchard extended spending key (ZIP 32). Only hardened derivation exists for
/// Orchard.
#[derive(Clone)]
pub struct OrchardExtendedSpendingKey {
    inner: HardenedOnlyKey<OrchardContext>,
    sk: SpendingKey,
}

impl OrchardExtendedSpendingKey {
    fn from_inner(inner: HardenedOnlyKey<OrchardContext>) -> Result<Self, Error> {
        let sk = Option::from(SpendingKey::from_bytes(*inner.parts().0))
            .ok_or(Error::InvalidSpendingKey)?;
        Ok(Self { inner, sk })
    }

    /// Master key generation from a BIP 39 seed.
    pub fn master(seed: &[u8]) -> Result<Self, Error> {
        if !(MIN_SEED_LEN..=MAX_SEED_LEN).contains(&seed.len()) {
            return Err(Error::InvalidSeed);
        }
        Self::from_inner(HardenedOnlyKey::master(&[seed]))
    }

    /// Hardened child derivation; `index` is the non-hardened value.
    pub fn derive_hardened_child(&self, index: u32) -> Result<Self, Error> {
        if index >= (1 << 31) {
            return Err(Error::InvalidChildIndex);
        }
        Self::from_inner(self.inner.derive_child(ChildIndex::hardened(index)))
    }

    pub fn spending_key(&self) -> &SpendingKey {
        &self.sk
    }

    pub fn full_viewing_key(&self) -> FullViewingKey {
        FullViewingKey::from(&self.sk)
    }

    pub fn address(&self, diversifier_index: u32, scope: Scope) -> [u8; 43] {
        self.full_viewing_key()
            .address_at(diversifier_index, scope)
            .to_raw_address_bytes()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use zip32::AccountId;

    const SEED: [u8; 32] = [7u8; 32];

    #[test]
    fn matches_upstream_zip32_account_derivation() {
        let coin_type = 133;
        for account in [0u32, 1, 5] {
            let ours = OrchardExtendedSpendingKey::master(&SEED)
                .and_then(|k| k.derive_hardened_child(32))
                .and_then(|k| k.derive_hardened_child(coin_type))
                .and_then(|k| k.derive_hardened_child(account))
                .unwrap();
            let upstream = SpendingKey::from_zip32_seed(
                &SEED,
                coin_type,
                AccountId::try_from(account).unwrap(),
            )
            .unwrap();
            assert_eq!(ours.spending_key().to_bytes(), upstream.to_bytes());
        }
    }

    #[test]
    fn rejects_bad_input() {
        assert!(OrchardExtendedSpendingKey::master(&[0u8; 31]).is_err());
        assert!(OrchardExtendedSpendingKey::master(&[0u8; 253]).is_err());
        let key = OrchardExtendedSpendingKey::master(&SEED).unwrap();
        assert!(key.derive_hardened_child(1 << 31).is_err());
    }
}
