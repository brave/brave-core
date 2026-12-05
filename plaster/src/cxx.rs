// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The C++ vocabulary: the ast-grep rules each kind of scope matches with,
//! and how its actions become edits once matched. It records what it finds
//! on the graph's resolution; `Graph::check` decides whether that is valid.

use anyhow::Result;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Match, Matches, Rule};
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

fn access_id(graph: &Graph, type_id: NodeId) -> String {
    format!("{}__access_specifiers", rule_id(graph, type_id))
}

fn last_entry_id(graph: &Graph, enum_id: NodeId) -> String {
    format!("{}__last_entry", rule_id(graph, enum_id))
}

fn final_id(graph: &Graph, type_id: NodeId) -> String {
    format!("{}__final", rule_id(graph, type_id))
}

fn tokens_id(graph: &Graph, type_id: NodeId) -> String {
    format!("{}__name_tokens", rule_id(graph, type_id))
}

/// Binds a child matching `with` if there is one, and matches either way.
fn optional_capture(with: Value, without: Value) -> Value {
    json!({"any": [{"has": with}, {"not": {"has": without}}]})
}

/// Collapses runs of whitespace to single spaces, and trims.
fn collapse(text: &str) -> String {
    text.split_whitespace().collect::<Vec<_>>().join(" ")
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
        // Matched by regex, in `resolve`.
        if matches!(node.kind, Kind::Regex | Kind::Feature) {
            continue;
        }
        // Matched, with their own rules, as each header is placed.
        if node.kind == Kind::Includes {
            continue;
        }
        if node.kind == Kind::Enum {
            let id_rule = rule_id(graph, id);
            rules.push(Rule::new(
                &id_rule,
                json!({
                    "kind": "enum_specifier",
                    "has": {"field": "name", "regex": exact(&node.name)},
                    "all": [{"has": {"field": "body", "kind": "enumerator_list"}}],
                }),
            ));
            // Its last entry, which comments after it do not displace.
            rules.push(Rule::new(
                &last_entry_id(graph, id),
                json!({
                    "kind": "enumerator",
                    "nthChild": {"position": 1, "reverse": true, "ofRule": {"kind": "enumerator"}},
                    "inside": {"kind": "enumerator_list", "inside": {"matches": id_rule}},
                }),
            ));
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
                    {"has": {"field": "body", "kind": "field_declaration_list", "pattern": "$BODY"}},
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
            // The definition, named by its declarator as written there. The
            // optional captures give the function's return type.
            Kind::Function => json!({
                "kind": "function_definition",
                "all": [
                    {"has": {"field": "body", "pattern": "$BODY"}},
                    {"has": {
                        "kind": "function_declarator",
                        "stopBy": "end",
                        "all": [
                            {"has": {"field": "declarator", "pattern": "$FUNCTION", "regex": exact(&node.name)}},
                            optional_capture(json!({"kind": "trailing_return_type", "has": {"kind": "type_descriptor", "pattern": "$TRAILING_RETURN_TYPE"}}),
                                json!({"kind": "trailing_return_type"})),
                        ],
                    }},
                    optional_capture(json!({"field": "type", "pattern": "$RETURN_TYPE"}),
                        json!({"field": "type", "pattern": "$_"})),
                    optional_capture(json!({"kind": "type_qualifier", "pattern": "$LEADING_QUALIFIER"}),
                        json!({"kind": "type_qualifier"})),
                ],
            }),
            Kind::Regex | Kind::Feature | Kind::Includes | Kind::Enum => {
                unreachable!("skipped above")
            }
            Kind::GnTarget
            | Kind::GnTemplate
            | Kind::GnCondition
            | Kind::GnImports
            | Kind::GnVariable
            | Kind::PyOverride
            | Kind::TsImports
            | Kind::TsCall
            | Kind::Json5Entry
            | Kind::Json5List
            | Kind::JavaImports
            | Kind::JavaType
            | Kind::JavaMethod
            | Kind::JavaConstructor
            | Kind::JavaField
            | Kind::JavaEnum
            | Kind::JavaIntDef
            | Kind::JavaAnonymous
            | Kind::JavaConstruction
            | Kind::JavaCall
            | Kind::JavaStatement
            | Kind::JavaCondition
            | Kind::JavaInitialiser
            | Kind::JavaSwitch
            | Kind::JavaCase
            | Kind::JavaStaticBlock => {
                unreachable!("`Graph::build` keeps other languages' scopes out of C++ files")
            }
        };
        rules.push(Rule::new(&rule_id(graph, id), rule));
        if node.kind.is_type()
            && node.children.iter().any(|&c| {
                graph.nodes[c].kind == Kind::Section
                    && graph.nodes[c].actions.iter().any(|a| matches!(a, Action::Append(_)))
            })
        {
            // Every access specifier directly in the type, so a section's
            // end is where the next one starts.
            let id_rule = rule_id(graph, id);
            rules.push(Rule::new(
                &access_id(graph, id),
                json!({
                    "kind": "access_specifier",
                    "inside": {
                        "kind": "field_declaration_list",
                        "inside": {"matches": id_rule},
                    },
                }),
            ));
        }
        if node.kind.is_type() && node.actions.contains(&Action::DropFinal) {
            // The class head's `final`, not a method's.
            let type_rule = rule_id(graph, id);
            rules.push(Rule::new(
                &final_id(graph, id),
                json!({
                    "kind": "virtual_specifier",
                    "regex": "^final$",
                    "inside": {"matches": type_rule},
                }),
            ));
        }
        if node.kind.is_type() && node.actions.iter().any(|a| matches!(a, Action::Rename(_))) {
            // File-wide, so out-of-line definitions and uses outside the
            // class follow.
            rules.push(Rule::new(&tokens_id(graph, id), name_tokens(&node.name)));
        }
    }
    rules
}

struct Resolver<'a> {
    ast_grep: &'a AstGrep,
    language: &'a str,
    graph: &'a Graph,
    source: &'a str,
    matches: &'a Matches,
    resolution: Resolution,
    /// The node and action being planned, which own the edits made.
    current: (NodeId, usize),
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
        self.matches_of(&rule_id(self.graph, id)).iter().find(|m| m.range == *range)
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

    fn edit(
        &mut self,
        range: std::ops::Range<usize>,
        text: String,
        within: Option<NodeId>,
        origin: &str,
    ) {
        let made_by = vec![self.current];
        self.resolution.edits.push(crate::graph::Edit {
            range,
            text,
            within,
            creates: None,
            made_by,
            origin: origin.to_owned(),
        });
    }

    /// The offset just past the `:` ending an access specifier.
    fn after_colon(&self, specifier: &Match) -> Option<usize> {
        self.source[specifier.range.end..].starts_with(':').then_some(specifier.range.end + 1)
    }

    fn plan(&mut self, id: NodeId) {
        let graph = self.graph;
        let node = &graph.nodes[id];
        for (index, action) in node.actions.iter().enumerate() {
            self.current = (id, index);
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
                (Kind::Method, Action::MakeVirtual { .. }) => {
                    // At the start of each overload's declaration, after any
                    // attributes; the graph checks their number.
                    let ranges = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
                    for range in ranges {
                        let at = range.start
                            + ATTRIBUTES.find(&self.source[range.start..]).map_or(0, |m| m.end());
                        self.edit(at..at, "virtual ".to_owned(), Some(id), &node.origin);
                    }
                }
                (Kind::Name, Action::Rename(rename)) => {
                    let tokens = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
                    for range in tokens {
                        self.edit(range, rename.clone(), None, &node.origin);
                    }
                }
                (Kind::Feature, Action::SetDefault { value, .. }) => {
                    // In every definition, one per `#if` branch.
                    let ranges = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
                    for range in ranges {
                        let captures = feature_pattern(&node.name)
                            .captures(&self.source[range.clone()])
                            .expect("the binding is a match");
                        let group = |i| captures.get(i).map_or("", |m| m.as_str());
                        // The arguments before the default, and their layout,
                        // are kept; only the default and the macro change.
                        let text = format!(
                            "{}BASE_OVERRIDDEN_FEATURE({}{}{}{value}{}",
                            group(1),
                            group(2),
                            group(3),
                            group(4),
                            group(5)
                        );
                        self.edit(range, text, Some(id), &node.origin);
                    }
                }
                (kind, Action::DropFinal) if kind.is_type() => {
                    let Some(type_range) = self.single(id).map(|m| m.range.clone()) else {
                        continue;
                    };
                    let found = self
                        .matches_of(&final_id(graph, id))
                        .iter()
                        .map(|m| m.range.clone())
                        .find(|r| type_range.start <= r.start && r.end <= type_range.end);
                    let Some(specifier) = found else {
                        self.resolution.conflicts.push((id, "the class is not final".to_owned()));
                        continue;
                    };
                    // The space before `final` goes with it.
                    let start = if self.source[..specifier.start].ends_with(' ') {
                        specifier.start - 1
                    } else {
                        specifier.start
                    };
                    self.edit(start..specifier.end, String::new(), Some(id), &node.origin);
                }
                (Kind::Includes, Action::AddIncludes(headers)) => {
                    match crate::include::add(
                        self.ast_grep,
                        self.language,
                        self.source,
                        headers,
                        self.current,
                    ) {
                        Ok(added) => {
                            for header in &added.already {
                                self.resolution
                                    .conflicts
                                    .push((id, format!("{header} is already included")));
                            }
                            for header in &added.nowhere {
                                self.resolution.conflicts.push((
                                    id,
                                    format!("there is nowhere to include {header}: the file opens with code"),
                                ));
                            }
                            for insertion in added.insertions.into_insertions() {
                                let at = insertion.at;
                                self.edit(at..at, insertion.text, None, &node.origin);
                            }
                        }
                        Err(error) => self.resolution.conflicts.push((id, format!("{error:#}"))),
                    }
                }
                (Kind::Function, Action::Then { code, result_var, return_type }) => {
                    let Some(found) = self.single(id).cloned() else {
                        continue;
                    };
                    let (Some(body), Some(function)) =
                        (found.captures.get("BODY"), found.captures.get("FUNCTION"))
                    else {
                        continue;
                    };
                    // What the lambda returns: the trailing return type, or
                    // the type (and a leading qualifier) up to the name.
                    let span = |name: &str| {
                        found
                            .captures
                            .get(name)
                            .map(|r| collapse(&self.source[r.start..function.start]))
                    };
                    let return_type = return_type
                        .clone()
                        .or_else(|| {
                            found
                                .captures
                                .get("TRAILING_RETURN_TYPE")
                                .map(|r| collapse(&self.source[r.clone()]))
                        })
                        .or_else(|| span("LEADING_QUALIFIER"))
                        .or_else(|| span("RETURN_TYPE"))
                        .unwrap_or_else(|| "void".to_owned());
                    let declaration = result_var
                        .as_ref()
                        .map(|var| format!("{return_type} {var} = "))
                        .unwrap_or_default();
                    let indent = format!("{}  ", line_indent(self.source, found.range.start));
                    // The upstream body is wrapped as it is, not reindented:
                    // the lambda opens after its `{`, and closes, followed by
                    // the code, on the line of its `}`.
                    let head = body.start + 1;
                    self.edit(
                        head..head,
                        format!("\n{indent}{declaration}[&]() -> {return_type} {{"),
                        Some(id),
                        &node.origin,
                    );
                    let tail = self.line_start(body.end - 1);
                    let text = format!("{indent}}}();\n{}\n", indent_lines(code, &indent));
                    self.edit(tail..tail, text, Some(id), &node.origin);
                }
                (Kind::Function, Action::Before(code)) => {
                    let Some(found) = self.single(id).cloned() else {
                        continue;
                    };
                    let Some(body) = found.captures.get("BODY") else {
                        continue;
                    };
                    // One level in from the definition, outside the lambda.
                    let indent = format!("{}  ", line_indent(self.source, found.range.start));
                    let at = body.start + 1;
                    self.edit(
                        at..at,
                        format!("\n{}", indent_lines(code, &indent)),
                        Some(id),
                        &node.origin,
                    );
                }
                (Kind::Includes, Action::AfterIncludes(code)) => {
                    match crate::include::after(self.ast_grep, self.language, self.source, code) {
                        Ok(Some((at, text))) => self.edit(at..at, text, None, &node.origin),
                        Ok(None) => self.resolution.conflicts.push((
                            id,
                            "the file opens with no directive to insert after".to_owned(),
                        )),
                        Err(error) => self.resolution.conflicts.push((id, format!("{error:#}"))),
                    }
                }
                (Kind::Enum, Action::AddEntries { entries, last }) => {
                    self.add_entries(id, entries, last.as_deref())
                }
                (Kind::Section, Action::Prepend(code)) => self.prepend_member(id, code),
                (Kind::Section, Action::Append(blocks)) => self.append_member(id, blocks),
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
                    // Preprocessor lines, and comments ahead of them, may sit
                    // at column 0, so they do not count.
                    let statement = inner.lines().skip(1).find(|l| {
                        let line = l.trim_start();
                        !line.is_empty() && !line.starts_with('#') && !line.starts_with("//")
                    });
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

    fn add_entries(&mut self, id: NodeId, entries: &[String], last: Option<&str>) {
        let graph = self.graph;
        let node = &graph.nodes[id];
        let Some(enum_range) = self.single(id).map(|m| m.range.clone()) else {
            return;
        };
        let Some(entry) = self
            .matches_of(&last_entry_id(graph, id))
            .iter()
            .map(|m| m.range.clone())
            .find(|r| enum_range.start <= r.start && r.end <= enum_range.end)
        else {
            self.resolution.conflicts.push((id, "the enum has no entries".to_owned()));
            return;
        };
        let text = &self.source[entry.clone()];
        let name: String = text.chars().take_while(|c| c.is_alphanumeric() || *c == '_').collect();
        let indent = line_indent(self.source, entry.start).to_owned();
        let block = entries.join(&format!(",\n{indent}")) + ",";
        match last {
            Some(sentinel) => {
                if name != sentinel {
                    self.resolution
                        .conflicts
                        .push((id, format!("the enum ends in `{name}`, not in `{sentinel}`")));
                    return;
                }
                // The sentinel stays last; one carrying a value follows the
                // last new entry.
                let value = if text.contains('=') {
                    let new_last: String = entries[entries.len() - 1]
                        .chars()
                        .take_while(|c| c.is_alphanumeric() || *c == '_')
                        .collect();
                    format!(" = {new_last}")
                } else {
                    String::new()
                };
                let replacement = format!("{block}\n{indent}{name}{value}");
                self.edit(entry, replacement, Some(id), &node.origin);
            }
            None => {
                // After the last entry and its comma, if it has one.
                let rest = &self.source[entry.end..];
                let comma = rest.len() - rest.trim_start_matches([' ', '\t']).len();
                let (at, lead) = if rest[comma..].starts_with(',') {
                    (entry.end + comma + 1, "")
                } else {
                    (entry.end, ",")
                };
                self.edit(at..at, format!("{lead}\n{indent}{block}"), Some(id), &node.origin);
            }
        }
    }

    fn prepend_member(&mut self, section: NodeId, code: &str) {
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
        self.create_section(section, code);
    }

    /// The offset where the line holding `offset` starts.
    fn line_start(&self, offset: usize) -> usize {
        self.source[..offset].rfind('\n').map_or(0, |i| i + 1)
    }

    fn append_member(&mut self, section: NodeId, blocks: &[String]) {
        let graph = self.graph;
        let node = &graph.nodes[section];
        let type_id = node.parent.expect("sections have a type");
        let Some(binding) = self.single(section).map(|m| m.range.clone()) else {
            self.create_section(section, &blocks.join("\n"));
            return;
        };
        let Some(type_match) = self.single(type_id).cloned() else {
            return;
        };
        // Before the next section, a blank line apart, one column in from
        // its specifier.
        let next = self
            .matches_of(&access_id(graph, type_id))
            .iter()
            .map(|m| m.range.start)
            .filter(|&start| {
                type_match.range.start <= start
                    && start < type_match.range.end
                    && start > binding.end
            })
            .min();
        if let Some(next) = next {
            let at = self.line_start(next);
            let member = format!("{} ", line_indent(self.source, next));
            let text: String =
                blocks.iter().map(|code| format!("{}\n\n", indent_lines(code, &member))).collect();
            self.edit(at..at, text, Some(type_id), &node.origin);
            return;
        }
        // Or, as the last section, before the type's closing brace.
        let Some(body) = type_match.captures.get("BODY") else {
            return;
        };
        let close = body.end - 1;
        let at = self.line_start(close);
        let member = format!("{}  ", line_indent(self.source, close));
        let text: String =
            blocks.iter().map(|code| format!("{}\n", indent_lines(code, &member))).collect();
        self.edit(at..at, text, Some(type_id), &node.origin);
    }

    /// Opens a new section with `code`, before the type's private one.
    fn create_section(&mut self, section: NodeId, code: &str) {
        let graph = self.graph;
        let node = &graph.nodes[section];
        if !node.creatable {
            return;
        }
        let type_id = node.parent.expect("sections have a type");
        let Some(private) = graph.child(type_id, Kind::Section, "private") else {
            return;
        };
        let Some(at) = self.single(private).map(|m| m.range.start) else {
            return;
        };
        let indent = line_indent(self.source, at);
        let members = indent_lines(code, &format!("{indent} "));
        // A second action on the same new section joins its members.
        if let Some(existing) =
            self.resolution.edits.iter_mut().find(|e| e.creates == Some(section))
        {
            let tail = format!("\n\n{indent}");
            let head = existing.text.strip_suffix(&tail).expect("built below").to_owned();
            existing.text = format!("{head}\n{members}{tail}");
            existing.made_by.push(self.current);
            return;
        }
        let text = format!("{}:\n{members}\n\n{indent}", node.name);
        let made_by = vec![self.current];
        self.resolution.edits.push(Edit {
            range: at..at,
            text,
            within: Some(type_id),
            creates: Some(section),
            made_by,
            origin: node.origin.clone(),
        });
    }
}

/// A `BASE_FEATURE` defining `name`, from its indentation to its `);`. The
/// groups are the indentation, the name, any arguments before the default,
/// the whitespace before the default, and the closing `);`.
fn feature_pattern(name: &str) -> regex::Regex {
    regex::Regex::new(&format!(
        r"([ \t]*)BASE_FEATURE\((\s*{}\s*,)([^;]*,)?(\s*)[^;]*?(\);)",
        regex::escape(name)
    ))
    .expect("the pattern is valid")
}

/// Records, on a resolution of `file`, what each node matched in `source`
/// and the edits its actions make.
pub fn resolve(
    ast_grep: &AstGrep,
    language: &str,
    graph: &Graph,
    file: &str,
    source: &str,
    matches: &Matches,
) -> Result<Resolution> {
    let mut resolver = Resolver {
        ast_grep,
        language,
        graph,
        source,
        matches,
        resolution: Resolution::default(),
        current: (0, 0),
    };
    let nodes: Vec<NodeId> = graph
        .file_nodes(file)
        .into_iter()
        .filter(|&id| graph.nodes[id].kind != Kind::Regex)
        .collect();
    for &id in &nodes {
        if graph.nodes[id].kind == Kind::Includes {
            // The whole file: the preamble it adds to is found per header.
            resolver.resolution.bindings.insert(id, std::iter::once(0..source.len()).collect());
        } else if graph.nodes[id].kind == Kind::Feature {
            let found = feature_pattern(&graph.nodes[id].name)
                .find_iter(source)
                .map(|m| m.range())
                .collect();
            resolver.resolution.bindings.insert(id, found);
        } else {
            resolver.bind(id);
        }
    }
    for &id in &nodes {
        resolver.plan(id);
    }
    Ok(resolver.resolution)
}
