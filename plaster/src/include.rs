// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Adding `#include`s where clang-format sorts them.
//!
//! The headers of one action are placed one after another, each among the
//! includes the earlier ones left, so a second header joins the group a first
//! one opened. That order is internal to the action: every placement is
//! recorded as an insertion into pristine upstream, which the graph checks
//! like any other edit.

use std::sync::LazyLock;

use crate::language::Language;
use anyhow::Result;
use regex::Regex;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Match, Rule};
use crate::decl::Code;
use crate::graph::NodeId;
use crate::sequence::Sequence;

const ANY_INCLUDE: &str = r"^#[ \t]*(?:include|import)";
const ANY_DIRECTIVE: &str = "^#";
const INCLUDES: &str = "preamble_includes";
const DIRECTIVES: &str = "preamble_directives";

/// The header an include names, ahead of any comment an `#import` carries.
static DECORATED_HEADER: LazyLock<Regex> =
    LazyLock::new(|| Regex::new(r#"^(?:<[^<>"\s]+>|"[^<>"\s]+")"#).expect("valid"));

/// The `IncludeCategories` of Chromium's `//.clang-format`, in the order
/// they are tried; the first that matches gives a header's priority.
static CATEGORIES: LazyLock<Vec<(Regex, u8)>> = LazyLock::new(|| {
    [
        (r"^<objbase\.h>", 1),
        (
            r"^<(atlbase|initguid|mmdeviceapi|ocidl|ole2|shobjidl|tchar|unknwn|windows|winsock2|winternl|ws2tcpip)\.h>",
            2,
        ),
        (r"^<UIAutomation.*\.h>", 6),
        (r"^<.*\.h>", 3),
        (r"^<.*>", 4),
        (r#""(.*/)?windows_h_disallowed\.h""#, 7),
        (r".*", 5),
    ]
    .into_iter()
    .map(|(pattern, priority)| (Regex::new(&format!("(?i){pattern}")).expect("valid"), priority))
    .collect()
});

fn sort_key(header: &str) -> (u8, String) {
    let priority = CATEGORIES
        .iter()
        .find(|(regex, _)| regex.is_match(header))
        .map(|(_, priority)| *priority)
        .expect("the last category matches everything");
    (priority, header.to_owned())
}

/// A header as plaster files write it, as it is included: a path in quotes,
/// a system header in its angle brackets.
pub fn decorate(header: &str) -> String {
    if header.starts_with('<') {
        header.to_owned()
    } else {
        format!("\"{header}\"")
    }
}

/// The directives a C++ source opens with, ahead of its first declaration,
/// at file scope or inside the include guard, whose text `selector` matches.
/// An include binds `$HEADER`, and one inside the guard `$GUARD` too.
fn preamble_rule(id: &str, selector: &str) -> Rule {
    let rule = json!({
        "any": [
            {"kind": "preproc_include", "has": {"field": "path", "pattern": "$HEADER"}},
            {"kind": "preproc_call", "all": [
                {"has": {"field": "directive", "regex": r"^#[ \t]*import$"}},
                {"has": {"field": "argument", "pattern": "$HEADER"}},
            ]},
            {"kind": "preproc_def"},
            {"kind": "preproc_function_def"},
            {"kind": "preproc_call"},
            {"all": [
                {"any": [{"kind": "preproc_if"}, {"kind": "preproc_ifdef"}]},
                {"not": {"any": [
                    {"matches": "holds_declarations"},
                    {"matches": "include_guard"},
                ]}},
            ]},
        ],
        "regex": selector,
        "inside": {"any": [
            {"kind": "translation_unit"},
            {"all": [{"matches": "include_guard"}, {"pattern": "$GUARD"}]},
        ]},
        "not": {"follows": {"stopBy": "end", "any": [
            {"matches": "declaration"},
            {"matches": "holds_declarations"},
        ]}},
    });
    // What may follow the directives at file scope, ERROR nodes included,
    // since they only show up where code is.
    let kinds: Vec<Value> = [
        "declaration",
        "function_definition",
        "linkage_specification",
        "type_definition",
        "class_specifier",
        "struct_specifier",
        "union_specifier",
        "enum_specifier",
        "namespace_definition",
        "namespace_alias_definition",
        "concept_definition",
        "using_declaration",
        "alias_declaration",
        "static_assert_declaration",
        "template_declaration",
        "template_instantiation",
        "expression_statement",
        "compound_statement",
        "attributed_statement",
        "ERROR",
    ]
    .iter()
    .map(|kind| json!({"kind": kind}))
    .collect();
    let declaration = json!({"any": kinds});
    let holds_declarations = json!({
        "any": [{"kind": "preproc_if"}, {"kind": "preproc_ifdef"}],
        "has": {"stopBy": "end", "matches": "declaration"},
    });
    // An `#ifndef` with a bare `#define` that nothing but comments follows,
    // which tells it apart from a macro given a default in a `.cc`.
    let include_guard = json!({
        "kind": "preproc_ifdef",
        "regex": r"^#[ \t]*ifndef",
        "inside": {"kind": "translation_unit"},
        "has": {"kind": "preproc_def", "not": {"has": {"field": "value", "kind": "preproc_arg"}}},
        "not": {"precedes": {"stopBy": "end", "any": [
            {"matches": "declaration"},
            {"kind": "preproc_include"},
            {"kind": "preproc_def"},
            {"kind": "preproc_function_def"},
            {"kind": "preproc_call"},
            {"kind": "preproc_if"},
            {"kind": "preproc_ifdef"},
        ]}},
    });
    let mut rule = Rule::new(id, rule);
    rule.utils = vec![
        ("declaration".to_owned(), crate::ast_grep::to_yaml(declaration)),
        ("holds_declarations".to_owned(), crate::ast_grep::to_yaml(holds_declarations)),
        ("include_guard".to_owned(), crate::ast_grep::to_yaml(include_guard)),
    ];
    rule
}

/// The rules adding includes needs.
pub fn rules() -> Vec<Rule> {
    vec![preamble_rule(INCLUDES, ANY_INCLUDE), preamble_rule(DIRECTIVES, ANY_DIRECTIVE)]
}

#[derive(Clone)]
struct Include {
    start: usize,
    end: usize,
    header: String,
}

impl Include {
    fn key(&self) -> (u8, String) {
        sort_key(&self.header)
    }
}

/// Regions of groups of includes, as clang-format sees them: a region is a
/// run of include and blank lines, sorted as a unit; blank lines split its
/// groups. An include naming its header through a macro splits regions.
fn regions(source: &str, includes: &[Match]) -> Vec<Vec<Vec<Include>>> {
    let mut regions: Vec<Vec<Vec<Include>>> = Vec::new();
    let mut previous: Option<usize> = None;
    for found in includes {
        let header_range = found.captures.get("HEADER").expect("includes bind it");
        let Some(header) = DECORATED_HEADER.find(&source[*header_range]) else {
            previous = None;
            continue;
        };
        let include = Include {
            start: found.range.start,
            end: found.range.end,
            header: header.as_str().to_owned(),
        };
        match previous {
            Some(end) if source[end..include.start].trim().is_empty() => {
                // A previous include opened a region, and a group in it.
                let region = regions.last_mut().expect("a previous include's region");
                if end == include.start {
                    region.last_mut().expect("a region holds a group").push(include);
                } else {
                    region.push(vec![include]);
                }
            }
            _ => regions.push(vec![vec![include]]),
        }
        previous = Some(found.range.end);
    }
    regions
}

/// The rest of the line a directive ending at `end` is on, and the line
/// break a paragraph inserted after it needs, unless a blank line follows.
fn rest_of_line(source: &str, end: usize) -> (usize, &'static str) {
    let after = source[end.saturating_sub(1)..]
        .find('\n')
        .map_or(source.len(), |i| end.saturating_sub(1) + i + 1);
    let blank_follows = after == source.len() || source[after..].starts_with('\n');
    (after.max(end), if blank_follows { "" } else { "\n" })
}

/// Where `header` goes in `source`, as an insertion: `(offset, text)`.
fn place(
    source: &str,
    includes: &[Match],
    directives: &[Match],
    header: &str,
) -> Option<(usize, String)> {
    let line = format!("#include {header}\n");
    let key = sort_key(header);
    let priority = key.0;
    let paragraph_after = |end: usize| {
        let (at, trail) = rest_of_line(source, end);
        (at, format!("\n{line}{trail}"))
    };

    let mut regions = regions(source, includes);
    // A source's first include, quoted and alone in its group, includes the
    // header it implements. A header, whose includes are in its guard, has
    // none.
    let has_guard = includes.iter().any(|m| m.captures.contains_key("GUARD"));
    let main = match regions.first().and_then(|r| r.first()) {
        Some(group) if !has_guard && group.len() == 1 && group[0].header.starts_with('"') => {
            Some(group[0].clone())
        }
        _ => None,
    };
    if main.is_some() {
        regions[0].remove(0);
    }
    regions.retain(|r| !r.is_empty());

    if regions.is_empty() {
        if let Some(main) = main {
            return Some(paragraph_after(main.end));
        }
        return directives.last().map(|d| paragraph_after(d.range.end));
    }

    let has_priority = |group: &[Include]| group.iter().any(|i| i.key().0 == priority);
    // The header joins the region already holding its kind of include, or
    // else the first one.
    let region = regions.iter().find(|r| r.iter().any(|g| has_priority(g))).unwrap_or(&regions[0]);
    let same: Vec<&Vec<Include>> = region.iter().filter(|g| has_priority(g)).collect();
    if let Some(&last_same) = same.last() {
        let group = same
            .iter()
            .find(|g| g.last().is_some_and(|i| i.key() > key))
            .copied()
            .unwrap_or(last_same);
        return Some(match group.iter().find(|i| i.key() > key) {
            Some(successor) => (successor.start, line),
            None => (group.last().expect("a group holds an include").end, line),
        });
    }
    // A new group, ordered among the others by its priority.
    match region.iter().find(|g| g.iter().map(|i| i.key().0).min().unwrap_or(u8::MAX) > priority) {
        Some(successor) => Some((successor[0].start, format!("{line}\n"))),
        None => {
            let group = region.last().expect("a region holds a group");
            Some(paragraph_after(group.last().expect("a group holds an include").end))
        }
    }
}

/// Where code following the leading directives goes, and its text: after
/// the last directive's line, a blank line apart, as a paragraph.
pub fn after(
    ast_grep: &AstGrep,
    language: Language,
    source: &str,
    code: &Code,
) -> Result<Option<(usize, String)>> {
    let matches = ast_grep.scan(language, &[preamble_rule(DIRECTIVES, ANY_DIRECTIVE)], source)?;
    let Some(last) = matches.get(DIRECTIVES).and_then(|m| m.last()) else {
        return Ok(None);
    };
    let (at, trail) = rest_of_line(source, last.range.end);
    Ok(Some((at, format!("\n{}\n{trail}", code.as_str().trim_matches('\n')))))
}

/// What adding headers found.
#[derive(Default)]
pub struct Added {
    /// The headers' insertions, in order.
    pub insertions: Sequence,
    /// Headers the file already includes.
    pub already: Vec<String>,
    /// Headers there was nowhere to include, in a file opening with code.
    pub nowhere: Vec<String>,
}

/// Adds `headers`, one after another, to `source`.
pub fn add(
    ast_grep: &AstGrep,
    language: Language,
    source: &str,
    headers: &[String],
    maker: (NodeId, usize),
) -> Result<Added> {
    let mut added = Added::default();
    let rules = rules();
    for header in headers {
        let header = decorate(header);
        let working = added.insertions.render(source);
        let included = Regex::new(&format!(
            r"(?m)^[ \t]*#[ \t]*(?:include|import)[ \t]*{}",
            regex::escape(&header)
        ))?;
        if included.is_match(&working) {
            added.already.push(header);
            continue;
        }
        let matches = ast_grep.scan(language, &rules, &working)?;
        let none = Vec::new();
        let includes = matches.get(INCLUDES).unwrap_or(&none);
        let directives = matches.get(DIRECTIVES).unwrap_or(&none);
        match place(&working, includes, directives, &header) {
            Some((at, text)) => added.insertions.insert(at, &text, maker),
            None => added.nowhere.push(header),
        }
    }
    Ok(added)
}
