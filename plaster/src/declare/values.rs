// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The values plaster's helpers return for scopes to take: compiled regexes and
//! guards.

use std::fmt;

use allocative::Allocative;
use anyhow::Result;
use starlark::any::ProvidesStaticType;
use starlark::starlark_simple_value;
use starlark::values::{starlark_value, NoSerialize, StarlarkValue};

use crate::decl::Pattern;

/// A regex, as `re.pattern` or `re.literal` returns it: compiled once, when
/// the plaster file is evaluated, so an invalid one fails with a location.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
pub(super) struct PatternValue(pub(super) Pattern);

impl fmt::Display for PatternValue {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "re.pattern({:?})", self.0.source)
    }
}

starlark_simple_value!(PatternValue);

#[starlark_value(type = "re.pattern")]
impl<'v> StarlarkValue<'v> for PatternValue {}

/// A guard, as `preprocessor_if` or `gn_if` returns it, for `wrap`.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
pub(super) struct GuardValue(pub(super) crate::decl::Guard);

impl fmt::Display for GuardValue {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match &self.0 {
            crate::decl::Guard::Preprocessor(c) => write!(f, "preprocessor_if({c:?})"),
            crate::decl::Guard::Gn(c) => write!(f, "gn_if({c:?})"),
        }
    }
}

starlark_simple_value!(GuardValue);

#[starlark_value(type = "guard")]
impl<'v> StarlarkValue<'v> for GuardValue {}

pub(super) fn checked(pattern: Pattern) -> Result<PatternValue> {
    crate::text::compile(&pattern)?;
    Ok(PatternValue(pattern))
}
