// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Python vocabulary: bindings and edits, recorded on the graph.

use std::ops::Range;

use anyhow::Result;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Match, Matches, Rule};
use crate::code::{
    append_to_list, beside, collapse, element_removal, line_start, list_elements_in, removal,
    replacement, spaced,
};
use crate::decl::{Action, Kind};
use crate::edit::{indent_lines, line_indent};
use crate::graph::{Edit, Graph, NodeId, Resolution};
use crate::language::Language;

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
    Rule::new(&format!("node_{id}"), rule)
}

/// The statements directly in the node's block: its body, or the branch
/// of an `if`.
fn statements_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &format!("node_{id}_statements"),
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
    Rule::new(&format!("node_{id}_statement"), json!({"any": statement_kinds(), "has": construct}))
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

    fn within(&self, id: NodeId, rule: &str) -> Vec<Range<usize>> {
        let Some(found) = self.single(id) else {
            return Vec::new();
        };
        let range = found.range.clone();
        let mut inner: Vec<Range<usize>> = self
            .matches(&format!("node_{id}_{rule}"))
            .iter()
            .map(|m| m.range.clone())
            .filter(|r| range.start <= r.start && r.end <= range.end)
            .collect();
        inner.sort_by_key(|r| r.start);
        inner.dedup();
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

    fn inline_override(&mut self, id: NodeId, index: usize, file: Option<&str>) {
        let call = inline_call(file);
        let marker = match file {
            Some(_) => call.as_str(),
            None => "inline_chromium_src_override",
        };
        if self.source.contains(marker) {
            self.conflict(id, "the file already loads its override".to_owned());
            return;
        }
        // Before the last guard, so the override applies before `main()`
        // runs; at the end of a file without one.
        let snippet = format!("{SYS_PATH}\n{call}\n");
        let source = self.source;
        let (at, text) = match self.matches(MAIN_GUARD).last() {
            Some(guard) => (guard.range.start, snippet),
            None if source.is_empty() || source.ends_with('\n') => (source.len(), snippet),
            None => (source.len(), format!("\n{snippet}")),
        };
        self.edit(id, index, at..at, text);
    }

    /// Statements after the last top-level import, or ahead of the first
    /// statement but a docstring.
    fn add_imports(&mut self, id: NodeId, index: usize, statements: &[String]) {
        if let Some(present) = statements.iter().find(|s| self.source.contains(s.as_str())) {
            self.conflict(id, format!("`{present}` is already imported"));
            return;
        }
        let text = statements.join("\n");
        if let Some(last) = self.matches(IMPORTS).iter().map(|m| m.range.end).max() {
            self.edit(id, index, last..last, format!("\n{text}"));
            return;
        }
        let first =
            self.matches(TOP_STATEMENTS).iter().map(|m| m.range.clone()).min_by_key(|r| r.start);
        match first {
            Some(first) if is_docstring(&self.source[first.clone()]) => {
                self.edit(id, index, first.end..first.end, format!("\n\n{text}"));
            }
            Some(first) => {
                let at = line_start(self.source, first.start);
                self.edit(id, index, at..at, format!("{text}\n\n"));
            }
            None => self.conflict(id, "the file has no statement to import above".to_owned()),
        }
    }

    /// Code at the start of the node's block, after a definition's
    /// docstring, or at its end.
    fn insert_in_block(&mut self, id: NodeId, index: usize, code: &str, at_start: bool) {
        if self.single(id).is_none() {
            return;
        }
        let statements = self.within(id, "statements");
        let (Some(first), Some(last)) = (statements.first(), statements.last()) else {
            self.conflict(id, "has no block".to_owned());
            return;
        };
        let definition =
            matches!(self.graph.nodes[id].kind, Kind::PyFunction | Kind::PyMethod | Kind::PyType);
        let (anchor, after) = match at_start {
            true => (first.clone(), definition && is_docstring(&self.source[first.clone()])),
            false => (last.clone(), true),
        };
        let (range, text) = beside(self.source, &anchor, code, after);
        self.edit(id, index, range, text);
    }

    /// The statement a scope's insertions go around: its own, or the
    /// innermost statement holding it.
    fn statement_of(&self, id: NodeId) -> Option<Range<usize>> {
        let found = self.single(id)?.range.clone();
        if !matches!(self.graph.nodes[id].kind, Kind::PyCall | Kind::PyAssignment) {
            return Some(found);
        }
        self.matches(&format!("node_{id}_statement"))
            .iter()
            .map(|m| m.range.clone())
            .filter(|r| r.start <= found.start && found.end <= r.end)
            .min_by_key(|r| r.end - r.start)
    }

    fn insert_around(&mut self, id: NodeId, index: usize, code: &str, after: bool) {
        if matches!(self.graph.nodes[id].kind, Kind::PyFunction | Kind::PyMethod | Kind::PyType) {
            return self.insert_beside_definition(id, index, code, after);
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

    /// Definitions before or after the definition, set apart as PEP 8 sets
    /// them: by two blank lines at the top level, one in a class.
    fn insert_beside_definition(&mut self, id: NodeId, index: usize, code: &str, after: bool) {
        let Some(found) = self.single(id).map(|m| m.range.clone()) else {
            return;
        };
        let indent = line_indent(self.source, found.start).to_owned();
        let blank = if indent.is_empty() { "\n\n" } else { "\n" };
        let code = indent_lines(code, &indent);
        if after {
            let end = line_end(self.source, found.end);
            self.edit_beside(id, index, end..end, format!("\n{blank}{code}"));
        } else {
            let at = definition_start(self.source, found.start);
            self.edit_beside(id, index, at..at, format!("{code}\n{blank}"));
        }
    }

    fn add_decorator(&mut self, id: NodeId, index: usize, decorator: &str) {
        let Some(found) = self.single(id).map(|m| m.range.clone()) else {
            return;
        };
        let at = line_start(self.source, found.start);
        let indent = line_indent(self.source, found.start);
        self.edit_beside(id, index, at..at, format!("{indent}{decorator}\n"));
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

    fn extend_condition(&mut self, id: NodeId, index: usize, joint: &str, clause: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let condition = found.captures["CONDITION"].clone();
        // Either side binding looser than `joint` is parenthesised.
        let loose = |text: &str| {
            let words: Vec<&str> = text.split_whitespace().collect();
            words.contains(&"if")
                || words.contains(&"lambda")
                || (joint == "and" && words.contains(&"or"))
        };
        let clause = if loose(clause) { format!("({clause})") } else { clause.to_owned() };
        let existing = &self.source[condition.clone()];
        if loose(existing) {
            self.edit(id, index, condition, format!("({existing}) {joint} {clause}"));
        } else {
            self.edit(id, index, condition.end..condition.end, format!(" {joint} {clause}"));
        }
    }

    fn elements(&self, region: &Range<usize>) -> Vec<Range<usize>> {
        list_elements_in(self.source, region.clone(), "#")
    }

    fn add_argument(&mut self, id: NodeId, index: usize, argument: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let args = &found.captures["ARGS"];
        let region = args.start + 1..args.end - 1;
        match self.elements(&region).last() {
            Some(last) => {
                let (range, text) = append_to_list(self.source, last, &[argument.to_owned()]);
                self.edit(id, index, range, text);
            }
            None => self.edit(id, index, region.start..region.start, argument.to_owned()),
        }
    }

    fn replace_callee(&mut self, id: NodeId, index: usize, callee: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        self.edit(id, index, found.captures["CALLEE"].clone(), callee.to_owned());
    }

    /// The span of the elements of the list, tuple, set or dict the node
    /// holds.
    fn list_region(&mut self, id: NodeId) -> Option<Range<usize>> {
        let value = self.single(id)?.captures["VALUE"].clone();
        if !self.source[value.clone()].starts_with(['[', '(', '{']) {
            self.conflict(id, "is not a list, tuple, set or dict".to_owned());
            return None;
        }
        Some(value.start + 1..value.end - 1)
    }

    /// Elements at the start of the list, before the comments opening it,
    /// as those describe its first elements.
    fn prepend_elements(&mut self, id: NodeId, index: usize, added: &[String]) {
        let Some(region) = self.list_region(id) else {
            return;
        };
        let text = &self.source[region.clone()];
        if !text.contains('\n') {
            let rest = if text.trim().is_empty() { "" } else { ", " };
            self.edit(id, index, region.start..region.start, format!("{}{rest}", added.join(", ")));
            return;
        }
        let first_line = text[1..]
            .lines()
            .map(str::trim_end)
            .find(|l| !l.trim().is_empty())
            .map_or(String::new(), |l| l[..l.len() - l.trim_start().len()].to_owned());
        let lines: String = added.iter().map(|e| format!("\n{first_line}{e},")).collect();
        self.edit(id, index, region.start..region.start, lines);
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
        let elements = self.elements(&region);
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
        let elements = self.elements(&region);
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
        let elements = self.elements(&region);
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

    /// Entries after the pair, their later lines at its indent.
    fn insert_entries_after(&mut self, id: NodeId, index: usize, entries: &[String]) {
        let Some(found) = self.single(id).map(|m| m.range.clone()) else {
            return;
        };
        let indent = line_indent(self.source, found.start);
        let entries: Vec<String> =
            entries.iter().map(|e| indent_lines(e, indent).trim_start().to_owned()).collect();
        let (range, text) = append_to_list(self.source, &found, &entries);
        self.edit_beside(id, index, range, text);
    }

    fn plan(&mut self, id: NodeId) {
        let node = &self.graph.nodes[id];
        for (index, action) in node.actions.iter().enumerate() {
            if action.is_shared() {
                continue;
            }
            match action {
                Action::InlineOverride(file) => self.inline_override(id, index, file.as_deref()),
                Action::AddImports(statements) => self.add_imports(id, index, statements),
                Action::Prepend(code) => self.insert_in_block(id, index, code, true),
                Action::Append(blocks) => {
                    for code in blocks {
                        self.insert_in_block(id, index, code, false);
                    }
                }
                Action::InsertBefore(code) => self.insert_around(id, index, code, false),
                Action::InsertAfter(code) => self.insert_around(id, index, code, true),
                Action::AddDecorator(decorator) => self.add_decorator(id, index, decorator),
                Action::ReplaceStatement(code) => self.replace_statement(id, index, Some(code)),
                Action::Remove => self.replace_statement(id, index, None),
                Action::AddOr(clause) => self.extend_condition(id, index, "or", clause),
                Action::AddAnd(clause) => self.extend_condition(id, index, "and", clause),
                Action::AddArgument(argument) => self.add_argument(id, index, argument),
                Action::ReplaceCallee(callee) => self.replace_callee(id, index, callee),
                Action::SetValue(value) => {
                    if let Some(found) = self.single(id).cloned() {
                        self.edit(id, index, found.captures["VALUE"].clone(), value.clone());
                    }
                }
                Action::PrependElements(added) => self.prepend_elements(id, index, added),
                Action::AppendElements(added) => self.append_elements(id, index, added),
                Action::RemoveElements(names) => self.remove_elements(id, index, names),
                Action::ReplaceElements(replaced) => self.replace_elements(id, index, replaced),
                Action::InsertElementsAfter(entries) => {
                    self.insert_entries_after(id, index, entries)
                }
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
    let mut resolver = Resolver { graph, source, found: &found, resolution: Resolution::default() };
    for &id in &nodes {
        if matches!(graph.nodes[id].kind, Kind::PyOverride | Kind::PyImports) {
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
