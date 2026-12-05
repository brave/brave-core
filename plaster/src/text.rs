// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Regexes, the fallback matcher: each runs over the pristine text of its
//! scope's binding, or the whole file. Like the C++ vocabulary, it only
//! records matches and edits on the resolution; `Graph::check` judges them.

use std::ops::Range;

use anyhow::{Result, anyhow};

use crate::decl::{Action, Kind, Pattern};
use crate::graph::{Edit, Graph, Resolution};

pub enum Compiled {
    Plain(regex::Regex),
    Fancy(fancy_regex::Regex),
}

/// Compiles `pattern`, with the engine and flags it asks for.
pub fn compile(pattern: &Pattern) -> Result<Compiled> {
    let mut flags = String::new();
    if pattern.dotall {
        flags.push('s');
    }
    if pattern.multiline {
        flags.push('m');
    }
    let source = if flags.is_empty() {
        pattern.source.clone()
    } else {
        format!("(?{flags}){}", pattern.source)
    };
    if pattern.fancy {
        return Ok(Compiled::Fancy(fancy_regex::Regex::new(&source)?));
    }
    regex::Regex::new(&source).map(Compiled::Plain).map_err(|error| match error {
        regex::Error::Syntax(message) if message.contains("look-around") => anyhow!(
            "{message}\nlookaround and backreferences need `re.pattern(..., fancy = True)`"
        ),
        other => other.into(),
    })
}

impl Compiled {
    /// Each match in `text`, with `replace` expanded for it.
    pub fn replacements(&self, text: &str, replace: &str) -> Result<Vec<(Range<usize>, String)>> {
        let mut found = Vec::new();
        match self {
            Compiled::Plain(regex) => {
                for captures in regex.captures_iter(text) {
                    let mut expanded = String::new();
                    captures.expand(replace, &mut expanded);
                    found.push((captures.get(0).expect("group 0 exists").range(), expanded));
                }
            }
            Compiled::Fancy(regex) => {
                for captures in regex.captures_iter(text) {
                    let captures = captures?;
                    let mut expanded = String::new();
                    captures.expand(replace, &mut expanded);
                    found.push((captures.get(0).expect("group 0 exists").range(), expanded));
                }
            }
        }
        Ok(found)
    }
}

/// Records, on `resolution`, what each regex of `file` matched in `source`
/// and the edits replacing its matches. Runs after the scopes are bound,
/// since a regex only searches its scope's text.
pub fn resolve(graph: &Graph, file: &str, source: &str, resolution: &mut Resolution) -> Result<()> {
    for id in graph.file_nodes(file) {
        let node = &graph.nodes[id];
        if node.kind != Kind::Regex {
            continue;
        }
        let Some(Action::Regex { pattern, replace, .. }) = node.actions.first() else {
            unreachable!("regex nodes hold their regex");
        };
        let scope = match node.parent {
            None => 0..source.len(),
            Some(parent) => match resolution.bindings.get(&parent).map(Vec::as_slice) {
                Some([range]) => range.clone(),
                // The check reports the unmatched or ambiguous scope.
                _ => continue,
            },
        };
        let compiled = compile(pattern)?;
        let mut bindings = Vec::new();
        for (range, text) in compiled.replacements(&source[scope.clone()], replace)? {
            let range = range.start + scope.start..range.end + scope.start;
            bindings.push(range.clone());
            resolution.edits.push(Edit {
                range,
                text,
                within: node.parent,
                creates: None,
                owner: id,
                actions: vec![0],
                origin: node.origin.clone(),
            });
        }
        resolution.bindings.insert(id, bindings);
    }
    Ok(())
}
