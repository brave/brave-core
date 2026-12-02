// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! wasm-bindgen entry points of the Zcash wallet core.

use wasm_bindgen::prelude::*;

/// Liveness check used by the host page.
#[wasm_bindgen]
pub fn ping() -> u32 {
    1
}
