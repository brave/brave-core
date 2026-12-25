// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! What resolving a file is in every language: binding each scope to the
//! matches of its ast-grep rule, within its parent's, and recording the
//! edits and conflicts of its actions. The actions that read alike in every
//! language, on statements and lists, are planned here once, from what the
//! language finds of them.

use std::collections::BTreeSet;
use std::sync::LazyLock;

use anyhow::Result;

use crate::ast_grep::{Match, Matches};
use crate::code::{append_to_list, beside, collapse, element_removals, removal, replacement};
use crate::conflict::Conflict;
use crate::decl::{Action, Code, Elements, Statement};
use crate::graph::{ActionId, Edit, Graph, NodeId, Resolution};
use crate::span::Span;

/// The id of a node's rule, from its path: `type_Foo__method_Bar__3`.
pub fn rule_id(graph: &Graph, id: NodeId) -> String {
    // Identifier characters only, which ast-grep requires of a utility's
    // id; the node's number keeps names that read alike apart.
    let segments: Vec<String> = graph.nodes[id]
        .key
        .path
        .iter()
        .map(|(kind, name)| {
            let kind = kind.as_str().split_once('.').map_or("", |(_, k)| k);
            let name: String = name
                .chars()
                .map(|c| if c.is_ascii_alphanumeric() || c == '_' { c } else { '_' })
                .collect();
            format!("{kind}_{name}")
        })
        .collect();
    format!("{}__{id}", segments.join("__"))
}

/// The id of a rule finding something of a node's, such as its statement.
pub fn aux_rule_id(graph: &Graph, id: NodeId, aux: &str) -> String {
    format!("{}__{aux}", rule_id(graph, id))
}

/// A language's side of resolving a file: binding its scopes and planning
/// their actions. `Resolver` holds what every language shares.
pub trait Backend<'a> {
    /// The resolution being built.
    fn resolver(&mut self) -> &mut Resolver<'a>;

    /// Binds the node: by default, to the matches of its rule.
    fn bind(&mut self, id: NodeId) {
        self.resolver().bind(id, |_| true);
    }

    /// Plans the node's actions: by default, each in turn.
    fn plan_node(&mut self, id: NodeId) -> Result<()> {
        plan_actions(self, id)
    }

    /// The statement the node is, or is in, that statement actions go
    /// beside or replace.
    fn statement_of(&self, id: NodeId) -> Option<Span>;

    /// Plans an action on the node's statement: by default, code beside or
    /// in place of `statement_of`'s.
    fn plan_statement(&mut self, act: ActionId, action: &'a Statement) {
        plan_statement(self, act, action);
    }

    /// The list the node holds, or none, with the conflict recorded, when
    /// upstream's value is not one.
    fn list(&mut self, id: NodeId) -> Option<List>;

    /// Plans an action on the elements of the node's list: by default, on
    /// those of `list`'s.
    fn plan_elements(&mut self, act: ActionId, action: &'a Elements) {
        plan_elements(self, act, action);
    }

    /// Plans one of the language's own actions.
    fn plan(&mut self, act: ActionId, action: &'a Action) -> Result<()>;
}

/// The nodes of `file` its language's backend resolves: all but those of
/// the shared vocabulary.
pub fn nodes(graph: &Graph, file: &str) -> Vec<NodeId> {
    graph
        .file_nodes(file)
        .into_iter()
        .filter(|&id| !graph.nodes[id].kind.language().is_none())
        .collect()
}

/// Binds every one of `nodes`, parents first, then plans their actions.
pub fn run<'a>(backend: &mut impl Backend<'a>, nodes: &[NodeId]) -> Result<Resolution> {
    for &id in nodes {
        backend.bind(id);
    }
    for &id in nodes {
        backend.plan_node(id)?;
    }
    Ok(std::mem::take(&mut backend.resolver().resolution))
}

/// Plans each of the node's actions the language plans: shared actions are
/// `shared`'s, and regexes `text`'s, once every scope is bound.
pub fn plan_actions<'a>(backend: &mut (impl Backend<'a> + ?Sized), id: NodeId) -> Result<()> {
    let graph = backend.resolver().graph;
    for (index, action) in graph.nodes[id].actions.iter().enumerate() {
        let act = ActionId::new(id, index);
        match action {
            Action::Shared(_) | Action::Regex { .. } => {}
            Action::Statement(action) => backend.plan_statement(act, action),
            Action::Elements(action) => backend.plan_elements(act, action),
            action => backend.plan(act, action)?,
        }
    }
    Ok(())
}

/// Plans `action` beside or in place of the node's statement, if it is or
/// is in one.
pub fn plan_statement<'a>(
    backend: &mut (impl Backend<'a> + ?Sized),
    act: ActionId,
    action: &Statement,
) {
    let statement = backend.statement_of(act.node);
    let r = backend.resolver();
    match (action, statement) {
        (Statement::InsertBefore(code), _) => r.insert_around(act, statement, code, false),
        (Statement::InsertAfter(code), _) => r.insert_around(act, statement, code, true),
        (Statement::Replace(code), Some(statement)) => {
            r.replace_statement(act, statement, Some(code))
        }
        (Statement::Remove, Some(statement)) => r.replace_statement(act, statement, None),
        (Statement::Replace(_) | Statement::Remove, None) => {}
    }
}

/// Plans `action` on the elements of the node's list, if it holds one.
pub fn plan_elements<'a>(
    backend: &mut (impl Backend<'a> + ?Sized),
    act: ActionId,
    action: &Elements,
) {
    let Some(list) = backend.list(act.node) else {
        return;
    };
    let r = backend.resolver();
    match action {
        Elements::Prepend(added) => r.prepend_elements(act, &list, added),
        Elements::Append(added) => r.append_elements(act, &list, added),
        Elements::Remove(names) => r.remove_elements(act, &list, names),
        Elements::Replace(replaced) => r.replace_elements(act, &list, replaced),
    }
}

/// A list a scope holds: the span within its brackets, and its elements.
pub struct List {
    /// The span between the brackets.
    pub region: Span,
    /// Each element, its comma aside.
    pub elements: Vec<Span>,
}

/// A file's resolution as it is built: what its rules matched, and what its
/// scopes bound and their actions made of it so far.
pub struct Resolver<'a> {
    /// The graph the file's nodes are in.
    pub graph: &'a Graph,
    /// The upstream text.
    pub source: &'a str,
    found: &'a Matches,
    /// What is recorded so far.
    pub resolution: Resolution,
}

impl<'a> Resolver<'a> {
    /// A resolver of `source`, whose rules found `found`.
    pub fn new(graph: &'a Graph, source: &'a str, found: &'a Matches) -> Resolver<'a> {
        Resolver { graph, source, found, resolution: Resolution::default() }
    }

    /// A resolver going on from `resolution`, which a file's backend
    /// recorded, without rule matches of its own: for the vocabulary every
    /// language shares.
    pub fn resume(graph: &'a Graph, source: &'a str, resolution: Resolution) -> Resolver<'a> {
        static NO_MATCHES: LazyLock<Matches> = LazyLock::new(Matches::new);
        Resolver { graph, source, found: &NO_MATCHES, resolution }
    }

    /// The matches of the rule `rule`, in source order.
    pub fn matches(&self, rule: &str) -> &'a [Match] {
        self.found.get(rule).map_or(&[], Vec::as_slice)
    }

    /// The matches of the node's rule.
    pub fn matches_of(&self, id: NodeId) -> &'a [Match] {
        self.matches(&rule_id(self.graph, id))
    }

    /// The node's binding, with its captures, when it has exactly one.
    pub fn single(&self, id: NodeId) -> Option<&'a Match> {
        let [span] = self.resolution.bindings.get(&id)?.as_slice() else {
            return None;
        };
        self.matches_of(id).iter().find(|m| m.range == *span)
    }

    /// Every span the node bound, none if it is unbound.
    pub fn bound(&self, id: NodeId) -> &[Span] {
        self.resolution.bindings.get(&id).map_or(&[], Vec::as_slice)
    }

    /// The node's single binding's span.
    pub fn span(&self, id: NodeId) -> Option<Span> {
        match self.resolution.bindings.get(&id)?.as_slice() {
            [span] => Some(*span),
            _ => None,
        }
    }

    /// Binds the node to the matches of its rule that `keep` accepts.
    pub fn bind(&mut self, id: NodeId, keep: impl Fn(&Match) -> bool) {
        let spans = self.matches_of(id).iter().filter(|m| keep(m)).map(|m| m.range).collect();
        self.bind_spans(id, spans);
    }

    /// Binds the node to those of `spans` within one of its parent's
    /// bindings, or the whole file at the top level: the `nth` of them if
    /// it says which.
    pub fn bind_spans(&mut self, id: NodeId, spans: Vec<Span>) {
        let node = &self.graph.nodes[id];
        let file = [Span::up_to(self.source.len())];
        let parents = match node.parent {
            Some(p) => self.resolution.bindings.get(&p).map_or(&[][..], Vec::as_slice),
            None => &file,
        };
        let mut found: Vec<Span> =
            spans.into_iter().filter(|s| parents.iter().any(|p| p.contains(*s))).collect();
        if let Some(nth) = node.nth {
            found.sort_by_key(|s| s.start);
            found = found.into_iter().nth(nth as usize - 1).into_iter().collect();
        }
        self.resolution.bindings.insert(id, found);
    }

    /// Binds the node to the whole file.
    pub fn bind_file(&mut self, id: NodeId) {
        self.resolution.bindings.insert(id, vec![Span::up_to(self.source.len())]);
    }

    /// The matches of one of the node's auxiliary rules within its single
    /// binding, in source order.
    pub fn within(&self, id: NodeId, aux: &str) -> Vec<&'a Match> {
        let Some(outer) = self.span(id) else {
            return Vec::new();
        };
        let mut inner: Vec<&Match> = self
            .matches(&aux_rule_id(self.graph, id, aux))
            .iter()
            .filter(|m| outer.contains(m.range))
            .collect();
        inner.sort_by_key(|m| m.range.start);
        inner
    }

    /// The innermost match of the node's `statement` rule holding its
    /// binding: the statement a call or an expression is in.
    pub fn enclosing_statement(&self, id: NodeId) -> Option<Span> {
        let found = self.span(id)?;
        self.matches(&aux_rule_id(self.graph, id, "statement"))
            .iter()
            .map(|m| m.range)
            .filter(|s| s.contains(found))
            .min_by_key(|s| s.len())
    }

    /// Records an edit `act` makes within its node's span.
    pub fn edit(&mut self, act: ActionId, range: Span, text: String) {
        self.push(act, range, text, Some(act.node));
    }

    /// Records an edit `act` makes beside its node's span: around or in
    /// place of the statement holding it.
    pub fn edit_beside(&mut self, act: ActionId, range: Span, text: String) {
        self.push(act, range, text, None);
    }

    /// Records an edit `act` makes within another node's span, as a
    /// section's members are within its type's.
    pub fn edit_within(&mut self, act: ActionId, within: NodeId, range: Span, text: String) {
        self.push(act, range, text, Some(within));
    }

    fn push(&mut self, act: ActionId, range: Span, text: String, within: Option<NodeId>) {
        let edit = Edit::new(range, text, vec![act]);
        self.record(match within {
            Some(node) => edit.within(node),
            None => edit,
        });
    }

    /// Records `edit` as built: one several actions make together, or one
    /// creating a node.
    pub fn record(&mut self, edit: Edit) {
        self.resolution.edits.push(edit);
    }

    /// Records what keeps one of the node's actions from applying.
    pub fn conflict(&mut self, id: NodeId, conflict: Conflict) {
        self.resolution.conflicts.push((id, conflict));
    }

    /// Code on lines of its own before or after `statement`, the one
    /// `act`'s node is or is in, if it is in one.
    pub fn insert_around(
        &mut self,
        act: ActionId,
        statement: Option<Span>,
        code: &Code,
        after: bool,
    ) {
        let Some(statement) = statement else {
            if self.span(act.node).is_some() {
                self.conflict(act.node, Conflict::NotInStatement);
            }
            return;
        };
        let (range, text) = beside(self.source, statement, code, after);
        self.edit_beside(act, range, text);
    }

    /// `statement` replaced with `code`, or removed with its line if
    /// there is none.
    pub fn replace_statement(&mut self, act: ActionId, statement: Span, code: Option<&Code>) {
        match code {
            Some(code) => {
                let text = replacement(self.source, code, statement);
                self.edit_beside(act, statement, text);
            }
            None => {
                let range = removal(self.source, statement);
                self.edit_beside(act, range, String::new());
            }
        }
    }

    /// `added` at the list's start, ahead of the comments opening it, as
    /// those describe its first elements: on lines of their own, at its
    /// first line's indentation, when it spans lines.
    pub fn prepend_elements(&mut self, act: ActionId, list: &List, added: &[String]) {
        let text = &self.source[list.region];
        let at = Span::empty(list.region.start);
        if !text.contains('\n') {
            let rest = if text.trim().is_empty() { "" } else { ", " };
            return self.edit(act, at, format!("{}{rest}", added.join(", ")));
        }
        let indent = text[1..]
            .lines()
            .find(|l| !l.trim().is_empty())
            .map_or("", |l| &l[..l.len() - l.trim_start().len()]);
        let lines: String = added.iter().map(|e| format!("\n{indent}{e},")).collect();
        self.edit(act, at, lines);
    }

    /// `added` after the list's last element, removed or not, as removing
    /// one takes the comma before it; at its start if none remains.
    pub fn append_elements(&mut self, act: ActionId, list: &List, added: &[String]) {
        let removed: Vec<String> = self.graph.nodes[act.node]
            .actions
            .iter()
            .filter_map(|a| match a {
                Action::Elements(Elements::Remove(names)) => {
                    Some(names.iter().map(|n| collapse(n)))
                }
                _ => None,
            })
            .flatten()
            .collect();
        let kept = list.elements.iter().any(|e| !removed.contains(&collapse(&self.source[*e])));
        let (range, text) = match list.elements.last() {
            Some(last) if kept => append_to_list(self.source, *last, added),
            _ => (Span::empty(list.region.start), added.join(", ")),
        };
        self.edit(act, range, text);
    }

    /// Each element of the list written as `old`, as `new`.
    pub fn replace_elements(&mut self, act: ActionId, list: &List, replaced: &[(String, String)]) {
        for (old, new) in replaced {
            match self.element(list, old) {
                Some(position) => self.edit(act, list.elements[position], new.clone()),
                None => self.conflict(act.node, Conflict::NoElement(collapse(old))),
            }
        }
    }

    /// The elements of the list written as `names`, with their commas.
    pub fn remove_elements(&mut self, act: ActionId, list: &List, names: &[String]) {
        let mut positions = BTreeSet::new();
        for name in names {
            match self.element(list, name) {
                Some(position) => {
                    positions.insert(position);
                }
                None => self.conflict(act.node, Conflict::NoElement(collapse(name))),
            }
        }
        for range in element_removals(&list.elements, &positions) {
            self.edit(act, range, String::new());
        }
    }

    /// Where the element written as `text`, blanks aside, is in the list.
    fn element(&self, list: &List, text: &str) -> Option<usize> {
        let wanted = collapse(text);
        list.elements.iter().position(|e| collapse(&self.source[*e]) == wanted)
    }
}
