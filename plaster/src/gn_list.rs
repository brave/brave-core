// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! GN lists as `gn format` lays them out: which lists it sorts and how,
//! where a new assignment goes in a target, and the text of a list.

use std::cmp::Ordering;
use crate::span::Span;

/// How `gn format` orders a list's items, by the list's name.
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Sort {
    /// `*deps` and `visibility`: by label.
    Labels,
    /// `*sources` and `public`: as strings.
    Strings,
    /// Any other list keeps the order it has.
    None,
}

/// How the GN list literal `list` is sorted, as `gn format` keeps it.
pub fn sort_of(list: &str) -> Sort {
    if list.ends_with("deps") || list == "visibility" {
        Sort::Labels
    } else if list.ends_with("sources") || list == "public" {
        Sort::Strings
    } else {
        Sort::None
    }
}

/// A label's sort key: local (`:x`), then relative, then absolute, then
/// anything that is not a string, each by the parts around the `:`.
fn label_key(item: &str) -> (u8, String, String) {
    let Some(label) = item.strip_prefix('"').and_then(|i| i.strip_suffix('"')) else {
        return (3, item.to_owned(), String::new());
    };
    let category = if label.starts_with(':') {
        0
    } else if label.starts_with("//") {
        2
    } else {
        1
    };
    let (before, after) = label.split_once(':').unwrap_or((label, ""));
    (category, before.to_owned(), after.to_owned())
}

/// How `a` and `b` order in a list sorted as `sort` says.
pub fn compare(sort: Sort, a: &str, b: &str) -> Ordering {
    match sort {
        Sort::Labels => label_key(a).cmp(&label_key(b)),
        Sort::Strings => a.cmp(b),
        Sort::None => Ordering::Equal,
    }
}

/// A value as `gn format` writes it in the list: quoted, and for a label
/// list, `//a/b:b` shortened to `//a/b`.
pub fn token(sort: Sort, value: &str) -> String {
    let mut value = value.to_owned();
    if sort == Sort::Labels
        && let Some((path, name)) = value.rsplit_once(':')
        && path.rsplit('/').next() == Some(name)
    {
        value = path.to_owned();
    }
    format!("\"{value}\"")
}

/// The style guide's order of a target's attributes, which places a new one.
pub fn attribute_order(name: &str) -> Option<u32> {
    Some(match name {
        "output_name" | "output_prefix_override" | "output_dir" | "output_extension" => 100,
        "visibility" => 110,
        "testonly" => 120,
        "friend" => 130,
        "script" => 200,
        "args" => 210,
        "sources" => 220,
        "public" => 230,
        "inputs" => 240,
        "outputs" => 250,
        "depfile" | "response_file_contents" => 260,
        "defines" | "include_dirs" | "asmflags" | "ldflags" | "arflags" | "data" | "rustflags" => {
            300
        }
        name if name.starts_with("cflags") || name.ends_with("configs") => 300,
        "public_deps" => 400,
        "deps" => 410,
        "data_deps" => 420,
        _ => return None,
    })
}

/// The `[ ... ]` of the first list literal in `text`, by offset.
pub fn first_list(text: &str) -> Option<Span> {
    let mut in_string = false;
    let mut depth = 0;
    let mut start = None;
    let bytes = text.as_bytes();
    let mut i = 0;
    while i < bytes.len() {
        match bytes[i] {
            b'\\' if in_string => i += 1,
            b'"' => in_string = !in_string,
            b'#' if !in_string => {
                while i < bytes.len() && bytes[i] != b'\n' {
                    i += 1;
                }
            }
            b'[' if !in_string => {
                if depth == 0 {
                    start = Some(i);
                }
                depth += 1;
            }
            b']' if !in_string => {
                depth -= 1;
                if depth == 0 {
                    return start.map(|s| Span::new(s, i + 1));
                }
            }
            _ => {}
        }
        i += 1;
    }
    None
}

/// A list literal's items, and where its last sorted group starts: after
/// the last comment line, which `gn format` sorts the items up to apart.
pub struct Items {
    /// The list's elements, as written.
    pub items: Vec<String>,
    /// The index in `items` where the last group starts: the first element
    /// after the last comment.
    pub last_group: usize,
    /// Whether every item is a literal or an identifier, which is when
    /// `gn format` sorts the group.
    pub sortable: bool,
}

/// The elements of the GN list literal `list`.
pub fn items(list: &str) -> Items {
    let inner = &list[1..list.len() - 1];
    let mut items = Vec::new();
    let mut last_group = 0;
    let mut sortable = true;
    for line in inner.lines() {
        let line = line.trim();
        if line.is_empty() {
            continue;
        }
        if line.starts_with('#') {
            last_group = items.len();
            continue;
        }
        for item in line.split(',') {
            let item = item.trim();
            if item.is_empty() {
                continue;
            }
            let item = item.split(" #").next().unwrap_or(item).trim().to_owned();
            if !(item.starts_with('"')
                || item.chars().all(|c| c.is_alphanumeric() || c == '_' || c == '.'))
            {
                sortable = false;
            }
            items.push(item);
        }
    }
    Items { items, last_group, sortable }
}
