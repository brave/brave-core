// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! TypeScript vocabulary: bindings and edits, recorded on the graph.

use std::ops::Range;

use anyhow::Result;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Match, Matches, Rule};
use crate::code::{
    append_to_list, beside, body_insertion, collapse, element_removal, line_start, list_elements,
    removal, replacement, spaced,
};
use crate::decl::{Action, Kind};
use crate::edit::{indent_lines, line_indent};
use crate::graph::{Edit, Graph, NodeId, Resolution};
use crate::language::Language;

const LANGUAGE: Language = Language::TypeScript;
const FIRST_STATEMENT: &str = "first_statement";
const IMPORTS: &str = "imports";
const INDENT: &str = "  ";

fn exact(text: &str) -> String {
    format!("^{}$", regex::escape(text))
}

fn kinds(kinds: &[&str]) -> Value {
    json!(kinds.iter().map(|k| json!({"kind": k})).collect::<Vec<_>>())
}

/// The kinds of statement a WebUI source opens with.
fn top_statement() -> Value {
    json!({"any": kinds(&[
        "import_statement",
        "export_statement",
        "expression_statement",
        "lexical_declaration",
        "variable_declaration",
        "class_declaration",
        "abstract_class_declaration",
        "function_declaration",
        "interface_declaration",
        "enum_declaration",
        "type_alias_declaration",
        "ambient_declaration",
        "debugger_statement",
    ])})
}

/// The kinds of statement code is made of.
fn statement_kinds() -> Value {
    kinds(&[
        "expression_statement",
        "lexical_declaration",
        "variable_declaration",
        "return_statement",
        "if_statement",
        "for_statement",
        "for_in_statement",
        "while_statement",
        "do_statement",
        "try_statement",
        "throw_statement",
        "break_statement",
        "continue_statement",
        "switch_statement",
    ])
}

fn optional_capture(with: Value, without: Value) -> Value {
    json!({"any": [{"has": with}, {"not": {"has": without}}]})
}

/// The file's first statement, below any leading comments.
fn first_statement_rule() -> Rule {
    let mut rule = top_statement();
    rule["inside"] = json!({"kind": "program"});
    rule["nthChild"] = json!({"position": 1, "ofRule": top_statement()});
    Rule::new(FIRST_STATEMENT, rule)
}

/// The file's value imports, by module, with their named imports.
fn imports_rule() -> Rule {
    Rule::new(
        IMPORTS,
        json!({
            "kind": "import_statement",
            "inside": {"kind": "program"},
            "not": {"regex": r"^import\s+type\b"},
            "all": [
                {"has": {"field": "source", "pattern": "$SOURCE"}},
                optional_capture(
                    json!({"kind": "import_clause", "has": {"kind": "named_imports", "pattern": "$NAMED"}}),
                    json!({"kind": "import_clause", "has": {"kind": "named_imports"}}),
                ),
            ],
        }),
    )
}

/// The declaration a node is: one at the top level of the file, exported
/// or not; a member of its enclosing class; or a construct anywhere within
/// its enclosing scope.
fn declaration(graph: &Graph, id: NodeId) -> Value {
    let node = &graph.nodes[id];
    let within_code = matches!(
        node.kind,
        Kind::TsVariable | Kind::TsCall | Kind::TsStatement | Kind::TsObjectKey
    );
    let inside = match node.parent {
        Some(parent) if within_code => {
            let mut owner = declaration(graph, parent);
            owner["stopBy"] = json!("end");
            Some(owner)
        }
        Some(parent) => Some(json!({"kind": "class_body", "inside": declaration(graph, parent)})),
        None if within_code => None,
        None => Some(json!({"any": [
            {"kind": "program"},
            {"kind": "export_statement", "inside": {"kind": "program"}},
        ]})),
    };
    let name = json!({"field": "name", "regex": exact(&node.name)});
    let mut rule = match node.kind {
        Kind::TsType => json!({
            "any": kinds(&["class_declaration", "abstract_class_declaration"]),
            "has": name,
        }),
        Kind::TsInterface => json!({"kind": "interface_declaration", "has": name}),
        Kind::TsEnum => json!({"kind": "enum_declaration", "has": name}),
        Kind::TsFunction => json!({"kind": "function_declaration", "has": name}),
        Kind::TsMethod => json!({"kind": "method_definition", "has": name}),
        Kind::TsProperties => json!({
            "kind": "method_definition",
            "regex": r"^static\s",
            "has": {"field": "name", "regex": "^properties$"},
        }),
        Kind::TsVariable => json!({"kind": "variable_declarator", "has": name}),
        Kind::TsObjectKey => {
            let key = regex::escape(&node.name);
            json!({
                "kind": "pair",
                "has": {"field": "key", "regex": format!("^(?:{key}|'{key}'|\"{key}\")$")},
            })
        }
        Kind::TsCall => {
            let mut all = vec![json!({"has": {"field": "function", "regex": spaced(&node.name)}})];
            if let Some(argument) = &node.qualifier {
                all.push(
                    json!({"has": {"field": "arguments", "has": {"regex": spaced(argument)}}}),
                );
            }
            json!({"kind": "call_expression", "all": all})
        }
        // By its start: the graph requires a single match.
        Kind::TsStatement => {
            let text = spaced(&node.name);
            json!({"any": statement_kinds(), "regex": &text[..text.len() - 1]})
        }
        _ => unreachable!("only TypeScript declarations have a declaration rule"),
    };
    if let Some(inside) = inside {
        rule["inside"] = inside;
    }
    rule
}

/// The node's rule, capturing what its actions edit.
fn scope_rule(graph: &Graph, id: NodeId) -> Rule {
    let node = &graph.nodes[id];
    let mut rule = declaration(graph, id);
    let has = |field: &str, capture: &str| json!({"has": {"field": field, "pattern": format!("${capture}")}});
    let captures = match node.kind {
        Kind::TsType | Kind::TsInterface | Kind::TsEnum | Kind::TsMethod | Kind::TsFunction => {
            vec![has("body", "BODY")]
        }
        Kind::TsProperties => vec![json!({"has": {
            "field": "body",
            "has": {"kind": "return_statement", "has": {"kind": "object", "pattern": "$OBJECT"}},
        }})],
        Kind::TsVariable => vec![optional_capture(
            json!({"field": "value", "pattern": "$VALUE"}),
            json!({"field": "value", "pattern": "$_"}),
        )],
        Kind::TsObjectKey => vec![has("value", "VALUE")],
        Kind::TsCall => vec![has("function", "CALLEE"), has("arguments", "ARGS")],
        Kind::TsStatement => Vec::new(),
        _ => unreachable!("only TypeScript declarations have a scope rule"),
    };
    // After the declaration's own conditions, if it has any.
    let mut all = rule["all"].as_array().cloned().unwrap_or_default();
    all.extend(captures);
    if !all.is_empty() {
        rule["all"] = json!(all);
    }
    Rule::new(&format!("node_{id}"), rule)
}

/// The statements holding the call: the innermost is its statement.
fn statement_rule(graph: &Graph, id: NodeId) -> Rule {
    let mut call = declaration(graph, id);
    call["stopBy"] = json!("end");
    Rule::new(&format!("node_{id}_statement"), json!({"any": statement_kinds(), "has": call}))
}

/// The members of a class or an interface, by name.
fn members_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &format!("node_{id}_members"),
        json!({
            "any": kinds(&[
                "method_definition",
                "public_field_definition",
                "property_signature",
                "method_signature",
            ]),
            "inside": {
                "any": kinds(&["class_body", "interface_body", "object_type"]),
                "inside": declaration(graph, id),
            },
            "all": [{"has": {"field": "name", "pattern": "$NAME"}}],
        }),
    )
}

/// The entries of an enum: `NAME = value`, or `NAME`.
fn entries_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &format!("node_{id}_entries"),
        json!({
            "any": kinds(&["enum_assignment", "property_identifier"]),
            "inside": {"kind": "enum_body", "inside": declaration(graph, id)},
        }),
    )
}

/// Where the comment lines directly above `at`, a line's start, start,
/// such as a doc comment, unless they open the file, as a licence header
/// does.
fn attached_comments(source: &str, at: usize) -> usize {
    let mut start = at;
    while start > 0 {
        let line_start = source[..start - 1].rfind('\n').map_or(0, |i| i + 1);
        let line = source[line_start..start - 1].trim_start();
        let comment = ["//", "/*", "*"].iter().any(|p| line.starts_with(p));
        if !comment {
            break;
        }
        start = line_start;
    }
    if start == 0 {
        at
    } else {
        start
    }
}

/// Where the line holding `offset` ends, its line break excluded.
fn line_end(source: &str, offset: usize) -> usize {
    source[offset..].find('\n').map_or(source.len(), |e| offset + e)
}

struct Resolver<'a> {
    graph: &'a Graph,
    source: &'a str,
    found: &'a Matches,
    resolution: Resolution,
}

impl Resolver<'_> {
    fn matches(&self, rule: &str) -> &[Match] {
        self.found.get(rule).map(Vec::as_slice).unwrap_or(&[])
    }

    /// The node's single binding, with its captures.
    fn single(&self, id: NodeId) -> Option<&Match> {
        let [range] = self.resolution.bindings.get(&id)?.as_slice() else {
            return None;
        };
        self.matches(&format!("node_{id}")).iter().find(|m| m.range == *range)
    }

    fn bind(&mut self, id: NodeId) {
        let node = &self.graph.nodes[id];
        let parent = match node.parent {
            Some(p) => self.single(p).map(|m| m.range.clone()),
            None => Some(0..self.source.len()),
        };
        let Some(parent) = parent else {
            self.resolution.bindings.insert(id, Vec::new());
            return;
        };
        let mut found: Vec<Range<usize>> = self
            .matches(&format!("node_{id}"))
            .iter()
            .filter(|m| parent.start <= m.range.start && m.range.end <= parent.end)
            .map(|m| m.range.clone())
            .collect();
        if let Some(nth) = node.nth {
            found.sort_by_key(|r| r.start);
            found = found.into_iter().nth(nth as usize - 1).into_iter().collect();
        }
        self.resolution.bindings.insert(id, found);
    }

    /// The node's matches of an auxiliary rule within its binding, in order.
    fn within(&self, id: NodeId, rule: &str) -> Vec<Match> {
        let Some(found) = self.single(id) else {
            return Vec::new();
        };
        let range = found.range.clone();
        let mut inner: Vec<Match> = self
            .matches(&format!("node_{id}_{rule}"))
            .iter()
            .filter(|m| range.start <= m.range.start && m.range.end <= range.end)
            .cloned()
            .collect();
        inner.sort_by_key(|m| m.range.start);
        inner
    }

    fn edit(&mut self, id: NodeId, index: usize, range: Range<usize>, text: String) {
        self.resolution.edits.push(Edit {
            range,
            text,
            within: Some(id),
            creates: None,
            made_by: vec![(id, index)],
            origin: self.graph.nodes[id].origin.clone(),
        });
    }

    fn edit_beside(&mut self, id: NodeId, index: usize, range: Range<usize>, text: String) {
        self.edit(id, index, range, text);
        self.resolution.edits.last_mut().expect("just added").within = None;
    }

    fn conflict(&mut self, id: NodeId, message: String) {
        self.resolution.conflicts.push((id, message));
    }

    /// The named imports from `module`, braces included.
    fn named_imports_from(&self, module: &str) -> Option<Range<usize>> {
        self.matches(IMPORTS).iter().find_map(|m| {
            let source = &self.source[m.captures["SOURCE"].clone()];
            let named = m.captures.get("NAMED")?;
            (source.trim_matches(['\'', '"']) == module).then(|| named.clone())
        })
    }

    /// Imports statements in full, and names into the named imports from a
    /// module, or in a statement of their own if the file has none.
    fn plan_imports(&mut self, id: NodeId) {
        let node = &self.graph.nodes[id];
        let mut added = Vec::new();
        let mut made_by = Vec::new();
        for (index, action) in node.actions.iter().enumerate() {
            match action {
                Action::AddImports(statements) => {
                    if let Some(present) =
                        statements.iter().find(|s| self.source.contains(s.as_str()))
                    {
                        self.conflict(id, format!("`{present}` is already imported"));
                        continue;
                    }
                    added.extend(statements.iter().cloned());
                    made_by.push((id, index));
                }
                Action::AddNamedImports(named) => {
                    for (module, names) in named {
                        let Some(list) = self.named_imports_from(module) else {
                            added.push(format!("import {{{}}} from '{module}';", names.join(", ")));
                            made_by.push((id, index));
                            continue;
                        };
                        let elements = list_elements(self.source, list.start + 1..list.end - 1);
                        let present = names.iter().find(|n| {
                            elements.iter().any(|e| collapse(&self.source[e.clone()]) == **n)
                        });
                        if let Some(present) = present {
                            self.conflict(
                                id,
                                format!("`{present}` is already imported from `{module}`"),
                            );
                            continue;
                        }
                        match elements.last() {
                            Some(last) => {
                                let (range, text) = append_to_list(self.source, last, names);
                                self.edit(id, index, range, text);
                            }
                            None => {
                                let at = list.start + 1;
                                self.edit(id, index, at..at, names.join(", "));
                            }
                        }
                    }
                }
                _ => unreachable!("ts.imports takes imports"),
            }
        }
        if added.is_empty() {
            return;
        }
        let Some(first) = self.matches(FIRST_STATEMENT).first().cloned() else {
            self.conflict(id, "the file has no statement to import above".to_owned());
            return;
        };
        // Imports join an import or export block, and are set apart from
        // code by a blank line.
        let opening = &self.source[first.range.clone()];
        let joins = ["import", "export"].iter().any(|k| {
            opening
                .strip_prefix(k)
                .is_some_and(|rest| !rest.starts_with(|c: char| c.is_alphanumeric() || c == '_'))
        });
        let separator = if joins { "" } else { "\n" };
        let text = format!("{}\n{separator}", added.join("\n"));
        // Above code's doc comment; a comment above imports is the file's,
        // such as a `@fileoverview`.
        let at = if joins {
            first.range.start
        } else {
            attached_comments(self.source, first.range.start)
        };
        self.resolution.edits.push(Edit {
            range: at..at,
            text,
            within: Some(id),
            creates: None,
            made_by,
            origin: node.origin.clone(),
        });
    }

    /// Code into the body of the node: at its start, or at its end.
    fn insert_in_body(&mut self, id: NodeId, index: usize, code: &str, at_start: bool) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let body = found.captures["BODY"].clone();
        let start = at_start.then_some(body.start + 1);
        let (range, text) =
            body_insertion(self.source, found.range.start, &body, code, start, INDENT);
        self.edit(id, index, range, text);
    }

    fn add_members(&mut self, id: NodeId, index: usize, members: &[String], after: Option<&str>) {
        let code = members.join("\n");
        let Some(after) = after else {
            self.insert_in_body(id, index, &code, false);
            return;
        };
        if self.single(id).is_none() {
            return;
        }
        let named: Vec<Match> = self
            .within(id, "members")
            .into_iter()
            .filter(|m| self.source[m.captures["NAME"].clone()] == *after)
            .collect();
        let [member] = named.as_slice() else {
            let message = match named.len() {
                0 => format!("has no member `{after}`"),
                n => format!("has {n} members named `{after}`"),
            };
            self.conflict(id, message);
            return;
        };
        // After its line, which holds the `;` ending it.
        let end = line_end(self.source, member.range.end);
        let indent = line_indent(self.source, member.range.start);
        self.edit(id, index, end..end, format!("\n{}", indent_lines(&code, indent)));
    }

    /// The statement a scope's insertions go around: its own, or for a
    /// call, the innermost statement holding it.
    fn statement_of(&self, id: NodeId) -> Option<Range<usize>> {
        let found = self.single(id)?.range.clone();
        if self.graph.nodes[id].kind != Kind::TsCall {
            return Some(found);
        }
        self.matches(&format!("node_{id}_statement"))
            .iter()
            .map(|m| m.range.clone())
            .filter(|r| r.start <= found.start && found.end <= r.end)
            .min_by_key(|r| r.end - r.start)
    }

    fn insert_around(&mut self, id: NodeId, index: usize, code: &str, after: bool) {
        if self.graph.nodes[id].kind == Kind::TsMethod {
            return self.insert_beside_member(id, index, code, after);
        }
        let Some(statement) = self.statement_of(id) else {
            if self.single(id).is_some() {
                self.conflict(id, "is not in a statement".to_owned());
            }
            return;
        };
        let (range, text) = beside(self.source, &statement, code, after);
        self.edit_beside(id, index, range, text);
    }

    /// Members before the member, above its doc comment, or after it.
    fn insert_beside_member(&mut self, id: NodeId, index: usize, code: &str, after: bool) {
        let Some(found) = self.single(id).map(|m| m.range.clone()) else {
            return;
        };
        let code = indent_lines(code, line_indent(self.source, found.start));
        if after {
            let end = line_end(self.source, found.end);
            self.edit_beside(id, index, end..end, format!("\n{code}"));
        } else {
            let at = attached_comments(self.source, line_start(self.source, found.start));
            self.edit_beside(id, index, at..at, format!("{code}\n"));
        }
    }

    fn replace_statement(&mut self, id: NodeId, index: usize, code: Option<&str>) {
        let Some(statement) = self.statement_of(id) else {
            return;
        };
        match code {
            Some(code) => {
                let text = replacement(self.source, code, &statement);
                self.edit_beside(id, index, statement, text);
            }
            None => {
                let range = removal(self.source, &statement);
                self.edit_beside(id, index, range, String::new());
            }
        }
    }

    fn add_argument(&mut self, id: NodeId, index: usize, argument: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let args = &found.captures["ARGS"];
        let close = args.end - 1;
        let empty = self.source[args.start + 1..close].trim().is_empty();
        let text = if empty { argument.to_owned() } else { format!(", {argument}") };
        let at = if empty { args.start + 1 } else { close };
        self.edit(id, index, at..close.max(at), text);
    }

    fn replace_callee(&mut self, id: NodeId, index: usize, callee: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        self.edit(id, index, found.captures["CALLEE"].clone(), callee.to_owned());
    }

    /// The span of a list's elements: within a variable's array or object,
    /// or the object `properties` returns.
    fn list_region(&mut self, id: NodeId) -> Option<Range<usize>> {
        let found = self.single(id)?.clone();
        let list = match found.captures.get("OBJECT").or(found.captures.get("VALUE")) {
            Some(list) if self.source[list.clone()].starts_with(['[', '{']) => list.clone(),
            _ => {
                self.conflict(id, "is not initialised with an array or an object".to_owned());
                return None;
            }
        };
        Some(list.start + 1..list.end - 1)
    }

    fn append_elements(&mut self, id: NodeId, index: usize, added: &[String]) {
        let Some(region) = self.list_region(id) else {
            return;
        };
        let removed: Vec<String> = self.graph.nodes[id]
            .actions
            .iter()
            .filter_map(|a| match a {
                Action::RemoveElements(names) => Some(names.iter().map(|n| collapse(n))),
                _ => None,
            })
            .flatten()
            .collect();
        // After the last element, removed or not, as removing one takes the
        // comma before it; at the start if none remains.
        let elements = list_elements(self.source, region.clone());
        let kept = elements.iter().any(|e| !removed.contains(&collapse(&self.source[e.clone()])));
        match elements.last() {
            Some(last) if kept => {
                let (range, text) = append_to_list(self.source, last, added);
                self.edit(id, index, range, text);
            }
            _ => self.edit(id, index, region.start..region.start, added.join(", ")),
        }
    }

    fn replace_elements(&mut self, id: NodeId, index: usize, replaced: &[(String, String)]) {
        let Some(region) = self.list_region(id) else {
            return;
        };
        let elements = list_elements(self.source, region);
        for (old, new) in replaced {
            let wanted = collapse(old);
            match elements.iter().find(|e| collapse(&self.source[(*e).clone()]) == wanted) {
                Some(element) => self.edit(id, index, element.clone(), new.clone()),
                None => self.conflict(id, format!("has no element `{wanted}`")),
            }
        }
    }

    fn remove_elements(&mut self, id: NodeId, index: usize, names: &[String]) {
        let Some(region) = self.list_region(id) else {
            return;
        };
        let elements = list_elements(self.source, region);
        for name in names {
            let wanted = collapse(name);
            let Some(position) =
                elements.iter().position(|e| collapse(&self.source[e.clone()]) == wanted)
            else {
                self.conflict(id, format!("has no element `{wanted}`"));
                continue;
            };
            let range = element_removal(&elements, position);
            self.edit(id, index, range, String::new());
        }
    }

    fn add_entries(&mut self, id: NodeId, index: usize, entries: &[String]) {
        let Some(last) = self.within(id, "entries").last().map(|m| m.range.clone()) else {
            if self.single(id).is_some() {
                self.conflict(id, "has no entries".to_owned());
            }
            return;
        };
        let (range, text) = append_to_list(self.source, &last, entries);
        self.edit(id, index, range, text);
    }

    fn plan(&mut self, id: NodeId) {
        let node = &self.graph.nodes[id];
        if node.kind == Kind::TsImports {
            return self.plan_imports(id);
        }
        for (index, action) in node.actions.iter().enumerate() {
            if action.is_shared() {
                continue;
            }
            match action {
                Action::AddMembers { members, after } => {
                    self.add_members(id, index, members, after.as_deref())
                }
                Action::Prepend(code) => self.insert_in_body(id, index, code, true),
                Action::Append(blocks) => {
                    for code in blocks {
                        self.insert_in_body(id, index, code, false);
                    }
                }
                Action::InsertBefore(code) => self.insert_around(id, index, code, false),
                Action::InsertAfter(code) => self.insert_around(id, index, code, true),
                Action::ReplaceStatement(code) => self.replace_statement(id, index, Some(code)),
                Action::Remove => self.replace_statement(id, index, None),
                Action::AddArgument(argument) => self.add_argument(id, index, argument),
                Action::ReplaceCallee(callee) => self.replace_callee(id, index, callee),
                Action::AppendElements(added) => self.append_elements(id, index, added),
                Action::RemoveElements(names) => self.remove_elements(id, index, names),
                Action::ReplaceElements(replaced) => self.replace_elements(id, index, replaced),
                Action::AddEntries { entries, .. } => self.add_entries(id, index, entries),
                Action::SetValue(value) => {
                    if let Some(found) = self.single(id).cloned() {
                        self.edit(id, index, found.captures["VALUE"].clone(), value.clone());
                    }
                }
                Action::InsertElementsAfter(entries) => {
                    if let Some(found) = self.single(id).map(|m| m.range.clone()) {
                        let (range, text) = append_to_list(self.source, &found, entries);
                        self.edit_beside(id, index, range, text);
                    }
                }
                // Resolved by `text`, once the scopes are bound.
                Action::Regex { .. } => {}
                _ => unreachable!("declare only builds valid TypeScript actions"),
            }
        }
    }
}

/// Records, on a resolution of `file`, what each TypeScript node matched in
/// `source` and the edits its actions make.
pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let nodes: Vec<NodeId> = graph
        .file_nodes(file)
        .into_iter()
        .filter(|&id| !graph.nodes[id].kind.is_shared())
        .collect();
    let mut rules = vec![first_statement_rule(), imports_rule()];
    for &id in &nodes {
        let node = &graph.nodes[id];
        match node.kind {
            Kind::TsImports => continue,
            Kind::TsCall => rules.push(statement_rule(graph, id)),
            Kind::TsType | Kind::TsInterface => rules.push(members_rule(graph, id)),
            Kind::TsEnum => rules.push(entries_rule(graph, id)),
            _ => {}
        }
        rules.push(scope_rule(graph, id));
    }
    let found = ast_grep.scan(LANGUAGE, &rules, source)?;
    let mut resolver = Resolver { graph, source, found: &found, resolution: Resolution::default() };
    for &id in &nodes {
        if graph.nodes[id].kind == Kind::TsImports {
            resolver.resolution.bindings.insert(id, std::iter::once(0..source.len()).collect());
        } else {
            resolver.bind(id);
        }
    }
    for &id in &nodes {
        resolver.plan(id);
    }
    Ok(resolver.resolution)
}
