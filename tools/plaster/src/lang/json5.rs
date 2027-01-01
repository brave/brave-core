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
use crate::conflict::Conflict;
use crate::decl::{Action, Elements, Json5Kind, Kind};
use crate::graph::{ActionId, Graph, NodeId, Resolution};
use crate::language::Language;
use crate::lines::{indent_lines, line_indent};
use crate::resolver::{self, aux_rule_id, rule_id, Backend, List, Resolver};
use crate::span::Span;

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

/// The rules finding the node, and the fields its actions set.
fn json5_rules(graph: &Graph, id: NodeId, kind: Json5Kind) -> Vec<Rule> {
    let node = &graph.nodes[id];
    let mut rules = vec![match kind {
        Json5Kind::Entry => entry_rule(&rule_id(graph, id), &node.name),
        Json5Kind::List => list_rule(&rule_id(graph, id), &node.name),
    }];
    for (index, action) in node.actions.iter().enumerate() {
        if let Action::SetField { name, .. } = action {
            rules.push(field_rule(&field_id(graph, ActionId::new(id, index)), &node.name, name));
        }
    }
    rules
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
fn list_head(source: &str, list: &Span) -> usize {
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
fn list_tail(source: &str, list: &Span) -> usize {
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

/// The id of the rule finding the field `act` sets.
fn field_id(graph: &Graph, act: ActionId) -> String {
    aux_rule_id(graph, act.node, &format!("field_{}", act.index))
}

/// The JSON5 side of resolving a file.
struct Json5<'a> {
    r: Resolver<'a>,
}

impl<'a> Backend<'a> for Json5<'a> {
    fn resolver(&mut self) -> &mut Resolver<'a> {
        &mut self.r
    }

    /// JSON5 has no statements.
    fn statement_of(&self, _: NodeId) -> Option<Span> {
        None
    }

    /// A JSON5 list's elements are its lines, which `plan_elements` edits.
    fn list(&mut self, _: NodeId) -> Option<List> {
        None
    }

    /// Elements a line each, after the comments opening the list or at its
    /// end.
    fn plan_elements(&mut self, act: ActionId, action: &'a Elements) {
        let Some(list) = self.r.span(act.node) else {
            return;
        };
        let source = self.r.source;
        let (at, added) = match action {
            Elements::Prepend(added) => (list_head(source, &list), added),
            Elements::Append(added) => (list_tail(source, &list), added),
            Elements::Remove(_) | Elements::Replace(_) => {
                return resolver::plan_elements(self, act, action);
            }
        };
        let text = format!("\n{}", elements(source, list.start, added));
        self.r.edit(act, Span::empty(at), text);
    }

    fn plan(&mut self, act: ActionId, action: &'a Action) -> Result<()> {
        let id = act.node;
        let Some(bound) = self.r.span(id) else {
            return Ok(());
        };
        let source = self.r.source;
        let text = &source[bound];
        match action {
            Action::SetField { name, value } => {
                let pairs = self.r.matches(&field_id(self.r.graph, act));
                match pairs.iter().find(|m| bound.contains(m.range)) {
                    Some(pair) => self.r.edit(act, pair.captures["VALUE"], value.clone()),
                    None => self.r.conflict(id, Conflict::EntryLacks(name.clone())),
                }
            }
            // The mark goes ahead of the field, so the override shows even
            // where upstream's value already agrees.
            Action::SetRuntimeFeatureState(value) => {
                if let Some(found) = STATUS.captures(text)? {
                    let (indent, field, end) =
                        (&found[1], found.get(2).expect("group"), found.get(3).expect("group"));
                    let replacement = format!(
                        "brave_base_feature_overridden: true,\n{indent}{}{value}",
                        field.as_str()
                    );
                    let range = Span::new(bound.start + field.start(), bound.start + end.start());
                    self.r.edit(act, range, replacement);
                } else if let Some(found) = NAME.captures(text)? {
                    let indent = &found[1];
                    let at = bound.start + found.get(0).expect("match").end();
                    let insertion = format!(
                        "\n{indent}brave_base_feature_overridden: true,\n{indent}base_feature_status: \"{value}\","
                    );
                    self.r.edit(act, Span::empty(at), insertion);
                } else {
                    self.r.conflict(id, Conflict::NoFieldForState);
                }
            }
            _ => unreachable!("declare only builds valid JSON5 actions"),
        }
        Ok(())
    }
}

/// Records, on a resolution of `file`, what each JSON5 node matched in
/// `source` and the edits its actions make.
pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let scopes: Vec<(NodeId, Json5Kind)> = resolver::nodes(graph, file)
        .into_iter()
        .filter_map(|id| match graph.nodes[id].kind {
            Kind::Json5(kind) => Some((id, kind)),
            _ => None,
        })
        .collect();
    let rules: Vec<Rule> =
        scopes.iter().flat_map(|&(id, kind)| json5_rules(graph, id, kind)).collect();
    let found = ast_grep.scan(LANGUAGE, &rules, source)?;
    let nodes: Vec<NodeId> = scopes.iter().map(|&(id, _)| id).collect();
    resolver::run(&mut Json5 { r: Resolver::new(graph, source, &found) }, &nodes)
}
