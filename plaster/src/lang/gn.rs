// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The GN vocabulary: targets, templates, conditions and imports, matched
//! with the vendored ast-grep's `gn` grammar.
//!
//! The values added to one target are placed one after another, since where
//! one goes depends on where an earlier one went (a second value for a list
//! a first one opened is appended after it). Every placement is recorded as
//! an insertion into pristine upstream, as `sequence` describes.

pub mod lists;

use std::collections::HashMap;

use anyhow::Result;
use regex::Regex;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Match, Rule};
use crate::conflict::Conflict;
use crate::decl::{Action, Code, GnKind, GnValue, Kind, Qualifier};
use crate::graph::{ActionId, Edit, Graph, NodeId, Resolution};
use crate::language::Language;
use crate::lines::line_indent;
use crate::sequence::Sequence;
use crate::span::Span;

const LANGUAGE: Language = Language::Gn;
static IMPORT: std::sync::LazyLock<Regex> =
    std::sync::LazyLock::new(|| Regex::new(r"^import\s*\(").expect("valid"));

/// Replacements of upstream ranges.
type Edits = Vec<(Span, String)>;

/// What an action plans, or the conflict keeping it from applying.
type Planned<T> = std::result::Result<T, Conflict>;

/// A pattern no text matches, to switch off a branch of an `any`.
const NEVER: &str = r"\b\B";

fn exact(text: &str) -> String {
    format!("^{}$", regex::escape(text))
}

/// Where a target is declared: the name, the call declaring it (any, if
/// `kind` is `None`), and the `template()` it is declared in, if any.
#[derive(Clone)]
struct Scope {
    target: String,
    kind: Option<String>,
    template: Option<String>,
}

/// The `primary_expression` holding a target's `{ ... }`: tree-sitter-gn
/// does not attach the block to its call, so it follows the call instead.
fn body_holder(scope: &Scope) -> Value {
    let call = |function: &str, name: Value| {
        json!({"kind": "primary_expression", "has": {"kind": "call_expression", "all": [
            {"has": {"field": "function", "regex": function}},
            {"has": {"kind": "primary_expression", "any": name}},
        ]}})
    };
    let target = call(
        &scope.kind.as_deref().map_or(".".to_owned(), exact),
        json!([
            {"regex": exact(&format!("\"{}\"", scope.target))},
            {"regex": exact(&scope.target)},
        ]),
    );
    let template = call(
        "^template$",
        json!([{"regex": scope.template.as_deref().map_or(".".to_owned(), |t| exact(&format!("\"{t}\"")))}]),
    );
    let unscoped = if scope.template.is_some() { NEVER } else { "." };
    json!({
        "kind": "primary_expression",
        "follows": target,
        "any": [
            {"regex": unscoped},
            {"inside": {"kind": "block", "stopBy": "end", "inside": {
                "kind": "primary_expression", "follows": template,
            }}},
        ],
    })
}

fn body_rule(scope: &Scope) -> Value {
    json!({"kind": "block", "inside": body_holder(scope)})
}

/// The target's own assignments of `list`, with `=` or `+=`.
fn assignment_rule(scope: &Scope, list: &str) -> Value {
    json!({
        "kind": "assignment_statement",
        "any": [{"pattern": format!("{list} = $VALUE")}, {"pattern": format!("{list} += $VALUE")}],
        "inside": {"kind": "block", "inside": body_holder(scope)},
    })
}

/// The bodies of the `if`s the target declares directly whose condition
/// `condition` (a regex) matches, capturing the condition.
fn condition_rule(scope: &Scope, condition: &str) -> Value {
    json!({
        "kind": "block",
        "inside": {
            "kind": "if_statement",
            "has": {"field": "condition", "regex": condition, "pattern": "$CONDITION"},
            "inside": {"kind": "block", "inside": body_holder(scope)},
        },
    })
}

/// The block of a condition: directly in its target, or anywhere within
/// its template, condition or file. Only the node's own rule captures its
/// condition, as ast-grep unifies captures of one name.
fn condition_block_rule(graph: &Graph, id: NodeId, capture: bool) -> Value {
    let node = &graph.nodes[id];
    let condition = crate::code::spaced(&node.name);
    let parent = node.parent.map(|p| (p, graph.nodes[p].kind));
    if let Some((target, Kind::Gn(GnKind::Target))) = parent {
        let mut rule = condition_rule(&scope_of(graph, target), &condition);
        if !capture {
            rule["inside"]["has"]["pattern"] = json!("$_");
        }
        return rule;
    }
    let mut has = json!({"field": "condition", "regex": condition});
    if capture {
        has["pattern"] = json!("$CONDITION");
    }
    let mut if_statement = json!({"kind": "if_statement", "has": has});
    if let Some((parent, kind)) = parent {
        let mut owner = match kind {
            Kind::Gn(GnKind::Template) => template_rule(&graph.nodes[parent].name),
            _ => condition_block_rule(graph, parent, false),
        };
        owner["stopBy"] = json!("end");
        if_statement["inside"] = owner;
    }
    json!({"kind": "block", "inside": if_statement})
}

/// The call declaring a target, capturing the function it calls.
fn target_call_rule(scope: &Scope) -> Value {
    json!({"kind": "primary_expression", "has": {"kind": "call_expression", "all": [
        {"has": {"field": "function", "pattern": "$FUNCTION", "regex": scope.kind.as_deref().map_or(".".to_owned(), exact)}},
        {"has": {"kind": "primary_expression", "any": [
            {"regex": exact(&format!("\"{}\"", scope.target))},
            {"regex": exact(&scope.target)},
        ]}},
    ]}})
}

fn template_rule(name: &str) -> Value {
    json!({"kind": "block", "inside": {"kind": "primary_expression", "follows": {
        "kind": "primary_expression", "has": {"kind": "call_expression", "all": [
            {"has": {"field": "function", "regex": "^template$"}},
            {"has": {"kind": "primary_expression", "regex": exact(&format!("\"{name}\""))}},
        ]},
    }}})
}

/// The file's last `import()`.
fn last_import_rule() -> Value {
    json!({
        "kind": "import_statement",
        "inside": {"kind": "source_file"},
        "nthChild": {"position": 1, "reverse": true, "ofRule": {"kind": "import_statement"}},
    })
}

/// The file's first statement, which an import goes above.
fn first_statement_rule() -> Value {
    let statement = json!([
        {"kind": "import_statement"}, {"kind": "if_statement"}, {"kind": "foreach_statement"},
        {"kind": "assignment_statement"}, {"kind": "primary_expression"},
        {"kind": "binary_expression"}, {"kind": "unary_expression"},
    ]);
    json!({
        "any": statement,
        "inside": {"kind": "source_file"},
        "nthChild": {"position": 1, "ofRule": {"any": statement}},
    })
}

fn scan(
    ast_grep: &AstGrep,
    rules: &[(&str, Value)],
    text: &str,
) -> Result<HashMap<String, Vec<Match>>> {
    let rules: Vec<Rule> = rules.iter().map(|(id, rule)| Rule::new(id, rule.clone())).collect();
    ast_grep.scan(LANGUAGE, &rules, text)
}

/// The offset of the line break ending the line before the one holding the
/// block's closing brace: where a statement closing the block goes.
fn before_closing_line(text: &str, block: &Match) -> usize {
    let close = block.range.end - 1;
    text[..close].rfind('\n').unwrap_or(close)
}

/// Where values for a list go in a target.
#[derive(Clone, PartialEq)]
enum Placement {
    /// After the list's assignment, or in a new one opening the body.
    Assignment,
    /// At the end of the body, for a list defined elsewhere, e.g. by
    /// `set_defaults`.
    End,
    /// In the target's `if (condition)` block, or a new one after the list's
    /// assignment.
    Condition(String),
}

/// What a step adds to a target.
enum Addition {
    /// Values for one list, placed together, in order.
    Values {
        /// The list.
        list: String,
        /// Its values, as GN writes them.
        values: Vec<String>,
        /// Where they go.
        placement: Placement,
    },
    /// Code at the end of the body, for `append`.
    Code(Code),
}

/// What one scope's actions add to its target, placed at once.
struct Step {
    owner: NodeId,
    actions: Vec<usize>,
    addition: Addition,
}

/// `list += value` for each value, a line each at `indent`.
fn appends(list: &str, values: &[String], indent: &str) -> String {
    values.iter().map(|value| format!("\n{indent}{list} += {value}")).collect()
}

impl Step {
    /// Records `text` at `at` as made by every action of the step.
    fn insert(&self, sequence: &mut Sequence, at: usize, text: &str) {
        sequence.insert(at, text, ActionId::new(self.owner, self.actions[0]));
        for &index in &self.actions[1..] {
            sequence.insert(at, "", ActionId::new(self.owner, index));
        }
    }
}

/// Places one step, in `working`, recording it in `sequence`. A reason it
/// cannot be placed is returned instead.
fn place(
    ast_grep: &AstGrep,
    working: &str,
    scope: &Scope,
    step: &Step,
    sequence: &mut Sequence,
) -> Result<Option<Conflict>> {
    let (list, values, placement) = match &step.addition {
        Addition::Code(code) => {
            let found = scan(ast_grep, &[("body", body_rule(scope))], working)?;
            // The graph reports a target that is not declared exactly once.
            if let Some([body]) = found.get("body").map(Vec::as_slice) {
                let indent = format!("{}  ", line_indent(working, body.range.end - 1));
                let text = format!("\n{}", code.indented(&indent));
                step.insert(sequence, before_closing_line(working, body), &text);
            }
            return Ok(None);
        }
        Addition::Values { list, values, placement } => (list.as_str(), values, placement),
    };
    let mut rules = vec![("body", body_rule(scope)), ("assignment", assignment_rule(scope, list))];
    match placement {
        Placement::Condition(condition) => {
            rules.push(("condition", condition_rule(scope, &exact(condition))))
        }
        Placement::Assignment | Placement::End => {
            rules.push(("conditions", condition_rule(scope, ".")))
        }
    }
    let found = scan(ast_grep, &rules, working)?;
    let none = Vec::new();
    let get = |id: &str| found.get(id).unwrap_or(&none);
    let [body] = get("body").as_slice() else {
        return Ok(None);
    };
    let assignment = get("assignment").first();
    match placement {
        Placement::Condition(condition) => {
            if let Some(block) = get("condition").first() {
                let indent = line_indent(working, block.range.end - 1);
                let at = before_closing_line(working, block);
                step.insert(sequence, at, &appends(list, values, &format!("{indent}  ")));
                return Ok(None);
            }
            let Some(assignment) = assignment else {
                let (condition, list) = (condition.clone(), list.to_owned());
                return Ok(Some(Conflict::NoConditionOrAssignment { condition, list }));
            };
            let indent = line_indent(working, assignment.range.start);
            let inner = appends(list, values, &format!("{indent}  "));
            let text = format!("\n{indent}if ({condition}) {{{inner}\n{indent}}}");
            step.insert(sequence, assignment.range.end, &text);
        }
        Placement::End => {
            let indent = line_indent(working, body.range.end - 1);
            let text = appends(list, values, &format!("{indent}  "));
            step.insert(sequence, before_closing_line(working, body), &text);
        }
        Placement::Assignment => {
            if let Some(assignment) = assignment {
                let indent = line_indent(working, assignment.range.start);
                step.insert(sequence, assignment.range.end, &appends(list, values, indent));
                return Ok(None);
            }
            // Creating the list where only a conditional assigns it would
            // apply the values in every configuration.
            let assigns = Regex::new(&format!(r"(?m)^\s*{}\s*[-+]?=", regex::escape(list)))?;
            if get("conditions").iter().any(|b| assigns.is_match(&working[b.range])) {
                return Ok(Some(Conflict::AssignedInConditional(list.to_owned())));
            }
            let indent = format!("{}  ", line_indent(working, body.range.end - 1));
            let (first, rest) = values.split_first().expect("a step has values");
            let rest: String =
                rest.iter().map(|value| format!("\n{indent}{list} += {value}")).collect();
            let text = format!("\n{indent}{list} = {first}{rest}");
            step.insert(sequence, body.range.start + 1, &text);
        }
    }
    Ok(None)
}

/// The statements directly in a target's body.
fn statements_rule(scope: &Scope) -> Value {
    json!({
        "any": [
            {"kind": "assignment_statement"}, {"kind": "if_statement"},
            {"kind": "foreach_statement"}, {"kind": "primary_expression"},
        ],
        "inside": {"kind": "block", "inside": body_holder(scope)},
    })
}

static ASSIGNED: std::sync::LazyLock<Regex> =
    std::sync::LazyLock::new(|| Regex::new(r"(?m)^\s*(\w+)\s*[-+]?=").expect("valid"));

/// The style guide's order of a statement in a target: its attribute's, or
/// for a conditional, the one attribute it assigns (last if several).
fn statement_order(text: &str) -> Option<u32> {
    if text.starts_with("if") {
        let mut names: Vec<&str> = ASSIGNED
            .captures_iter(text)
            .map(|c| c.get(1).expect("its one group").as_str())
            .collect();
        names.sort();
        names.dedup();
        return match names.as_slice() {
            [] => None,
            [name] => lists::attribute_order(name),
            _ => Some(u32::MAX),
        };
    }
    let name = text.split(['=', '+', '-']).next()?.trim();
    lists::attribute_order(name)
}

/// A list, as `gn format` writes it at `indent`.
fn render_list(items: &[String], indent: &str) -> String {
    match items {
        [] => "[]".to_owned(),
        [item] => format!("[ {item} ]"),
        items => {
            let lines: String = items.iter().map(|i| format!("{indent}  {i},\n")).collect();
            format!("[\n{lines}{indent}]")
        }
    }
}

/// `gn edit add` moves a value to `public_deps` out of `deps`, and to
/// `public` out of `sources`: the edits removing `tokens` from the target's
/// own assignments of that list.
fn moved_out(
    ast_grep: &AstGrep,
    source: &str,
    scope: &Scope,
    list: &str,
    tokens: &[String],
) -> Result<Vec<(Span, String)>> {
    let from = match list {
        "public_deps" => "deps",
        "public" => "sources",
        _ => return Ok(Vec::new()),
    };
    let found = scan(ast_grep, &[("from", assignment_rule(scope, from))], source)?;
    let mut edits = Vec::new();
    for assignment in found.get("from").into_iter().flatten() {
        let Some(span) = lists::first_list(&source[assignment.range]) else {
            continue;
        };
        let span = span.shifted(assignment.range.start);
        let parsed = lists::items(&source[span]);
        if !parsed.items.iter().any(|item| tokens.contains(item)) {
            continue;
        }
        if !source[span].contains('\n') {
            let kept: Vec<String> =
                parsed.items.into_iter().filter(|i| !tokens.contains(i)).collect();
            let indent = line_indent(source, assignment.range.start);
            edits.push((span, render_list(&kept, indent)));
            continue;
        }
        // A list left with one item, or none, is written on one line.
        let kept: Vec<String> =
            parsed.items.iter().filter(|i| !tokens.contains(i)).cloned().collect();
        if kept.len() <= 1 {
            let indent = line_indent(source, assignment.range.start);
            edits.push((span, render_list(&kept, indent)));
            continue;
        }
        // Otherwise the lines naming a moved value go, line breaks included.
        let mut offset = span.start;
        for line in source[span].split_inclusive('\n') {
            let item = line.trim().trim_end_matches(',').trim();
            if tokens.iter().any(|t| t == item) {
                edits.push((Span::new(offset, offset + line.len()), String::new()));
            }
            offset += line.len();
        }
    }
    Ok(edits)
}

/// Inserts `values` into `list` in the target, as `gn edit add` does.
/// Returns the edits, or why it cannot.
fn insert_values(
    ast_grep: &AstGrep,
    source: &str,
    scope: &Scope,
    list: &str,
    values: &[String],
) -> Result<Planned<Edits>> {
    let rules = [
        ("body", body_rule(scope)),
        ("assignment", assignment_rule(scope, list)),
        ("conditions", condition_rule(scope, ".")),
        ("statements", statements_rule(scope)),
    ];
    let found = scan(ast_grep, &rules, source)?;
    let none = Vec::new();
    let get = |id: &str| found.get(id).unwrap_or(&none);
    let [body] = get("body").as_slice() else {
        return Ok(Ok(Vec::new()));
    };
    let sort = lists::sort_of(list);
    let mut tokens: Vec<String> = values.iter().map(|v| lists::token(sort, v)).collect();

    let Some(assignment) = get("assignment").first() else {
        let assigns = Regex::new(&format!(r"(?m)^\s*{}\s*[-+]?=", regex::escape(list)))?;
        if get("conditions").iter().any(|b| assigns.is_match(&source[b.range])) {
            return Ok(Err(Conflict::AssignedInConditionalForGnEdit(list.to_owned())));
        }
        // A new assignment, where the style guide orders it.
        if sort != lists::Sort::None {
            tokens.sort_by(|a, b| lists::compare(sort, a, b));
        }
        let indent = format!("{}  ", line_indent(source, body.range.end - 1));
        let value = render_list(&tokens, &indent);
        return Ok(Ok(vec![new_statement(source, body, get("statements"), list, &value)]));
    };

    let mut edits = moved_out(ast_grep, source, scope, list, &tokens)?;
    let text = &source[assignment.range];
    let Some(span) = lists::first_list(text) else {
        return Ok(Err(Conflict::NotListLiteral(list.to_owned())));
    };
    let span = span.shifted(assignment.range.start);
    let parsed = lists::items(&source[span]);
    if let Some(present) = tokens.iter().find(|t| parsed.items.contains(t)) {
        return Ok(Err(Conflict::AlreadyInList { value: present.clone(), list: list.to_owned() }));
    }
    let sorts = sort != lists::Sort::None && parsed.sortable;
    if sorts {
        tokens.sort_by(|a, b| lists::compare(sort, a, b));
    }
    let indent = line_indent(source, assignment.range.start);

    if !source[span].contains('\n') {
        // A one-line list gaining an item is written one item per line.
        let mut items = parsed.items.clone();
        items.extend(tokens);
        if sorts {
            items.sort_by(|a, b| lists::compare(sort, a, b));
        }
        edits.push((span, render_list(&items, indent)));
        return Ok(Ok(edits));
    }

    // Each item's line, and the line closing the list.
    let mut lines = Vec::new();
    let mut offset = span.start;
    for line in source[span].split_inclusive('\n') {
        lines.push((offset, line));
        offset += line.len();
    }
    let item_lines: Vec<(usize, &str)> = lines[1..lines.len() - 1]
        .iter()
        .filter(|(_, line)| !line.trim().is_empty() && !line.trim().starts_with('#'))
        .copied()
        .collect();
    let close = lines.last().map_or(span.end - 1, |(offset, _)| *offset);
    let item_indent = item_lines
        .first()
        .map(|(_, line)| line[..line.len() - line.trim_start().len()].to_owned())
        .unwrap_or_else(|| format!("{indent}  "));
    for token in tokens {
        let at = if sorts {
            item_lines
                .iter()
                .enumerate()
                .skip(parsed.last_group)
                .find(|(_, (_, line))| {
                    let item = line.trim().trim_end_matches(',').trim();
                    lists::compare(sort, item, &token) == std::cmp::Ordering::Greater
                })
                .map_or(close, |(_, (offset, _))| *offset)
        } else {
            close
        };
        let line = format!("{item_indent}{token},\n");
        match edits.iter_mut().find(|(range, _)| range.start == at) {
            Some((_, text)) => text.push_str(&line),
            None => edits.push((Span::empty(at), line)),
        }
    }
    Ok(Ok(edits))
}

/// A new statement in the target, placed where the style guide orders its
/// attribute: before the first statement ordered at or after it, or last.
fn new_statement(
    source: &str,
    body: &Match,
    statements: &[Match],
    name: &str,
    value: &str,
) -> (Span, String) {
    let indent = format!("{}  ", line_indent(source, body.range.end - 1));
    let statement = format!("{name} = {value}");
    let order = lists::attribute_order(name);
    let before = order.and_then(|order| {
        statements.iter().find(|s| statement_order(&source[s.range]).is_some_and(|o| o >= order))
    });
    match before {
        Some(next) => {
            let at = source[..next.range.start].rfind('\n').map_or(0, |i| i + 1);
            (Span::empty(at), format!("{indent}{statement}\n"))
        }
        None => {
            let at = before_closing_line(source, body);
            (Span::empty(at), format!("\n{indent}{statement}"))
        }
    }
}

/// A set value as `gn format` writes it in `{indent}{name} = ...`: a list
/// of one stays on one line unless that passes 80 columns.
fn render_value(value: &GnValue, indent: &str, name: &str) -> String {
    match value {
        GnValue::Scalar(text) => text.clone(),
        GnValue::List(items) => {
            let one_line = render_list(items, indent);
            if items.len() == 1 && indent.len() + name.len() + 3 + one_line.len() > 80 {
                format!("[\n{indent}  {},\n{indent}]", items[0])
            } else {
                one_line
            }
        }
    }
}

/// Sets `name` in the target, as `gn edit set` does: the first
/// unconditional assignment's value is replaced, or a new one added.
fn set_attribute(
    ast_grep: &AstGrep,
    source: &str,
    scope: &Scope,
    name: &str,
    value: &GnValue,
) -> Result<Planned<(Span, String)>> {
    let rules = [
        ("body", body_rule(scope)),
        ("assignment", assignment_rule(scope, name)),
        ("statements", statements_rule(scope)),
    ];
    let found = scan(ast_grep, &rules, source)?;
    let none = Vec::new();
    let get = |id: &str| found.get(id).unwrap_or(&none);
    let [body] = get("body").as_slice() else {
        return Ok(Err(Conflict::TargetNotDeclaredOnce));
    };
    let Some(assignment) = get("assignment").first() else {
        let indent = format!("{}  ", line_indent(source, body.range.end - 1));
        let rendered = render_value(value, &indent, name);
        return Ok(Ok(new_statement(source, body, get("statements"), name, &rendered)));
    };
    let text = &source[assignment.range];
    let operator = text.find('=').expect("an assignment has `=`");
    let rest = &text[operator + 1..];
    let start = assignment.range.start + operator + 1 + (rest.len() - rest.trim_start().len());
    let indent = line_indent(source, assignment.range.start);
    let rendered = render_value(value, indent, name);
    if source[start..assignment.range.end] == rendered {
        return Ok(Err(Conflict::AlreadySet { name: name.to_owned(), value: rendered }));
    }
    Ok(Ok((Span::new(start, assignment.range.end), rendered)))
}

/// Removes `name`'s unconditional assignments from the target, as `gn edit
/// remove` does: each statement's line, and a blank line after it that
/// `gn format` would otherwise fold away.
fn remove_attribute(
    ast_grep: &AstGrep,
    source: &str,
    scope: &Scope,
    name: &str,
) -> Result<Planned<Edits>> {
    let rules =
        [("assignment", assignment_rule(scope, name)), ("conditions", condition_rule(scope, "."))];
    let found = scan(ast_grep, &rules, source)?;
    let assigns = Regex::new(&format!(r"(?m)^\s*{}\s*[-+]?=", regex::escape(name)))?;
    if found.get("conditions").into_iter().flatten().any(|b| assigns.is_match(&source[b.range])) {
        return Ok(Err(Conflict::AlsoAssignedInConditional(name.to_owned())));
    }
    let mut edits = Vec::new();
    for assignment in found.get("assignment").into_iter().flatten() {
        let start = source[..assignment.range.start].rfind('\n').map_or(0, |i| i + 1);
        let mut end = source[assignment.range.end..]
            .find('\n')
            .map_or(source.len(), |i| assignment.range.end + i + 1);
        let previous = source[..start.saturating_sub(1)].rsplit('\n').next().unwrap_or("");
        let next_blank = source[end..].starts_with('\n');
        if next_blank && (previous.trim().is_empty() || previous.trim_end().ends_with('{')) {
            end += 1;
        }
        edits.push((Span::new(start, end), String::new()));
    }
    Ok(Ok(edits))
}

fn scope_of(graph: &Graph, id: NodeId) -> Scope {
    let node = &graph.nodes[id];
    Scope {
        target: node.name.clone(),
        kind: match &node.qualifier {
            Some(Qualifier::TargetType(kind)) => Some(kind.clone()),
            _ => None,
        },
        template: node
            .parent
            .filter(|&p| graph.nodes[p].kind == Kind::Gn(GnKind::Template))
            .map(|p| graph.nodes[p].name.clone()),
    }
}

/// Records, on a resolution of `file`, what each GN node matched in
/// `source` and the edits its actions make.
pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let mut resolution = Resolution::default();
    // The file's GN scopes; regexes and text scopes are resolved elsewhere.
    let scopes: Vec<(NodeId, GnKind)> = graph
        .file_nodes(file)
        .into_iter()
        .filter_map(|id| match graph.nodes[id].kind {
            Kind::Gn(kind) => Some((id, kind)),
            _ => None,
        })
        .collect();

    // Bind every scope against pristine upstream.
    let mut rules: Vec<(String, Value)> = Vec::new();
    for &(id, kind) in &scopes {
        let node = &graph.nodes[id];
        let rule = match kind {
            GnKind::Target => body_rule(&scope_of(graph, id)),
            GnKind::Template => template_rule(&node.name),
            GnKind::Condition => condition_block_rule(graph, id, true),
            GnKind::Variable if node.qualifier == Some(Qualifier::Imported) => last_import_rule(),
            GnKind::Variable => json!({
                "kind": "assignment_statement",
                "pattern": format!("{} = $VALUE", node.name),
                "inside": {"kind": "source_file"},
            }),
            GnKind::Imports => continue,
        };
        rules.push((format!("node_{id}"), rule));
    }
    let rule_refs: Vec<(&str, Value)> =
        rules.iter().map(|(id, r)| (id.as_str(), r.clone())).collect();
    let found = scan(ast_grep, &rule_refs, source)?;
    for &(id, kind) in &scopes {
        let ranges = match kind {
            GnKind::Imports => vec![Span::up_to(source.len())],
            _ => found
                .get(&format!("node_{id}"))
                .map(|m| m.iter().map(|m| m.range).collect())
                .unwrap_or_default(),
        };
        resolution.bindings.insert(id, ranges);
    }
    let bound_once = |resolution: &Resolution, id: NodeId| {
        resolution.bindings.get(&id).is_some_and(|b| b.len() == 1)
    };

    // Plan each top-level node's values in turn.
    for &(id, kind) in &scopes {
        let node = &graph.nodes[id];
        let mut sequence = Sequence::default();
        match kind {
            GnKind::Target => {
                if !bound_once(&resolution, id) {
                    continue;
                }
                let scope = scope_of(graph, id);
                // The target's own values, then each condition's: a step per
                // list, so a list's values stay together and in order.
                let mut steps: Vec<Step> = Vec::new();
                let mut add =
                    |owner: NodeId, index: usize, placement: Placement, list: &str, value: &str| {
                        for step in steps.iter_mut().filter(|s| s.owner == owner) {
                            if let Addition::Values { list: l, values, placement: p } =
                                &mut step.addition
                                && *l == list
                                && *p == placement
                            {
                                step.actions.push(index);
                                values.push(value.to_owned());
                                return;
                            }
                        }
                        let addition = Addition::Values {
                            list: list.to_owned(),
                            values: vec![value.to_owned()],
                            placement,
                        };
                        steps.push(Step { owner, actions: vec![index], addition });
                    };
                let mut code_steps = Vec::new();
                for (index, action) in node.actions.iter().enumerate() {
                    match action {
                        Action::AddToList { list, value } => {
                            add(id, index, Placement::Assignment, list, value)
                        }
                        Action::ExtendList { list, value } => {
                            add(id, index, Placement::End, list, value)
                        }
                        Action::AppendCode(code) => code_steps.push((index, code.clone())),
                        // On pristine upstream, after the steps below.
                        Action::InsertIntoList { .. }
                        | Action::SetAttribute { .. }
                        | Action::RemoveAttribute(_)
                        | Action::Retype(_)
                        | Action::Regex { .. } => {}
                        Action::Shared(_) => {}
                        _ => unreachable!("gn.target takes list and code actions"),
                    }
                }
                for &child in &node.children {
                    let child_node = &graph.nodes[child];
                    if child_node.kind != Kind::Gn(GnKind::Condition) {
                        continue;
                    }
                    for (index, action) in child_node.actions.iter().enumerate() {
                        // Its condition's own edits are planned with it.
                        if let Action::AddToList { list, value } = action {
                            let placement = Placement::Condition(child_node.name.clone());
                            add(child, index, placement, list, value);
                        }
                    }
                }
                // Code closes the body, after any values extending it.
                for (index, code) in code_steps {
                    steps.push(Step {
                        owner: id,
                        actions: vec![index],
                        addition: Addition::Code(code),
                    });
                }
                for step in &steps {
                    let working = sequence.render(source);
                    if let Some(conflict) = place(ast_grep, &working, &scope, step, &mut sequence)?
                    {
                        resolution.conflicts.push((step.owner, conflict));
                    }
                }
                // Values inserted into a list, a list at a time.
                let mut inserts: Vec<(String, Vec<usize>, Vec<String>)> = Vec::new();
                for (index, action) in node.actions.iter().enumerate() {
                    if let Action::InsertIntoList { list, value } = action {
                        match inserts.iter_mut().find(|(l, _, _)| l == list) {
                            Some((_, indices, values)) => {
                                indices.push(index);
                                values.push(value.clone());
                            }
                            None => inserts.push((list.clone(), vec![index], vec![value.clone()])),
                        }
                    }
                }
                let record =
                    |resolution: &mut Resolution, index: usize, range: Span, text: String| {
                        resolution.edits.push(Edit {
                            range,
                            text,
                            within: Some(id),
                            creates: None,
                            made_by: vec![ActionId::new(id, index)],
                        });
                    };
                for (index, action) in node.actions.iter().enumerate() {
                    match action {
                        Action::SetAttribute { name, value } => {
                            match set_attribute(ast_grep, source, &scope, name, value)? {
                                Ok((range, text)) => record(&mut resolution, index, range, text),
                                Err(conflict) => resolution.conflicts.push((id, conflict)),
                            }
                        }
                        Action::Retype(function) => {
                            let body = resolution.bindings[&id][0];
                            let found =
                                scan(ast_grep, &[("call", target_call_rule(&scope))], source)?;
                            // The call declaring the body is the last before
                            // it.
                            let call = found
                                .get("call")
                                .into_iter()
                                .flatten()
                                .filter(|m| m.range.end <= body.start)
                                .max_by_key(|m| m.range.end);
                            match call {
                                Some(call) => resolution.edits.push(Edit {
                                    range: call.captures["FUNCTION"],
                                    text: function.clone(),
                                    within: None,
                                    creates: None,
                                    made_by: vec![ActionId::new(id, index)],
                                }),
                                None => {
                                    resolution.conflicts.push((id, Conflict::DeclaringCallNotFound))
                                }
                            }
                        }
                        Action::RemoveAttribute(name) => {
                            match remove_attribute(ast_grep, source, &scope, name)? {
                                Ok(edits) => {
                                    for (range, text) in edits {
                                        record(&mut resolution, index, range, text);
                                    }
                                }
                                Err(conflict) => resolution.conflicts.push((id, conflict)),
                            }
                        }
                        _ => {}
                    }
                }
                for (list, indices, values) in inserts {
                    match insert_values(ast_grep, source, &scope, &list, &values)? {
                        Ok(edits) => {
                            for (range, text) in edits {
                                resolution.edits.push(Edit {
                                    range,
                                    text,
                                    within: Some(id),
                                    creates: None,
                                    made_by: indices
                                        .iter()
                                        .map(|&i| ActionId::new(id, i))
                                        .collect(),
                                });
                            }
                        }
                        Err(conflict) => resolution.conflicts.push((id, conflict)),
                    }
                }
            }
            GnKind::Imports => {
                // Above the file's first statement, together and in order.
                let mut lines = String::new();
                let mut makers = Vec::new();
                for (index, action) in node.actions.iter().enumerate() {
                    let Action::Import(path) = action else {
                        unreachable!("gn.imports takes imports");
                    };
                    let import = format!("import(\"{path}\")");
                    if source.contains(&import) {
                        resolution.conflicts.push((id, Conflict::AlreadyImported(path.clone())));
                        continue;
                    }
                    lines.push_str(&format!("{import}\n"));
                    makers.push(ActionId::new(id, index));
                }
                if !makers.is_empty() {
                    let found = scan(ast_grep, &[("first", first_statement_rule())], source)?;
                    let Some(first) = found.get("first").and_then(|m| m.first()) else {
                        resolution.conflicts.push((id, Conflict::NoStatementToImportAbove));
                        continue;
                    };
                    // Imports join the imports below them, but stand apart
                    // from code by a blank line.
                    let joins = IMPORT.is_match(&source[first.range]);
                    let text = format!("{lines}{}", if joins { "" } else { "\n" });
                    for maker in makers {
                        sequence.insert(first.range.start, "", maker);
                    }
                    sequence.insert(first.range.start, &text, ActionId::new(id, 0));
                }
            }
            GnKind::Condition => {
                let matches: Vec<Match> = found
                    .get(&format!("node_{id}"))
                    .into_iter()
                    .flatten()
                    .filter(|m| resolution.bindings[&id].contains(&m.range))
                    .cloned()
                    .collect();
                for (index, action) in node.actions.iter().enumerate() {
                    for found in &matches {
                        let condition = found.captures["CONDITION"];
                        let (range, text) = match action {
                            Action::SetCondition { value, .. } => (condition, value.clone()),
                            Action::AddAnd(clause) => {
                                crate::code::extended_expression(source, condition, "&&", clause)
                            }
                            Action::AddOr(clause) => {
                                crate::code::extended_expression(source, condition, "||", clause)
                            }
                            // Planned with its target.
                            Action::AddToList { .. } | Action::Regex { .. } => break,
                            Action::Shared(_) => break,
                            _ => unreachable!("gn.condition takes list and condition actions"),
                        };
                        // The condition lies outside the block bound.
                        resolution.edits.push(Edit {
                            range,
                            text,
                            within: None,
                            creates: None,
                            made_by: vec![ActionId::new(id, index)],
                        });
                    }
                }
                continue;
            }
            GnKind::Variable => {
                let Some([binding]) = resolution.bindings.get(&id).map(Vec::as_slice) else {
                    continue;
                };
                let at = binding.end;
                // After the assignment, or the last import supplying it.
                for (index, action) in node.actions.iter().enumerate() {
                    let (operator, value) = match action {
                        Action::AddToList { value, .. } => ("+=", value),
                        Action::SubtractFromList { value, .. } => ("-=", value),
                        _ => unreachable!("gn.variable takes list actions"),
                    };
                    let text = format!("\n{} {operator} {value}", node.name);
                    let rendered = sequence.render(source);
                    let offset = at + (rendered.len() - source.len());
                    sequence.insert(offset, &text, ActionId::new(id, index));
                }
            }
            _ => continue,
        }
        for insertion in sequence.into_insertions() {
            let (at, text, made_by) = (insertion.at, insertion.text, insertion.made_by);
            // An insertion by a condition upstream lacks opens its block.
            let creates = made_by.iter().map(|maker| maker.node).find(|&maker| {
                graph.nodes[maker].kind == Kind::Gn(GnKind::Condition)
                    && resolution.bindings.get(&maker).is_some_and(Vec::is_empty)
            });
            resolution.edits.push(Edit {
                range: Span::empty(at),
                text,
                within: None,
                creates,
                made_by,
            });
        }
    }
    Ok(resolution)
}
