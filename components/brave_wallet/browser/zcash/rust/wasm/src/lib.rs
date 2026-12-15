// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! wasm-bindgen entry points of the ZCash wallet core.
//!
//! Results are plain JS objects shaped like the mojom structs of
//! `zcash_core.mojom`: camelCase fields, `array<uint8>` as arrays of numbers.
//! Secrets (the seed) are not passed as arguments: the host copies them into
//! `secret_buf_ptr()` and the call wipes that buffer before returning.

mod secret;

use orchard::keys::{FullViewingKey, Scope, SpendingKey};
use serde::Serialize;
use wasm_bindgen::prelude::*;
use zeroize::Zeroize;

const MAINNET_COIN_TYPE: u32 = 133;
const TESTNET_COIN_TYPE: u32 = 1;
// ZIP 32 master key generation bounds.
const MIN_SEED_LEN: usize = 32;
const MAX_SEED_LEN: usize = 252;

fn to_js<T: Serialize>(value: &T) -> Result<JsValue, JsError> {
    let serializer = serde_wasm_bindgen::Serializer::new().serialize_missing_as_null(true);
    value.serialize(&serializer).map_err(|e| JsError::new(&e.to_string()))
}

/// Address of the buffer the host writes a secret into before calling a
/// `*_with_secret` function.
#[wasm_bindgen]
pub fn secret_buf_ptr() -> *mut u8 {
    secret::buffer_ptr()
}

#[wasm_bindgen]
pub fn secret_buf_size() -> usize {
    secret::BUFFER_SIZE
}

/// The instance's linear memory, for writing into `secret_buf_ptr()`.
#[wasm_bindgen]
pub fn wasm_memory() -> JsValue {
    wasm_bindgen::memory()
}

/// `ZCashCoreOrchardAccountKeys` of zcash_core.mojom.
#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct OrchardAccountKeys {
    account: u32,
    fvk: Vec<u8>,
    spending_key: Vec<u8>,
    // Raw receivers at diversifier index 0.
    external_address: Vec<u8>,
    internal_address: Vec<u8>,
}

impl Drop for OrchardAccountKeys {
    fn drop(&mut self) {
        self.spending_key.zeroize();
    }
}

fn derive_account(
    seed: &[u8],
    coin_type: u32,
    account: u32,
) -> Result<OrchardAccountKeys, JsError> {
    let account_id =
        zip32::AccountId::try_from(account).map_err(|_| JsError::new("invalid account"))?;
    // Zeroized on drop.
    let sk = SpendingKey::from_zip32_seed(seed, coin_type, account_id)
        .map_err(|e| JsError::new(&e.to_string()))?;
    let fvk = FullViewingKey::from(&sk);
    Ok(OrchardAccountKeys {
        account,
        fvk: fvk.to_bytes().to_vec(),
        spending_key: sk.to_bytes().to_vec(),
        external_address: fvk.address_at(0u32, Scope::External).to_raw_address_bytes().to_vec(),
        internal_address: fvk.address_at(0u32, Scope::Internal).to_raw_address_bytes().to_vec(),
    })
}

/// Derives the Orchard keys of accounts m/32'/coin'/account' from the
/// `seed_len`-byte seed in the secret buffer. Replies
/// `{value: [ZCashCoreOrchardAccountKeys], secretWiped}`.
#[wasm_bindgen]
pub fn derive_orchard_accounts_with_secret(
    seed_len: usize,
    testnet: bool,
    accounts: Vec<u32>,
) -> Result<JsValue, JsError> {
    let seed = secret::take(seed_len)?;
    let keys = (|| {
        if !(MIN_SEED_LEN..=MAX_SEED_LEN).contains(&seed.len()) {
            return Err(JsError::new("invalid seed size"));
        }
        let coin_type = if testnet { TESTNET_COIN_TYPE } else { MAINNET_COIN_TYPE };
        accounts
            .iter()
            .map(|&account| derive_account(&seed, coin_type, account))
            .collect::<Result<Vec<_>, JsError>>()
    })();
    drop(seed);
    // The spending keys are wiped when `keys` drops; from then on they live in
    // the JS reply only.
    to_js(&secret::WithWipe { value: keys?, secret_wiped: secret::is_wiped() })
}
