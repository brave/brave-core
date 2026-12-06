// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Insertions placed one after another, each against the text the earlier
//! ones left, but recorded as insertions into pristine upstream.
//!
//! Some vocabulary places several values whose positions depend on each
//! other (a second include joining the group a first one opened). The order
//! stays inside the node: what the graph sees are plain insertions into
//! upstream, checked like any other edit.

use std::collections::BTreeMap;

use crate::graph::NodeId;

/// Text inserted at a pristine offset, and the actions that inserted it.
#[derive(Default)]
struct Inserted {
    text: String,
    made_by: Vec<(NodeId, usize)>,
}

/// One insertion into pristine upstream.
pub struct Insertion {
    /// Where it goes in upstream.
    pub at: usize,
    /// What it inserts.
    pub text: String,
    /// The nodes and actions making it.
    pub made_by: Vec<(NodeId, usize)>,
}

/// Insertions planned one after another, each placed in the text the earlier
/// ones make.
#[derive(Default)]
pub struct Sequence {
    by_offset: BTreeMap<usize, Inserted>,
}

impl Sequence {
    /// Upstream with every insertion so far.
    pub fn render(&self, source: &str) -> String {
        let mut out = String::with_capacity(source.len());
        let mut cursor = 0;
        for (&at, inserted) in &self.by_offset {
            out.push_str(&source[cursor..at]);
            out.push_str(&inserted.text);
            cursor = at;
        }
        out.push_str(&source[cursor..]);
        out
    }

    /// Records `text` inserted at offset `at` of the rendered text, by
    /// `maker`, as an insertion into pristine upstream. An offset within an
    /// earlier insertion splices into it.
    pub fn insert(&mut self, at: usize, text: &str, maker: (NodeId, usize)) {
        let mut shift = 0;
        for (&pristine, inserted) in self.by_offset.iter_mut() {
            let start = pristine + shift;
            if at < start {
                break;
            }
            if at <= start + inserted.text.len() {
                inserted.text.insert_str(at - start, text);
                if !inserted.made_by.contains(&maker) {
                    inserted.made_by.push(maker);
                }
                return;
            }
            shift += inserted.text.len();
        }
        let inserted = self.by_offset.entry(at - shift).or_default();
        inserted.text.insert_str(0, text);
        inserted.made_by.push(maker);
    }

    /// Every insertion, by pristine offset.
    pub fn into_insertions(self) -> Vec<Insertion> {
        self.by_offset
            .into_iter()
            .map(|(at, inserted)| Insertion { at, text: inserted.text, made_by: inserted.made_by })
            .collect()
    }
}
