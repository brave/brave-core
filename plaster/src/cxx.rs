// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The C++ vocabulary: the ast-grep rules each kind of scope matches with,
//! and how its actions become edits once matched. It records what it finds
//! on the graph's resolution; `Graph::check` decides whether that is valid.

use anyhow::Result;
use serde_json::{Value, json};

use crate::ast_grep::{Match, Matches, Rule};
use crate::decl::{Action, Kind};
use crate::edit::{indent_lines, line_indent};
use crate::graph::{Edit, Graph, NodeId, Resolution};

/// Leading `[[attributes]]`, which `virtual` goes after.
static ATTRIBUTES: std::sync::LazyLock<regex::Regex> = std::sync::LazyLock::new(|| {
    regex::Regex::new(r"^(?:\[\[.*?\]\]\s*)*").expect("the pattern is valid")
});

/// Escapes `text` for an ast-grep (Rust `regex`) pattern.
fn escape_regex(text: &str) -> String {
    let mut escaped = String::with_capacity(text.len());
    for c in text.chars() {
        if "\\.+*?()|[]{}^$#&-~".contains(c) {
            escaped.push('\\');
        }
        escaped.push(c);
    }
    escaped
}

fn exact(text: &str) -> String {
    format!("^{}$", escape_regex(text))
}

/// Converts a rule written with `json!` to YAML, keeping key order.
fn to_yaml(value: Value) -> serde_yaml::Value {
    match value {
        Value::Null => serde_yaml::Value::Null,
        Value::Bool(b) => b.into(),
        Value::Number(n) => match n.as_i64() {
            Some(i) => i.into(),
            None => n.as_f64().expect("rules hold plain numbers").into(),
        },
        Value::String(s) => s.into(),
        Value::Array(items) => items.into_iter().map(to_yaml).collect(),
        Value::Object(map) => serde_yaml::Value::Mapping(
            map.into_iter().map(|(k, v)| (k.into(), to_yaml(v))).collect(),
        ),
    }
}

/// The id of a node's rule, from its path: `type_Foo__method_Bar`.
fn rule_id(graph: &Graph, id: NodeId) -> String {
    let segments: Vec<String> = graph.nodes[id]
        .key
        .path
        .iter()
        .map(|(kind, name)| {
            let kind = kind.as_str().split_once('.').map_or("", |(_, k)| k);
            format!("{kind}_{name}")
        })
        .collect();
    segments.join("__")
}

fn tokens_id(graph: &Graph, type_id: NodeId) -> String {
    format!("{}__name_tokens", rule_id(graph, type_id))
}

/// Every code token spelling `name`: types, namespaces, identifiers, and
/// member initialisers naming a base.
fn name_tokens(name: &str) -> Value {
    json!({
        "regex": exact(name),
        "any": [
            {"kind": "type_identifier"},
            {"kind": "namespace_identifier"},
            {"kind": "identifier"},
            {"all": [
                {"kind": "field_identifier"},
                {"nthChild": 1},
                {"inside": {"kind": "field_initializer"}},
            ]},
        ],
    })
}

/// The rules resolving `file`'s nodes needs, all run in one scan.
pub fn rules(graph: &Graph, file: &str) -> Vec<Rule> {
    let mut rules = Vec::new();
    for id in graph.file_nodes(file) {
        let node = &graph.nodes[id];
        if node.kind == Kind::Regex {
            continue;
        }
        let parent = node.parent.map(|p| rule_id(graph, p));
        let rule = match node.kind {
            // A definition, not a declaration.
            kind @ (Kind::Type | Kind::Struct | Kind::Union) => json!({
                "any": match kind {
                    Kind::Struct => vec![json!({"kind": "struct_specifier"})],
                    Kind::Union => vec![json!({"kind": "union_specifier"})],
                    _ => vec![
                        json!({"kind": "class_specifier"}),
                        json!({"kind": "struct_specifier"}),
                        json!({"kind": "union_specifier"}),
                    ],
                },
                "all": [
                    {"has": {"field": "name", "regex": exact(&node.name)}},
                    {"has": {"field": "body", "kind": "field_declaration_list"}},
                ],
            }),
            Kind::Method => {
                let all = vec![
                    json!({"any": [
                        {"kind": "field_declaration"},
                        {"kind": "declaration"},
                        {"all": [
                            {"kind": "function_definition"},
                            {"not": {"inside": {"kind": "template_declaration", "stopBy": "end"}}},
                        ]},
                    ]}),
                    json!({"has": {
                        "kind": "function_declarator",
                        "stopBy": "end",
                        "has": {"field": "declarator", "regex": exact(&node.name)},
                    }}),
                ];
                json!({"all": all, "inside": {"matches": parent, "stopBy": "end"}})
            }
            // Directly in the type: its body's parent is the type.
            Kind::Section => json!({
                "kind": "access_specifier",
                "regex": exact(&node.name),
                "inside": {
                    "kind": "field_declaration_list",
                    "inside": {"matches": parent},
                },
            }),
            Kind::Name => name_tokens(&node.name),
            // The definition, named by its declarator as written there.
            Kind::Function => json!({
                "kind": "function_definition",
                "has": {
                    "kind": "function_declarator",
                    "stopBy": "end",
                    "has": {"field": "declarator", "regex": exact(&node.name)},
                },
                "all": [{"has": {"field": "body", "pattern": "$BODY"}}],
            }),
            Kind::Regex => unreachable!("skipped above"),
        };
        rules.push(Rule {
            id: rule_id(graph, id),
            rule: to_yaml(rule),
        });
        if node.kind.is_type()
            && node.actions.iter().any(|a| matches!(a, Action::Rename(_)))
        {
            // File-wide, so out-of-line definitions and uses outside the
            // class follow.
            rules.push(Rule {
                id: tokens_id(graph, id),
                rule: to_yaml(name_tokens(&node.name)),
            });
        }
    }
    rules
}

struct Resolver<'a> {
    graph: &'a Graph,
    source: &'a str,
    matches: &'a Matches,
    resolution: Resolution,
}

impl Resolver<'_> {
    fn matches_of(&self, rule: &str) -> &[Match] {
        self.matches.get(rule).map(Vec::as_slice).unwrap_or(&[])
    }

    /// The node's single binding, with its captures, if it has exactly one.
    fn single(&self, id: NodeId) -> Option<&Match> {
        let [range] = self.resolution.bindings.get(&id)?.as_slice() else {
            return None;
        };
        self.matches_of(&rule_id(self.graph, id))
            .iter()
            .find(|m| m.range == *range)
    }

    fn bind(&mut self, id: NodeId) {
        let node = &self.graph.nodes[id];
        let whole_file = 0..self.source.len();
        let parents = match node.parent {
            Some(p) => self.resolution.bindings.get(&p).map_or(&[][..], Vec::as_slice),
            None => std::slice::from_ref(&whole_file),
        };
        let mut found: Vec<_> = self
            .matches_of(&rule_id(self.graph, id))
            .iter()
            .map(|m| m.range.clone())
            .filter(|r| parents.iter().any(|p| p.start <= r.start && r.end <= p.end))
            .collect();
        // A class may reopen a section; the first one is the section.
        if node.kind == Kind::Section {
            found.truncate(1);
        }
        self.resolution.bindings.insert(id, found);
    }

    fn edit(&mut self, range: std::ops::Range<usize>, text: String, within: Option<NodeId>, origin: &str) {
        self.resolution.edits.push(crate::graph::Edit {
            range,
            text,
            within,
            creates: None,
            origin: origin.to_owned(),
        });
    }

    /// The offset just past the `:` ending an access specifier.
    fn after_colon(&self, specifier: &Match) -> Option<usize> {
        self.source[specifier.range.end..]
            .starts_with(':')
            .then_some(specifier.range.end + 1)
    }

    fn plan(&mut self, id: NodeId) {
        let graph = self.graph;
        let node = &graph.nodes[id];
        for action in &node.actions {
            match (node.kind, action) {
                (kind, Action::Rename(rename)) if kind.is_type() => {
                    let tokens: Vec<_> = self
                        .matches_of(&tokens_id(graph, id))
                        .iter()
                        .map(|m| m.range.clone())
                        .collect();
                    for range in tokens {
                        self.edit(range, rename.clone(), None, &node.origin);
                    }
                }
                (kind, Action::Friend(friend)) if kind.is_type() => {
                    let Some(private) = graph.child(id, Kind::Section, "private") else {
                        continue;
                    };
                    let Some(at) = self.single(private).and_then(|m| self.after_colon(m)) else {
                        continue;
                    };
                    let member = format!("{} ", line_indent(self.source, at));
                    let text = format!("\n{}", indent_lines(&format!("friend {friend};"), &member));
                    self.edit(at..at, text, Some(id), &node.origin);
                }
                (Kind::Method, Action::MakeVirtual) => {
                    // At the start of the declaration, after any attributes.
                    let Some(start) = self.single(id).map(|m| m.range.start) else {
                        continue;
                    };
                    let at = start
                        + ATTRIBUTES
                            .find(&self.source[start..])
                            .map_or(0, |m| m.end());
                    self.edit(at..at, "virtual ".to_owned(), Some(id), &node.origin);
                }
                (Kind::Name, Action::Rename(rename)) => {
                    let tokens = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
                    for range in tokens {
                        self.edit(range, rename.clone(), None, &node.origin);
                    }
                }
                (Kind::Section, Action::AddMember(code)) => self.add_member(id, code),
                (Kind::Function, Action::Prepend(code)) => {
                    let Some(found) = self.single(id) else {
                        continue;
                    };
                    let Some(body) = found.captures.get("BODY") else {
                        continue;
                    };
                    // After the body's `{`, aligned with its first statement,
                    // or one level in from the definition if it has none.
                    let at = body.start + 1;
                    let inner = &self.source[at..body.end.saturating_sub(1)];
                    // Preprocessor lines sit at column 0, so they do not count.
                    let statement = inner
                        .lines()
                        .skip(1)
                        .find(|l| !l.trim().is_empty() && !l.trim_start().starts_with('#'));
                    let indent = match statement {
                        Some(line) => line[..line.len() - line.trim_start().len()].to_owned(),
                        None => format!("{}  ", line_indent(self.source, found.range.start)),
                    };
                    let text = format!("\n{}", indent_lines(code, &indent));
                    self.edit(at..at, text, Some(id), &node.origin);
                }
                // Resolved by `text`, once the scopes are bound.
                (Kind::Regex, Action::Regex { .. }) => {}
                _ => unreachable!("declare only builds valid actions"),
            }
        }
    }

    fn add_member(&mut self, section: NodeId, code: &str) {
        let graph = self.graph;
        let node = &graph.nodes[section];
        let type_id = node.parent.expect("sections have a type");
        if let Some(at) = self.single(section).and_then(|m| self.after_colon(m)) {
            // At the head of the existing section.
            let member = format!("{} ", line_indent(self.source, at));
            let text = format!("\n{}", indent_lines(code, &member));
            self.edit(at..at, text, Some(type_id), &node.origin);
            return;
        }
        // Or a new section, opened before the private one.
        let Some(private) = graph.child(type_id, Kind::Section, "private") else {
            return;
        };
        let Some(at) = self.single(private).map(|m| m.range.start) else {
            return;
        };
        let indent = line_indent(self.source, at);
        let text = format!(
            "{}:\n{}\n\n{indent}",
            node.name,
            indent_lines(code, &format!("{indent} "))
        );
        self.resolution.edits.push(Edit {
            range: at..at,
            text,
            within: Some(type_id),
            creates: Some(section),
            origin: node.origin.clone(),
        });
    }
}

/// Records, on a resolution of `file`, what each node matched in `source`
/// and the edits its actions make.
pub fn resolve(graph: &Graph, file: &str, source: &str, matches: &Matches) -> Result<Resolution> {
    let mut resolver = Resolver {
        graph,
        source,
        matches,
        resolution: Resolution::default(),
    };
    let nodes: Vec<NodeId> = graph
        .file_nodes(file)
        .into_iter()
        .filter(|&id| graph.nodes[id].kind != Kind::Regex)
        .collect();
    for &id in &nodes {
        resolver.bind(id);
    }
    for &id in &nodes {
        resolver.plan(id);
    }
    Ok(resolver.resolution)
}
