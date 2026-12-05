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

use anyhow::Result;
use regex::Regex;
use serde_json::{Value, json};

use crate::ast_grep::{AstGrep, Match, Rule};
use crate::decl::{Action, Kind};
use crate::edit::line_indent;
use crate::graph::{Edit, Graph, NodeId, Resolution};
use crate::sequence::Sequence;

const LANGUAGE: &str = "gn";
static IMPORT: std::sync::LazyLock<Regex> =
    std::sync::LazyLock::new(|| Regex::new(r"^import\s*\(").expect("valid"));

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
/// `condition` (a regex) matches.
fn condition_rule(scope: &Scope, condition: &str) -> Value {
    json!({
        "kind": "block",
        "inside": {
            "kind": "if_statement",
            "has": {"field": "condition", "regex": condition},
            "inside": {"kind": "block", "inside": body_holder(scope)},
        },
    })
}

fn template_rule(name: &str) -> Value {
    json!({"kind": "block", "inside": {"kind": "primary_expression", "follows": {
        "kind": "primary_expression", "has": {"kind": "call_expression", "all": [
            {"has": {"field": "function", "regex": "^template$"}},
            {"has": {"kind": "primary_expression", "regex": exact(&format!("\"{name}\""))}},
        ]},
    }}})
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

fn scan(ast_grep: &AstGrep, rules: &[(&str, Value)], text: &str) -> Result<HashMap<String, Vec<Match>>> {
    let rules: Vec<Rule> = rules.iter().map(|(id, rule)| Rule::new(id, rule.clone())).collect();
    ast_grep.scan(LANGUAGE, &rules, text)
}

/// The offset of the line break ending the line before the one holding the
/// block's closing brace: where a statement closing the block goes.
fn before_closing_line(text: &str, block: &Match) -> usize {
    let close = block.range.end - 1;
    text[..close].rfind('\n').unwrap_or(close)
}

/// Values added to one list by one scope, placed together, in order.
struct Step {
    owner: NodeId,
    actions: Vec<usize>,
    condition: Option<String>,
    extend: bool,
    list: String,
    values: Vec<String>,
}

impl Step {
    /// `list += value` for each value, a line each at `indent`.
    fn appends(&self, indent: &str) -> String {
        self.values
            .iter()
            .map(|value| format!("\n{indent}{} += {value}", self.list))
            .collect()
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
    let mut rules = vec![
        ("body", body_rule(scope)),
        ("assignment", assignment_rule(scope, list)),
    ];
    if let Some(condition) = &step.condition {
        rules.push(("condition", condition_rule(scope, &exact(condition))));
    } else {
        rules.push(("conditions", condition_rule(scope, ".")));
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
            Kind::GnCondition => {
                let target = node.parent.expect("conditions are in a target");
                condition_rule(&scope_of(graph, target), &exact(&node.name))
            }
            _ => continue,
        };
        rules.push((format!("node_{id}"), rule));
    }
    let rule_refs: Vec<(&str, Value)> = rules.iter().map(|(id, r)| (id.as_str(), r.clone())).collect();
    let found = scan(ast_grep, &rule_refs, source)?;
    for &id in &nodes {
        let node = &graph.nodes[id];
        let ranges = match node.kind {
            Kind::GnImports => std::iter::once(0..source.len()).collect(),
            Kind::Regex => continue,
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
                        s.owner == owner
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
                    });
                };
                for (index, action) in node.actions.iter().enumerate() {
                    match action {
                        Action::AddToList { list, value } => add(id, index, None, false, list, value),
                        Action::ExtendList { list, value } => add(id, index, None, true, list, value),
                        _ => unreachable!("gn.target takes list actions"),
                    }
                }
                for &child in &node.children {
                    let child_node = &graph.nodes[child];
                    if child_node.kind != Kind::GnCondition {
                        continue;
                    }
                    for (index, action) in child_node.actions.iter().enumerate() {
                        let Action::AddToList { list, value } = action else {
                            unreachable!("gn.condition takes list actions");
                        };
                        add(child, index, Some(child_node.name.clone()), false, list, value);
                    }
                }
                for step in &steps {
                    let working = sequence.render(source);
                    if let Some(conflict) = place(ast_grep, &working, &scope, step, &mut sequence)? {
                        resolution.conflicts.push((step.owner, conflict));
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
                        resolution.conflicts.push((id, "there is no statement to import above".to_owned()));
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
