// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! TypeScript vocabulary: bindings and edits, recorded on the graph.

use anyhow::Result;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Rule};
use crate::decl::{Action, Kind};
use crate::graph::{Edit, Graph, NodeId, Resolution};

const LANGUAGE: &str = "typescript";
const FIRST_STATEMENT: &str = "first_statement";

fn exact(text: &str) -> String {
    format!("^{}$", regex::escape(text))
}

/// The kinds of statement a WebUI source opens with.
fn statement() -> Value {
    let kinds = [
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
    ];
    json!({"any": kinds.iter().map(|k| json!({"kind": k})).collect::<Vec<_>>()})
}

/// The file's first statement, below any leading comments.
fn first_statement_rule() -> Rule {
    let mut rule = statement();
    rule["inside"] = json!({"kind": "program"});
    rule["nthChild"] = json!({"position": 1, "ofRule": statement()});
    Rule::new(FIRST_STATEMENT, rule)
}

fn call_rule(id: NodeId, callee: &str, argument: Option<&str>) -> Rule {
    let mut call = vec![json!({"has": {"field": "function", "regex": exact(callee)}})];
    if let Some(argument) = argument {
        call.push(json!({"has": {"field": "arguments", "has": {"kind": "identifier", "regex": exact(argument)}}}));
    }
    Rule::new(
        &format!("node_{id}"),
        json!({
            "kind": "expression_statement",
            "has": {"kind": "call_expression", "all": call},
        }),
    )
}

/// Where the comment lines directly above `at` start, such as a doc
/// comment, unless they open the file, as a licence header does.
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

pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let mut resolution = Resolution::default();
    let nodes = graph.file_nodes(file);
    let mut rules = vec![first_statement_rule()];
    for &id in &nodes {
        let node = &graph.nodes[id];
        if node.kind == Kind::TsCall {
            rules.push(call_rule(id, &node.name, node.qualifier.as_deref()));
        }
    }
    let found = ast_grep.scan(LANGUAGE, &rules, source)?;
    for &id in &nodes {
        let node = &graph.nodes[id];
        let edit = |range: std::ops::Range<usize>, text: String, index: usize| Edit {
            range,
            text,
            within: Some(id),
            creates: None,
            made_by: vec![(id, index)],
            origin: node.origin.clone(),
        };
        match node.kind {
            Kind::TsImports => {
                resolution.bindings.insert(id, std::iter::once(0..source.len()).collect());
                for (index, action) in node.actions.iter().enumerate() {
                    let Action::AddImports(statements) = action else {
                        unreachable!("ts.imports takes imports");
                    };
                    if let Some(present) = statements.iter().find(|s| source.contains(s.as_str())) {
                        resolution.conflicts.push((id, format!("`{present}` is already imported")));
                        continue;
                    }
                    let Some(first) = found.get(FIRST_STATEMENT).and_then(|f| f.first()) else {
                        resolution
                            .conflicts
                            .push((id, "the file has no statement to import above".to_owned()));
                        continue;
                    };
                    // Imports join an import or export block, and are set
                    // apart from code by a blank line.
                    let opening = &source[first.range.clone()];
                    let joins = ["import", "export"].iter().any(|k| {
                        opening.strip_prefix(k).is_some_and(|rest| {
                            !rest.starts_with(|c: char| c.is_alphanumeric() || c == '_')
                        })
                    });
                    let separator = if joins { "" } else { "\n" };
                    let text = format!("{}\n{separator}", statements.join("\n"));
                    // Above code's doc comment; a comment above imports is
                    // the file's, such as a `@fileoverview`.
                    let at = if joins {
                        first.range.start
                    } else {
                        attached_comments(source, first.range.start)
                    };
                    resolution.edits.push(edit(at..at, text, index));
                }
            }
            Kind::TsCall => {
                let ranges: Vec<_> = found
                    .get(&format!("node_{id}"))
                    .map(|m| m.iter().map(|m| m.range.clone()).collect())
                    .unwrap_or_default();
                resolution.bindings.insert(id, ranges.clone());
                for (index, action) in node.actions.iter().enumerate() {
                    if *action != Action::Remove {
                        unreachable!("ts.call takes `remove`");
                    }
                    let [range] = ranges.as_slice() else {
                        continue;
                    };
                    // The line goes whole; the blank line above it stays, as
                    // context for what remains.
                    if !source[range.end..].starts_with('\n') {
                        resolution
                            .conflicts
                            .push((id, "the call does not end its line".to_owned()));
                        continue;
                    }
                    // The line break lies past the statement, so the edit
                    // is not held within it.
                    let mut removal = edit(range.start..range.end + 1, String::new(), index);
                    removal.within = None;
                    resolution.edits.push(removal);
                }
            }
            _ => {}
        }
    }
    Ok(resolution)
}
