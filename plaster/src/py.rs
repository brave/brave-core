// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Python vocabulary: bindings and edits, recorded on the graph.

use anyhow::Result;
use serde_json::json;

use crate::ast_grep::{AstGrep, Rule};
use crate::decl::{Action, Kind};
use crate::graph::{Edit, Graph, Resolution};

const LANGUAGE: &str = "python";
const MAIN_GUARD: &str = "main_guard";

/// Puts `brave/script` on `sys.path`, from wherever the file is checked out.
const SYS_PATH: &str = "import pathlib, sys; sys.path.append(str(next(p / 'brave/script' for p in \
                        pathlib.Path(__file__).resolve().parents if (p / 'brave/script').is_dir())))";

/// A top-level `if __name__ == '__main__':`, either way round, possibly
/// parenthesised, and not part of a compound condition.
fn main_guard_rule() -> Rule {
    let comparison = r#"^(__name__\s*==\s*['"]__main__['"]|['"]__main__['"]\s*==\s*__name__)$"#;
    Rule::new(
        MAIN_GUARD,
        json!({
            "kind": "if_statement",
            "inside": {"kind": "module"},
            "has": {
                "field": "condition",
                "any": [
                    {"kind": "comparison_operator", "regex": comparison},
                    {"kind": "parenthesized_expression", "has": {"kind": "comparison_operator", "regex": comparison}},
                ],
            },
        }),
    )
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

pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let mut resolution = Resolution::default();
    for id in graph.file_nodes(file) {
        let node = &graph.nodes[id];
        if node.kind != Kind::PyOverride {
            continue;
        }
        resolution.bindings.insert(id, std::iter::once(0..source.len()).collect());
        for (index, action) in node.actions.iter().enumerate() {
            let Action::InlineOverride(override_file) = action else {
                unreachable!("py.inline_chromium_src_override takes its override");
            };
            let call = inline_call(override_file.as_deref());
            let marker = match override_file {
                Some(_) => call.as_str(),
                None => "inline_chromium_src_override",
            };
            if source.contains(marker) {
                resolution
                    .conflicts
                    .push((id, "the file already loads its override".to_owned()));
                continue;
            }
            // Before the last guard, so the override applies before `main()`
            // runs; at the end of a file without one.
            let guards = ast_grep.scan(LANGUAGE, &[main_guard_rule()], source)?;
            let snippet = format!("{SYS_PATH}\n{call}\n");
            let (at, text) = match guards.get(MAIN_GUARD).and_then(|g| g.last()) {
                Some(guard) => (guard.range.start, snippet),
                None if source.is_empty() || source.ends_with('\n') => (source.len(), snippet),
                None => (source.len(), format!("\n{snippet}")),
            };
            resolution.edits.push(Edit {
                range: at..at,
                text,
                within: Some(id),
                creates: None,
                made_by: vec![(id, index)],
                origin: node.origin.clone(),
            });
        }
    }
    Ok(resolution)
}
