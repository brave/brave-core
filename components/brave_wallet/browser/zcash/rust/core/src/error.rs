// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

use std::fmt;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    /// The request contains malformed or inconsistent data.
    InvalidRequest(String),
    /// The consensus branch id derived from the target height doesn't match
    /// the one reported by the server.
    BranchIdMismatch { expected: u32, actual: u32 },
    /// The requested fee is lower than the ZIP 317 conventional fee.
    FeeTooLow { requested: u64, required: u64 },
    /// Transaction building failed.
    Build(String),
    /// Proving failed.
    Prove(String),
    /// Signing failed.
    Sign(String),
    /// Finalization or extraction failed.
    Extract(String),
    /// Seed length is outside of the ZIP 32 accepted range.
    InvalidSeed,
    /// Child index has the hardened bit set.
    InvalidChildIndex,
    /// Derivation produced an invalid Orchard spending key.
    InvalidSpendingKey,
    /// Note commitment tree operation failed.
    Tree(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::InvalidRequest(e) => write!(f, "invalid request: {e}"),
            Error::BranchIdMismatch { expected, actual } => {
                write!(f, "consensus branch id mismatch: expected {expected:#x}, got {actual:#x}")
            }
            Error::FeeTooLow { requested, required } => {
                write!(f, "fee {requested} is lower than required {required}")
            }
            Error::Build(e) => write!(f, "build error: {e}"),
            Error::Prove(e) => write!(f, "prove error: {e}"),
            Error::Sign(e) => write!(f, "sign error: {e}"),
            Error::Extract(e) => write!(f, "extract error: {e}"),
            Error::InvalidSeed => write!(f, "invalid seed length"),
            Error::InvalidChildIndex => write!(f, "invalid child index"),
            Error::InvalidSpendingKey => write!(f, "invalid spending key"),
            Error::Tree(e) => write!(f, "commitment tree error: {e}"),
        }
    }
}

impl std::error::Error for Error {}
