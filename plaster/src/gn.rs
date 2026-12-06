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

use std::collections::HashMap;
use std::ops::Range;

use anyhow::Result;
use regex::Regex;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Match, Rule};
use crate::decl::{Action, GnValue, Kind};
use crate::edit::line_indent;
use crate::gn_list;
use crate::graph::{Edit, Graph, NodeId, Resolution};
use crate::language::Language;
use crate::sequence::Sequence;

const LANGUAGE: Language = Language::Gn;
static IMPORT: std::sync::LazyLock<Regex> =
    std::sync::LazyLock::new(|| Regex::new(r"^import\s*\(").expect("valid"));

/// Replacements of upstream ranges.
type Edits = Vec<(Range<usize>, String)>;

/// What an action plans, or the conflict keeping it from applying.
type Planned<T> = std::result::Result<T, String>;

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
    if let Some((target, Kind::GnTarget)) = parent {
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
            Kind::GnTemplate => template_rule(&graph.nodes[parent].name),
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

/// Values added to one list by one scope, placed together, in order, or
/// code appended to the body.
struct Step {
    owner: NodeId,
    actions: Vec<usize>,
    condition: Option<String>,
    extend: bool,
    list: String,
    values: Vec<String>,
    /// Code appended at the end of the body, for `append`.
    code: Option<String>,
}

impl Step {
    /// `list += value` for each value, a line each at `indent`.
    fn appends(&self, indent: &str) -> String {
        self.values.iter().map(|value| format!("\n{indent}{} += {value}", self.list)).collect()
    }

    /// Records `text` at `at` as made by every action of the step.
    fn insert(&self, sequence: &mut Sequence, at: usize, text: &str) {
        sequence.insert(at, text, (self.owner, self.actions[0]));
        for &index in &self.actions[1..] {
            sequence.insert(at, "", (self.owner, index));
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
) -> Result<Option<String>> {
    let list = step.list.as_str();
    let mut rules = vec![("body", body_rule(scope))];
    // Code needs only the body; values need the list's assignment too.
    if step.code.is_none() {
        rules.push(("assignment", assignment_rule(scope, list)));
        if let Some(condition) = &step.condition {
            rules.push(("condition", condition_rule(scope, &exact(condition))));
        } else {
            rules.push(("conditions", condition_rule(scope, ".")));
        }
    }
    let found = scan(ast_grep, &rules, working)?;
    let none = Vec::new();
    let get = |id: &str| found.get(id).unwrap_or(&none);
    let [body] = get("body").as_slice() else {
        // The graph reports a target that is not declared exactly once.
        return Ok(None);
    };
    let assignment = get("assignment").first();

    if let Some(condition) = &step.condition {
        if let Some(block) = get("condition").first() {
            let indent = line_indent(working, block.range.end - 1);
            let at = before_closing_line(working, block);
            step.insert(sequence, at, &step.appends(&format!("{indent}  ")));
            return Ok(None);
        }
        let Some(assignment) = assignment else {
            return Ok(Some(format!(
                "the target has no `if ({condition})`, nor an assignment of `{list}` to add one after"
            )));
        };
        let indent = line_indent(working, assignment.range.start);
        let text = format!(
            "\n{indent}if ({condition}) {{{}\n{indent}}}",
            step.appends(&format!("{indent}  "))
        );
        step.insert(sequence, assignment.range.end, &text);
        return Ok(None);
    }
    if let Some(code) = &step.code {
        let indent = format!("{}  ", line_indent(working, body.range.end - 1));
        let text = format!("\n{}", crate::edit::indent_lines(code, &indent));
        step.insert(sequence, before_closing_line(working, body), &text);
        return Ok(None);
    }
    if step.extend {
        let indent = line_indent(working, body.range.end - 1);
        let text = step.appends(&format!("{indent}  "));
        step.insert(sequence, before_closing_line(working, body), &text);
        return Ok(None);
    }
    if let Some(assignment) = assignment {
        let indent = line_indent(working, assignment.range.start);
        step.insert(sequence, assignment.range.end, &step.appends(indent));
        return Ok(None);
    }
    // Creating the list where only a conditional assigns it would apply the
    // values in every configuration.
    let assigns = Regex::new(&format!(r"(?m)^\s*{}\s*[-+]?=", regex::escape(list)))?;
    if get("conditions").iter().any(|b| assigns.is_match(&working[b.range.clone()])) {
        return Ok(Some(format!(
            "`{list}` is only assigned inside a conditional in the target; add it there with gn.condition"
        )));
    }
    let indent = format!("{}  ", line_indent(working, body.range.end - 1));
    let (first, rest) = step.values.split_first().expect("a step has values");
    let rest: String = rest.iter().map(|value| format!("\n{indent}{list} += {value}")).collect();
    let text = format!("\n{indent}{list} = {first}{rest}");
    step.insert(sequence, body.range.start + 1, &text);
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
            [name] => gn_list::attribute_order(name),
            _ => Some(u32::MAX),
        };
    }
    let name = text.split(['=', '+', '-']).next()?.trim();
    gn_list::attribute_order(name)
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
) -> Result<Vec<(Range<usize>, String)>> {
    let from = match list {
        "public_deps" => "deps",
        "public" => "sources",
        _ => return Ok(Vec::new()),
    };
    let found = scan(ast_grep, &[("from", assignment_rule(scope, from))], source)?;
    let mut edits = Vec::new();
    for assignment in found.get("from").into_iter().flatten() {
        let Some(span) = gn_list::first_list(&source[assignment.range.clone()]) else {
            continue;
        };
        let span = assignment.range.start + span.start..assignment.range.start + span.end;
        let parsed = gn_list::items(&source[span.clone()]);
        if !parsed.items.iter().any(|item| tokens.contains(item)) {
            continue;
        }
        if !source[span.clone()].contains('\n') {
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
        for line in source[span.clone()].split_inclusive('\n') {
            let item = line.trim().trim_end_matches(',').trim();
            if tokens.iter().any(|t| t == item) {
                edits.push((offset..offset + line.len(), String::new()));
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
    let sort = gn_list::sort_of(list);
    let mut tokens: Vec<String> = values.iter().map(|v| gn_list::token(sort, v)).collect();

    let Some(assignment) = get("assignment").first() else {
        let assigns = Regex::new(&format!(r"(?m)^\s*{}\s*[-+]?=", regex::escape(list)))?;
        if get("conditions").iter().any(|b| assigns.is_match(&source[b.range.clone()])) {
            return Ok(Err(format!(
                "`{list}` is only assigned inside a conditional in the target, which gn edit would rewrite"
            )));
        }
        // A new assignment, where the style guide orders it.
        if sort != gn_list::Sort::None {
            tokens.sort_by(|a, b| gn_list::compare(sort, a, b));
        }
        let indent = format!("{}  ", line_indent(source, body.range.end - 1));
        let value = render_list(&tokens, &indent);
        return Ok(Ok(vec![new_statement(source, body, get("statements"), list, &value)]));
    };

    let mut edits = moved_out(ast_grep, source, scope, list, &tokens)?;
    let text = &source[assignment.range.clone()];
    let Some(span) = gn_list::first_list(text) else {
        return Ok(Err(format!("`{list}` is not assigned a list literal")));
    };
    let span = assignment.range.start + span.start..assignment.range.start + span.end;
    let parsed = gn_list::items(&source[span.clone()]);
    if let Some(present) = tokens.iter().find(|t| parsed.items.contains(t)) {
        return Ok(Err(format!("{present} is already in `{list}`")));
    }
    let sorts = sort != gn_list::Sort::None && parsed.sortable;
    if sorts {
        tokens.sort_by(|a, b| gn_list::compare(sort, a, b));
    }
    let indent = line_indent(source, assignment.range.start);

    if !source[span.clone()].contains('\n') {
        // A one-line list gaining an item is written one item per line.
        let mut items = parsed.items.clone();
        items.extend(tokens);
        if sorts {
            items.sort_by(|a, b| gn_list::compare(sort, a, b));
        }
        edits.push((span, render_list(&items, indent)));
        return Ok(Ok(edits));
    }

    // Each item's line, and the line closing the list.
    let mut lines = Vec::new();
    let mut offset = span.start;
    for line in source[span.clone()].split_inclusive('\n') {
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
                    gn_list::compare(sort, item, &token) == std::cmp::Ordering::Greater
                })
                .map_or(close, |(_, (offset, _))| *offset)
        } else {
            close
        };
        let line = format!("{item_indent}{token},\n");
        match edits.iter_mut().find(|(range, _)| range.start == at) {
            Some((_, text)) => text.push_str(&line),
            None => edits.push((at..at, line)),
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
) -> (Range<usize>, String) {
    let indent = format!("{}  ", line_indent(source, body.range.end - 1));
    let statement = format!("{name} = {value}");
    let order = gn_list::attribute_order(name);
    let before = order.and_then(|order| {
        statements
            .iter()
            .find(|s| statement_order(&source[s.range.clone()]).is_some_and(|o| o >= order))
    });
    match before {
        Some(next) => {
            let at = source[..next.range.start].rfind('\n').map_or(0, |i| i + 1);
            (at..at, format!("{indent}{statement}\n"))
        }
        None => {
            let at = before_closing_line(source, body);
            (at..at, format!("\n{indent}{statement}"))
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
) -> Result<Planned<(Range<usize>, String)>> {
    let rules = [
        ("body", body_rule(scope)),
        ("assignment", assignment_rule(scope, name)),
        ("statements", statements_rule(scope)),
    ];
    let found = scan(ast_grep, &rules, source)?;
    let none = Vec::new();
    let get = |id: &str| found.get(id).unwrap_or(&none);
    let [body] = get("body").as_slice() else {
        return Ok(Err("the target is not declared once".to_owned()));
    };
    let Some(assignment) = get("assignment").first() else {
        let indent = format!("{}  ", line_indent(source, body.range.end - 1));
        let rendered = render_value(value, &indent, name);
        return Ok(Ok(new_statement(source, body, get("statements"), name, &rendered)));
    };
    let text = &source[assignment.range.clone()];
    let operator = text.find('=').expect("an assignment has `=`");
    let rest = &text[operator + 1..];
    let start = assignment.range.start + operator + 1 + (rest.len() - rest.trim_start().len());
    let indent = line_indent(source, assignment.range.start);
    let rendered = render_value(value, indent, name);
    if source[start..assignment.range.end] == rendered {
        return Ok(Err(format!("`{name}` is already set to {rendered}")));
    }
    Ok(Ok((start..assignment.range.end, rendered)))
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
    if found
        .get("conditions")
        .into_iter()
        .flatten()
        .any(|b| assigns.is_match(&source[b.range.clone()]))
    {
        return Ok(Err(format!(
            "`{name}` is also assigned inside a conditional, which gn edit leaves for manual review"
        )));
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
        edits.push((start..end, String::new()));
    }
    Ok(Ok(edits))
}

fn scope_of(graph: &Graph, id: NodeId) -> Scope {
    let node = &graph.nodes[id];
    Scope {
        target: node.name.clone(),
        kind: node.qualifier.clone(),
        template: node
            .parent
            .filter(|&p| graph.nodes[p].kind == Kind::GnTemplate)
            .map(|p| graph.nodes[p].name.clone()),
    }
}

/// Records, on a resolution of `file`, what each GN node matched in
/// `source` and the edits its actions make.
pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let mut resolution = Resolution::default();
    let nodes = graph.file_nodes(file);

    // Bind every scope against pristine upstream.
    let mut rules: Vec<(String, Value)> = Vec::new();
    for &id in &nodes {
        let node = &graph.nodes[id];
        let rule = match node.kind {
            Kind::GnTarget => body_rule(&scope_of(graph, id)),
            Kind::GnTemplate => template_rule(&node.name),
            Kind::GnCondition => condition_block_rule(graph, id, true),
            Kind::GnVariable if node.qualifier.as_deref() == Some("imported") => last_import_rule(),
            Kind::GnVariable => json!({
                "kind": "assignment_statement",
                "pattern": format!("{} = $VALUE", node.name),
                "inside": {"kind": "source_file"},
            }),
            _ => continue,
        };
        rules.push((format!("node_{id}"), rule));
    }
    let rule_refs: Vec<(&str, Value)> =
        rules.iter().map(|(id, r)| (id.as_str(), r.clone())).collect();
    let found = scan(ast_grep, &rule_refs, source)?;
    for &id in &nodes {
        let node = &graph.nodes[id];
        let ranges = match node.kind {
            Kind::GnImports => std::iter::once(0..source.len()).collect(),
            kind if kind.is_shared() => continue,
            _ => found
                .get(&format!("node_{id}"))
                .map(|m| m.iter().map(|m| m.range.clone()).collect())
                .unwrap_or_default(),
        };
        resolution.bindings.insert(id, ranges);
    }
    let bound_once = |resolution: &Resolution, id: NodeId| {
        resolution.bindings.get(&id).is_some_and(|b| b.len() == 1)
    };

    // Plan each top-level node's values in turn.
    for &id in &nodes {
        let node = &graph.nodes[id];
        let mut sequence = Sequence::default();
        match node.kind {
            Kind::GnTarget => {
                if !bound_once(&resolution, id) {
                    continue;
                }
                let scope = scope_of(graph, id);
                // The target's own values, then each condition's: a step per
                // list, so a list's values stay together and in order.
                let mut steps: Vec<Step> = Vec::new();
                let mut add = |owner: NodeId,
                               index: usize,
                               condition: Option<String>,
                               extend: bool,
                               list: &str,
                               value: &str| {
                    if let Some(step) = steps.iter_mut().find(|s| {
                        s.code.is_none()
                            && s.owner == owner
                            && s.condition == condition
                            && s.extend == extend
                            && s.list == list
                    }) {
                        step.actions.push(index);
                        step.values.push(value.to_owned());
                        return;
                    }
                    steps.push(Step {
                        owner,
                        actions: vec![index],
                        condition,
                        extend,
                        list: list.to_owned(),
                        values: vec![value.to_owned()],
                        code: None,
                    });
                };
                let mut code_steps = Vec::new();
                for (index, action) in node.actions.iter().enumerate() {
                    match action {
                        Action::AddToList { list, value } => {
                            add(id, index, None, false, list, value)
                        }
                        Action::ExtendList { list, value } => {
                            add(id, index, None, true, list, value)
                        }
                        Action::AppendCode(code) => code_steps.push((index, code.clone())),
                        // On pristine upstream, after the steps below.
                        Action::InsertIntoList { .. }
                        | Action::SetAttribute { .. }
                        | Action::RemoveAttribute(_)
                        | Action::Retype(_)
                        | Action::Regex { .. } => {}
                        action if action.is_shared() => {}
                        _ => unreachable!("gn.target takes list and code actions"),
                    }
                }
                for &child in &node.children {
                    let child_node = &graph.nodes[child];
                    if child_node.kind != Kind::GnCondition {
                        continue;
                    }
                    for (index, action) in child_node.actions.iter().enumerate() {
                        // Its condition's own edits are planned with it.
                        if let Action::AddToList { list, value } = action {
                            add(child, index, Some(child_node.name.clone()), false, list, value);
                        }
                    }
                }
                // Code closes the body, after any values extending it.
                for (index, code) in code_steps {
                    steps.push(Step {
                        owner: id,
                        actions: vec![index],
                        condition: None,
                        extend: true,
                        list: String::new(),
                        values: Vec::new(),
                        code: Some(code),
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
                let record = |resolution: &mut Resolution,
                              index: usize,
                              range: Range<usize>,
                              text: String| {
                    resolution.edits.push(Edit {
                        range,
                        text,
                        within: Some(id),
                        creates: None,
                        made_by: vec![(id, index)],
                        origin: node.origin.clone(),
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
                            let body = resolution.bindings[&id][0].clone();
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
                                    range: call.captures["FUNCTION"].clone(),
                                    text: function.clone(),
                                    within: None,
                                    creates: None,
                                    made_by: vec![(id, index)],
                                    origin: node.origin.clone(),
                                }),
                                None => resolution
                                    .conflicts
                                    .push((id, "its declaring call is not found".to_owned())),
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
                                    made_by: indices.iter().map(|&i| (id, i)).collect(),
                                    origin: node.origin.clone(),
                                });
                            }
                        }
                        Err(conflict) => resolution.conflicts.push((id, conflict)),
                    }
                }
            }
            Kind::GnImports => {
                // Above the file's first statement, together and in order.
                let mut lines = String::new();
                let mut makers = Vec::new();
                for (index, action) in node.actions.iter().enumerate() {
                    let Action::Import(path) = action else {
                        unreachable!("gn.imports takes imports");
                    };
                    let import = format!("import(\"{path}\")");
                    if source.contains(&import) {
                        resolution.conflicts.push((id, format!("{path} is already imported")));
                        continue;
                    }
                    lines.push_str(&format!("{import}\n"));
                    makers.push((id, index));
                }
                if !makers.is_empty() {
                    let found = scan(ast_grep, &[("first", first_statement_rule())], source)?;
                    let Some(first) = found.get("first").and_then(|m| m.first()) else {
                        resolution
                            .conflicts
                            .push((id, "there is no statement to import above".to_owned()));
                        continue;
                    };
                    // Imports join the imports below them, but stand apart
                    // from code by a blank line.
                    let joins = IMPORT.is_match(&source[first.range.clone()]);
                    let text = format!("{lines}{}", if joins { "" } else { "\n" });
                    for maker in makers {
                        sequence.insert(first.range.start, "", maker);
                    }
                    sequence.insert(first.range.start, &text, (id, 0));
                }
            }
            Kind::GnCondition => {
                let matches: Vec<Match> = found
                    .get(&format!("node_{id}"))
                    .into_iter()
                    .flatten()
                    .filter(|m| resolution.bindings[&id].contains(&m.range))
                    .cloned()
                    .collect();
                for (index, action) in node.actions.iter().enumerate() {
                    for found in &matches {
                        let condition = found.captures["CONDITION"].clone();
                        let (range, text) = match action {
                            Action::SetCondition { value, .. } => (condition, value.clone()),
                            Action::AddAnd(clause) => {
                                crate::code::extended_expression(source, &condition, "&&", clause)
                            }
                            Action::AddOr(clause) => {
                                crate::code::extended_expression(source, &condition, "||", clause)
                            }
                            // Planned with its target.
                            Action::AddToList { .. } | Action::Regex { .. } => break,
                            action if action.is_shared() => break,
                            _ => unreachable!("gn.condition takes list and condition actions"),
                        };
                        // The condition lies outside the block bound.
                        resolution.edits.push(Edit {
                            range,
                            text,
                            within: None,
                            creates: None,
                            made_by: vec![(id, index)],
                            origin: node.origin.clone(),
                        });
                    }
                }
                continue;
            }
            Kind::GnVariable => {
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
                    sequence.insert(offset, &text, (id, index));
                }
            }
            _ => continue,
        }
        for insertion in sequence.into_insertions() {
            let (at, text, made_by) = (insertion.at, insertion.text, insertion.made_by);
            // An insertion by a condition upstream lacks opens its block.
            let creates = made_by.iter().map(|&(maker, _)| maker).find(|&maker| {
                graph.nodes[maker].kind == Kind::GnCondition
                    && resolution.bindings.get(&maker).is_some_and(Vec::is_empty)
            });
            resolution.edits.push(Edit {
                range: at..at,
                text,
                within: None,
                creates,
                made_by,
                origin: node.origin.clone(),
            });
        }
    }
    Ok(resolution)
}
