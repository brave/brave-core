// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Cases added to a switch as code: what a block of them holds, read by
//! parsing it in a switch of its own.

use anyhow::Result;
use serde_json::json;

use crate::ast_grep::{AstGrep, Rule};
use crate::code::collapse;

/// The cases a block holds, in order.
pub struct Cases {
    /// Every label, `default` for a default case, whitespace collapsed.
    pub labels: Vec<String>,
    /// Whether they are written `case X ->`.
    pub arrow: bool,
    /// Whether the last case has no statements, so falls into the next.
    pub falls_through: bool,
}

/// The labels a C++ or Java case group's text has.
pub fn labels_of(text: &str) -> Vec<String> {
    let mut labels = Vec::new();
    let mut rest = text.trim_start();
    loop {
        if let Some(after) = rest.strip_prefix("default") {
            labels.push("default".to_owned());
            rest = after.trim_start().trim_start_matches([':', '-', '>']).trim_start();
            continue;
        }
        let Some(after) = rest.strip_prefix("case") else {
            break;
        };
        // Up to the `:` ending the label, past any `::` in it, or `->`.
        let bytes = after.as_bytes();
        let mut end = None;
        let mut i = 0;
        while i < bytes.len() {
            match bytes[i] {
                b':' if bytes.get(i + 1) == Some(&b':') => i += 2,
                b':' => {
                    end = Some((i, i + 1));
                    break;
                }
                b'-' if bytes.get(i + 1) == Some(&b'>') => {
                    end = Some((i, i + 2));
                    break;
                }
                _ => i += 1,
            }
        }
        let Some((label_end, next)) = end else {
            break;
        };
        labels.extend(after[..label_end].split(',').map(collapse).filter(|l| !l.is_empty()));
        rest = after[next..].trim_start();
    }
    labels
}

/// The cases `block` holds, parsed in a switch of `language`, or what keeps
/// it from being cases alone.
pub fn parse(
    ast_grep: &AstGrep,
    language: &str,
    block: &str,
) -> Result<std::result::Result<Cases, String>> {
    let (open, close, groups) = match language {
        "java" => (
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
    groups.sort_by_key(|g| g.range.start);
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
        return Ok(Err("`add_case` holds code outside cases".to_owned()));
    }
    let texts: Vec<&str> = groups.iter().map(|g| &source[g.range.clone()]).collect();
    let arrow = texts.iter().any(|t| {
        let labels = labels_of(t);
        !labels.is_empty() && t.split_once("->").is_some_and(|(head, _)| !head.contains(':'))
    });
    let last = texts.last().expect("not empty");
    let falls_through = !arrow && statements_after_labels(last).is_empty();
    Ok(Ok(Cases {
        labels: texts.iter().flat_map(|t| labels_of(t)).collect(),
        arrow,
        falls_through,
    }))
}

/// A colon case group's text after its labels, comments aside.
pub fn statements_after_labels(text: &str) -> String {
    let mut rest = text.trim_start();
    loop {
        let label = if rest.starts_with("default") {
            rest.find(':').map(|i| i + 1)
        } else if let Some(after) = rest.strip_prefix("case") {
            let bytes = after.as_bytes();
            let mut i = 0;
            let mut end = None;
            while i < bytes.len() {
                match bytes[i] {
                    b':' if bytes.get(i + 1) == Some(&b':') => i += 2,
                    b':' => {
                        end = Some(4 + i + 1);
                        break;
                    }
                    _ => i += 1,
                }
            }
            end
        } else {
            None
        };
        let Some(end) = label else {
            break;
        };
        rest = rest[end..].trim_start();
    }
    rest.lines()
        .map(str::trim)
        .filter(|l| !l.is_empty() && !l.starts_with("//"))
        .collect::<Vec<_>>()
        .join("\n")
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
}
