// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! ZIP 317 fee estimation for a transaction shape.

use orchard::bundle::BundleVersion;
use zcash_primitives::transaction::builder::BundlePadding;
use zcash_primitives::transaction::fees::{
    transparent::InputSize,
    zip317::{self, P2PKH_STANDARD_OUTPUT_SIZE},
    FeeRule,
};
use zcash_protocol::consensus::{BlockHeight, MainNetwork};

use crate::Error;

/// Counts of P2PKH inputs/outputs and Orchard-family spends/outputs of a
/// post-NU6.3 (v6) transaction, as passed to the builder.
#[derive(Clone, Copy, Debug, Default)]
pub struct FeeShape {
    pub transparent_inputs: usize,
    pub transparent_outputs: usize,
    pub orchard_spends: usize,
    pub orchard_outputs: usize,
    pub ironwood_spends: usize,
    pub ironwood_outputs: usize,
}

fn action_count(version: BundleVersion, spends: usize, outputs: usize) -> Result<usize, Error> {
    BundlePadding::DEFAULT
        .bundle_type()
        .num_actions(version.default_flags(), spends, outputs)
        .map_err(|e| Error::InvalidRequest(e.to_string()))
}

/// Returns the ZIP 317 conventional fee, counting actions exactly as the
/// `Builder` pads them (legacy Orchard cannot pair spends and outputs after
/// NU6.3, Ironwood can).
pub fn zip317_fee(shape: &FeeShape) -> Result<u64, Error> {
    let orchard_actions =
        action_count(BundleVersion::orchard_v3(), shape.orchard_spends, shape.orchard_outputs)?;
    let ironwood_actions =
        action_count(BundleVersion::ironwood_v3(), shape.ironwood_spends, shape.ironwood_outputs)?;
    // The ZIP 317 rule doesn't depend on network or height.
    let fee = zip317::FeeRule::standard()
        .fee_required(
            &MainNetwork,
            BlockHeight::from_u32(0),
            std::iter::repeat_n(InputSize::STANDARD_P2PKH, shape.transparent_inputs),
            std::iter::repeat_n(P2PKH_STANDARD_OUTPUT_SIZE, shape.transparent_outputs),
            0,
            0,
            orchard_actions,
            ironwood_actions,
        )
        .map_err(|e| Error::InvalidRequest(e.to_string()))?;
    Ok(fee.into())
}
