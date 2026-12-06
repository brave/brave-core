// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! JSON5 vocabulary, parsed with the JavaScript grammar: bindings and edits,
//! recorded on the graph.

use std::sync::LazyLock;

use anyhow::Result;
use fancy_regex::Regex;
use serde_json::json;

use crate::ast_grep::{AstGrep, Rule};
use crate::decl::{Action, Kind};
use crate::edit::{indent_lines, line_indent};
use crate::graph::{Edit, Graph, NodeId, Resolution};
use crate::language::Language;

const LANGUAGE: Language = Language::Json5;

/// The field upstream may already set, with its indentation.
static STATUS: LazyLock<Regex> = LazyLock::new(|| {
    Regex::new(r#"([ \t]*)((?<![A-Za-z0-9_])base_feature_status:\s*")[^"]*(",)"#).expect("valid")
});

/// The entry's `name`, after which a missing field goes.
static NAME: LazyLock<Regex> =
    LazyLock::new(|| Regex::new(r#"([ \t]*)((?<![A-Za-z0-9_])name:\s*"[^"]*",)"#).expect("valid"));

/// The object whose `name` field is `name`. Matched through `has` rather
/// than a pattern, which comments ahead of fields confuse.
fn entry_rule(id: &str, name: &str) -> Rule {
    Rule::new(id, entry_json(name))
}

fn entry_json(name: &str) -> serde_json::Value {
    json!({
        "kind": "object",
        "has": {
            "kind": "pair",
            "all": [
                {"has": {"field": "key", "regex": "^name$"}},
                {"has": {"field": "value", "regex": format!("^\"{}\"$", regex::escape(name))}},
            ],
        },
    })
}

/// The array the top-level object holds under `key`.
fn list_rule(id: &str, key: &str) -> Rule {
    Rule::new(
        id,
        json!({
            "kind": "array",
            "inside": {
                "kind": "pair",
                "has": {"field": "key", "regex": format!("^{}$", regex::escape(key))},
                "inside": {"kind": "object", "inside": {"kind": "expression_statement"}},
            },
        }),
    )
}

fn rule_for(graph: &Graph, id: NodeId) -> Rule {
    let node = &graph.nodes[id];
    let rule_id = format!("node_{id}");
    match node.kind {
        Kind::Json5Entry => entry_rule(&rule_id, &node.name),
        Kind::Json5List => list_rule(&rule_id, &node.name),
        _ => unreachable!("only JSON5 scopes are resolved here"),
    }
}

/// Elements as written, each with its comma and indented one level in from
/// the list's key.
fn elements(source: &str, list_start: usize, elements: &[String]) -> String {
    let indent = format!("{}  ", line_indent(source, list_start));
    let lines: Vec<String> = elements
        .iter()
        .map(|e| indent_lines(&format!("{},", e.trim_end_matches(',')), &indent))
        .collect();
    lines.join("\n")
}

/// After the list's `[` and the comment lines directly following it.
fn list_head(source: &str, list: &std::ops::Range<usize>) -> usize {
    let mut at = list.start + 1;
    while let Some(line_end) = source[at + 1..list.end].find('\n').map(|i| at + 1 + i)
        && source[at..].starts_with('\n')
        && source[at + 1..line_end].trim_start().starts_with("//")
    {
        at = line_end;
    }
    at
}

/// At the end of the line before the list's `]`.
fn list_tail(source: &str, list: &std::ops::Range<usize>) -> usize {
    source[list.start..list.end - 1].rfind('\n').map_or(list.end - 1, |i| list.start + i)
}

/// The rule finding the pair setting `field` directly in the entry.
fn field_rule(id: &str, entry: &str, field: &str) -> Rule {
    Rule::new(
        id,
        json!({
            "kind": "pair",
            "has": {"field": "key", "regex": format!("^{}$", regex::escape(field))},
            "all": [{"has": {"field": "value", "pattern": "$VALUE"}}],
            "inside": entry_json(entry),
        }),
    )
}

fn field_id(id: NodeId, index: usize) -> String {
    format!("node_{id}_set_{index}")
}

/// Records, on a resolution of `file`, what each JSON5 node matched in `source`
/// and the edits its actions make.
pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let mut resolution = Resolution::default();
    let nodes: Vec<_> = graph
        .file_nodes(file)
        .into_iter()
        .filter(|&id| matches!(graph.nodes[id].kind, Kind::Json5Entry | Kind::Json5List))
        .collect();
    let mut rules: Vec<Rule> = nodes.iter().map(|&id| rule_for(graph, id)).collect();
    for &id in &nodes {
        for (index, action) in graph.nodes[id].actions.iter().enumerate() {
            if let Action::SetField { name, .. } = action {
                rules.push(field_rule(&field_id(id, index), &graph.nodes[id].name, name));
            }
        }
    }
    let found = ast_grep.scan(LANGUAGE, &rules, source)?;
    for id in nodes {
        let node = &graph.nodes[id];
        let ranges: Vec<_> = found[&format!("node_{id}")].iter().map(|m| m.range.clone()).collect();
        resolution.bindings.insert(id, ranges.clone());
        let [bound] = ranges.as_slice() else {
            continue;
        };
        for (index, action) in node.actions.iter().enumerate() {
            let edit = |range: std::ops::Range<usize>, text: String| Edit {
                range,
                text,
                within: Some(id),
                creates: None,
                made_by: vec![(id, index)],
                origin: node.origin.clone(),
            };
            let text = &source[bound.clone()];
            match action {
                Action::PrependElements(added) => {
                    let at = list_head(source, bound);
                    resolution
                        .edits
                        .push(edit(at..at, format!("\n{}", elements(source, bound.start, added))));
                }
                Action::AppendElements(added) => {
                    let at = list_tail(source, bound);
                    resolution
                        .edits
                        .push(edit(at..at, format!("\n{}", elements(source, bound.start, added))));
                }
                Action::SetField { name, value } => {
                    let pairs = &found[&field_id(id, index)];
                    let Some(pair) = pairs
                        .iter()
                        .find(|m| bound.start <= m.range.start && m.range.end <= bound.end)
                    else {
                        resolution.conflicts.push((id, format!("the entry has no `{name}`")));
                        continue;
                    };
                    resolution.edits.push(edit(pair.captures["VALUE"].clone(), value.clone()));
                }
                // The mark goes ahead of the field, so the override shows
                // even where upstream's value already agrees.
                Action::SetRuntimeFeatureState(value) => {
                    if let Some(found) = STATUS.captures(text)? {
                        let (indent, field, end) =
                            (&found[1], found.get(2).expect("group"), found.get(3).expect("group"));
                        let replacement = format!(
                            "brave_base_feature_overridden: true,\n{indent}{}{value}",
                            field.as_str()
                        );
                        resolution.edits.push(edit(
                            bound.start + field.start()..bound.start + end.start(),
                            replacement,
                        ));
                    } else if let Some(found) = NAME.captures(text)? {
                        let indent = &found[1];
                        let at = bound.start + found.get(0).expect("match").end();
                        let insertion = format!(
                            "\n{indent}brave_base_feature_overridden: true,\n{indent}base_feature_status: \"{value}\","
                        );
                        resolution.edits.push(edit(at..at, insertion));
                    } else {
                        resolution
                            .conflicts
                            .push((id, "the entry has no field to place the state by".to_owned()));
                    }
                }
                action if action.is_shared() => {}
                _ => unreachable!("JSON5 scopes take list, field and runtime feature actions"),
            }
        }
    }
    Ok(resolution)
}
