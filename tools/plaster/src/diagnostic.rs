// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! What the graph's checks find wrong with the plasters, each at the call
//! responsible, as in `foo.h.star:3:5: cxx.type("Foo") matches nothing in
//! foo.h`. Every one found is reported together.

use std::fmt;

use crate::conflict::Conflict;
use crate::decl::Origin;

/// A scope or edit's call, by its origin and as it is written.
#[derive(Clone, Debug)]
pub struct Call {
    /// Where it is.
    pub origin: Origin,
    /// The call, e.g. `cxx.function("Foo")`.
    pub describe: String,
}

/// How often a scope matched, when not as often as it must.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Mismatch {
    /// It matched nothing.
    Nothing,
    /// It matched nothing, and no edit of its own can create it.
    NowhereToCreate,
    /// It matched `count` times, where it must match once or, if given,
    /// exactly `expected` times.
    Times {
        /// How often it matched.
        count: usize,
        /// How often it must, when not once.
        expected: Option<u32>,
    },
}

/// A problem the graph's checks found.
#[derive(Clone, Debug)]
pub enum Diagnostic {
    // Building the graph from declarations.
    /// Two plasters patch one file.
    PatchedTwice {
        /// The file.
        file: String,
        /// The plaster seen first.
        first: String,
        /// The other.
        second: String,
    },
    /// A scope is declared where its kind cannot nest.
    Misplaced {
        /// The scope.
        scope: Call,
        /// Its parent, or the top level.
        place: String,
    },
    /// A scope of one language is declared for another language's file.
    WrongLanguage {
        /// The scope.
        scope: Call,
        /// The file.
        file: String,
    },
    /// A call that edits has no description above it.
    Undescribed(Call),
    /// Two scopes have one key.
    DeclaredTwice {
        /// The key, as `file: kind("name") > …`.
        key: String,
        /// Where it is declared first.
        first: Origin,
        /// Where again.
        second: Origin,
    },

    // Checking a file's resolution.
    /// A scope did not match as often as it must.
    Unmatched {
        /// The scope.
        scope: Call,
        /// Its parent, or its file.
        place: String,
        /// How it matched.
        mismatch: Mismatch,
        /// For a scope no plaster declares, the action that needs it.
        needed_by: Option<&'static str>,
    },
    /// A scope matched outside its parent's span.
    Outside {
        /// The scope.
        scope: Call,
        /// Its parent.
        place: String,
    },
    /// Two scopes matched the same construct.
    SameConstruct {
        /// The scope declared later.
        scope: Call,
        /// The one declared first.
        other: Call,
    },
    /// An edit lies outside the scope it must lie within.
    EditOutside {
        /// Where the edit's maker is declared.
        origin: Origin,
        /// The scope, as written.
        scope: String,
    },
    /// An edit replaces text with itself.
    ChangesNothing {
        /// Where the edit's maker is declared.
        origin: Origin,
        /// The text.
        text: String,
    },
    /// Upstream keeps one of a scope's actions from applying.
    Conflict {
        /// The scope.
        scope: Call,
        /// Why.
        conflict: Conflict,
    },
    /// An action of a matched scope made no edit: a bug in the vocabulary.
    NoEdit {
        /// The scope.
        scope: Call,
        /// The action, as debugged.
        action: String,
    },
    /// Two edits overlap.
    Overlap {
        /// Where one's maker is declared.
        first: Origin,
        /// Where the other's is.
        second: Origin,
    },
}

impl fmt::Display for Diagnostic {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Diagnostic::PatchedTwice { file, first, second } => {
                write!(f, "{file} is patched by both {first} and {second}")
            }
            Diagnostic::Misplaced { scope, place } => {
                write!(f, "{}: {} cannot be declared in {place}", scope.origin, scope.describe)
            }
            Diagnostic::WrongLanguage { scope, file } => {
                write!(f, "{}: {} cannot be declared for {file}", scope.origin, scope.describe)
            }
            Diagnostic::Undescribed(scope) => write!(
                f,
                "{}: {} has no description: say what it does and why in a comment directly above it",
                scope.origin, scope.describe
            ),
            Diagnostic::DeclaredTwice { key, first, second } => {
                write!(f, "{key} is declared twice: at {first} and at {second}")
            }
            Diagnostic::Unmatched { scope, place, mismatch, needed_by } => {
                let because = needed_by
                    .map(|action| format!(" (needed by `{action}`)"))
                    .unwrap_or_default();
                write!(f, "{}: {} ", scope.origin, scope.describe)?;
                match mismatch {
                    Mismatch::Nothing => write!(f, "matches nothing in {place}{because}"),
                    Mismatch::NowhereToCreate => {
                        write!(f, "is not in {place}, and there is nowhere to create it")
                    }
                    Mismatch::Times { count, expected: None } => {
                        write!(f, "matches {count} times in {place}{because}")
                    }
                    Mismatch::Times { count, expected: Some(expected) } => {
                        write!(f, "matches {count} times in {place}, expected {expected}")
                    }
                }
            }
            Diagnostic::Outside { scope, place } => {
                write!(f, "{}: {} lies outside {place}", scope.origin, scope.describe)
            }
            Diagnostic::SameConstruct { scope, other } => write!(
                f,
                "{}: {} and {} at {} are the same construct",
                scope.origin, scope.describe, other.describe, other.origin
            ),
            Diagnostic::EditOutside { origin, scope } => {
                write!(f, "{origin}: an edit lies outside {scope}")
            }
            Diagnostic::ChangesNothing { origin, text } => {
                write!(f, "{origin}: replacing `{text}` with itself changes nothing")
            }
            Diagnostic::Conflict { scope, conflict } => {
                write!(f, "{}: {}: {conflict}", scope.origin, scope.describe)
            }
            Diagnostic::NoEdit { scope, action } => {
                write!(f, "{}: {action} on {} made no edit", scope.origin, scope.describe)
            }
            Diagnostic::Overlap { first, second } => {
                write!(f, "edits overlap: {first} and {second}")
            }
        }
    }
}

/// Every problem a check found, in the order found.
#[derive(Debug, Default)]
pub struct Diagnostics(Vec<Diagnostic>);

impl Diagnostics {
    /// Records `diagnostic`.
    pub fn push(&mut self, diagnostic: Diagnostic) {
        self.0.push(diagnostic);
    }

    /// Whether the check found nothing.
    pub fn is_empty(&self) -> bool {
        self.0.is_empty()
    }

    /// Nothing, if the check found nothing, or else every problem.
    pub fn into_result(self) -> Result<(), Diagnostics> {
        match self.is_empty() {
            true => Ok(()),
            false => Err(self),
        }
    }
}

impl fmt::Display for Diagnostics {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        for (i, diagnostic) in self.0.iter().enumerate() {
            if i > 0 {
                writeln!(f)?;
            }
            write!(f, "{diagnostic}")?;
        }
        Ok(())
    }
}

impl std::error::Error for Diagnostics {}
