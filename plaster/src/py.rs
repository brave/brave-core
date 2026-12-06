// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Python vocabulary: bindings and edits, recorded on the graph.


use anyhow::Result;
use serde_json::{json, Value};

use crate::conflict::Conflict;
use crate::ast_grep::{AstGrep, Rule};
use crate::code::{append_to_list, beside, list_elements_in, spaced};
use crate::lines::{indent_lines, line_indent, line_start};
use crate::decl::{Action, Code, Kind};
use crate::graph::{ActionId, Graph, NodeId, Resolution};
use crate::language::Language;
use crate::resolver::{aux_rule_id, rule_id, List, Resolver};
use crate::span::Span;

const LANGUAGE: Language = Language::Python;
const MAIN_GUARD: &str = "main_guard";
const IMPORTS: &str = "imports";
const TOP_STATEMENTS: &str = "top_statements";

/// Puts `brave/script` on `sys.path`, from wherever the file is checked out.
const SYS_PATH: &str = "import pathlib, sys; sys.path.append(str(next(p / 'brave/script' for p in \
                        pathlib.Path(__file__).resolve().parents if (p / 'brave/script').is_dir())))";

const MAIN_COMPARISON: &str =
    r#"^(__name__\s*==\s*['"]__main__['"]|['"]__main__['"]\s*==\s*__name__)$"#;

fn exact(text: &str) -> String {
    format!("^{}$", regex::escape(text))
}

/// A string literal or a name spelling `text`.
fn quoted(text: &str) -> String {
    let text = regex::escape(text);
    format!("^(?:{text}|'{text}'|\"{text}\")$")
}

fn kinds(kinds: &[&str]) -> Value {
    json!(kinds.iter().map(|k| json!({"kind": k})).collect::<Vec<_>>())
}

fn statement_kinds() -> Value {
    kinds(&[
        "expression_statement",
        "return_statement",
        "if_statement",
        "for_statement",
        "while_statement",
        "try_statement",
        "with_statement",
        "raise_statement",
        "pass_statement",
        "assert_statement",
        "delete_statement",
        "global_statement",
        "nonlocal_statement",
        "break_statement",
        "continue_statement",
        "import_statement",
        "import_from_statement",
        "function_definition",
        "class_definition",
        "decorated_definition",
        "match_statement",
    ])
}

/// A top-level `if __name__ == '__main__':`, either way round, possibly
/// parenthesised, and not part of a compound condition.
fn main_guard() -> Value {
    json!({
        "kind": "if_statement",
        "inside": {"kind": "module"},
        "has": {
            "field": "condition",
            "any": [
                {"kind": "comparison_operator", "regex": MAIN_COMPARISON},
                {"kind": "parenthesized_expression", "has": {"kind": "comparison_operator", "regex": MAIN_COMPARISON}},
            ],
        },
    })
}

/// Directly in `owner`'s block, decorated or not.
fn member_of(owner: Value) -> Value {
    json!({"any": [
        {"kind": "block", "inside": owner},
        {"kind": "decorated_definition", "inside": {"kind": "block", "inside": owner}},
    ]})
}

/// The declaration a node is: a definition at the top level or in its
/// enclosing class, or a construct anywhere within its enclosing scope.
fn declaration(graph: &Graph, id: NodeId) -> Value {
    let node = &graph.nodes[id];
    let top = json!({"any": [
        {"kind": "module"},
        {"kind": "decorated_definition", "inside": {"kind": "module"}},
    ]});
    let inside = match (node.kind, node.parent) {
        (Kind::PyMainGuard, _) => None,
        (Kind::PyType | Kind::PyMethod, Some(parent)) => {
            Some(member_of(declaration(graph, parent)))
        }
        (Kind::PyType | Kind::PyFunction, None) => Some(top),
        (_, Some(parent)) => {
            let mut owner = declaration(graph, parent);
            owner["stopBy"] = json!("end");
            Some(owner)
        }
        // Assignments to module variables.
        (Kind::PyAssignment, None) => {
            Some(json!({"kind": "expression_statement", "inside": {"kind": "module"}}))
        }
        (_, None) => None,
    };
    let name = json!({"field": "name", "regex": exact(&node.name)});
    let mut rule = match node.kind {
        Kind::PyType => json!({"kind": "class_definition", "has": name}),
        Kind::PyFunction | Kind::PyMethod => json!({"kind": "function_definition", "has": name}),
        Kind::PyAssignment => {
            let mut all = vec![json!({"has": {"field": "left", "regex": spaced(&node.name)}})];
            if let Some(element) = &node.qualifier {
                all.push(json!({"has": {"field": "right", "has": {"regex": spaced(element)}}}));
            }
            json!({"any": kinds(&["assignment", "augmented_assignment"]), "all": all})
        }
        Kind::PyCall => {
            let mut all = vec![json!({"has": {"field": "function", "regex": spaced(&node.name)}})];
            if let Some(argument) = &node.qualifier {
                all.push(
                    json!({"has": {"field": "arguments", "has": {"regex": spaced(argument)}}}),
                );
            }
            json!({"kind": "call", "all": all})
        }
        Kind::PyDictKey => {
            json!({"kind": "pair", "has": {"field": "key", "regex": quoted(&node.name)}})
        }
        Kind::PyEntry => {
            let key = node.qualifier.as_deref().unwrap_or("name");
            json!({
                "kind": "dictionary",
                "inside": {"any": kinds(&["list", "tuple"])},
                "has": {"kind": "pair", "all": [
                    {"has": {"field": "key", "regex": quoted(key)}},
                    {"has": {"field": "value", "regex": quoted(&node.name)}},
                ]},
            })
        }
        Kind::PyCondition => json!({
            "kind": "if_statement",
            "has": {"field": "condition", "regex": spaced(&node.name)},
        }),
        Kind::PyMainGuard => main_guard(),
        // By its start: the graph requires a single match.
        Kind::PyStatement => {
            let text = spaced(&node.name);
            json!({"any": statement_kinds(), "regex": &text[..text.len() - 1]})
        }
        _ => unreachable!("only Python declarations have a declaration rule"),
    };
    if let Some(inside) = inside {
        // An entry is inside a list, which is inside its parent.
        match rule.get_mut("inside") {
            Some(list) => list["inside"] = inside,
            None => rule["inside"] = inside,
        }
    }
    rule
}

/// The node's rule, capturing what its actions edit.
fn scope_rule(graph: &Graph, id: NodeId) -> Rule {
    let node = &graph.nodes[id];
    let mut rule = declaration(graph, id);
    let has = |field: &str, capture: &str| json!({"has": {"field": field, "pattern": format!("${capture}")}});
    let captures = match node.kind {
        Kind::PyAssignment => vec![has("right", "VALUE")],
        Kind::PyDictKey => vec![has("value", "VALUE")],
        Kind::PyCall => vec![has("function", "CALLEE"), has("arguments", "ARGS")],
        Kind::PyCondition | Kind::PyMainGuard => vec![has("condition", "CONDITION")],
        _ => Vec::new(),
    };
    let mut all = rule["all"].as_array().cloned().unwrap_or_default();
    all.extend(captures);
    if !all.is_empty() {
        rule["all"] = json!(all);
    }
    Rule::new(&rule_id(graph, id), rule)
}

/// The statements directly in the node's block: its body, or the branch
/// of an `if`.
fn statements_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &aux_rule_id(graph, id, "statements"),
        json!({
            "any": statement_kinds(),
            "inside": {"kind": "block", "inside": declaration(graph, id)},
        }),
    )
}

/// The statements holding the construct: the innermost is its statement.
fn statement_rule(graph: &Graph, id: NodeId) -> Rule {
    let mut construct = declaration(graph, id);
    construct["stopBy"] = json!("end");
    Rule::new(&aux_rule_id(graph, id, "statement"), json!({"any": statement_kinds(), "has": construct}))
}

fn inline_call(file: Option<&str>) -> String {
    match file {
        Some(file) => format!(
            "from brave_chromium_utils import inline_file; inline_file({}, globals(), locals())",
            serde_json::to_string(file).expect("strings serialise")
        ),
        None => "from brave_chromium_utils import inline_chromium_src_override; \
                 inline_chromium_src_override(globals(), locals())"
            .to_owned(),
    }
}

/// Whether `text`, a statement, is a string literal: a docstring, where it
/// opens a body.
fn is_docstring(text: &str) -> bool {
    let text = text.trim_start_matches(|c: char| "rRbBuUfF".contains(c));
    text.starts_with(['\'', '"'])
}

/// Where the line holding `offset` ends, its line break excluded.
fn line_end(source: &str, offset: usize) -> usize {
    source[offset..].find('\n').map_or(source.len(), |e| offset + e)
}

/// Where a definition starting at `offset` starts with its decorators and
/// the comment lines directly above them.
fn definition_start(source: &str, offset: usize) -> usize {
    let mut start = line_start(source, offset);
    while start > 0 {
        let above = line_start(source, start - 1);
        let line = source[above..start - 1].trim_start();
        if !(line.starts_with('@') || line.starts_with('#')) {
            break;
        }
        start = above;
    }
    start
}

/// The Python side of resolving a file.
struct Py<'a> {
    r: Resolver<'a>,
}

impl<'a> Py<'a> {
    fn inline_override(&mut self, act: ActionId, file: Option<&str>) {
        let call = inline_call(file);
        let marker = match file {
            Some(_) => call.as_str(),
            None => "inline_chromium_src_override",
        };
        let source = self.r.source;
        if source.contains(marker) {
            return self.r.conflict(act.node, Conflict::AlreadyLoadsOverride);
        }
        // Before the last guard, so the override applies before `main()`
        // runs; at the end of a file without one.
        let snippet = format!("{SYS_PATH}\n{call}\n");
        let (at, text) = match self.r.matches(MAIN_GUARD).last() {
            Some(guard) => (guard.range.start, snippet),
            None if source.is_empty() || source.ends_with('\n') => (source.len(), snippet),
            None => (source.len(), format!("\n{snippet}")),
        };
        self.r.edit(act, Span::empty(at), text);
    }

    /// Statements after the last top-level import, or ahead of the first
    /// statement but a docstring.
    fn add_imports(&mut self, act: ActionId, statements: &[String]) {
        let source = self.r.source;
        if let Some(present) = statements.iter().find(|s| source.contains(s.as_str())) {
            return self.r.conflict(act.node, Conflict::AlreadyImported(present.to_string()));
        }
        let text = statements.join("\n");
        if let Some(last) = self.r.matches(IMPORTS).iter().map(|m| m.range.end).max() {
            return self.r.edit(act, Span::empty(last), format!("\n{text}"));
        }
        let first = self.r.matches(TOP_STATEMENTS).iter().map(|m| m.range).min_by_key(|r| r.start);
        match first {
            Some(first) if is_docstring(&source[first]) => {
                self.r.edit(act, Span::empty(first.end), format!("\n\n{text}"));
            }
            Some(first) => {
                let at = line_start(source, first.start);
                self.r.edit(act, Span::empty(at), format!("{text}\n\n"));
            }
            None => self.r.conflict(act.node, Conflict::NoStatementToImportAbove),
        }
    }

    /// The statements directly in the node's block.
    fn statements(&self, id: NodeId) -> Vec<Span> {
        let mut statements: Vec<Span> =
            self.r.within(id, "statements").into_iter().map(|m| m.range).collect();
        statements.dedup();
        statements
    }

    /// Code at the start of the node's block, after a definition's
    /// docstring, or at its end.
    fn insert_in_block(&mut self, act: ActionId, code: &Code, at_start: bool) {
        if self.r.span(act.node).is_none() {
            return;
        }
        let statements = self.statements(act.node);
        let (Some(first), Some(last)) = (statements.first(), statements.last()) else {
            return self.r.conflict(act.node, Conflict::NoBlock);
        };
        let (anchor, after) = match at_start {
            true => (*first, self.is_definition(act.node) && is_docstring(&self.r.source[*first])),
            false => (*last, true),
        };
        let (range, text) = beside(self.r.source, anchor, code, after);
        self.r.edit(act, range, text);
    }

    fn is_definition(&self, id: NodeId) -> bool {
        matches!(self.r.graph.nodes[id].kind, Kind::PyFunction | Kind::PyMethod | Kind::PyType)
    }

    /// The statement a scope's insertions go around: its own, or the
    /// innermost statement holding it.
    fn statement_of(&self, id: NodeId) -> Option<Span> {
        match self.r.graph.nodes[id].kind {
            Kind::PyCall | Kind::PyAssignment => self.r.enclosing_statement(id),
            _ => self.r.span(id),
        }
    }

    fn insert_around(&mut self, act: ActionId, code: &Code, after: bool) {
        if self.is_definition(act.node) {
            return self.insert_beside_definition(act, code, after);
        }
        let statement = self.statement_of(act.node);
        self.r.insert_around(act, statement, code, after);
    }

    /// Definitions before or after the definition, set apart as PEP 8 sets
    /// them: by two blank lines at the top level, one in a class.
    fn insert_beside_definition(&mut self, act: ActionId, code: &Code, after: bool) {
        let Some(found) = self.r.span(act.node) else {
            return;
        };
        let source = self.r.source;
        let indent = line_indent(source, found.start);
        let blank = if indent.is_empty() { "\n\n" } else { "\n" };
        let code = code.indented(indent);
        if after {
            let end = line_end(source, found.end);
            self.r.edit_beside(act, Span::empty(end), format!("\n{blank}{code}"));
        } else {
            let at = definition_start(source, found.start);
            self.r.edit_beside(act, Span::empty(at), format!("{code}\n{blank}"));
        }
    }

    fn add_decorator(&mut self, act: ActionId, decorator: &str) {
        let Some(found) = self.r.span(act.node) else {
            return;
        };
        let at = line_start(self.r.source, found.start);
        let indent = line_indent(self.r.source, found.start);
        self.r.edit_beside(act, Span::empty(at), format!("{indent}{decorator}\n"));
    }

    fn replace_statement(&mut self, act: ActionId, code: Option<&Code>) {
        if let Some(statement) = self.statement_of(act.node) {
            self.r.replace_statement(act, statement, code);
        }
    }

    fn extend_condition(&mut self, act: ActionId, joint: &str, clause: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let condition = found.captures["CONDITION"];
        // Either side binding looser than `joint` is parenthesised.
        let loose = |text: &str| {
            let words: Vec<&str> = text.split_whitespace().collect();
            words.contains(&"if")
                || words.contains(&"lambda")
                || (joint == "and" && words.contains(&"or"))
        };
        let clause = if loose(clause) { format!("({clause})") } else { clause.to_owned() };
        let existing = &self.r.source[condition];
        if loose(existing) {
            self.r.edit(act, condition, format!("({existing}) {joint} {clause}"));
        } else {
            self.r.edit(act, Span::empty(condition.end), format!(" {joint} {clause}"));
        }
    }

    fn elements(&self, region: Span) -> Vec<Span> {
        list_elements_in(self.r.source, region, "#")
    }

    fn add_argument(&mut self, act: ActionId, argument: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let region = found.captures["ARGS"].inside();
        let (range, text) = match self.elements(region).last() {
            Some(last) => append_to_list(self.r.source, *last, &[argument.to_owned()]),
            None => (Span::empty(region.start), argument.to_owned()),
        };
        self.r.edit(act, range, text);
    }

    /// The elements of the list, tuple, set or dict the node holds.
    fn list(&mut self, id: NodeId) -> Option<List> {
        let value = self.r.single(id)?.captures["VALUE"];
        if !self.r.source[value].starts_with(['[', '(', '{']) {
            self.r.conflict(id, Conflict::NotCollection);
            return None;
        }
        let region = value.inside();
        Some(List { region, elements: self.elements(region) })
    }

    /// Elements at the start of the list, before the comments opening it,
    /// as those describe its first elements.
    fn prepend_elements(&mut self, act: ActionId, added: &[String]) {
        let Some(list) = self.list(act.node) else {
            return;
        };
        let text = &self.r.source[list.region];
        if !text.contains('\n') {
            let rest = if text.trim().is_empty() { "" } else { ", " };
            let text = format!("{}{rest}", added.join(", "));
            return self.r.edit(act, Span::empty(list.region.start), text);
        }
        let first_line = text[1..]
            .lines()
            .map(str::trim_end)
            .find(|l| !l.trim().is_empty())
            .map_or(String::new(), |l| l[..l.len() - l.trim_start().len()].to_owned());
        let lines: String = added.iter().map(|e| format!("\n{first_line}{e},")).collect();
        self.r.edit(act, Span::empty(list.region.start), lines);
    }

    /// Entries after the pair, their later lines at its indent.
    fn insert_entries_after(&mut self, act: ActionId, entries: &[String]) {
        let Some(found) = self.r.span(act.node) else {
            return;
        };
        let indent = line_indent(self.r.source, found.start);
        let entries: Vec<String> =
            entries.iter().map(|e| indent_lines(e, indent).trim_start().to_owned()).collect();
        let (range, text) = append_to_list(self.r.source, found, &entries);
        self.r.edit_beside(act, range, text);
    }

    fn plan(&mut self, id: NodeId) {
        let node = &self.r.graph.nodes[id];
        for (index, action) in node.actions.iter().enumerate() {
            let act = ActionId::new(id, index);
            match action {
                _ if action.is_shared() => {}
                Action::InlineOverride(file) => self.inline_override(act, file.as_deref()),
                Action::AddImports(statements) => self.add_imports(act, statements),
                Action::Prepend(code) => self.insert_in_block(act, code, true),
                Action::Append(blocks) => {
                    for code in blocks {
                        self.insert_in_block(act, code, false);
                    }
                }
                Action::InsertBefore(code) => self.insert_around(act, code, false),
                Action::InsertAfter(code) => self.insert_around(act, code, true),
                Action::AddDecorator(decorator) => self.add_decorator(act, decorator),
                Action::ReplaceStatement(code) => self.replace_statement(act, Some(code)),
                Action::Remove => self.replace_statement(act, None),
                Action::AddOr(clause) => self.extend_condition(act, "or", clause),
                Action::AddAnd(clause) => self.extend_condition(act, "and", clause),
                Action::AddArgument(argument) => self.add_argument(act, argument),
                Action::ReplaceCallee(callee) => {
                    if let Some(found) = self.r.single(id) {
                        self.r.edit(act, found.captures["CALLEE"], callee.clone());
                    }
                }
                Action::SetValue(value) => {
                    if let Some(found) = self.r.single(id) {
                        self.r.edit(act, found.captures["VALUE"], value.clone());
                    }
                }
                Action::PrependElements(added) => self.prepend_elements(act, added),
                Action::AppendElements(added) => {
                    if let Some(list) = self.list(id) {
                        self.r.append_elements(act, &list, added);
                    }
                }
                Action::RemoveElements(names) => {
                    if let Some(list) = self.list(id) {
                        self.r.remove_elements(act, &list, names);
                    }
                }
                Action::ReplaceElements(replaced) => {
                    if let Some(list) = self.list(id) {
                        self.r.replace_elements(act, &list, replaced);
                    }
                }
                Action::InsertElementsAfter(entries) => self.insert_entries_after(act, entries),
                // Resolved by `text`, once the scopes are bound.
                Action::Regex { .. } => {}
                _ => unreachable!("declare only builds valid Python actions"),
            }
        }
    }
}

/// Records, on a resolution of `file`, what each Python node matched in
/// `source` and the edits its actions make.
pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let nodes: Vec<NodeId> = graph
        .file_nodes(file)
        .into_iter()
        .filter(|&id| !graph.nodes[id].kind.is_shared())
        .collect();
    let mut rules = vec![
        Rule::new(MAIN_GUARD, main_guard()),
        Rule::new(
            IMPORTS,
            json!({"any": kinds(&["import_statement", "import_from_statement"]), "inside": {"kind": "module"}}),
        ),
        Rule::new(TOP_STATEMENTS, json!({"any": statement_kinds(), "inside": {"kind": "module"}})),
    ];
    for &id in &nodes {
        let node = &graph.nodes[id];
        if matches!(node.kind, Kind::PyOverride | Kind::PyImports) {
            continue;
        }
        rules.push(scope_rule(graph, id));
        match node.kind {
            Kind::PyType
            | Kind::PyFunction
            | Kind::PyMethod
            | Kind::PyCondition
            | Kind::PyMainGuard => rules.push(statements_rule(graph, id)),
            Kind::PyCall | Kind::PyAssignment => rules.push(statement_rule(graph, id)),
            _ => {}
        }
    }
    let found = ast_grep.scan(LANGUAGE, &rules, source)?;
    let mut py = Py { r: Resolver::new(graph, source, &found) };
    for &id in &nodes {
        match graph.nodes[id].kind {
            Kind::PyOverride | Kind::PyImports => py.r.bind_file(id),
            _ => py.r.bind(id, |_| true),
        }
    }
    for &id in &nodes {
        py.plan(id);
    }
    Ok(py.r.resolution)
}
