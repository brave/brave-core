// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Regexes, the fallback matcher: each runs over the pristine text of its
//! scope's binding, or the whole file. Like the C++ vocabulary, it only
//! records matches and edits on the resolution; `Graph::check` judges them.

use std::ops::Range;

use anyhow::{anyhow, Result};

use crate::decl::{Action, Kind, Pattern};
use crate::graph::{Edit, Graph, Resolution};

/// A regex, compiled with the engine its pattern needs.
pub enum Compiled {
    /// Without lookaround or backreferences.
    Plain(regex::Regex),
    /// With lookaround or backreferences.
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
        regex::Error::Syntax(message) if message.contains("look-around") => {
            anyhow!("{message}\nlookaround and backreferences need `re.pattern(..., fancy = True)`")
        }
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

/// Where the line holding `offset` ends, its line break excluded.
fn line_end(source: &str, offset: usize) -> usize {
    source[offset..].find('\n').map_or(source.len(), |e| offset + e)
}

/// The lines `scope` spans, each without its line break.
fn lines(source: &str, scope: &Range<usize>) -> Vec<Range<usize>> {
    let mut found = Vec::new();
    let mut at = line_start(source, scope.start);
    loop {
        let end = line_end(source, at);
        found.push(at..end);
        if end >= scope.end || end >= source.len() {
            return found;
        }
        at = end + 1;
    }
}

fn line_start(source: &str, offset: usize) -> usize {
    source[..offset].rfind('\n').map_or(0, |i| i + 1)
}

/// What a text scope or an anchor binds within `scope`.
fn bind(
    node: &crate::graph::Node,
    source: &str,
    scope: &Range<usize>,
) -> Result<Vec<Range<usize>>> {
    let collapse = |t: &str| t.split_whitespace().collect::<Vec<_>>().join(" ");
    Ok(match node.kind {
        Kind::TextFile => std::iter::once(0..source.len()).collect(),
        Kind::TextLine => {
            let wanted = collapse(&node.name);
            lines(source, scope)
                .into_iter()
                .filter(|l| collapse(&source[l.clone()]) == wanted)
                .collect()
        }
        Kind::TextRegion => {
            let end_text = node.qualifier.as_deref().unwrap_or_default();
            let all = lines(source, scope);
            let mut found = Vec::new();
            for (i, line) in all.iter().enumerate() {
                if !source[line.clone()].contains(node.name.as_str()) {
                    continue;
                }
                if let Some(end) =
                    all[i + 1..].iter().find(|l| source[(*l).clone()].contains(end_text))
                {
                    found.push(line.start..end.end);
                }
            }
            found
        }
        Kind::Anchor => {
            let Some(Action::AnchorCode { pattern, .. }) = node.actions.first() else {
                unreachable!("anchors hold their pattern");
            };
            compile(pattern)?
                .replacements(&source[scope.clone()], "")?
                .into_iter()
                .map(|(r, _)| r.start + scope.start..r.end + scope.start)
                .collect()
        }
        _ => unreachable!("only text scopes and anchors bind here"),
    })
}

/// The edits a text scope's or an anchor's actions make on `range`.
fn plan(
    node: &crate::graph::Node,
    source: &str,
    range: &Range<usize>,
) -> Vec<(usize, Range<usize>, String)> {
    let indent = crate::edit::line_indent(source, range.start);
    let lines_of = |code: &str| crate::edit::indent_lines(code, indent);
    let before = line_start(source, range.start);
    let after = line_end(source, range.end);
    let mut edits = Vec::new();
    for (index, action) in node.actions.iter().enumerate() {
        let edit = match (node.kind, action) {
            (Kind::TextFile, Action::Prepend(code)) => (0..0, format!("{code}\n")),
            (Kind::TextFile, Action::Append(blocks)) => {
                let lead = if source.is_empty() || source.ends_with('\n') { "" } else { "\n" };
                let text: String = blocks.iter().map(|c| format!("{c}\n")).collect();
                (source.len()..source.len(), format!("{lead}{text}"))
            }
            (Kind::TextLine | Kind::Anchor, Action::InsertBefore(code))
            | (Kind::Anchor, Action::AnchorCode { code, after: false, .. }) => {
                (before..before, format!("{}\n", lines_of(code)))
            }
            (Kind::TextLine | Kind::Anchor, Action::InsertAfter(code))
            | (Kind::Anchor, Action::AnchorCode { code, after: true, .. }) => {
                (after..after, format!("\n{}", lines_of(code)))
            }
            (Kind::TextLine, Action::ReplaceStatement(code)) => {
                (before + indent.len()..after, lines_of(code).trim_start().to_owned())
            }
            // After the region's first line, and before its last.
            (Kind::TextRegion, Action::Prepend(code)) => {
                let at = line_end(source, range.start);
                (
                    at..at,
                    format!(
                        "\n{}",
                        crate::edit::indent_lines(
                            code,
                            crate::edit::line_indent(source, range.start)
                        )
                    ),
                )
            }
            // At the indentation of the lines within, if it has any.
            (Kind::TextRegion, Action::Append(blocks)) => {
                let at = line_start(source, range.end);
                let inner = match at > range.start && line_start(source, at - 1) > range.start {
                    true => crate::edit::line_indent(source, line_start(source, at - 1)),
                    false => crate::edit::line_indent(source, at),
                };
                let text: String = blocks
                    .iter()
                    .map(|c| format!("{}\n", crate::edit::indent_lines(c, inner)))
                    .collect();
                (at..at, text)
            }
            (_, action) if action.is_shared() => continue,
            _ => unreachable!("declare only builds valid text actions"),
        };
        edits.push((index, edit.0, edit.1));
    }
    edits
}

/// Records, on `resolution`, what each regex of `file` matched in `source`
/// and the edits replacing its matches. Runs after the scopes are bound,
/// since a regex only searches its scope's text.
pub fn resolve(graph: &Graph, file: &str, source: &str, resolution: &mut Resolution) -> Result<()> {
    for id in graph.file_nodes(file) {
        let node = &graph.nodes[id];
        if matches!(node.kind, Kind::TextFile | Kind::TextLine | Kind::TextRegion | Kind::Anchor) {
            let scope = match node.parent {
                None => 0..source.len(),
                Some(parent) => match resolution.bindings.get(&parent).map(Vec::as_slice) {
                    Some([range]) => range.clone(),
                    _ => continue,
                },
            };
            let mut found = bind(node, source, &scope)?;
            if let Some(nth) = node.nth {
                found = found.into_iter().nth(nth as usize - 1).into_iter().collect();
            }
            if let [range] = found.as_slice() {
                for (index, range, text) in plan(node, source, range) {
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
            resolution.bindings.insert(id, found);
            continue;
        }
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
                made_by: vec![(id, 0)],
                origin: node.origin.clone(),
            });
        }
        resolution.bindings.insert(id, bindings);
    }
    Ok(())
}
