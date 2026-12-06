// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Regexes, the fallback matcher: each runs over the pristine text of its
//! scope's binding, or the whole file. Like the C++ vocabulary, it only
//! records matches and edits on the resolution; `Graph::check` judges them.

use anyhow::{anyhow, Result};

use crate::decl::{Action, Code, Kind, Pattern, Qualifier, Statement};
use crate::graph::{ActionId, Edit, Graph, Resolution};
use crate::span::Span;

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
    pub fn replacements(&self, text: &str, replace: &str) -> Result<Vec<(Span, String)>> {
        let mut found = Vec::new();
        match self {
            Compiled::Plain(regex) => {
                for captures in regex.captures_iter(text) {
                    let mut expanded = String::new();
                    captures.expand(replace, &mut expanded);
                    found.push((captures.get(0).expect("group 0 exists").range().into(), expanded));
                }
            }
            Compiled::Fancy(regex) => {
                for captures in regex.captures_iter(text) {
                    let captures = captures?;
                    let mut expanded = String::new();
                    captures.expand(replace, &mut expanded);
                    found.push((captures.get(0).expect("group 0 exists").range().into(), expanded));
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
fn lines(source: &str, scope: Span) -> Vec<Span> {
    let mut found = Vec::new();
    let mut at = line_start(source, scope.start);
    loop {
        let end = line_end(source, at);
        found.push(Span::new(at, end));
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
    scope: Span,
) -> Result<Vec<Span>> {
    let collapse = |t: &str| t.split_whitespace().collect::<Vec<_>>().join(" ");
    Ok(match node.kind {
        Kind::TextFile => vec![Span::up_to(source.len())],
        Kind::TextLine => {
            let wanted = collapse(&node.name);
            lines(source, scope)
                .into_iter()
                .filter(|l| collapse(&source[*l]) == wanted)
                .collect()
        }
        Kind::TextRegion => {
            let end_text = match &node.qualifier {
                Some(Qualifier::End(end)) => end.as_str(),
                _ => "",
            };
            let all = lines(source, scope);
            let mut found = Vec::new();
            for (i, line) in all.iter().enumerate() {
                if !source[*line].contains(node.name.as_str()) {
                    continue;
                }
                if let Some(end) =
                    all[i + 1..].iter().find(|l| source[**l].contains(end_text))
                {
                    found.push(Span::new(line.start, end.end));
                }
            }
            found
        }
        Kind::Anchor => {
            let Some(Action::AnchorCode { pattern, .. }) = node.actions.first() else {
                unreachable!("anchors hold their pattern");
            };
            compile(pattern)?
                .replacements(&source[scope], "")?
                .into_iter()
                .map(|(span, _)| span.shifted(scope.start))
                .collect()
        }
        _ => unreachable!("only text scopes and anchors bind here"),
    })
}

/// The edits a text scope's or an anchor's actions make on `range`.
fn plan(
    node: &crate::graph::Node,
    source: &str,
    range: Span,
) -> Vec<(usize, Span, String)> {
    let indent = crate::lines::line_indent(source, range.start);
    let lines_of = |code: &Code| code.indented(indent);
    let before = line_start(source, range.start);
    let after = line_end(source, range.end);
    let mut edits = Vec::new();
    for (index, action) in node.actions.iter().enumerate() {
        let edit = match (node.kind, action) {
            (Kind::TextFile, Action::Prepend(code)) => (Span::empty(0), format!("{}\n", code.as_str())),
            (Kind::TextFile, Action::Append(blocks)) => {
                let lead = if source.is_empty() || source.ends_with('\n') { "" } else { "\n" };
                let text: String = blocks.iter().map(|c| format!("{}\n", c.as_str())).collect();
                (Span::empty(source.len()), format!("{lead}{text}"))
            }
            (Kind::TextLine | Kind::Anchor, Action::Statement(Statement::InsertBefore(code)))
            | (Kind::Anchor, Action::AnchorCode { code, after: false, .. }) => {
                (Span::empty(before), format!("{}\n", lines_of(code)))
            }
            (Kind::TextLine | Kind::Anchor, Action::Statement(Statement::InsertAfter(code)))
            | (Kind::Anchor, Action::AnchorCode { code, after: true, .. }) => {
                (Span::empty(after), format!("\n{}", lines_of(code)))
            }
            (Kind::TextLine, Action::Statement(Statement::Replace(code))) => {
                (Span::new(before + indent.len(), after), lines_of(code).trim_start().to_owned())
            }
            // After the region's first line, and before its last.
            (Kind::TextRegion, Action::Prepend(code)) => {
                let at = line_end(source, range.start);
                (
                    Span::empty(at),
                    format!(
                        "\n{}",
                        code.indented(crate::lines::line_indent(source, range.start))
                    ),
                )
            }
            // At the indentation of the lines within, if it has any.
            (Kind::TextRegion, Action::Append(blocks)) => {
                let at = line_start(source, range.end);
                let inner = match at > range.start && line_start(source, at - 1) > range.start {
                    true => crate::lines::line_indent(source, line_start(source, at - 1)),
                    false => crate::lines::line_indent(source, at),
                };
                let text: String = blocks
                    .iter()
                    .map(|c| format!("{}\n", c.indented(inner)))
                    .collect();
                (Span::empty(at), text)
            }
            (_, Action::Shared(_)) => continue,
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
                None => Span::up_to(source.len()),
                Some(parent) => match resolution.bindings.get(&parent).map(Vec::as_slice) {
                    Some([span]) => *span,
                    _ => continue,
                },
            };
            let mut found = bind(node, source, scope)?;
            if let Some(nth) = node.nth {
                found = found.into_iter().nth(nth as usize - 1).into_iter().collect();
            }
            if let [span] = found.as_slice() {
                for (index, range, text) in plan(node, source, *span) {
                    resolution.edits.push(Edit {
                        range,
                        text,
                        within: None,
                        creates: None,
                        made_by: vec![ActionId::new(id, index)],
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
            None => Span::up_to(source.len()),
            Some(parent) => match resolution.bindings.get(&parent).map(Vec::as_slice) {
                Some([span]) => *span,
                // The check reports the unmatched or ambiguous scope.
                _ => continue,
            },
        };
        let compiled = compile(pattern)?;
        let mut bindings = Vec::new();
        for (range, text) in compiled.replacements(&source[scope], replace)? {
            let range = range.shifted(scope.start);
            bindings.push(range);
            resolution.edits.push(Edit {
                range,
                text,
                within: node.parent,
                creates: None,
                made_by: vec![ActionId::new(id, 0)],
            });
        }
        resolution.bindings.insert(id, bindings);
    }
    Ok(())
}
