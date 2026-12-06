// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The actions every language shares, planned from their scope's binding
//! once each language has bound its scopes: removing, renaming, disabling
//! and guarding a scope, code before each `return`, tokens replaced as the
//! file's grammar reads them, and arguments inserted.

use std::ops::Range;

use anyhow::Result;
use serde_json::json;

use crate::ast_grep::{AstGrep, Rule};
use crate::code::{append_to_list, line_start};
use crate::decl::{language_of, Action, Guard, Kind};
use crate::edit::{indent_lines, line_indent};
use crate::graph::{Edit, Graph, NodeId, Resolution};

/// Where the line holding `offset` ends, past its line break.
fn next_line(source: &str, offset: usize) -> usize {
    source[offset..].find('\n').map_or(source.len(), |e| offset + e + 1)
}

/// Whether `range` has its lines to itself, a comment after it on its last
/// line, such as `// namespace foo`, being its own.
fn alone(source: &str, file: &str, range: &Range<usize>) -> bool {
    let after = source[range.end..next_line(source, range.end)].trim();
    let commented = comment_starts(file).iter().any(|m| after.starts_with(m));
    source[line_start(source, range.start)..range.start].trim().is_empty()
        && (after.is_empty() || commented)
}

/// The line comment marker of `file`'s language.
fn comment_marker(file: &str) -> &'static str {
    match language_of(file) {
        Some("python" | "gn") => "#",
        _ => "//",
    }
}

/// How lines of comments open in `file`'s language; none for text.
fn comment_starts(file: &str) -> &'static [&'static str] {
    match language_of(file) {
        Some("python" | "gn") => &["#"],
        Some(_) => &["//", "/*", "*"],
        None => &[],
    }
}

/// The ast-grep rule for every code token spelling `name` in `language`,
/// strings and comments aside, as `cxx.name` matches C++'s.
fn token_rule(language: &str, name: &str) -> serde_json::Value {
    let kinds: &[&str] = match language {
        // `cxx.name`'s, and members' names as well.
        "cpp" => {
            return json!({"any": [
                crate::cxx::name_tokens(name),
                {"kind": "field_identifier", "regex": format!("^{}$", regex::escape(name))},
            ]});
        }
        "java" => &["identifier", "type_identifier"],
        "typescript" => &[
            "identifier",
            "property_identifier",
            "type_identifier",
            "shorthand_property_identifier",
            "shorthand_property_identifier_pattern",
        ],
        _ => &["identifier"],
    };
    json!({
        "regex": format!("^{}$", regex::escape(name)),
        "any": kinds.iter().map(|k| json!({"kind": k})).collect::<Vec<_>>(),
    })
}

struct Planner<'a> {
    ast_grep: &'a AstGrep,
    graph: &'a Graph,
    file: &'a str,
    source: &'a str,
    resolution: &'a mut Resolution,
}

impl Planner<'_> {
    fn single(&self, id: NodeId) -> Option<Range<usize>> {
        match self.resolution.bindings.get(&id).map(Vec::as_slice) {
            Some([range]) => Some(range.clone()),
            _ => None,
        }
    }

    /// What the scope's code spans: its binding, or for a GN target,
    /// template or condition, which binds its body, from the head opening
    /// it on the body's line.
    fn span(&self, id: NodeId) -> Option<Range<usize>> {
        let range = self.single(id)?;
        match self.graph.nodes[id].kind {
            Kind::GnTarget | Kind::GnTemplate | Kind::GnCondition => {
                let start = line_start(self.source, range.start);
                let head = &self.source[start..range.start];
                Some(start + head.len() - head.trim_start().len()..range.end)
            }
            // With the keywords declaring it, and a variable with its `;`.
            Kind::TsType
            | Kind::TsInterface
            | Kind::TsEnum
            | Kind::TsFunction
            | Kind::TsVariable => {
                static KEYWORDS: std::sync::LazyLock<regex::Regex> = std::sync::LazyLock::new(
                    || {
                        regex::Regex::new(r"^[ \t]*(?:(?:export|default|declare|abstract|async|const|let|var)[ \t]+)+$")
                        .expect("valid")
                    },
                );
                let line = line_start(self.source, range.start);
                let head = &self.source[line..range.start];
                let start = match KEYWORDS.is_match(head) {
                    true => line + head.len() - head.trim_start().len(),
                    false => range.start,
                };
                let rest = &self.source[range.end..];
                let blanks = rest.len() - rest.trim_start_matches([' ', '\t']).len();
                let kind = self.graph.nodes[id].kind;
                let end = match kind == Kind::TsVariable && rest[blanks..].starts_with(';') {
                    true => range.end + blanks + 1,
                    false => range.end,
                };
                Some(start..end)
            }
            _ => Some(range),
        }
    }

    fn edit(&mut self, id: NodeId, index: usize, range: Range<usize>, text: String) {
        self.resolution.edits.push(Edit {
            range,
            text,
            within: None,
            creates: None,
            made_by: vec![(id, index)],
            origin: self.graph.nodes[id].origin.clone(),
        });
    }

    fn conflict(&mut self, id: NodeId, message: &str) {
        self.resolution.conflicts.push((id, message.to_owned()));
    }

    /// The scope's lines, when it has them to itself.
    fn lines(&mut self, id: NodeId) -> Option<Range<usize>> {
        let range = self.span(id)?;
        if !alone(self.source, self.file, &range) {
            self.conflict(id, "shares its lines with other code");
            return None;
        }
        Some(line_start(self.source, range.start)..next_line(self.source, range.end))
    }

    /// The scope's span, with the comment lines directly above it and one
    /// of the blank lines around it, when it has its lines to itself.
    fn delete(&mut self, id: NodeId, index: usize) {
        let Some(mut range) = self.span(id) else {
            return;
        };
        // An element of a list goes with the comma after it.
        let element = matches!(
            self.graph.nodes[id].kind,
            Kind::TsObjectKey | Kind::PyDictKey | Kind::PyEntry | Kind::Json5Entry
        );
        let rest = &self.source[range.end..];
        let blanks = rest.len() - rest.trim_start_matches([' ', '\t']).len();
        if element && rest[blanks..].starts_with(',') {
            range.end += blanks + 1;
        }
        if !alone(self.source, self.file, &range) {
            let rest = &self.source[range.end..];
            let end = range.end + rest.len() - rest.trim_start_matches([' ', '\t']).len();
            return self.edit(id, index, range.start..end, String::new());
        }
        let mut start = line_start(self.source, range.start);
        while start > 0 {
            let above = line_start(self.source, start - 1);
            let line = self.source[above..start - 1].trim_start();
            if !comment_starts(self.file).iter().any(|m| line.starts_with(m)) || above == 0 {
                break;
            }
            start = above;
        }
        let mut end = next_line(self.source, range.end);
        // So does one opening the file.
        let blank_before = start == 0 || (start >= 2 && &self.source[start - 2..start] == "\n\n");
        if blank_before && self.source[end..].starts_with('\n') {
            end += 1;
        }
        self.edit(id, index, start..end, String::new());
    }

    /// The scope's lines, commented out, or for C++ preprocessed out.
    fn disable(&mut self, id: NodeId, index: usize) {
        let Some(lines) = self.lines(id) else {
            return;
        };
        if language_of(self.file) == Some("cpp") {
            self.edit(id, index, lines.start..lines.start, "#if 0\n".to_owned());
            return self.edit(id, index, lines.end..lines.end, "#endif\n".to_owned());
        }
        let marker = comment_marker(self.file);
        let text = &self.source[lines.clone()];
        let indent = text
            .lines()
            .filter(|l| !l.trim().is_empty())
            .map(|l| l.len() - l.trim_start().len())
            .min()
            .unwrap_or(0);
        let commented: String = text
            .split_inclusive('\n')
            .map(|l| match l.trim().is_empty() {
                true => l.to_owned(),
                false => format!("{}{marker} {}", &l[..indent], &l[indent..]),
            })
            .collect();
        self.edit(id, index, lines, commented);
    }

    fn guard(&mut self, id: NodeId, index: usize, guard: &Guard) {
        let language = language_of(self.file);
        let Some(lines) = self.lines(id) else {
            return;
        };
        match guard {
            Guard::Preprocessor(condition) if language == Some("cpp") => {
                self.edit(id, index, lines.start..lines.start, format!("#if {condition}\n"));
                self.edit(id, index, lines.end..lines.end, format!("#endif  // {condition}\n"));
            }
            Guard::Gn(condition) if language == Some("gn") => {
                let indent = line_indent(self.source, lines.start).to_owned();
                let inner = indent_lines(&self.source[lines.clone()], "  ");
                let text = format!("{indent}if ({condition}) {{\n{inner}\n{indent}}}\n");
                self.edit(id, index, lines, text);
            }
            Guard::Preprocessor(_) => self.conflict(id, "`preprocessor_if` guards C++ only"),
            Guard::Gn(_) => self.conflict(id, "`gn_if` guards GN only"),
        }
    }

    /// Each code token `old` within `range`, as `new`: as its file's
    /// grammar reads tokens, or for a file with none, each whole word.
    fn replace_tokens(
        &mut self,
        id: NodeId,
        index: usize,
        range: Range<usize>,
        old: &str,
        new: &str,
    ) -> Result<Vec<Range<usize>>> {
        let found: Vec<Range<usize>> = match language_of(self.file) {
            Some(language) => {
                let text = match language {
                    "cpp" => crate::blank::for_parsing(self.source),
                    _ => self.source.to_owned(),
                };
                let rules = [Rule::new("tokens", token_rule(language, old))];
                let found = self.ast_grep.scan(language, &rules, &text)?;
                found.get("tokens").into_iter().flatten().map(|m| m.range.clone()).collect()
            }
            None => regex::Regex::new(&format!(r"\b{}\b", regex::escape(old)))
                .expect("escaped")
                .find_iter(self.source)
                .map(|m| m.range())
                .collect(),
        };
        let mut tokens: Vec<Range<usize>> =
            found.into_iter().filter(|t| range.start <= t.start && t.end <= range.end).collect();
        tokens.sort_by_key(|t| t.start);
        tokens.dedup();
        for token in &tokens {
            self.edit(id, index, token.clone(), new.to_owned());
        }
        Ok(tokens)
    }

    /// The argument at `position`, its neighbours written as they are.
    fn insert_argument(
        &mut self,
        id: NodeId,
        index: usize,
        argument: &str,
        position: usize,
    ) -> Result<()> {
        let Some(call) = self.single(id) else {
            return Ok(());
        };
        let Some(language) = language_of(self.file) else {
            return Ok(());
        };
        // The argument list ending the call, each argument as its own node.
        let kind = match language {
            "typescript" => "arguments",
            _ => "argument_list",
        };
        let rules = [Rule::new(
            "lists",
            json!({"pattern": {"context": "f($$$ARGUMENTS)", "selector": kind}}),
        )];
        let text = match language {
            "cpp" => crate::blank::for_parsing(self.source),
            _ => self.source.to_owned(),
        };
        let found = self.ast_grep.scan(language, &rules, &text)?;
        let Some(list) = found
            .get("lists")
            .into_iter()
            .flatten()
            .find(|l| l.range.end == call.end && call.start <= l.range.start)
            .cloned()
        else {
            self.conflict(id, "ends in no argument list");
            return Ok(());
        };
        // Its nodes, separators and comments among them.
        let comment = |r: &Range<usize>| {
            let text = &self.source[r.clone()];
            text == "," || ["//", "/*", "#"].iter().any(|m| text.starts_with(m))
        };
        let elements: Vec<Range<usize>> = list
            .multi
            .get("ARGUMENTS")
            .into_iter()
            .flatten()
            .filter(|r| !comment(r))
            .cloned()
            .collect();
        let list = list.range;
        let open = list.start;
        if position > elements.len() {
            let message =
                format!("has {} arguments, too few for one at {position}", elements.len());
            self.conflict(id, &message);
            return Ok(());
        }
        match elements.get(position) {
            None => match elements.last() {
                Some(last) => {
                    let (range, text) = append_to_list(self.source, last, &[argument.to_owned()]);
                    self.edit(id, index, range, text);
                }
                None => self.edit(id, index, open + 1..open + 1, argument.to_owned()),
            },
            Some(next) => {
                // On the next's line, if it opens one, else beside it.
                let opens_line =
                    self.source[line_start(self.source, next.start)..next.start].trim().is_empty();
                let text = match opens_line {
                    true => format!("{argument},\n{}", line_indent(self.source, next.start)),
                    false => format!("{argument}, "),
                };
                self.edit(id, index, next.start..next.start, text);
            }
        }
        Ok(())
    }

    /// Code on lines before each `return` of the body, those of the
    /// functions and lambdas within it aside.
    fn before_return(&mut self, id: NodeId, index: usize, code: &str) -> Result<()> {
        let Some(body) = self.single(id) else {
            return Ok(());
        };
        let language = language_of(self.file).unwrap_or_default();
        let nested = match language {
            "cpp" => vec!["lambda_expression"],
            "java" => vec!["lambda_expression", "class_body"],
            "typescript" => vec![
                "arrow_function",
                "function_expression",
                "function_declaration",
                "generator_function_declaration",
                "method_definition",
                "class_body",
            ],
            "python" => vec!["function_definition", "lambda"],
            _ => {
                self.conflict(id, "has no returns plaster can find");
                return Ok(());
            }
        };
        let rules = [
            Rule::new("returns", json!({"kind": "return_statement"})),
            Rule::new(
                "nested",
                json!({"any": nested.iter().map(|k| json!({"kind": k})).collect::<Vec<_>>()}),
            ),
        ];
        let text = match language {
            "cpp" => crate::blank::for_parsing(self.source),
            _ => self.source.to_owned(),
        };
        let found = self.ast_grep.scan(language, &rules, &text)?;
        let within = |r: &Range<usize>| body.start <= r.start && r.end <= body.end;
        let nested: Vec<Range<usize>> = found
            .get("nested")
            .into_iter()
            .flatten()
            .map(|m| m.range.clone())
            .filter(|r| within(r) && *r != body)
            .collect();
        let mut returns: Vec<Range<usize>> = found
            .get("returns")
            .into_iter()
            .flatten()
            .map(|m| m.range.clone())
            .filter(|r| within(r) && !nested.iter().any(|n| n.start <= r.start && r.end <= n.end))
            .collect();
        returns.sort_by_key(|r| r.start);
        if returns.is_empty() {
            self.conflict(id, "has no `return`");
        }
        for ret in returns {
            let start = line_start(self.source, ret.start);
            if !self.source[start..ret.start].trim().is_empty() {
                self.conflict(id, "has a `return` sharing its line, which code cannot go before");
                continue;
            }
            // A line before the body of an `if` or `else` without braces
            // would take its place.
            let above = self.source[..start].trim_end();
            if language != "python" && (above.ends_with(')') || above.ends_with("else")) {
                self.conflict(id, "has a `return` an `if` or `else` holds without braces");
                continue;
            }
            let indent = line_indent(self.source, ret.start);
            self.edit(id, index, start..start, format!("{}\n", indent_lines(code, indent)));
        }
        Ok(())
    }

    /// Each whole token of the declaration's name in the file, renamed.
    fn rename(&mut self, id: NodeId, index: usize, new: &str) -> Result<()> {
        let name = self.graph.nodes[id].name.clone();
        let old = name.rsplit(['.', ':']).next().unwrap_or(&name).to_owned();
        if self.single(id).is_some() {
            self.replace_tokens(id, index, 0..self.source.len(), &old, new)?;
        }
        Ok(())
    }
}

/// Plans `file`'s shared actions and binds its `replace_token` nodes.
pub fn resolve(
    ast_grep: &AstGrep,
    graph: &Graph,
    file: &str,
    source: &str,
    resolution: &mut Resolution,
) -> Result<()> {
    let mut planner = Planner { ast_grep, graph, file, source, resolution };
    for id in graph.file_nodes(file) {
        let node = &graph.nodes[id];
        if node.kind == Kind::Token {
            let scope = match node.parent {
                None => Some(0..source.len()),
                Some(parent) => planner.single(parent),
            };
            let Some(scope) = scope else {
                planner.resolution.bindings.insert(id, Vec::new());
                continue;
            };
            let Some(Action::ReplaceToken(new)) = node.actions.first() else {
                unreachable!("tokens hold their replacement");
            };
            let tokens = planner.replace_tokens(id, 0, scope, &node.name.clone(), &new.clone())?;
            planner.resolution.bindings.insert(id, tokens);
            continue;
        }
        for (index, action) in node.actions.iter().enumerate() {
            match action {
                Action::Delete => planner.delete(id, index),
                Action::Disable => planner.disable(id, index),
                Action::Guard(guard) => planner.guard(id, index, guard),
                Action::RenameTo(new) => planner.rename(id, index, new)?,
                Action::InsertArgument { argument, position } => {
                    planner.insert_argument(id, index, argument, *position)?
                }
                Action::BeforeReturn(code) => planner.before_return(id, index, code)?,
                _ => {}
            }
        }
    }
    Ok(())
}
