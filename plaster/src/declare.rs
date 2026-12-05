// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Phase 1: evaluates a plaster file into a tree of declarations.
//!
//! A scope call nested in another returns an unattached node, which its parent
//! adopts. A node nobody adopts is a root, unless it is bound to a global, in
//! which case it was declared but never attached, which is an error.

use std::cell::RefCell;
use std::collections::HashSet;
use std::fmt;

use allocative::Allocative;
use anyhow::{Result, anyhow, bail};
use starlark::any::ProvidesStaticType;
use starlark::environment::{Globals, GlobalsBuilder, Module};
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::starlark_simple_value;
use starlark::syntax::{AstModule, Dialect};
use starlark::values::tuple::UnpackTuple;
use starlark::values::{NoSerialize, StarlarkValue, Value, ValueLike, starlark_value};

use crate::decl::{Action, Decl, Kind};

/// The value a scope call returns: a frozen declaration and the identity its
/// registry knows it by.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
struct Node {
    id: usize,
    decl: Decl,
}

impl fmt::Display for Node {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}({:?})", self.decl.kind.as_str(), self.decl.name)
    }
}

starlark_simple_value!(Node);

#[starlark_value(type = "plaster.node")]
impl<'v> StarlarkValue<'v> for Node {}

/// Every node created while evaluating one file, and which were adopted.
#[derive(Default, ProvidesStaticType)]
struct Registry {
    nodes: RefCell<Vec<Decl>>,
    adopted: RefCell<HashSet<usize>>,
}

fn registry<'a>(eval: &'a Evaluator) -> &'a Registry {
    eval.extra
        .and_then(|extra| extra.downcast_ref::<Registry>())
        .expect("plaster globals are only callable from `evaluate`")
}

fn origin(eval: &Evaluator) -> String {
    eval.call_stack_top_location()
        .map(|span| span.resolve_span().begin.to_string())
        .map(|begin| format!("{}:{}", eval_file(eval), begin))
        .unwrap_or_default()
}

fn eval_file(eval: &Evaluator) -> String {
    eval.call_stack_top_location()
        .map(|span| span.filename().to_owned())
        .unwrap_or_default()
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
        let node = child
            .downcast_ref::<Node>()
            .ok_or_else(|| anyhow!("{}: expected a scope, got `{child}`", kind.as_str()))?;
        if !registry.adopted.borrow_mut().insert(node.id) {
            bail!("{node} is already part of another scope");
        }
        adopted.push(node.decl.clone());
    }
    let decl = Decl {
        kind,
        name: name.to_owned(),
        actions,
        children: adopted,
        origin: origin(eval),
    };
    let mut nodes = registry.nodes.borrow_mut();
    nodes.push(decl.clone());
    Ok(Node { id: nodes.len() - 1, decl })
}

/// A class-like scope: `cxx.type`, `cxx.struct` or `cxx.union`.
fn declare_type<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    name: &str,
    children: UnpackTuple<Value<'v>>,
    rename: Option<&str>,
    friend: Option<&str>,
) -> Result<Node> {
    let mut actions = Vec::new();
    if let Some(rename) = rename {
        actions.push(Action::Rename(rename.to_owned()));
    }
    if let Some(friend) = friend {
        actions.push(Action::Friend(friend.to_owned()));
    }
    declare(eval, kind, name, actions, &children.items)
}

#[starlark_module]
fn cxx_members(builder: &mut GlobalsBuilder) {
    /// A class, struct or union, by its upstream name.
    fn r#type<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] friend: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        declare_type(eval, Kind::Type, name, children, rename, friend)
    }

    /// A struct, by its upstream name.
    fn r#struct<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] friend: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        declare_type(eval, Kind::Struct, name, children, rename, friend)
    }

    /// A union, by its upstream name.
    fn union<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] friend: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        declare_type(eval, Kind::Union, name, children, rename, friend)
    }

    /// A member function declared in the enclosing type.
    fn method<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named, default = false)] make_virtual: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions = if make_virtual {
            vec![Action::MakeVirtual]
        } else {
            vec![]
        };
        declare(eval, Kind::Method, name, actions, &[])
    }

    /// An access section of the enclosing type.
    fn section<'v>(
        #[starlark(require = pos)] access: &str,
        #[starlark(require = named)] add_member: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        if access != "protected" {
            bail!("cxx.section: only \"protected\" is supported yet, got {access:?}");
        }
        let actions = add_member
            .map(|code| vec![Action::AddMember(code.to_owned())])
            .unwrap_or_default();
        declare(eval, Kind::Section, access, actions, &[])
    }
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

fn globals() -> Globals {
    GlobalsBuilder::standard()
        .with_namespace("cxx", cxx_members)
        .build()
}

/// Evaluates the plaster file `filename` and returns its top-level
/// declarations, in declaration order. Whether they form a valid graph is
/// `Graph::build`'s to check.
pub fn evaluate(filename: &str, source: String) -> Result<Vec<Decl>> {
    let ast = AstModule::parse(filename, source, &plaster_dialect())
        .map_err(|e| e.into_anyhow())?;
    let globals = globals();
    let registry = Registry::default();
    Module::with_temp_heap(|module| {
        {
            let mut eval = Evaluator::new(&module);
            eval.extra = Some(&registry);
            eval.eval_module(ast, &globals)
                .map_err(|e| e.into_anyhow())?;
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
                        node.decl.origin,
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
