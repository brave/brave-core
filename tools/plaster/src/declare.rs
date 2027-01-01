// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Phase 1: evaluates a plaster file into a tree of declarations.
//!
//! A scope call nested in another returns an unattached node, which its parent
//! adopts. A node nobody adopts is a root, unless it is bound to a global, in
//! which case it was declared but never attached, which is an error.

// A Starlark builder takes one parameter per keyword argument its scope or
// action accepts, so many take more than clippy's limit.
#![allow(clippy::too_many_arguments)]

use std::cell::RefCell;
use std::collections::HashSet;
use std::fmt;
use std::sync::Arc;

use allocative::Allocative;
use anyhow::{anyhow, bail, Result};
use starlark::any::ProvidesStaticType;
use starlark::environment::{Globals, GlobalsBuilder, Module};
use starlark::eval::Evaluator;
use starlark::starlark_simple_value;
use starlark::syntax::{AstModule, Dialect};
use starlark::values::{starlark_value, NoSerialize, StarlarkValue, Value, ValueLike};

use crate::decl::{Action, Decl, Kind, Origin};

use cxx::cxx_members;
use globals::plaster_globals;
use gn::gn_members;
use java::java_members;
use json5::json5_members;
use py::py_members;
use re::re_members;
use text::text_members;
use ts::ts_members;

mod cxx;
mod globals;
mod gn;
mod java;
mod json5;
mod keywords;
mod py;
mod re;
mod scopes;
mod text;
mod ts;
mod values;

use values::VerbValue;

/// The value a scope call returns: the identity its registry knows its
/// declaration by, which the registry alone holds.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
struct Node {
    id: usize,
    kind: Kind,
    name: String,
}

impl fmt::Display for Node {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}({:?})", self.kind.as_str(), self.name)
    }
}

starlark_simple_value!(Node);

#[starlark_value(type = "plaster.node")]
impl<'v> StarlarkValue<'v> for Node {}

/// Every node created while evaluating one file, and which were adopted.
#[derive(Default, ProvidesStaticType)]
struct Registry {
    /// The file's name, which every origin in it shares.
    file: Arc<str>,
    /// The file's lines, for the comments describing its calls.
    lines: Vec<String>,
    nodes: RefCell<Vec<Decl>>,
    adopted: RefCell<HashSet<usize>>,
}

fn registry<'a>(eval: &'a Evaluator) -> &'a Registry {
    eval.extra
        .and_then(|extra| extra.downcast_ref::<Registry>())
        .expect("plaster globals are only callable from `evaluate`")
}

fn origin(eval: &Evaluator) -> Origin {
    let span = eval.call_stack_top_location().expect("plaster globals are called from Starlark");
    let begin = span.resolve_span().begin;
    let file = registry(eval).file.clone();
    Origin { file, line: begin.line + 1, column: begin.column + 1 }
}

/// The comment directly above the call being evaluated: the `#` lines
/// up to it, without a blank line between, their markers removed.
fn description(eval: &Evaluator) -> Option<String> {
    let line = eval.call_stack_top_location()?.resolve_span().begin.line;
    let lines = &registry(eval).lines;
    let comments: Vec<&str> = lines[..line.min(lines.len())]
        .iter()
        .rev()
        .map(|l| l.trim_start())
        .take_while(|l| l.starts_with('#'))
        .collect();
    if comments.is_empty() {
        return None;
    }
    let text: Vec<&str> = comments
        .iter()
        .rev()
        .map(|l| {
            let text = l.trim_start_matches('#');
            text.strip_prefix(' ').unwrap_or(text).trim_end()
        })
        .collect();
    Some(text.join("\n").trim().to_owned()).filter(|d| !d.is_empty())
}

/// Registers `decl`, adopting `children`, and returns its node.
fn declare<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    name: &str,
    actions: Vec<Action>,
    children: &[Value<'v>],
) -> Result<Node> {
    let registry = registry(eval);
    let mut adopted = Vec::new();
    for child in children {
        if child.downcast_ref::<VerbValue>().is_some() {
            bail!("{}: takes no `{child}`", kind.as_str());
        }
        let node = child
            .downcast_ref::<Node>()
            .ok_or_else(|| anyhow!("{}: expected a scope, got `{child}`", kind.as_str()))?;
        if !registry.adopted.borrow_mut().insert(node.id) {
            bail!("{node} is already part of another scope");
        }
        adopted.push(registry.nodes.borrow()[node.id].clone());
    }
    let decl = Decl {
        kind,
        name: name.to_owned(),
        actions,
        children: adopted,
        qualifier: None,
        nth: None,
        origin: origin(eval),
        description: description(eval),
    };
    let mut nodes = registry.nodes.borrow_mut();
    nodes.push(decl);
    Ok(Node { id: nodes.len() - 1, kind, name: name.to_owned() })
}

/// The node, with its declaration changed by `change`.
fn amend(eval: &Evaluator, node: Node, change: impl FnOnce(&mut Decl)) -> Node {
    change(&mut registry(eval).nodes.borrow_mut()[node.id]);
    node
}

/// The node's declaration's actions so far.
fn actions_of(eval: &Evaluator, node: &Node) -> Vec<Action> {
    registry(eval).nodes.borrow()[node.id].actions.clone()
}

/// The dialect for plaster files: standard Starlark without `def`, `lambda`
/// or load re-exports.
pub fn plaster_dialect() -> Dialect {
    Dialect {
        enable_def: false,
        enable_lambda: false,
        enable_load_reexport: false,
        ..Dialect::Standard
    }
}

/// The documentation of the vocabulary: every scope, action and helper a
/// plaster can call, from the doc comments of the functions declaring them.
pub fn documentation() -> starlark::docs::DocModule {
    vocabulary(GlobalsBuilder::new()).build().documentation()
}

fn vocabulary(builder: GlobalsBuilder) -> GlobalsBuilder {
    builder
        .with(plaster_globals)
        .with_namespace("cxx", cxx_members)
        .with_namespace("re", re_members)
        .with_namespace("gn", gn_members)
        .with_namespace("py", py_members)
        .with_namespace("ts", ts_members)
        .with_namespace("json5", json5_members)
        .with_namespace("java", java_members)
        .with_namespace("text", text_members)
}

fn globals() -> Globals {
    vocabulary(GlobalsBuilder::standard()).build()
}

/// Evaluates the plaster file `filename` and returns its top-level
/// declarations, in declaration order. Whether they form a valid graph is
/// `Graph::build`'s to check.
pub fn evaluate(filename: &str, source: String) -> Result<Vec<Decl>> {
    let lines = source.lines().map(str::to_owned).collect();
    let ast =
        AstModule::parse(filename, source, &plaster_dialect()).map_err(|e| e.into_anyhow())?;
    let globals = globals();
    let registry = Registry { file: filename.into(), lines, ..Registry::default() };
    Module::with_temp_heap(|module| {
        {
            let mut eval = Evaluator::new(&module);
            eval.extra = Some(&registry);
            eval.eval_module(ast, &globals).map_err(|e| e.into_anyhow())?;
        }
        let adopted = registry.adopted.borrow();
        let mut bound = HashSet::new();
        for name in module.names() {
            let Some(value) = module.get(&name) else {
                continue;
            };
            if let Some(node) = value.downcast_ref::<Node>() {
                if !adopted.contains(&node.id) {
                    bail!(
                        "{}: {node} is assigned to `{}` but never attached",
                        registry.nodes.borrow()[node.id].origin,
                        name.as_str()
                    );
                }
                bound.insert(node.id);
            }
        }
        let roots = registry
            .nodes
            .borrow()
            .iter()
            .enumerate()
            .filter(|(id, _)| !adopted.contains(id) && !bound.contains(id))
            .map(|(_, decl)| decl.clone())
            .collect();
        Ok(roots)
    })
}
