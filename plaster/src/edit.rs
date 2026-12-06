// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Applying checked edits to text, and the indentation edits take from it.

use crate::graph::{Edit, Resolution};

/// Applies `edits`, which `Graph::check` has found disjoint, to `source`.
/// Insertions at the same offset keep their order.
pub fn apply(source: &str, edits: &[Edit]) -> String {
    let mut sorted: Vec<&Edit> = edits.iter().collect();
    sorted.sort_by_key(|e| e.range.start);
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

/// Applies `resolution`'s moves: each takes the edits within the span it
/// moves to the span's new place, applied there, made by those that made
/// them as well as the move.
pub fn apply_moves(resolution: &mut Resolution, source: &str) {
    for moved in std::mem::take(&mut resolution.moves) {
        let range = moved.range.clone();
        let (inner, rest): (Vec<Edit>, Vec<Edit>) = std::mem::take(&mut resolution.edits)
            .into_iter()
            .partition(|e| range.start <= e.range.start && e.range.end <= range.end);
        resolution.edits = rest;
        let shifted: Vec<Edit> = inner
            .iter()
            .map(|e| Edit {
                range: e.range.start - range.start..e.range.end - range.start,
                ..e.clone()
            })
            .collect();
        let text = apply(&source[range], &shifted);
        let mut made_by = vec![moved.made_by];
        made_by.extend(inner.iter().flat_map(|e| e.made_by.iter().copied()));
        resolution.edits.push(Edit {
            range: moved.cut.clone(),
            text: String::new(),
            within: None,
            creates: None,
            made_by: vec![moved.made_by],
            origin: moved.origin.clone(),
        });
        resolution.edits.push(Edit {
            range: moved.to..moved.to,
            text: format!("{}{text}", moved.lead),
            within: None,
            creates: None,
            made_by,
            origin: moved.origin,
        });
    }
}

fn indent_of(line: &str) -> &str {
    let width = line.len() - line.trim_start_matches([' ', '\t']).len();
    &line[..width]
}

/// The indentation of the line `offset` is on.
pub fn line_indent(source: &str, offset: usize) -> &str {
    let start = source[..offset].rfind('\n').map_or(0, |i| i + 1);
    indent_of(&source[start..])
}

/// `code` with `indent` before each of its non-blank lines. A trailing line
/// break, as a YAML or triple-quoted block carries, is not a line.
pub fn indent_lines(code: &str, indent: &str) -> String {
    code.lines()
        .map(|line| if line.trim().is_empty() { String::new() } else { format!("{indent}{line}") })
        .collect::<Vec<_>>()
        .join("\n")
}
