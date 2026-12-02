// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Fixed buffer for secrets handed over by the host.
//!
//! Passing a secret as a `&[u8]` argument makes wasm-bindgen copy it into a
//! heap allocation that is freed without being wiped. Instead the host writes
//! the secret straight into this static buffer; `take` copies it into a
//! zeroize-on-drop vector and wipes the buffer.

use std::cell::UnsafeCell;

use serde::Serialize;
use zcash_wallet_core::Error;
use zeroize::{Zeroize, Zeroizing};

/// Large enough for a BIP 39 seed (64 bytes) and an Orchard spending key.
pub const BUFFER_SIZE: usize = 64;

struct SecretBuffer(UnsafeCell<[u8; BUFFER_SIZE]>);

// SAFETY: wasm32-unknown-unknown without the atomics target feature is single
// threaded; the buffer is only touched from exported functions on that thread.
unsafe impl Sync for SecretBuffer {}

static BUFFER: SecretBuffer = SecretBuffer(UnsafeCell::new([0; BUFFER_SIZE]));

pub fn buffer_ptr() -> *mut u8 {
    BUFFER.0.get().cast()
}

/// Copies the first `len` bytes out of the buffer and wipes the whole buffer.
/// The buffer is wiped even if `len` is invalid.
pub fn take(len: usize) -> Result<Zeroizing<Vec<u8>>, Error> {
    // SAFETY: single threaded (see above) and no reference to the buffer
    // outlives this function.
    let buffer = unsafe { &mut *BUFFER.0.get() };
    let result = if len <= BUFFER_SIZE {
        Ok(Zeroizing::new(buffer[..len].to_vec()))
    } else {
        Err(Error::InvalidRequest("secret too large".into()))
    };
    buffer.zeroize();
    result
}

pub fn is_wiped() -> bool {
    // SAFETY: as in `take`.
    let buffer = unsafe { &*BUFFER.0.get() };
    buffer.iter().all(|b| *b == 0)
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct WithWipe<T: Serialize> {
    pub value: T,
    /// The secret buffer reads back as zeros after the call.
    pub secret_wiped: bool,
}
