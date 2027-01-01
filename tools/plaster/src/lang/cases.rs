// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Cases added to a switch as code: what a block of them holds, read by
//! parsing it in a switch of its own.

use anyhow::Result;
use serde_json::json;

use std::fmt;

use crate::ast_grep::{AstGrep, Rule};
use crate::code::collapse;
use crate::conflict::Conflict;
use crate::language::Language;

/// How a switch writes its cases.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CaseStyle {
    /// `case X:`, whose statements fall into the next case's.
    Colon,
    /// `case X ->`, as Java may write them, each case on its own.
    Arrow,
}

impl CaseStyle {
    /// The style `case`, a case's text, is written in.
    pub fn of(case: &str) -> CaseStyle {
        let labelled = !labels_of(case).is_empty();
        match case.split_once("->") {
            Some((head, _)) if labelled && !head.contains(':') => CaseStyle::Arrow,
            _ => CaseStyle::Colon,
        }
    }
}

impl fmt::Display for CaseStyle {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            CaseStyle::Colon => f.write_str("`case X:`"),
            CaseStyle::Arrow => f.write_str("`case X ->`"),
        }
    }
}

/// The cases a block holds, in order.
pub struct Cases {
    /// Every label, `default` for a default case, whitespace collapsed.
    pub labels: Vec<String>,
    /// How they are written.
    pub style: CaseStyle,
    /// Whether the last case has no statements, so falls into the next.
    pub falls_through: bool,
}

/// A case's label: `case X:`, past any `::` in `X`, `case X, Y ->`, or
/// `default`, with what it labels.
static LABEL: std::sync::LazyLock<fancy_regex::Regex> = std::sync::LazyLock::new(|| {
    fancy_regex::Regex::new(r"^\s*(?:case\s+(?<labels>(?:[^:]|::)+?)|default)\s*(?:->|:(?!:))")
        .expect("valid")
});

/// The labels a C++ or Java case group's text opens with, in order.
pub fn labels_of(text: &str) -> Vec<String> {
    let mut labels = Vec::new();
    let mut rest = text;
    while let Ok(Some(label)) = LABEL.captures(rest) {
        match label.name("labels") {
            Some(list) => labels.extend(list.as_str().split(',').map(collapse)),
            None => labels.push("default".to_owned()),
        }
        rest = &rest[label.get(0).expect("whole match").end()..];
    }
    labels
}

/// A case group's text after its labels, comments aside.
pub fn statements_after_labels(text: &str) -> String {
    let mut rest = text;
    while let Ok(Some(label)) = LABEL.captures(rest) {
        rest = &rest[label.get(0).expect("whole match").end()..];
    }
    rest.lines()
        .map(str::trim)
        .filter(|l| !l.is_empty() && !l.starts_with("//"))
        .collect::<Vec<_>>()
        .join("\n")
}

/// The cases `block` holds, parsed in a switch of `language`, or what keeps
/// it from being cases alone.
pub fn parse(
    ast_grep: &AstGrep,
    language: Language,
    block: &str,
) -> Result<std::result::Result<Cases, Conflict>> {
    let (open, close, groups) = match language {
        Language::Java => (
            "class A {\nvoid f() {\nswitch (x) {\n",
            "\n}\n}\n}\n",
            json!({
                "any": [{"kind": "switch_block_statement_group"}, {"kind": "switch_rule"}],
                "inside": {"kind": "switch_block"},
            }),
        ),
        _ => (
            "void f() {\nswitch (x) {\n",
            "\n}\n}\n",
            json!({"kind": "case_statement", "inside": {"kind": "compound_statement", "inside": {"kind": "switch_statement"}}}),
        ),
    };
    let source = format!("{open}{block}{close}");
    // Only the cases are checked; code in them, such as Objective-C in a
    // `.mm` file, need not parse.
    let found = ast_grep.scan(language, &[Rule::new("groups", groups)], &source)?;
    let mut groups: Vec<_> = found.get("groups").cloned().unwrap_or_default();
    groups.sort_by_key(|g| (g.range.start, std::cmp::Reverse(g.range.end)));
    // The cases of a switch nested in a case are not the block's own.
    groups.dedup_by(|inner, outer| outer.range.contains(inner.range));
    // Every line of the block is in a case, a comment aside.
    let mut uncovered = source[open.len()..source.len() - close.len()].to_owned();
    for group in groups.iter().rev() {
        let start = group.range.start.max(open.len()) - open.len();
        let end = group.range.end.min(source.len() - close.len()) - open.len();
        uncovered.replace_range(start..end.max(start), "");
    }
    let stray = uncovered.lines().map(str::trim).any(|l| {
        !l.is_empty() && !l.starts_with("//") && !l.starts_with("/*") && !l.starts_with('*')
    });
    if groups.is_empty() || stray {
        return Ok(Err(Conflict::CodeOutsideCases));
    }
    let texts: Vec<&str> = groups.iter().map(|g| &source[g.range]).collect();
    let style = match texts.iter().any(|t| CaseStyle::of(t) == CaseStyle::Arrow) {
        true => CaseStyle::Arrow,
        false => CaseStyle::Colon,
    };
    let last = texts.last().expect("not empty");
    let falls_through = style == CaseStyle::Colon && statements_after_labels(last).is_empty();
    Ok(Ok(Cases {
        labels: texts.iter().flat_map(|t| labels_of(t)).collect(),
        style,
        falls_through,
    }))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn labels_read_past_qualified_names() {
        assert_eq!(labels_of("case a::B:\n  return 1;"), ["a::B"]);
        assert_eq!(labels_of("case A, B -> x();"), ["A", "B"]);
        assert_eq!(labels_of("case A:\ncase B:\ndefault:\n  break;"), ["A", "B", "default"]);
    }

    #[test]
    fn statements_follow_the_labels() {
        assert_eq!(statements_after_labels("case a::B:\n  // c\n"), "");
        assert_eq!(statements_after_labels("case A:\ncase B:\n  break;"), "break;");
    }

    #[test]
    fn a_nested_switch_does_not_add_cases() {
        let ast_grep = crate::vendored_ast_grep();
        let cxx = "case A: {\n  switch (y) {\n    case 1:\n      break;\n  }\n  break;\n}";
        let cases = parse(&ast_grep, Language::Cxx, cxx).expect("parses").expect("cases");
        assert_eq!(cases.labels, ["A"]);
        let java = "case A -> {\n  switch (y) {\n    case 1 -> f();\n    default -> g();\n  }\n}";
        let cases = parse(&ast_grep, Language::Java, java).expect("parses").expect("cases");
        assert_eq!(cases.labels, ["A"]);
    }
}
