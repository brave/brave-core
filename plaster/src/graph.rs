// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The graph of every plaster's declarations, and every invariant plaster
//! enforces, as checks on it.
//!
//! Finalising builds the graph from all files' declarations and checks its
//! structure. Resolving a file against upstream only records facts on it:
//! the spans each scope node matched, and the edits each node owns. `check`
//! then validates those facts. Vocabulary code never validates anything.

use crate::span::Span;
use std::collections::{BTreeMap, HashMap};
use std::fmt;

use anyhow::{bail, Result};

use crate::conflict::Conflict;
use crate::decl::{
    Action, CxxKind, Decl, Expect, GnKind, JavaKind, Json5Kind, Kind, Origin, PyKind, Qualifier,
    TextKind, TsKind,
};
use crate::language::Language;

/// A node, by its index in `Graph::nodes`.
pub type NodeId = usize;

/// One of a node's actions, by its index in `Node::actions`: what makes an
/// edit.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct ActionId {
    /// The node.
    pub node: NodeId,
    /// The action's index among the node's.
    pub index: usize,
}

impl ActionId {
    /// Action `index` of `node`.
    pub fn new(node: NodeId, index: usize) -> ActionId {
        ActionId { node, index }
    }
}

/// A node's identity: its upstream file and its path of scopes in it.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub struct Key {
    /// The upstream file.
    pub file: String,
    /// The scopes from the top of the file down to the node, by kind and name.
    pub path: Vec<(Kind, String)>,
}

impl fmt::Display for Key {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let path: Vec<String> =
            self.path.iter().map(|(kind, name)| format!("{}({name:?})", kind.as_str())).collect();
        write!(f, "{}: {}", self.file, path.join(" > "))
    }
}

/// A scope or regex a plaster declares, or one its children imply.
#[derive(Debug)]
pub struct Node {
    /// Its identity.
    pub key: Key,
    /// What it matches.
    pub kind: Kind,
    /// What it matches it by.
    pub name: String,
    /// What it does, in order.
    pub actions: Vec<Action>,
    /// The declaring call, or for an implied node, the call that implies it.
    pub origin: Origin,
    /// What the declaring call does and why; an implied node has none.
    pub description: Option<String>,
    /// The scope it is nested in, if any.
    pub parent: Option<NodeId>,
    /// The scopes nested in it, in order.
    pub children: Vec<NodeId>,
    /// Whether upstream must hold it.
    pub presence: Presence,
    /// For a node no plaster declares, the action that needs it.
    pub implied_by: Option<&'static str>,
    /// How many times it must match: once for a scope.
    pub expect: Expect,
    /// What tells the scope apart from others of its name.
    pub qualifier: Option<Qualifier>,
    /// Which of its matches within its parent the scope is, from 1.
    pub nth: Option<u32>,
}

/// Whether upstream must hold a node.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Presence {
    /// It must match upstream.
    Required,
    /// It must match upstream, or an edit of its own must create it.
    Creatable,
    /// It need not match: an implied node that only serves as a fallback
    /// anchor.
    Optional,
}

fn describe(kind: Kind, name: &str) -> String {
    if name.is_empty() {
        return format!("{}()", kind.as_str());
    }
    format!("{}({name:?})", kind.as_str())
}

impl Node {
    /// The node, as its call is written, e.g. `cxx.function("Foo")`.
    pub fn describe(&self) -> String {
        describe(self.kind, &self.name)
    }

    /// Why the node exists, for a node no plaster declares.
    fn because(&self) -> String {
        self.implied_by.map(|action| format!(" (needed by `{action}`)")).unwrap_or_default()
    }
}

/// The C++ scopes code is found in, and the top level of the file.
const CXX_CODE: &[Option<Kind>] = &[
    None,
    Some(Kind::Cxx(CxxKind::Namespace)),
    Some(Kind::Cxx(CxxKind::Type)),
    Some(Kind::Cxx(CxxKind::Struct)),
    Some(Kind::Cxx(CxxKind::Union)),
    Some(Kind::Cxx(CxxKind::Method)),
    Some(Kind::Cxx(CxxKind::Function)),
    Some(Kind::Cxx(CxxKind::Field)),
    Some(Kind::Cxx(CxxKind::Closure)),
    Some(Kind::Cxx(CxxKind::Condition)),
    Some(Kind::Cxx(CxxKind::Case)),
    Some(Kind::Cxx(CxxKind::Call)),
    Some(Kind::Cxx(CxxKind::Statement)),
    Some(Kind::Cxx(CxxKind::Initialiser)),
    Some(Kind::Cxx(CxxKind::Else)),
    Some(Kind::Cxx(CxxKind::Loop)),
];

/// The Java scopes code is found in, and the top level of the file.
const JAVA_CODE: &[Option<Kind>] = &[
    None,
    Some(Kind::Java(JavaKind::Type)),
    Some(Kind::Java(JavaKind::Enum)),
    Some(Kind::Java(JavaKind::Method)),
    Some(Kind::Java(JavaKind::Constructor)),
    Some(Kind::Java(JavaKind::Field)),
    Some(Kind::Java(JavaKind::Anonymous)),
    Some(Kind::Java(JavaKind::StaticBlock)),
    Some(Kind::Java(JavaKind::Condition)),
    Some(Kind::Java(JavaKind::Case)),
    Some(Kind::Java(JavaKind::Call)),
    Some(Kind::Java(JavaKind::Statement)),
    Some(Kind::Java(JavaKind::Initialiser)),
];

/// The TypeScript scopes code is found in, and the top level of the file.
const TS_CODE: &[Option<Kind>] = &[
    None,
    Some(Kind::Ts(TsKind::Method)),
    Some(Kind::Ts(TsKind::Function)),
    Some(Kind::Ts(TsKind::Call)),
    Some(Kind::Ts(TsKind::Statement)),
];

/// The Python scopes code is found in, and the top level of the file.
const PY_CODE: &[Option<Kind>] = &[
    None,
    Some(Kind::Py(PyKind::Type)),
    Some(Kind::Py(PyKind::Function)),
    Some(Kind::Py(PyKind::Method)),
    Some(Kind::Py(PyKind::Condition)),
    Some(Kind::Py(PyKind::MainGuard)),
    Some(Kind::Py(PyKind::Statement)),
    Some(Kind::Py(PyKind::Call)),
    Some(Kind::Py(PyKind::Assignment)),
    Some(Kind::Py(PyKind::DictKey)),
    Some(Kind::Py(PyKind::Entry)),
];

/// Which kinds a kind may be nested in; `None` is the top level of a file.
fn allowed_parents(kind: Kind) -> &'static [Option<Kind>] {
    const TYPES: &[Option<Kind>] = &[
        Some(Kind::Cxx(CxxKind::Type)),
        Some(Kind::Cxx(CxxKind::Struct)),
        Some(Kind::Cxx(CxxKind::Union)),
    ];
    const ANYWHERE: &[Option<Kind>] = &[
        None,
        Some(Kind::Cxx(CxxKind::Type)),
        Some(Kind::Cxx(CxxKind::Struct)),
        Some(Kind::Cxx(CxxKind::Union)),
        Some(Kind::Cxx(CxxKind::Method)),
        Some(Kind::Cxx(CxxKind::Section)),
        Some(Kind::Cxx(CxxKind::Function)),
        Some(Kind::Gn(GnKind::Target)),
        Some(Kind::Gn(GnKind::Template)),
        Some(Kind::Gn(GnKind::Condition)),
        Some(Kind::Ts(TsKind::Call)),
        Some(Kind::Ts(TsKind::Type)),
        Some(Kind::Ts(TsKind::Method)),
        Some(Kind::Ts(TsKind::Properties)),
        Some(Kind::Ts(TsKind::Interface)),
        Some(Kind::Ts(TsKind::Enum)),
        Some(Kind::Ts(TsKind::Variable)),
        Some(Kind::Ts(TsKind::Function)),
        Some(Kind::Ts(TsKind::ObjectKey)),
        Some(Kind::Ts(TsKind::Statement)),
        Some(Kind::Py(PyKind::Type)),
        Some(Kind::Py(PyKind::Function)),
        Some(Kind::Py(PyKind::Method)),
        Some(Kind::Py(PyKind::Assignment)),
        Some(Kind::Py(PyKind::Call)),
        Some(Kind::Py(PyKind::DictKey)),
        Some(Kind::Py(PyKind::Entry)),
        Some(Kind::Py(PyKind::Condition)),
        Some(Kind::Py(PyKind::MainGuard)),
        Some(Kind::Py(PyKind::Statement)),
        Some(Kind::Java(JavaKind::Type)),
        Some(Kind::Java(JavaKind::Method)),
        Some(Kind::Java(JavaKind::Constructor)),
        Some(Kind::Java(JavaKind::Field)),
        Some(Kind::Java(JavaKind::Enum)),
        Some(Kind::Java(JavaKind::IntDef)),
        Some(Kind::Java(JavaKind::Anonymous)),
        Some(Kind::Java(JavaKind::StaticBlock)),
        Some(Kind::Java(JavaKind::Condition)),
        Some(Kind::Java(JavaKind::Case)),
        Some(Kind::Java(JavaKind::Call)),
        Some(Kind::Java(JavaKind::Statement)),
        Some(Kind::Java(JavaKind::Initialiser)),
        Some(Kind::Java(JavaKind::Switch)),
        Some(Kind::Java(JavaKind::Annotation)),
        Some(Kind::Cxx(CxxKind::Namespace)),
        Some(Kind::Cxx(CxxKind::Statement)),
        Some(Kind::Cxx(CxxKind::Condition)),
        Some(Kind::Cxx(CxxKind::Call)),
        Some(Kind::Cxx(CxxKind::Construction)),
        Some(Kind::Cxx(CxxKind::Switch)),
        Some(Kind::Cxx(CxxKind::Case)),
        Some(Kind::Cxx(CxxKind::Initialiser)),
        Some(Kind::Cxx(CxxKind::Closure)),
        Some(Kind::Cxx(CxxKind::Field)),
        Some(Kind::Cxx(CxxKind::PpIf)),
        Some(Kind::Cxx(CxxKind::MacroList)),
        Some(Kind::Cxx(CxxKind::Metadata)),
        Some(Kind::Cxx(CxxKind::StaticAssert)),
        Some(Kind::Cxx(CxxKind::Constructor)),
        Some(Kind::Cxx(CxxKind::Destructor)),
        Some(Kind::Cxx(CxxKind::Else)),
        Some(Kind::Cxx(CxxKind::Loop)),
        Some(Kind::Text(TextKind::File)),
        Some(Kind::Text(TextKind::Line)),
        Some(Kind::Text(TextKind::Region)),
    ];
    match kind {
        Kind::Cxx(CxxKind::Type | CxxKind::Struct | CxxKind::Union) => &[
            None,
            Some(Kind::Cxx(CxxKind::Namespace)),
            Some(Kind::Cxx(CxxKind::Type)),
            Some(Kind::Cxx(CxxKind::Struct)),
            Some(Kind::Cxx(CxxKind::Union)),
        ],
        Kind::Cxx(CxxKind::Function | CxxKind::Namespace) => {
            &[None, Some(Kind::Cxx(CxxKind::Namespace))]
        }
        Kind::Cxx(CxxKind::Feature) => {
            &[None, Some(Kind::Cxx(CxxKind::Namespace)), Some(Kind::Cxx(CxxKind::PpIf))]
        }
        Kind::Cxx(
            CxxKind::Name
            | CxxKind::Statement
            | CxxKind::Condition
            | CxxKind::Call
            | CxxKind::Construction
            | CxxKind::Switch
            | CxxKind::Initialiser
            | CxxKind::Closure
            | CxxKind::Else
            | CxxKind::Loop,
        ) => CXX_CODE,
        Kind::Cxx(CxxKind::Case) => &[Some(Kind::Cxx(CxxKind::Switch))],
        Kind::Cxx(CxxKind::Field) => TYPES,
        // Read from the text, so within any scope with a span.
        Kind::Cxx(CxxKind::PpIf | CxxKind::MacroList | CxxKind::Metadata) => {
            &[None, Some(Kind::Cxx(CxxKind::Namespace)), Some(Kind::Cxx(CxxKind::PpIf))]
        }
        Kind::Cxx(CxxKind::StaticAssert) => CXX_CODE,
        Kind::Cxx(CxxKind::Includes | CxxKind::Enum)
        | Kind::Py(PyKind::Override | PyKind::Imports | PyKind::Function | PyKind::MainGuard)
        | Kind::Ts(
            TsKind::Imports | TsKind::Type | TsKind::Interface | TsKind::Enum | TsKind::Function,
        )
        | Kind::Json5(Json5Kind::Entry | Json5Kind::List)
        | Kind::Java(JavaKind::Imports) => &[None],
        Kind::Py(PyKind::Type) => &[None, Some(Kind::Py(PyKind::Type))],
        Kind::Py(PyKind::Method) => &[Some(Kind::Py(PyKind::Type))],
        Kind::Py(
            PyKind::Assignment
            | PyKind::Call
            | PyKind::DictKey
            | PyKind::Entry
            | PyKind::Condition
            | PyKind::Statement,
        ) => PY_CODE,
        Kind::Ts(TsKind::Method | TsKind::Properties) => &[Some(Kind::Ts(TsKind::Type))],
        Kind::Ts(TsKind::Call | TsKind::Statement | TsKind::Variable) => TS_CODE,
        Kind::Ts(TsKind::ObjectKey) => &[
            None,
            Some(Kind::Ts(TsKind::Method)),
            Some(Kind::Ts(TsKind::Function)),
            Some(Kind::Ts(TsKind::Call)),
            Some(Kind::Ts(TsKind::Statement)),
            Some(Kind::Ts(TsKind::Variable)),
            Some(Kind::Ts(TsKind::Properties)),
            Some(Kind::Ts(TsKind::ObjectKey)),
        ],
        Kind::Java(JavaKind::Type | JavaKind::Enum | JavaKind::IntDef) => {
            &[None, Some(Kind::Java(JavaKind::Type)), Some(Kind::Java(JavaKind::Enum))]
        }
        Kind::Java(JavaKind::Method | JavaKind::Field) => &[
            Some(Kind::Java(JavaKind::Type)),
            Some(Kind::Java(JavaKind::Enum)),
            Some(Kind::Java(JavaKind::Anonymous)),
        ],
        Kind::Java(JavaKind::Constructor) => {
            &[Some(Kind::Java(JavaKind::Type)), Some(Kind::Java(JavaKind::Enum))]
        }
        Kind::Java(
            JavaKind::Anonymous
            | JavaKind::Construction
            | JavaKind::Call
            | JavaKind::Statement
            | JavaKind::Condition
            | JavaKind::Initialiser
            | JavaKind::Switch,
        ) => JAVA_CODE,
        Kind::Java(JavaKind::Case) => &[Some(Kind::Java(JavaKind::Switch))],
        Kind::Java(JavaKind::StaticBlock) => {
            &[Some(Kind::Java(JavaKind::Type)), Some(Kind::Java(JavaKind::Enum))]
        }
        Kind::Java(JavaKind::Annotation) => &[
            Some(Kind::Java(JavaKind::Type)),
            Some(Kind::Java(JavaKind::Enum)),
            Some(Kind::Java(JavaKind::IntDef)),
            Some(Kind::Java(JavaKind::Method)),
            Some(Kind::Java(JavaKind::Constructor)),
            Some(Kind::Java(JavaKind::Field)),
        ],
        Kind::Cxx(
            CxxKind::Method | CxxKind::Section | CxxKind::Constructor | CxxKind::Destructor,
        ) => TYPES,
        Kind::Gn(GnKind::Target) => &[None, Some(Kind::Gn(GnKind::Template))],
        Kind::Gn(GnKind::Template | GnKind::Imports | GnKind::Variable) => &[None],
        Kind::Gn(GnKind::Condition) => &[
            None,
            Some(Kind::Gn(GnKind::Target)),
            Some(Kind::Gn(GnKind::Template)),
            Some(Kind::Gn(GnKind::Condition)),
        ],
        Kind::Regex
        | Kind::Token
        | Kind::Text(TextKind::Anchor | TextKind::Line | TextKind::Region) => ANYWHERE,
        Kind::Text(TextKind::File) => &[None],
    }
}

/// Every plaster file's declarations, built into one graph.
#[derive(Debug, Default)]
pub struct Graph {
    /// Every node, in the order declared.
    pub nodes: Vec<Node>,
    by_key: HashMap<Key, NodeId>,
    /// Each file's top-level nodes, in declaration order.
    roots: BTreeMap<String, Vec<NodeId>>,
}

/// Reports every violation found, not only the first.
fn report(errors: Vec<String>) -> Result<()> {
    if errors.is_empty() {
        return Ok(());
    }
    bail!("{}", errors.join("\n"))
}

impl Graph {
    /// Builds the graph from each file's declarations, and checks its
    /// structure: one plaster per file, unique keys, valid nesting.
    pub fn build(files: Vec<(String, String, Vec<Decl>)>) -> Result<Graph> {
        let mut graph = Graph::default();
        let mut errors = Vec::new();
        let mut plasters: HashMap<String, String> = HashMap::new();
        for (file, plaster, decls) in files {
            if let Some(other) = plasters.insert(file.clone(), plaster.clone()) {
                errors.push(format!("{file} is patched by both {other} and {plaster}"));
                continue;
            }
            graph.roots.insert(file.clone(), Vec::new());
            for decl in &decls {
                graph.add(&file, None, decl, &mut errors);
            }
        }
        graph.imply_scopes();
        report(errors)?;
        Ok(graph)
    }

    fn add(&mut self, file: &str, parent: Option<NodeId>, decl: &Decl, errors: &mut Vec<String>) {
        let parent_kind = parent.map(|p| self.nodes[p].kind);
        if !allowed_parents(decl.kind).contains(&parent_kind) {
            let place = match parent {
                Some(p) => self.nodes[p].describe(),
                None => "the top level".to_owned(),
            };
            errors.push(format!(
                "{}: {} cannot be declared in {place}",
                decl.origin,
                describe(decl.kind, &decl.name)
            ));
            return;
        }
        if let Some(language) = decl.kind.language()
            && Language::of(file) != Some(language)
        {
            errors.push(format!(
                "{}: {} cannot be declared for {file}",
                decl.origin,
                describe(decl.kind, &decl.name)
            ));
            return;
        }
        // What a plaster changes is reviewed by why it does: a call that
        // edits says so in a comment directly above it.
        if !decl.actions.is_empty() && decl.description.is_none() {
            errors.push(format!(
                "{}: {} has no description: say what it does and why in a comment directly above it",
                decl.origin,
                describe(decl.kind, &decl.name)
            ));
        }
        let mut path = parent.map(|p| self.nodes[p].key.path.clone()).unwrap_or_default();
        // A qualifier tells scopes of one name apart, so it is part of the key.
        let mut name = match &decl.qualifier {
            Some(qualifier) => format!("{} ({qualifier})", decl.name),
            None => decl.name.clone(),
        };
        if let Some(nth) = decl.nth {
            name = format!("{name} #{nth}");
        }
        path.push((decl.kind, name));
        let key = Key { file: file.to_owned(), path };
        if let Some(&existing) = self.by_key.get(&key) {
            errors.push(format!(
                "{key} is declared twice: at {} and at {}",
                self.nodes[existing].origin, decl.origin
            ));
            return;
        }
        let id = self.push(Node {
            key,
            kind: decl.kind,
            name: decl.name.clone(),
            actions: decl.actions.clone(),
            origin: decl.origin.clone(),
            description: decl.description.clone(),
            parent,
            children: Vec::new(),
            presence: match (decl.kind, decl.name.as_str()) {
                // A protected section code is added to, before the private
                // one, and a condition values are added under.
                (Kind::Cxx(CxxKind::Section), "protected")
                    if decl
                        .actions
                        .iter()
                        .any(|a| matches!(a, Action::Prepend(_) | Action::Append(_))) =>
                {
                    Presence::Creatable
                }
                (Kind::Gn(GnKind::Condition), _) if !decl.actions.is_empty() => Presence::Creatable,
                _ => Presence::Required,
            },
            implied_by: None,
            expect: decl
                .actions
                .iter()
                .find_map(|a| match a {
                    Action::Regex { expect, .. }
                    | Action::SetDefault { expect, .. }
                    | Action::MakeVirtual { expect }
                    | Action::ReplaceConstruction { expect, .. }
                    | Action::SetCondition { expect, .. } => Some(*expect),
                    _ => None,
                })
                .unwrap_or(if matches!(decl.kind, Kind::Cxx(CxxKind::Name) | Kind::Token) {
                    Expect::AtLeastOne
                } else {
                    Expect::Exactly(1)
                }),
            qualifier: decl.qualifier.clone(),
            nth: decl.nth,
        });
        match parent {
            Some(p) => self.nodes[p].children.push(id),
            None => self.roots.get_mut(file).expect("file is registered").push(id),
        }
        for child in &decl.children {
            self.add(file, Some(id), child, errors);
        }
    }

    fn push(&mut self, node: Node) -> NodeId {
        let id = self.nodes.len();
        self.by_key.insert(node.key.clone(), id);
        self.nodes.push(node);
        id
    }

    /// Adds the scopes actions depend on. `friend` needs the type's private
    /// section; adding to a protected section that may not exist needs the
    /// private section as a fallback anchor.
    fn imply_scopes(&mut self) {
        for id in 0..self.nodes.len() {
            let node = &self.nodes[id];
            let needs_private = match node.kind {
                kind if kind.is_type() => node
                    .actions
                    .iter()
                    .find(|a| matches!(a, Action::Friend(_) | Action::FriendTest { .. }))
                    .map(|_| (id, Presence::Required, "friend")),
                Kind::Cxx(CxxKind::Section) if node.presence == Presence::Creatable => Some((
                    node.parent.expect("sections have a type"),
                    Presence::Optional,
                    "a new protected section",
                )),
                _ => None,
            };
            if let Some((type_id, presence, action)) = needs_private {
                let origin = self.nodes[id].origin.clone();
                self.imply(
                    type_id,
                    Kind::Cxx(CxxKind::Section),
                    "private",
                    origin,
                    presence,
                    action,
                );
            }
        }
    }

    fn imply(
        &mut self,
        parent: NodeId,
        kind: Kind,
        name: &str,
        origin: Origin,
        presence: Presence,
        action: &'static str,
    ) {
        let mut key = self.nodes[parent].key.clone();
        key.path.push((kind, name.to_owned()));
        if let Some(&existing) = self.by_key.get(&key) {
            let node = &mut self.nodes[existing];
            if presence == Presence::Required && node.presence == Presence::Optional {
                node.presence = Presence::Required;
                node.origin = origin;
                node.implied_by = node.implied_by.map(|_| action);
            }
            return;
        }
        let id = self.push(Node {
            key,
            kind,
            name: name.to_owned(),
            actions: Vec::new(),
            origin,
            description: None,
            parent: Some(parent),
            children: Vec::new(),
            presence,
            implied_by: Some(action),
            expect: Expect::Exactly(1),
            qualifier: None,
            nth: None,
        });
        self.nodes[parent].children.push(id);
    }

    /// The files the graph plasters.
    pub fn files(&self) -> impl Iterator<Item = &str> {
        self.roots.keys().map(String::as_str)
    }

    /// The nodes of `file`, parents before children.
    pub fn file_nodes(&self, file: &str) -> Vec<NodeId> {
        let mut order = Vec::new();
        let mut pending: Vec<NodeId> =
            self.roots.get(file).map(|r| r.iter().rev().copied().collect()).unwrap_or_default();
        while let Some(id) = pending.pop() {
            order.push(id);
            pending.extend(self.nodes[id].children.iter().rev());
        }
        order
    }

    /// The child of `parent` of `kind` named `name`, if any.
    pub fn child(&self, parent: NodeId, kind: Kind, name: &str) -> Option<NodeId> {
        self.nodes[parent]
            .children
            .iter()
            .copied()
            .find(|&c| self.nodes[c].kind == kind && self.nodes[c].name == name)
    }

    /// The node that made `edit`, or the first of them.
    fn maker(&self, edit: &Edit) -> &Node {
        &self.nodes[edit.made_by.first().expect("every edit has a maker").node]
    }

    /// Checks what resolving `file` against `source` recorded.
    pub fn check(&self, file: &str, resolution: Placed, source: &str) -> Result<Checked> {
        let mut errors = Vec::new();
        let bound = |id: NodeId| resolution.bindings.get(&id).map(Vec::as_slice).unwrap_or(&[]);
        let single = |id: NodeId| match bound(id) {
            [span] => Some(*span),
            _ => None,
        };

        for id in self.file_nodes(file) {
            let node = &self.nodes[id];
            let place = match node.parent {
                Some(p) => self.nodes[p].describe(),
                None => file.to_owned(),
            };
            // Only the outermost unmatched scope is reported; its children
            // cannot match without it.
            if node.parent.is_some_and(|p| single(p).is_none()) {
                continue;
            }
            // A conflict says why better than a count would.
            if resolution.conflicts.iter().any(|(c, _)| *c == id) {
                continue;
            }
            let created = resolution.edits.iter().any(|e| e.creates == Some(id));
            let count = bound(id).len();
            let problem = match count {
                _ if node.expect.admits(count) => None,
                0 if node.presence == Presence::Optional => None,
                0 if node.presence == Presence::Creatable && created => None,
                0 if node.presence == Presence::Creatable => {
                    Some(format!("is not in {place}, and there is nowhere to create it"))
                }
                0 => Some(format!("matches nothing in {place}{}", node.because())),
                n => Some(match node.expect {
                    Expect::Exactly(1) | Expect::AtLeastOne => {
                        format!("matches {n} times in {place}{}", node.because())
                    }
                    Expect::Exactly(m) => format!("matches {n} times in {place}, expected {m}"),
                }),
            };
            if let Some(problem) = problem {
                errors.push(format!("{}: {} {problem}", node.origin, node.describe()));
            }
            if let Some(outer) = node.parent.and_then(single)
                && bound(id).iter().any(|&span| !outer.contains(span))
            {
                errors.push(format!("{}: {} lies outside {place}", node.origin, node.describe()));
            }
        }

        // Two scopes declaring the same upstream construct, e.g. `cxx.type`
        // and `cxx.struct` of one struct, would each edit it independently.
        let mut claimed: HashMap<Span, NodeId> = HashMap::new();
        for id in self.file_nodes(file) {
            if self.nodes[id].kind == Kind::Regex {
                continue;
            }
            let Some(range) = single(id) else {
                continue;
            };
            if let Some(&other) = claimed.get(&range) {
                errors.push(format!(
                    "{}: {} and {} at {} are the same construct",
                    self.nodes[id].origin,
                    self.nodes[id].describe(),
                    self.nodes[other].describe(),
                    self.nodes[other].origin
                ));
            } else {
                claimed.insert(range, id);
            }
        }

        for edit in &resolution.edits {
            if let Some(within) = edit.within
                && let Some(outer) = single(within)
                && !outer.contains(edit.range)
            {
                errors.push(format!(
                    "{}: an edit lies outside {}",
                    self.maker(edit).origin,
                    self.nodes[within].describe()
                ));
            }
            if !edit.range.is_empty() && source[edit.range] == edit.text {
                errors.push(format!(
                    "{}: replacing `{}` with itself changes nothing",
                    self.maker(edit).origin,
                    edit.text
                ));
            }
        }
        for (id, conflict) in &resolution.conflicts {
            let node = &self.nodes[*id];
            errors.push(format!("{}: {}: {conflict}", node.origin, node.describe()));
        }

        // An action on a scope that matched must change something; one that
        // made no edit is a bug in the vocabulary, not in the plaster. Only
        // checked once everything else holds, since a scope that failed to
        // match makes no edits by rights.
        if errors.is_empty() {
            for id in self.file_nodes(file) {
                let node = &self.nodes[id];
                for (index, action) in node.actions.iter().enumerate() {
                    if !resolution
                        .edits
                        .iter()
                        .any(|e| e.made_by.contains(&ActionId::new(id, index)))
                    {
                        errors.push(format!(
                            "{}: {action:?} on {} made no edit",
                            node.origin,
                            node.describe()
                        ));
                    }
                }
            }
        }

        for (i, a) in resolution.edits.iter().enumerate() {
            for b in &resolution.edits[i + 1..] {
                if a.range.overlaps(b.range) {
                    let (a, b) = (&self.maker(a).origin, &self.maker(b).origin);
                    errors.push(format!("edits overlap: {a} and {b}"));
                }
            }
        }
        report(errors)?;
        Ok(Checked { edits: resolution.edits })
    }
}

/// An edit a node owns: replace `range` (empty for an insertion) with `text`.
#[derive(Clone, Debug)]
pub struct Edit {
    /// The span replaced; empty for an insertion.
    pub range: Span,
    /// What takes its place.
    pub text: String,
    /// The node whose span the edit must lie within, if any.
    pub within: Option<NodeId>,
    /// The node the edit creates, if it creates one.
    pub creates: Option<NodeId>,
    /// The nodes, and the indices of their actions, that made the edit;
    /// never empty.
    pub made_by: Vec<ActionId>,
}

impl Edit {
    /// Replaces `range`, empty for an insertion, with `text`, made by
    /// `made_by`, which is not empty: bound by no scope and creating none.
    pub fn new(range: Span, text: String, made_by: Vec<ActionId>) -> Edit {
        debug_assert!(!made_by.is_empty(), "an edit is made by an action");
        Edit { range, text, within: None, creates: None, made_by }
    }

    /// The edit, which must lie within `node`'s span.
    pub fn within(self, node: NodeId) -> Edit {
        Edit { within: Some(node), ..self }
    }

    /// The edit, which creates `node` where upstream lacks it, if any.
    pub fn creating(self, node: Option<NodeId>) -> Edit {
        Edit { creates: node, ..self }
    }
}

/// What resolving one file against upstream found.
#[derive(Debug, Default)]
pub struct Resolution {
    /// Every span each node matched within its parent's.
    pub bindings: HashMap<NodeId, Vec<Span>>,
    /// In declaration order, which orders insertions at the same offset.
    pub edits: Vec<Edit>,
    /// What resolution found that keeps a node's action from applying, e.g.
    /// a header already included.
    pub conflicts: Vec<(NodeId, Conflict)>,
    /// Spans moved elsewhere, taking the edits made within them along.
    pub moves: Vec<Move>,
}

/// A resolution with its moves placed: each moved span's edits are where
/// it lands, as edits of their own.
#[derive(Debug)]
pub struct Placed {
    /// Every span each node matched within its parent's.
    pub bindings: HashMap<NodeId, Vec<Span>>,
    /// In declaration order, which orders insertions at the same offset.
    pub edits: Vec<Edit>,
    /// What keeps a node's action from applying.
    pub conflicts: Vec<(NodeId, Conflict)>,
}

/// A file's edits once `Graph::check` has found every invariant holds:
/// disjoint, each within its scope and changing something. Only checked
/// edits are applied.
#[derive(Debug)]
pub struct Checked {
    edits: Vec<Edit>,
}

impl Checked {
    /// The edits, in declaration order.
    pub fn edits(&self) -> &[Edit] {
        &self.edits
    }
}

/// A span of upstream moved elsewhere: `range` is cut as `cut` and
/// inserted, after `lead`, at `to`, with the edits within it applied.
#[derive(Clone, Debug)]
pub struct Move {
    /// The span moved.
    pub range: Span,
    /// The span cut, with the blank lines it takes.
    pub cut: Span,
    /// Where it goes.
    pub to: usize,
    /// What goes ahead of it there.
    pub lead: String,
    /// The node and action moving it.
    pub made_by: ActionId,
}
