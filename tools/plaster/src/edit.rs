// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Placing moves, and applying checked edits to text.

use crate::graph::{Checked, Edit, Placed, Resolution};
use crate::span::Span;

/// Applies `checked`'s edits to `source`. Insertions at the same offset
/// keep their order.
pub fn apply(source: &str, checked: &Checked) -> String {
    splice(source, checked.edits())
}

/// `source` with `edits`, which are disjoint, applied.
fn splice(source: &str, edits: &[Edit]) -> String {
    let mut sorted: Vec<&Edit> = edits.iter().collect();
    // An insertion goes before a replacement starting at its offset, and
    // insertions keep their order: the sort is stable.
    sorted.sort_by_key(|e| (e.range.start, e.range.end));
    let mut output = String::with_capacity(source.len());
    let mut cursor = 0;
    for edit in sorted {
        output.push_str(&source[cursor..edit.range.start]);
        output.push_str(&edit.text);
        cursor = edit.range.end;
    }
    output.push_str(&source[cursor..]);
    output
}

/// Places `resolution`'s moves: each takes the edits within the span it
/// moves to the span's new place, applied there, made by those that made
/// them as well as the move.
pub fn place_moves(mut resolution: Resolution, source: &str) -> Placed {
    for moved in std::mem::take(&mut resolution.moves) {
        let range = moved.range;
        let (inner, rest): (Vec<Edit>, Vec<Edit>) = std::mem::take(&mut resolution.edits)
            .into_iter()
            .partition(|e| range.contains(e.range));
        resolution.edits = rest;
        let shifted: Vec<Edit> =
            inner.iter().map(|e| Edit { range: e.range.relative_to(range), ..e.clone() }).collect();
        let text = splice(&source[range], &shifted);
        let mut made_by = vec![moved.made_by];
        made_by.extend(inner.iter().flat_map(|e| e.made_by.iter().copied()));
        resolution.edits.push(Edit::new(moved.cut, String::new(), vec![moved.made_by]));
        let moved_text = format!("{}{text}", moved.lead);
        resolution.edits.push(Edit::new(Span::empty(moved.to), moved_text, made_by));
    }
    let Resolution { bindings, edits, conflicts, moves: _ } = resolution;
    Placed { bindings, edits, conflicts }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::graph::ActionId;

    fn edit(start: usize, end: usize, text: &str) -> Edit {
        Edit::new(Span::new(start, end), text.to_owned(), vec![ActionId { node: 0, index: 0 }])
    }

    #[test]
    fn an_insertion_goes_before_a_replacement_at_its_offset() {
        let source = "0123456789";
        let replacement_first = [edit(5, 8, "R"), edit(5, 5, "I")];
        assert_eq!(splice(source, &replacement_first), "01234IR89");
        let insertion_first = [edit(5, 5, "I"), edit(5, 8, "R")];
        assert_eq!(splice(source, &insertion_first), "01234IR89");
    }

    #[test]
    fn insertions_at_one_offset_keep_their_order() {
        let edits = [edit(2, 2, "a"), edit(2, 2, "b"), edit(2, 4, "")];
        assert_eq!(splice("0123456", &edits), "01ab456");
    }

    #[test]
    fn an_insertion_at_the_end_of_a_replacement_follows_it() {
        let edits = [edit(5, 5, "I"), edit(2, 5, "R")];
        assert_eq!(splice("0123456789", &edits), "01RI56789");
    }
}
