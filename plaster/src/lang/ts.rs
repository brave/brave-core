// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! TypeScript vocabulary: bindings and edits, recorded on the graph.

use anyhow::Result;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Match, Rule};
use crate::code::{append_to_list, body_insertion, collapse, list_elements, spaced};
use crate::conflict::Conflict;
use crate::decl::{Action, Code, Kind, Qualifier, Statement, TsKind};
use crate::graph::{ActionId, Edit, Graph, NodeId, Resolution};
use crate::language::Language;
use crate::lines::{line_indent, line_start};
use crate::resolver::{self, aux_rule_id, rule_id, Backend, List, Resolver};
use crate::span::Span;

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

/// The TypeScript kind of a node of a TypeScript file.
fn kind(graph: &Graph, id: NodeId) -> TsKind {
    match graph.nodes[id].kind {
        Kind::Ts(kind) => kind,
        kind => unreachable!("`Graph::build` keeps `{}` out of TypeScript files", kind.as_str()),
    }
}

/// The rules finding the node and what its actions edit; none for the
/// file's imports, which bind the whole file.
fn ts_rules(graph: &Graph, id: NodeId) -> Vec<Rule> {
    let Some(declaration) = declaration(graph, id) else {
        return Vec::new();
    };
    let mut rules = vec![];
    match kind(graph, id) {
        TsKind::Call => rules.push(statement_rule(graph, id, &declaration)),
        TsKind::Type | TsKind::Interface => rules.push(members_rule(graph, id, &declaration)),
        TsKind::Enum => rules.push(entries_rule(graph, id, &declaration)),
        _ => {}
    }
    rules.push(scope_rule(graph, id, declaration));
    rules
}

/// The declaration a node is: one at the top level of the file, exported
/// or not; a member of its enclosing class; or a construct anywhere within
/// its enclosing scope. The file's imports are none.
fn declaration(graph: &Graph, id: NodeId) -> Option<Value> {
    let node = &graph.nodes[id];
    let kind = kind(graph, id);
    let within_code =
        matches!(kind, TsKind::Variable | TsKind::Call | TsKind::Statement | TsKind::ObjectKey);
    let inside = match node.parent {
        Some(parent) if within_code => {
            let mut owner = declaration(graph, parent)?;
            owner["stopBy"] = json!("end");
            Some(owner)
        }
        Some(parent) => Some(json!({"kind": "class_body", "inside": declaration(graph, parent)?})),
        None if within_code => None,
        None => Some(json!({"any": [
            {"kind": "program"},
            {"kind": "export_statement", "inside": {"kind": "program"}},
        ]})),
    };
    let name = json!({"field": "name", "regex": exact(&node.name)});
    let mut rule = match kind {
        TsKind::Imports => return None,
        TsKind::Type => json!({
            "any": kinds(&["class_declaration", "abstract_class_declaration"]),
            "has": name,
        }),
        TsKind::Interface => json!({"kind": "interface_declaration", "has": name}),
        TsKind::Enum => json!({"kind": "enum_declaration", "has": name}),
        TsKind::Function => json!({"kind": "function_declaration", "has": name}),
        TsKind::Method => json!({"kind": "method_definition", "has": name}),
        TsKind::Properties => json!({
            "kind": "method_definition",
            "regex": r"^static\s",
            "has": {"field": "name", "regex": "^properties$"},
        }),
        TsKind::Variable => json!({"kind": "variable_declarator", "has": name}),
        TsKind::ObjectKey => {
            let key = regex::escape(&node.name);
            json!({
                "kind": "pair",
                "has": {"field": "key", "regex": format!("^(?:{key}|'{key}'|\"{key}\")$")},
            })
        }
        TsKind::Call => {
            let mut all = vec![json!({"has": {"field": "function", "regex": spaced(&node.name)}})];
            if let Some(Qualifier::Argument(argument)) = &node.qualifier {
                all.push(
                    json!({"has": {"field": "arguments", "has": {"regex": spaced(argument)}}}),
                );
            }
            json!({"kind": "call_expression", "all": all})
        }
        // By its start: the graph requires a single match.
        TsKind::Statement => {
            let text = spaced(&node.name);
            json!({"any": statement_kinds(), "regex": &text[..text.len() - 1]})
        }
    };
    if let Some(inside) = inside {
        rule["inside"] = inside;
    }
    Some(rule)
}

/// The node's rule, capturing what its actions edit.
fn scope_rule(graph: &Graph, id: NodeId, declaration: Value) -> Rule {
    let mut rule = declaration;
    let has = |field: &str, capture: &str| json!({"has": {"field": field, "pattern": format!("${capture}")}});
    let captures = match kind(graph, id) {
        TsKind::Type | TsKind::Interface | TsKind::Enum | TsKind::Method | TsKind::Function => {
            vec![has("body", "BODY")]
        }
        TsKind::Properties => vec![json!({"has": {
            "field": "body",
            "has": {"kind": "return_statement", "has": {"kind": "object", "pattern": "$OBJECT"}},
        }})],
        TsKind::Variable => vec![optional_capture(
            json!({"field": "value", "pattern": "$VALUE"}),
            json!({"field": "value", "pattern": "$_"}),
        )],
        TsKind::ObjectKey => vec![has("value", "VALUE")],
        TsKind::Call => vec![has("function", "CALLEE"), has("arguments", "ARGS")],
        TsKind::Imports | TsKind::Statement => Vec::new(),
    };
    // After the declaration's own conditions, if it has any.
    let mut all = rule["all"].as_array().cloned().unwrap_or_default();
    all.extend(captures);
    if !all.is_empty() {
        rule["all"] = json!(all);
    }
    Rule::new(&rule_id(graph, id), rule)
}

/// The statements holding the call: the innermost is its statement.
fn statement_rule(graph: &Graph, id: NodeId, declaration: &Value) -> Rule {
    let mut call = declaration.clone();
    call["stopBy"] = json!("end");
    Rule::new(&aux_rule_id(graph, id, "statement"), json!({"any": statement_kinds(), "has": call}))
}

/// The members of a class or an interface, by name.
fn members_rule(graph: &Graph, id: NodeId, declaration: &Value) -> Rule {
    Rule::new(
        &aux_rule_id(graph, id, "members"),
        json!({
            "any": kinds(&[
                "method_definition",
                "public_field_definition",
                "property_signature",
                "method_signature",
            ]),
            "inside": {
                "any": kinds(&["class_body", "interface_body", "object_type"]),
                "inside": declaration,
            },
            "all": [{"has": {"field": "name", "pattern": "$NAME"}}],
        }),
    )
}

/// The entries of an enum: `NAME = value`, or `NAME`.
fn entries_rule(graph: &Graph, id: NodeId, declaration: &Value) -> Rule {
    Rule::new(
        &aux_rule_id(graph, id, "entries"),
        json!({
            "any": kinds(&["enum_assignment", "property_identifier"]),
            "inside": {"kind": "enum_body", "inside": declaration},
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

/// The TypeScript side of resolving a file.
struct Ts<'a> {
    r: Resolver<'a>,
}

impl<'a> Ts<'a> {
    /// The named imports from `module`, braces included.
    fn named_imports_from(&self, module: &str) -> Option<Span> {
        self.r.matches(IMPORTS).iter().find_map(|m| {
            let source = &self.r.source[m.captures["SOURCE"]];
            let named = m.captures.get("NAMED")?;
            (source.trim_matches(['\'', '"']) == module).then_some(*named)
        })
    }

    /// Imports statements in full, and names into the named imports from a
    /// module, or in a statement of their own if the file has none.
    fn plan_imports(&mut self, id: NodeId) {
        let node = &self.r.graph.nodes[id];
        let source = self.r.source;
        let mut added = Vec::new();
        let mut made_by = Vec::new();
        for (index, action) in node.actions.iter().enumerate() {
            let act = ActionId::new(id, index);
            match action {
                Action::AddImports(statements) => {
                    if let Some(present) = statements.iter().find(|s| source.contains(s.as_str())) {
                        self.r.conflict(id, Conflict::AlreadyImported(present.to_string()));
                        continue;
                    }
                    added.extend(statements.iter().cloned());
                    made_by.push(act);
                }
                Action::AddNamedImports(named) => {
                    for (module, names) in named {
                        let Some(list) = self.named_imports_from(module) else {
                            added.push(format!("import {{{}}} from '{module}';", names.join(", ")));
                            made_by.push(act);
                            continue;
                        };
                        let elements = list_elements(source, list.inside());
                        let present = names
                            .iter()
                            .find(|n| elements.iter().any(|e| collapse(&source[*e]) == **n));
                        if let Some(present) = present {
                            let (name, module) = (present.to_string(), module.to_string());
                            self.r.conflict(id, Conflict::AlreadyImportedFrom { name, module });
                            continue;
                        }
                        let (range, text) = match elements.last() {
                            Some(last) => append_to_list(source, *last, names),
                            None => (Span::empty(list.start + 1), names.join(", ")),
                        };
                        self.r.edit(act, range, text);
                    }
                }
                _ => unreachable!("ts.imports takes imports"),
            }
        }
        if added.is_empty() {
            return;
        }
        let Some(first) = self.r.matches(FIRST_STATEMENT).first() else {
            self.r.conflict(id, Conflict::NoStatementToImportAbove);
            return;
        };
        // Imports join an import or export block, and are set apart from
        // code by a blank line.
        let opening = &source[first.range];
        let joins = ["import", "export"].iter().any(|k| {
            opening
                .strip_prefix(k)
                .is_some_and(|rest| !rest.starts_with(|c: char| c.is_alphanumeric() || c == '_'))
        });
        let separator = if joins { "" } else { "\n" };
        let text = format!("{}\n{separator}", added.join("\n"));
        // Above code's doc comment; a comment above imports is the file's,
        // such as a `@fileoverview`.
        let at =
            if joins { first.range.start } else { attached_comments(source, first.range.start) };
        self.r.resolution.edits.push(Edit {
            range: Span::empty(at),
            text,
            within: Some(id),
            creates: None,
            made_by,
        });
    }

    /// Code into the body of the node: at its start, or at its end.
    fn insert_in_body(&mut self, act: ActionId, code: &Code, at_start: bool) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let body = found.captures["BODY"];
        let start = at_start.then_some(body.start + 1);
        let (range, text) =
            body_insertion(self.r.source, found.range.start, body, code, start, INDENT);
        self.r.edit(act, range, text);
    }

    fn add_members(&mut self, act: ActionId, members: &[Code], after: Option<&str>) {
        let code = Code::joined(members);
        let Some(after) = after else {
            return self.insert_in_body(act, &code, false);
        };
        if self.r.span(act.node).is_none() {
            return;
        }
        let source = self.r.source;
        let named: Vec<&Match> = self
            .r
            .within(act.node, "members")
            .into_iter()
            .filter(|m| source[m.captures["NAME"]] == *after)
            .collect();
        let [member] = named.as_slice() else {
            let conflict = match named.len() {
                0 => Conflict::NoMember(after.to_owned()),
                count => Conflict::MembersNamed { count, name: after.to_owned() },
            };
            return self.r.conflict(act.node, conflict);
        };
        // After its line, which holds the `;` ending it.
        let end = line_end(source, member.range.end);
        let indent = line_indent(source, member.range.start);
        self.r.edit(act, Span::empty(end), format!("\n{}", code.indented(indent)));
    }

    /// Members before the member, above its doc comment, or after it.
    fn insert_beside_member(&mut self, act: ActionId, code: &Code, after: bool) {
        let Some(found) = self.r.span(act.node) else {
            return;
        };
        let source = self.r.source;
        let code = code.indented(line_indent(source, found.start));
        if after {
            let end = line_end(source, found.end);
            self.r.edit_beside(act, Span::empty(end), format!("\n{code}"));
        } else {
            let at = attached_comments(source, line_start(source, found.start));
            self.r.edit_beside(act, Span::empty(at), format!("{code}\n"));
        }
    }

    fn add_argument(&mut self, act: ActionId, argument: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let args = found.captures["ARGS"];
        let close = args.end - 1;
        let empty = self.r.source[args.inside()].trim().is_empty();
        let text = if empty { argument.to_owned() } else { format!(", {argument}") };
        let at = if empty { args.start + 1 } else { close };
        self.r.edit(act, Span::new(at, close.max(at)), text);
    }

    fn add_entries(&mut self, act: ActionId, entries: &[String]) {
        let Some(last) = self.r.within(act.node, "entries").last().map(|m| m.range) else {
            if self.r.span(act.node).is_some() {
                self.r.conflict(act.node, Conflict::NoEntries);
            }
            return;
        };
        let (range, text) = append_to_list(self.r.source, last, entries);
        self.r.edit(act, range, text);
    }
}

impl<'a> Backend<'a> for Ts<'a> {
    fn resolver(&mut self) -> &mut Resolver<'a> {
        &mut self.r
    }

    fn bind(&mut self, id: NodeId) {
        match kind(self.r.graph, id) {
            TsKind::Imports => self.r.bind_file(id),
            _ => self.r.bind(id, |_| true),
        }
    }

    fn plan_node(&mut self, id: NodeId) -> Result<()> {
        match kind(self.r.graph, id) {
            TsKind::Imports => {
                self.plan_imports(id);
                Ok(())
            }
            _ => resolver::plan_actions(self, id),
        }
    }

    /// The statement a scope's insertions go around: its own, or for a
    /// call, the innermost statement holding it.
    fn statement_of(&self, id: NodeId) -> Option<Span> {
        match kind(self.r.graph, id) {
            TsKind::Call => self.r.enclosing_statement(id),
            _ => self.r.span(id),
        }
    }

    /// A method's members go before or after it rather than its statement.
    fn plan_statement(&mut self, act: ActionId, action: &'a Statement) {
        match action {
            Statement::InsertBefore(code) | Statement::InsertAfter(code)
                if kind(self.r.graph, act.node) == TsKind::Method =>
            {
                let after = matches!(action, Statement::InsertAfter(_));
                self.insert_beside_member(act, code, after);
            }
            _ => resolver::plan_statement(self, act, action),
        }
    }

    /// A list's elements: within a variable's array or object, or the
    /// object `properties` returns.
    fn list(&mut self, id: NodeId) -> Option<List> {
        let found = self.r.single(id)?;
        let list = match found.captures.get("OBJECT").or(found.captures.get("VALUE")) {
            Some(list) if self.r.source[*list].starts_with(['[', '{']) => *list,
            _ => {
                self.r.conflict(id, Conflict::NotArrayOrObject);
                return None;
            }
        };
        let region = list.inside();
        Some(List { region, elements: list_elements(self.r.source, region) })
    }

    fn plan(&mut self, act: ActionId, action: &'a Action) -> Result<()> {
        let id = act.node;
        match action {
            Action::AddMembers { members, after } => {
                self.add_members(act, members, after.as_deref())
            }
            Action::Prepend(code) => self.insert_in_body(act, code, true),
            Action::Append(blocks) => {
                for code in blocks {
                    self.insert_in_body(act, code, false);
                }
            }
            Action::AddArgument(argument) => self.add_argument(act, argument),
            Action::ReplaceCallee(callee) => {
                if let Some(found) = self.r.single(id) {
                    self.r.edit(act, found.captures["CALLEE"], callee.clone());
                }
            }
            Action::AddEntries { entries, .. } => self.add_entries(act, entries),
            Action::SetValue(value) => {
                if let Some(found) = self.r.single(id) {
                    self.r.edit(act, found.captures["VALUE"], value.clone());
                }
            }
            Action::InsertElementsAfter(entries) => {
                if let Some(found) = self.r.span(id) {
                    let (range, text) = append_to_list(self.r.source, found, entries);
                    self.r.edit_beside(act, range, text);
                }
            }
            _ => unreachable!("declare only builds valid TypeScript actions"),
        }
        Ok(())
    }
}

/// Records, on a resolution of `file`, what each TypeScript node matched in
/// `source` and the edits its actions make.
pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let nodes = resolver::nodes(graph, file);
    let mut rules = vec![first_statement_rule(), imports_rule()];
    rules.extend(nodes.iter().flat_map(|&id| ts_rules(graph, id)));
    let found = ast_grep.scan(LANGUAGE, &rules, source)?;
    resolver::run(&mut Ts { r: Resolver::new(graph, source, &found) }, &nodes)
}
