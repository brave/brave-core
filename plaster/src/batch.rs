// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The IR: the batch of matchers and edits a plaster file lowers to, written
//! to `generated/` and read back by the executor.

use serde::{Deserialize, Serialize};

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct Batch {
    /// The upstream file, relative to the source root.
    pub file: String,
    /// The ast-grep language its matchers are written for.
    pub language: String,
    pub matchers: Vec<Matcher>,
    pub edits: Vec<Edit>,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct Matcher {
    pub id: String,
    /// The matcher whose matches this one's must lie within.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub inside: Option<String>,
    pub expect: Expect,
    /// Whether only the first match, in source order, is used.
    #[serde(default, skip_serializing_if = "std::ops::Not::not")]
    pub first: bool,
    /// The `.star` location that declared it.
    pub origin: String,
    /// An ast-grep rule object. It may refer to other matchers of the batch
    /// with `matches: <id>`.
    pub rule: serde_yaml::Value,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Expect {
    /// Exactly one match.
    One,
    /// At least one match.
    AtLeastOne,
    /// Any number of matches, including none; the edits anchored on the
    /// matcher decide whether a match is needed.
    Any,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum Edit {
    /// Inserts `text` at `at`.
    Insert {
        at: Anchor,
        text: Vec<Segment>,
        origin: String,
    },
    /// Replaces every match of `matcher` with `text`.
    Replace {
        matcher: String,
        text: Vec<Segment>,
        origin: String,
    },
    /// The first alternative whose matcher matched.
    FirstOf { alternatives: Vec<Edit> },
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct Anchor {
    pub matcher: String,
    /// A metavariable of the matcher's rule, to anchor on instead of the
    /// whole match.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub capture: Option<String>,
    pub position: Position,
    /// Text that must follow the position, and that the anchor moves past.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub past: Option<String>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Position {
    Start,
    End,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(untagged)]
pub enum Segment {
    Text(String),
    Newlines { newlines: usize },
    Indent { indent: IndentOf },
}

/// Whose indentation an inserted segment takes.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum IndentOf {
    /// The line the anchor is on.
    Line,
    /// The first non-blank line after the anchor's.
    NextLine,
}

impl Edit {
    pub fn matcher(&self) -> Option<&str> {
        match self {
            Edit::Insert { at, .. } => Some(&at.matcher),
            Edit::Replace { matcher, .. } => Some(matcher),
            Edit::FirstOf { .. } => None,
        }
    }
}
