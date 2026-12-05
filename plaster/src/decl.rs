// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Declarations: the scopes and actions a plaster file declares, independent
//! of the Starlark frontend that produces them.

use allocative::Allocative;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum Kind {
    Type,
    Method,
    Section,
}

impl Kind {
    pub fn as_str(self) -> &'static str {
        match self {
            Kind::Type => "cxx.type",
            Kind::Method => "cxx.method",
            Kind::Section => "cxx.section",
        }
    }
}

#[derive(Clone, Debug, PartialEq, Allocative)]
pub enum Action {
    Rename(String),
    Friend(String),
    MakeVirtual,
    AddMember(String),
}

/// A scope and what to do in it.
#[derive(Clone, Debug, Allocative)]
pub struct Decl {
    pub kind: Kind,
    pub name: String,
    pub actions: Vec<Action>,
    pub children: Vec<Decl>,
    /// Where the declaring call is, as `file:line:column`.
    pub origin: String,
}

impl Decl {
    pub fn key(&self) -> (Kind, &str) {
        (self.kind, &self.name)
    }
}
