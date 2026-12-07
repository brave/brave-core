// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The actions every language shares, planned from their scope's binding
//! once each language has bound its scopes: removing, renaming, disabling
//! and guarding a scope, code before each `return`, tokens replaced as the
//! file's grammar reads them, and arguments inserted.

use anyhow::Result;
use serde_json::json;

use crate::ast_grep::{AstGrep, Rule};
use crate::code::append_to_list;
use crate::conflict::Conflict;
use crate::decl::{Action, Code, GnKind, Guard, Json5Kind, Kind, PyKind, Shared, TsKind};
use crate::graph::{ActionId, Edit, Graph, NodeId, Resolution};
use crate::language::Language;
use crate::lines::{indent_lines, line_indent, line_start, next_line};
use crate::span::Span;

/// Whether `range` has its lines to itself, a comment after it on its last
/// line, such as `// namespace foo`, being its own.
fn alone(source: &str, file: &str, range: Span) -> bool {
    let after = source[range.end..next_line(source, range.end)].trim();
    let commented = comment_starts(file).iter().any(|m| after.starts_with(m));
    source[line_start(source, range.start)..range.start].trim().is_empty()
        && (after.is_empty() || commented)
}

/// The line comment marker of `file`'s language, or `//` for text.
fn comment_marker(file: &str) -> &'static str {
    Language::of(file).map_or("//", Language::line_comment)
}

/// How lines of comments open in `file`'s language; none for text.
fn comment_starts(file: &str) -> &'static [&'static str] {
    Language::of(file).map_or(&[], Language::comment_starts)
}

/// The ast-grep rule for every code token spelling `name` in `language`,
/// strings and comments aside.
fn token_rule(language: Language, name: &str) -> serde_json::Value {
    json!({
        "regex": format!("^{}$", regex::escape(name)),
        "any": language.token_kinds().iter().map(|k| json!({"kind": k})).collect::<Vec<_>>(),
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
    fn single(&self, id: NodeId) -> Option<Span> {
        match self.resolution.bindings.get(&id).map(Vec::as_slice) {
            Some([span]) => Some(*span),
            _ => None,
        }
    }

    /// What the scope's code spans: its binding, or for a GN target,
    /// template or condition, which binds its body, from the head opening
    /// it on the body's line.
    fn span(&self, id: NodeId) -> Option<Span> {
        let range = self.single(id)?;
        match self.graph.nodes[id].kind {
            Kind::Gn(GnKind::Target | GnKind::Template | GnKind::Condition) => {
                let start = line_start(self.source, range.start);
                let head = &self.source[start..range.start];
                Some(Span::new(start + head.len() - head.trim_start().len(), range.end))
            }
            // With the keywords declaring it, and a variable with its `;`.
            Kind::Ts(
                TsKind::Type
                | TsKind::Interface
                | TsKind::Enum
                | TsKind::Function
                | TsKind::Variable,
            ) => {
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
                let end =
                    match kind == Kind::Ts(TsKind::Variable) && rest[blanks..].starts_with(';') {
                        true => range.end + blanks + 1,
                        false => range.end,
                    };
                Some(Span::new(start, end))
            }
            _ => Some(range),
        }
    }

    fn edit(&mut self, id: NodeId, index: usize, range: Span, text: String) {
        self.resolution.edits.push(Edit {
            range,
            text,
            within: None,
            creates: None,
            made_by: vec![ActionId::new(id, index)],
        });
    }

    fn conflict(&mut self, id: NodeId, conflict: Conflict) {
        self.resolution.conflicts.push((id, conflict));
    }

    /// The scope's lines, when it has them to itself.
    fn lines(&mut self, id: NodeId) -> Option<Span> {
        let range = self.span(id)?;
        if !alone(self.source, self.file, range) {
            self.conflict(id, Conflict::SharesLines);
            return None;
        }
        Some(Span::new(line_start(self.source, range.start), next_line(self.source, range.end)))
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
            Kind::Ts(TsKind::ObjectKey)
                | Kind::Py(PyKind::DictKey | PyKind::Entry)
                | Kind::Json5(Json5Kind::Entry)
        );
        let rest = &self.source[range.end..];
        let blanks = rest.len() - rest.trim_start_matches([' ', '\t']).len();
        if element && rest[blanks..].starts_with(',') {
            range.end += blanks + 1;
        }
        if !alone(self.source, self.file, range) {
            let rest = &self.source[range.end..];
            let end = range.end + rest.len() - rest.trim_start_matches([' ', '\t']).len();
            return self.edit(id, index, Span::new(range.start, end), String::new());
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
        self.edit(id, index, Span::new(start, end), String::new());
    }

    /// The scope's lines, commented out, or for C++ preprocessed out.
    fn disable(&mut self, id: NodeId, index: usize) {
        let Some(lines) = self.lines(id) else {
            return;
        };
        if Language::of(self.file) == Some(Language::Cxx) {
            self.edit(id, index, Span::empty(lines.start), "#if 0\n".to_owned());
            return self.edit(id, index, Span::empty(lines.end), "#endif\n".to_owned());
        }
        let marker = comment_marker(self.file);
        let text = &self.source[lines];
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
        let language = Language::of(self.file);
        let Some(lines) = self.lines(id) else {
            return;
        };
        match guard {
            Guard::Preprocessor(condition) if language == Some(Language::Cxx) => {
                self.edit(id, index, Span::empty(lines.start), format!("#if {condition}\n"));
                self.edit(id, index, Span::empty(lines.end), format!("#endif  // {condition}\n"));
            }
            Guard::Gn(condition) if language == Some(Language::Gn) => {
                let indent = line_indent(self.source, lines.start).to_owned();
                let inner = indent_lines(&self.source[lines], "  ");
                let text = format!("{indent}if ({condition}) {{\n{inner}\n{indent}}}\n");
                self.edit(id, index, lines, text);
            }
            Guard::Preprocessor(_) => self
                .conflict(id, Conflict::GuardsOnly { guard: "preprocessor_if", language: "C++" }),
            Guard::Gn(_) => {
                self.conflict(id, Conflict::GuardsOnly { guard: "gn_if", language: "GN" })
            }
        }
    }

    /// Each code token `old` within `range`, as `new`: as its file's
    /// grammar reads tokens, or for a file with none, each whole word.
    fn replace_tokens(
        &mut self,
        id: NodeId,
        index: usize,
        range: Span,
        old: &str,
        new: &str,
    ) -> Result<Vec<Span>> {
        let found: Vec<Span> = match Language::of(self.file) {
            Some(language) => {
                let rules = [Rule::new("tokens", token_rule(language, old))];
                let found =
                    self.ast_grep.scan(language, &rules, &language.parse_text(self.source))?;
                found.get("tokens").into_iter().flatten().map(|m| m.range).collect()
            }
            None => regex::Regex::new(&format!(r"\b{}\b", regex::escape(old)))
                .expect("escaped")
                .find_iter(self.source)
                .map(|m| m.range().into())
                .collect(),
        };
        let mut tokens: Vec<Span> = found.into_iter().filter(|&t| range.contains(t)).collect();
        tokens.sort_by_key(|t| t.start);
        tokens.dedup();
        for &token in &tokens {
            self.edit(id, index, token, new.to_owned());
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
        let Some(language) = Language::of(self.file) else {
            return Ok(());
        };
        // The argument list ending the call, each argument as its own node.
        let selector = language.argument_list_kind();
        let rules = [Rule::new(
            "lists",
            json!({"pattern": {"context": "f($$$ARGUMENTS)", "selector": selector}}),
        )];
        let found = self.ast_grep.scan(language, &rules, &language.parse_text(self.source))?;
        let Some(list) = found
            .get("lists")
            .into_iter()
            .flatten()
            .find(|l| l.range.end == call.end && call.start <= l.range.start)
            .cloned()
        else {
            self.conflict(id, Conflict::NoArgumentList);
            return Ok(());
        };
        // Its nodes, separators and comments among them.
        let comment = |&span: &Span| {
            let text = &self.source[span];
            text == "," || ["//", "/*", "#"].iter().any(|m| text.starts_with(m))
        };
        let elements: Vec<Span> = list
            .multi
            .get("ARGUMENTS")
            .into_iter()
            .flatten()
            .copied()
            .filter(|span| !comment(span))
            .collect();
        let list = list.range;
        let open = list.start;
        if position > elements.len() {
            self.conflict(id, Conflict::TooFewArguments { count: elements.len(), position });
            return Ok(());
        }
        match elements.get(position) {
            None => match elements.last() {
                Some(last) => {
                    let (range, text) = append_to_list(self.source, *last, &[argument.to_owned()]);
                    self.edit(id, index, range, text);
                }
                None => self.edit(id, index, Span::empty(open + 1), argument.to_owned()),
            },
            Some(next) => {
                // On the next's line, if it opens one, else beside it.
                let opens_line =
                    self.source[line_start(self.source, next.start)..next.start].trim().is_empty();
                let text = match opens_line {
                    true => format!("{argument},\n{}", line_indent(self.source, next.start)),
                    false => format!("{argument}, "),
                };
                self.edit(id, index, Span::empty(next.start), text);
            }
        }
        Ok(())
    }

    /// Code on lines before each `return` of the body, those of the
    /// functions and lambdas within it aside.
    fn before_return(&mut self, id: NodeId, index: usize, code: &Code) -> Result<()> {
        let Some(body) = self.single(id) else {
            return Ok(());
        };
        let Some((language, nested)) =
            Language::of(self.file).and_then(|l| Some((l, l.nested_function_kinds()?)))
        else {
            self.conflict(id, Conflict::NoReturnsToFind);
            return Ok(());
        };
        let rules = [
            Rule::new("returns", json!({"kind": "return_statement"})),
            Rule::new(
                "nested",
                json!({"any": nested.iter().map(|k| json!({"kind": k})).collect::<Vec<_>>()}),
            ),
        ];
        let found = self.ast_grep.scan(language, &rules, &language.parse_text(self.source))?;
        let nested: Vec<Span> = found
            .get("nested")
            .into_iter()
            .flatten()
            .map(|m| m.range)
            .filter(|&span| body.contains(span) && span != body)
            .collect();
        let mut returns: Vec<Span> = found
            .get("returns")
            .into_iter()
            .flatten()
            .map(|m| m.range)
            .filter(|&span| body.contains(span) && !nested.iter().any(|n| n.contains(span)))
            .collect();
        returns.sort_by_key(|r| r.start);
        if returns.is_empty() {
            self.conflict(id, Conflict::NoReturn);
        }
        for ret in returns {
            let start = line_start(self.source, ret.start);
            if !self.source[start..ret.start].trim().is_empty() {
                self.conflict(id, Conflict::ReturnSharesLine);
                continue;
            }
            // A line before the body of an `if` or `else` without braces
            // would take its place.
            let above = self.source[..start].trim_end();
            if !language.indents_blocks() && (above.ends_with(')') || above.ends_with("else")) {
                self.conflict(id, Conflict::ReturnWithoutBraces);
                continue;
            }
            let indent = line_indent(self.source, ret.start);
            self.edit(id, index, Span::empty(start), format!("{}\n", code.indented(indent)));
        }
        Ok(())
    }

    /// Each whole token of the declaration's name in the file, renamed.
    fn rename(&mut self, id: NodeId, index: usize, new: &str) -> Result<()> {
        let name = self.graph.nodes[id].name.clone();
        let old = name.rsplit(['.', ':']).next().unwrap_or(&name).to_owned();
        if self.single(id).is_some() {
            self.replace_tokens(id, index, Span::up_to(self.source.len()), &old, new)?;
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
                None => Some(Span::up_to(source.len())),
                Some(parent) => planner.single(parent),
            };
            let Some(scope) = scope else {
                planner.resolution.bindings.insert(id, Vec::new());
                continue;
            };
            let Some(Action::Shared(Shared::ReplaceToken(new))) = node.actions.first() else {
                unreachable!("tokens hold their replacement");
            };
            let tokens = planner.replace_tokens(id, 0, scope, &node.name.clone(), &new.clone())?;
            planner.resolution.bindings.insert(id, tokens);
            continue;
        }
        for (index, action) in node.actions.iter().enumerate() {
            let Action::Shared(action) = action else {
                continue;
            };
            match action {
                Shared::Delete => planner.delete(id, index),
                Shared::Disable => planner.disable(id, index),
                Shared::Guard(guard) => planner.guard(id, index, guard),
                Shared::RenameTo(new) => planner.rename(id, index, new)?,
                Shared::InsertArgument { argument, position } => {
                    planner.insert_argument(id, index, argument, *position)?
                }
                Shared::BeforeReturn(code) => planner.before_return(id, index, code)?,
                // Planned with the token it replaces, above.
                Shared::ReplaceToken(_) => {}
            }
        }
    }
    Ok(())
}
