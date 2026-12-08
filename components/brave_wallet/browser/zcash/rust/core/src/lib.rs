// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Zcash wallet logic built on top of librustzcash crates.
//!
//! This crate is intentionally free of FFI concerns: the cxx bridge lives in
//! the parent `zcash` crate.

pub mod decode;
pub mod error;
pub mod fees;
pub mod keys;
pub mod propose;
pub mod snapshot;
pub mod store;
pub mod tree;
pub mod tx_builder;

pub use error::Error;
