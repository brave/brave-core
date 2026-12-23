// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Each language's backend: the ast-grep rules finding its scopes, how they
//! bind, and its own actions. What every language shares is `resolver`'s.

pub mod cases;
pub mod cxx;
pub mod gn;
pub mod java;
pub mod json5;
pub mod py;
pub mod ts;
