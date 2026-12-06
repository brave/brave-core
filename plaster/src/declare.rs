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
use anyhow::{anyhow, bail, Result};
use starlark::any::ProvidesStaticType;
use starlark::environment::{Globals, GlobalsBuilder, Module};
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::starlark_simple_value;
use starlark::syntax::{AstModule, Dialect};
use starlark::values::dict::DictRef;
use starlark::values::list_or_tuple::UnpackListOrTuple;
use starlark::values::tuple::UnpackTuple;
use starlark::values::UnpackValue;
use starlark::values::{starlark_value, NoSerialize, StarlarkValue, Value, ValueLike};

use crate::decl::{Action, Decl, Expect, GnValue, Kind, Pattern};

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

fn origin(eval: &Evaluator) -> String {
    eval.call_stack_top_location()
        .map(|span| span.resolve_span().begin.to_string())
        .map(|begin| format!("{}:{}", eval_file(eval), begin))
        .unwrap_or_default()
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

fn eval_file(eval: &Evaluator) -> String {
    eval.call_stack_top_location().map(|span| span.filename().to_owned()).unwrap_or_default()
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
        qualifier: None,
        nth: None,
        origin: origin(eval),
        description: description(eval),
    };
    let mut nodes = registry.nodes.borrow_mut();
    nodes.push(decl.clone());
    Ok(Node { id: nodes.len() - 1, decl })
}

/// A class-like scope: `cxx.type`, `cxx.struct` or `cxx.union`.
/// What a type's head and members are changed by.
struct TypeEdits<'a, 'v> {
    rename: Option<&'a str>,
    friend: Option<Value<'v>>,
    friend_test: Option<Value<'v>>,
    drop_final: bool,
    change_base: Option<DictRef<'v>>,
}

fn declare_type<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    name: &str,
    children: UnpackTuple<Value<'v>>,
    edits: TypeEdits<'_, 'v>,
) -> Result<Node> {
    let what = kind.as_str();
    let mut actions = Vec::new();
    if let Some(rename) = edits.rename {
        actions.push(Action::Rename(rename.to_owned()));
    }
    // Several friends are declared in the order given.
    for friend in strings(what, "friend", edits.friend)? {
        actions.push(Action::Friend(friend));
    }
    // A `(suite, name)` pair, or a list of them.
    if let Some(tests) = edits.friend_test {
        let pairs: Vec<Value> = match UnpackListOrTuple::<&str>::unpack_value(tests).ok().flatten()
        {
            Some(pair) if pair.items.len() == 2 => vec![tests],
            _ => {
                UnpackListOrTuple::<Value>::unpack_value(tests)
                    .ok()
                    .flatten()
                    .ok_or_else(|| {
                        anyhow!("{what}: `friend_test` is a (suite, name) pair or a list of them")
                    })?
                    .items
            }
        };
        for pair in pairs {
            let pair = UnpackListOrTuple::<&str>::unpack_value(pair)
                .ok()
                .flatten()
                .filter(|p| p.items.len() == 2)
                .ok_or_else(|| {
                    anyhow!("{what}: `friend_test` is a (suite, name) pair or a list of them")
                })?;
            actions.push(Action::FriendTest {
                suite: pair.items[0].to_owned(),
                name: pair.items[1].to_owned(),
            });
        }
    }
    if edits.drop_final {
        actions.push(Action::DropFinal);
    }
    let mut bases = Vec::new();
    for (old, new) in edits.change_base.iter().flat_map(|d| d.iter()) {
        let (Some(old), Some(new)) = (old.unpack_str(), new.unpack_str()) else {
            bail!("{what}: `change_base` maps base classes to their replacements");
        };
        bases.push((old.to_owned(), new.to_owned()));
    }
    if !bases.is_empty() {
        actions.push(Action::ChangeBase(bases));
    }
    declare(eval, kind, name, actions, &children.items)
}

#[starlark_module]
fn cxx_members(builder: &mut GlobalsBuilder) {
    /// The `else` branch of the `if` whose condition is `expr`, whitespace
    /// aside. `prepend` adds statements to it.
    fn else_of<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions =
            prepend.map(|code| vec![Action::Prepend(code.to_owned())]).unwrap_or_default();
        let expr = expr.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::Else, &expr, actions, &children.items)?;
        with_nth(eval, node, nth)
    }

    /// A `for` or `while` loop by its header, whitespace aside: `"int i =
    /// 0; i < n; ++i"`, `"const auto& tab : tabs"` or `"!done"`. `prepend`
    /// adds statements to its body.
    #[allow(clippy::too_many_arguments)]
    fn r#loop<'v>(
        #[starlark(require = pos)] header: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named, default = false)] disable: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions =
            prepend.map(|code| vec![Action::Prepend(code.to_owned())]).unwrap_or_default();
        actions.extend(around(insert_before, insert_after));
        let header = header.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::Loop, &header, actions, &children.items)?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("cxx.loop", remove, None, disable, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A branch of a preprocessor conditional, `#if` or `#elif`, by its
    /// condition, whitespace aside. `set_condition` replaces it, in each of
    /// `expect` branches; `add_or` and `add_and` extend it.
    #[allow(clippy::too_many_arguments)]
    fn pp_if<'v>(
        #[starlark(require = pos)] condition: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] set_condition: Option<&str>,
        #[starlark(require = named)] add_or: Option<&str>,
        #[starlark(require = named)] add_and: Option<&str>,
        #[starlark(require = named)] expect: Option<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        match (set_condition, expect) {
            (Some(value), expect) => {
                let expect = match expect {
                    None => Expect::Exactly(1),
                    Some(value) if value.unpack_str() == Some("1+") => Expect::AtLeastOne,
                    Some(value) => match value.unpack_i32() {
                        Some(n) if n > 0 => Expect::Exactly(n as u32),
                        _ => bail!(
                            "cxx.pp_if: `expect` is a positive count or \"1+\", got `{value}`"
                        ),
                    },
                };
                actions.push(Action::SetCondition { value: value.to_owned(), expect });
            }
            (None, Some(_)) => {
                bail!("cxx.pp_if: `expect` counts the branches `set_condition` sets")
            }
            (None, None) => {}
        }
        if let Some(clause) = add_or {
            actions.push(Action::AddOr(clause.to_owned()));
        }
        if let Some(clause) = add_and {
            actions.push(Action::AddAnd(clause.to_owned()));
        }
        let condition = condition.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::PpIf, &condition, actions, &children.items)?;
        with_nth(eval, node, nth)
    }

    /// An X-macro list: the `#define` of `name` whose lines are entries.
    /// `prepend` and `append` add entries, a line each.
    fn macro_list<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] prepend: Option<Value<'v>>,
        #[starlark(require = named)] append: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        let prepended = strings("cxx.macro_list", "prepend", prepend)?;
        if !prepended.is_empty() {
            actions.push(Action::PrependElements(prepended));
        }
        let appended = strings("cxx.macro_list", "append", append)?;
        if !appended.is_empty() {
            actions.push(Action::AppendElements(appended));
        }
        if actions.is_empty() {
            bail!("cxx.macro_list: neither `prepend` nor `append` given");
        }
        declare(eval, Kind::MacroList, name, actions, &[])
    }

    /// The `BEGIN_METADATA(class ...) ... END_METADATA` block. `append`
    /// adds lines, e.g. `ADD_PROPERTY_METADATA(...)`, ahead of its end;
    /// `move_to_end` moves it to the end of the file.
    fn metadata<'v>(
        #[starlark(require = pos)] class: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] append: Option<Value<'v>>,
        #[starlark(require = named, default = false)] move_to_end: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let lines = strings("cxx.metadata", "append", append)?;
        let mut actions =
            if lines.is_empty() { Vec::new() } else { vec![Action::AppendElements(lines)] };
        if move_to_end {
            actions.push(Action::MoveToEnd);
        }
        declare(eval, Kind::Metadata, class, actions, &children.items)
    }

    /// A `static_assert` whose condition contains `containing`,
    /// whitespace aside. `adjust` adds to the integer it compares, as
    /// `N + adjust`, so upstream's number stays visible.
    #[allow(clippy::too_many_arguments)]
    fn static_assert<'v>(
        #[starlark(require = pos)] containing: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] adjust: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions = match adjust {
            Some(0) => bail!("cxx.static_assert: `adjust` by 0 changes nothing"),
            Some(by) => vec![Action::Adjust(by.into())],
            None => Vec::new(),
        };
        let containing = containing.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::StaticAssert, &containing, actions, &children.items)?;
        let shared = shared_actions("cxx.static_assert", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A namespace, by name, `"a::b"` for a nested one; `""` is the
    /// anonymous namespace. Types, functions and code nest in it.
    #[allow(clippy::too_many_arguments)]
    fn namespace<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = declare(eval, Kind::Namespace, name, Vec::new(), &children.items)?;
        let shared = shared_actions("cxx.namespace", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A statement within the enclosing scope, by its text or the start of
    /// it, whitespace aside. `replace` replaces it, `remove` removes its
    /// lines; `insert_before` and `insert_after` add statements around it.
    #[allow(clippy::too_many_arguments)]
    fn statement<'v>(
        #[starlark(require = pos)] text: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] disable: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = statement_scope(
            eval,
            Kind::Statement,
            "cxx.statement",
            text,
            &children.items,
            insert_before,
            insert_after,
            replace,
            remove,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("cxx.statement", false, None, disable, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// An `if` within the enclosing scope, by its condition, whitespace
    /// aside. `add_or` and `add_and` extend the condition; `prepend` adds
    /// statements to its branch.
    #[allow(clippy::too_many_arguments)]
    fn condition<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_or: Option<&str>,
        #[starlark(require = named)] add_and: Option<&str>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named, default = false)] disable: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = condition_scope(
            eval,
            Kind::Condition,
            expr,
            &children.items,
            add_or,
            add_and,
            prepend,
            insert_before,
            insert_after,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("cxx.condition", remove, None, disable, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A call within the enclosing scope, by its callee as written:
    /// `"Foo"`, `"obj->Method"` or `"base::Bind"`. `where_arg`, an argument
    /// as written, tells calls apart. `insert_before` and `insert_after`
    /// add statements around the statement holding it.
    #[allow(clippy::too_many_arguments)]
    fn call<'v>(
        #[starlark(require = pos)] callee: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] where_arg: Option<&str>,
        #[starlark(require = named)] add_argument: Option<&str>,
        #[starlark(require = named)] replace_callee: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] wrap: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] disable: bool,
        #[starlark(require = named)] argument_position: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = call_scope(
            eval,
            Kind::Call,
            callee,
            &children.items,
            where_arg,
            add_argument,
            replace_callee,
            insert_before,
            insert_after,
            wrap,
        )?;
        let node = with_nth(eval, node, nth)?;
        let node = with_argument_position(eval, node, argument_position)?;
        let shared = shared_actions("cxx.call", false, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }

    /// The sites constructing `type` within the enclosing scope, or the
    /// file: `std::make_unique<Type>(...)` and its kin, and `new Type(...)`.
    /// `replace` constructs another type there instead; `factory` calls a
    /// function in place of `std::make_unique<Type>`. `expect` is the
    /// number of sites, or "1+".
    fn construction<'v>(
        #[starlark(require = pos)] r#type: &str,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named)] factory: Option<&str>,
        #[starlark(require = named)] expect: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        construction_scope(
            eval,
            Kind::Construction,
            "cxx.construction",
            r#type,
            replace,
            factory,
            expect,
        )
    }

    /// A `switch` within the enclosing scope, by what it switches on.
    /// `add_case` adds cases, written as code in the switch's style, at its
    /// top; one block or a list of them.
    #[allow(clippy::too_many_arguments)]
    fn switch<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_case: Option<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named, default = false)] disable: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = switch_scope(eval, Kind::Switch, "cxx.switch", expr, &children.items, add_case)?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("cxx.switch", remove, None, disable, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A case of the enclosing switch, by its label, or `"default"`.
    /// `add_entries` adds labels falling through to it; `prepend` adds
    /// statements after its label.
    #[allow(clippy::too_many_arguments)]
    fn case<'v>(
        #[starlark(require = pos)] label: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        case_scope(
            eval,
            Kind::Case,
            "cxx.case",
            label,
            &children.items,
            add_entries,
            prepend,
            remove,
        )
    }

    /// The braced list a variable named `var` is initialised with, directly
    /// or as a call's argument, e.g. `base::MakeFixedFlatMap<...>({...})`.
    /// `append_element` adds elements at its end, `remove_element` removes
    /// elements and `replace_element` replaces them, by their text.
    fn initialiser<'v>(
        #[starlark(require = pos)] var: &str,
        #[starlark(require = named)] append_element: Option<Value<'v>>,
        #[starlark(require = named)] remove_element: Option<Value<'v>>,
        #[starlark(require = named)] replace_element: Option<DictRef<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        initialiser_scope(
            eval,
            Kind::Initialiser,
            "cxx.initialiser",
            var,
            append_element,
            remove_element,
            replace_element,
        )
    }

    /// The lambda a variable named `var` is initialised with; `lambda` is
    /// reserved. `add_capture` adds captures, e.g. `"&tab"`.
    fn closure<'v>(
        #[starlark(require = pos)] var: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_capture: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let captures = strings("cxx.closure", "add_capture", add_capture)?;
        let actions =
            if captures.is_empty() { Vec::new() } else { vec![Action::AddCapture(captures)] };
        declare(eval, Kind::Closure, var, actions, &children.items)
    }

    /// A data member of the enclosing type. `set_value` sets its default
    /// member initialiser; `insert_before` and `insert_after` add members
    /// beside it.
    #[allow(clippy::too_many_arguments)]
    fn field<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] set_value: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named, default = false)] drop_const: bool,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        if let Some(value) = set_value {
            actions.push(Action::SetValue(value.to_owned()));
        }
        actions.extend(around(insert_before, insert_after));
        if drop_const {
            actions.push(Action::DropConst);
        }
        let node = declare(eval, Kind::Field, name, actions, &children.items)?;
        let shared = shared_actions("cxx.field", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A class, struct or union, by its upstream name.
    #[allow(clippy::too_many_arguments)]
    fn r#type<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] friend: Option<Value<'v>>,
        #[starlark(require = named, default = false)] drop_final: bool,
        #[starlark(require = named)] friend_test: Option<Value<'v>>,
        #[starlark(require = named)] change_base: Option<DictRef<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = declare_type(
            eval,
            Kind::Type,
            name,
            children,
            TypeEdits { rename, friend, friend_test, drop_final, change_base },
        )?;
        let shared = shared_actions("cxx.type", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A struct, by its upstream name.
    #[allow(clippy::too_many_arguments)]
    fn r#struct<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] friend: Option<Value<'v>>,
        #[starlark(require = named, default = false)] drop_final: bool,
        #[starlark(require = named)] friend_test: Option<Value<'v>>,
        #[starlark(require = named)] change_base: Option<DictRef<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = declare_type(
            eval,
            Kind::Struct,
            name,
            children,
            TypeEdits { rename, friend, friend_test, drop_final, change_base },
        )?;
        let shared = shared_actions("cxx.struct", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A union, by its upstream name.
    #[allow(clippy::too_many_arguments)]
    fn union<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] friend: Option<Value<'v>>,
        #[starlark(require = named, default = false)] drop_final: bool,
        #[starlark(require = named)] friend_test: Option<Value<'v>>,
        #[starlark(require = named)] change_base: Option<DictRef<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = declare_type(
            eval,
            Kind::Union,
            name,
            children,
            TypeEdits { rename, friend, friend_test, drop_final, change_base },
        )?;
        let shared = shared_actions("cxx.union", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// Every code token spelling `name` in the file, for a name used but not
    /// defined there: out-of-line definitions, forward declarations, uses.
    fn name<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] rename: &str,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        declare(eval, Kind::Name, name, vec![Action::Rename(rename.to_owned())], &[])
    }

    /// A function's definition, by its name as written there: `Foo` or
    /// `Class::Method`; `signature`, its parameters' types, picks an
    /// overload. `prepend` inserts code as its first statements;
    /// `move_out` moves it out of its namespace, to just after it.
    // One parameter per keyword argument the scope takes.
    #[allow(clippy::too_many_arguments)]
    fn function<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] before: Option<&str>,
        #[starlark(require = named)] then: Option<&str>,
        #[starlark(require = named)] result_var: Option<&str>,
        #[starlark(require = named)] return_type: Option<&str>,
        #[starlark(require = named)] rename_to_impl: Option<&str>,
        #[starlark(require = named)] wrapper: Option<&str>,
        #[starlark(require = named)] signature: Option<&str>,
        #[starlark(require = named, default = false)] move_out: bool,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named, default = false)] disable: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        #[starlark(require = named)] before_return: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        if then.is_none() && (result_var.is_some() || return_type.is_some() || before.is_some()) {
            bail!("cxx.function: `before`, `result_var` and `return_type` need `then`");
        }
        // In the order their insertions after the body's `{` come: `before`,
        // then the wrapping lambda's head, then `prepend` inside it.
        let mut actions = Vec::new();
        if let Some(code) = before {
            actions.push(Action::Before(code.to_owned()));
        }
        if let Some(code) = then {
            actions.push(Action::Then {
                code: code.to_owned(),
                result_var: result_var.map(str::to_owned),
                return_type: return_type.map(str::to_owned),
            });
        }
        actions.extend(prepend.map(|code| Action::Prepend(code.to_owned())));
        match (rename_to_impl, wrapper) {
            (Some(impl_name), Some(wrapper)) => actions.push(Action::RenameToImpl {
                name: impl_name.to_owned(),
                wrapper: wrapper.to_owned(),
                visibility: None,
            }),
            (None, None) => {}
            _ => bail!("cxx.function: `rename_to_impl` and `wrapper` go together"),
        }
        if move_out {
            actions.push(Action::MoveOut);
        }
        let node = declare(eval, Kind::Function, name, actions, &children.items)?;
        let node = with_signature(eval, node, signature)?;
        let shared = shared_actions("cxx.function", remove, rename, disable, wrap, before_return)?;
        with_actions(eval, node, shared)
    }

    /// The `BASE_FEATURE` defining `name`. `set_default` overrides its default
    /// state, e.g. `"base::FEATURE_DISABLED_BY_DEFAULT"`, turning it into a
    /// `BASE_OVERRIDDEN_FEATURE`.
    #[allow(clippy::too_many_arguments)]
    fn feature<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] set_default: Option<&str>,
        #[starlark(require = named, default = 1)] expect: i32,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        if expect < 1 {
            bail!("cxx.feature: `expect` is the number of definitions, at least 1");
        }
        // A feature may be defined once per `#if` branch.
        let actions = match set_default {
            Some(value) => vec![Action::SetDefault {
                value: value.to_owned(),
                expect: Expect::Exactly(expect as u32),
            }],
            None if expect != 1 => {
                bail!("cxx.feature: `expect` counts the definitions `set_default` sets")
            }
            None if !remove && wrap.is_none() => {
                bail!("cxx.feature: none of `set_default`, `remove` and `wrap` given")
            }
            None => Vec::new(),
        };
        let node = declare(eval, Kind::Feature, name, actions, &[])?;
        let shared = shared_actions("cxx.feature", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// The includes the file opens with. `add` lists headers to include,
    /// paths or `<system>` headers, each where clang-format sorts it.
    fn includes<'v>(
        #[starlark(require = named)] add: Option<UnpackListOrTuple<&str>>,
        #[starlark(require = named)] after: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        if let Some(add) = add {
            let headers: Vec<String> = add.items.into_iter().map(str::to_owned).collect();
            if headers.is_empty() {
                bail!("cxx.includes: `add` lists no header");
            }
            let mut seen = std::collections::HashSet::new();
            if let Some(twice) = headers.iter().find(|h| !seen.insert(*h)) {
                bail!("cxx.includes: `add` lists {twice} twice");
            }
            actions.push(Action::AddIncludes(headers));
        }
        if let Some(code) = after {
            actions.push(Action::AfterIncludes(code.to_owned()));
        }
        if actions.is_empty() {
            bail!("cxx.includes: neither `add` nor `after` given");
        }
        declare(eval, Kind::Includes, "", actions, &[])
    }

    /// An enum, by name, or with `containing`, by one of its entries, as an
    /// anonymous one is. `add_entries` appends entries after its last one,
    /// or before `last`, the sentinel kept last, which is re-pointed at the
    /// last new entry if it carries a value.
    #[allow(clippy::too_many_arguments)]
    fn r#enum<'v>(
        #[starlark(require = pos, default = "")] name: &str,
        #[starlark(require = named)] add_entries: Value<'v>,
        #[starlark(require = named)] last: Option<&str>,
        #[starlark(require = named)] containing: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let entries = strings("cxx.enum", "add_entries", Some(add_entries))?;
        if entries.is_empty() {
            bail!("cxx.enum: `add_entries` lists no entry");
        }
        let action = Action::AddEntries { entries, last: last.map(str::to_owned) };
        if name.is_empty() && containing.is_none() {
            bail!("cxx.enum: give the enum's name, or `containing` for an anonymous one");
        }
        let mut node = declare(eval, Kind::Enum, name, vec![action], &[])?;
        if let Some(entry) = containing {
            node.decl.qualifier = Some(entry.to_owned());
            registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
        }
        let shared = shared_actions("cxx.enum", remove, None, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A member function declared in the enclosing type; `signature`, its
    /// parameters' types, picks an overload.
    #[allow(clippy::too_many_arguments)]
    fn method<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named, default = false)] make_virtual: bool,
        #[starlark(require = named, default = false)] drop_const: bool,
        #[starlark(require = named)] expect: Option<i32>,
        #[starlark(require = named)] signature: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let expect = match expect {
            None => Expect::Exactly(1),
            Some(n) if n > 0 && make_virtual => Expect::Exactly(n as u32),
            Some(n) if n > 0 => {
                bail!("cxx.method: `expect` counts the overloads `make_virtual` changes")
            }
            Some(_) => bail!("cxx.method: `expect` is the number of overloads, at least 1"),
        };
        let mut actions = if make_virtual { vec![Action::MakeVirtual { expect }] } else { vec![] };
        if drop_const {
            actions.push(Action::DropConst);
        }
        let node = declare(eval, Kind::Method, name, actions, &[])?;
        let node = with_signature(eval, node, signature)?;
        let shared = shared_actions("cxx.method", remove, rename, disable, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// The enclosing type's constructor; `nth` picks one of several.
    #[allow(clippy::too_many_arguments)]
    fn constructor<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = declare(eval, Kind::Constructor, "", Vec::new(), &children.items)?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("cxx.constructor", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// The enclosing type's destructor. `make_virtual` makes it virtual.
    #[allow(clippy::too_many_arguments)]
    fn destructor<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named, default = false)] make_virtual: bool,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions = if make_virtual {
            vec![Action::MakeVirtual { expect: Expect::Exactly(1) }]
        } else {
            vec![]
        };
        let node = declare(eval, Kind::Destructor, "", actions, &children.items)?;
        let shared = shared_actions("cxx.destructor", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// An access section of the enclosing type: the first `public:`,
    /// `protected:` or `private:` in it. `prepend` inserts members at its
    /// start, `append` at its end. A protected section that does not exist
    /// is created before the private one.
    fn section<'v>(
        #[starlark(require = pos)] access: &str,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        if !matches!(access, "public" | "protected" | "private") {
            bail!("cxx.section: the access is \"public\", \"protected\" or \"private\", got {access:?}");
        }
        let mut actions = Vec::new();
        if let Some(code) = prepend {
            actions.push(Action::Prepend(code.to_owned()));
        }
        if let Some(append) = append {
            let blocks = match append.unpack_str() {
                Some(code) => vec![code.to_owned()],
                None => UnpackListOrTuple::<&str>::unpack_value(append)
                    .ok()
                    .flatten()
                    .ok_or_else(|| {
                        anyhow!("cxx.section: `append` is a string or a list of strings")
                    })?
                    .items
                    .into_iter()
                    .map(str::to_owned)
                    .collect(),
            };
            actions.push(Action::Append(blocks));
        }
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

/// A regex, as `re.pattern` or `re.literal` returns it: compiled once, when
/// the plaster file is evaluated, so an invalid one fails with a location.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
struct PatternValue(Pattern);

impl fmt::Display for PatternValue {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "re.pattern({:?})", self.0.source)
    }
}

starlark_simple_value!(PatternValue);

#[starlark_value(type = "re.pattern")]
impl<'v> StarlarkValue<'v> for PatternValue {}

/// A guard, as `preprocessor_if` or `gn_if` returns it, for `wrap`.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
struct GuardValue(crate::decl::Guard);

impl fmt::Display for GuardValue {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match &self.0 {
            crate::decl::Guard::Preprocessor(c) => write!(f, "preprocessor_if({c:?})"),
            crate::decl::Guard::Gn(c) => write!(f, "gn_if({c:?})"),
        }
    }
}

starlark_simple_value!(GuardValue);

#[starlark_value(type = "guard")]
impl<'v> StarlarkValue<'v> for GuardValue {}

/// The actions the arguments every scope shares ask for, of those the scope
/// takes: `remove`, `rename`, `disable`, `wrap` with a guard and
/// `before_return`.
fn shared_actions<'v>(
    what: &str,
    remove: bool,
    rename: Option<&str>,
    disable: bool,
    wrap: Option<Value<'v>>,
    before_return: Option<&str>,
) -> Result<Vec<Action>> {
    let mut actions = Vec::new();
    if remove {
        actions.push(Action::Delete);
    }
    if let Some(name) = rename {
        if !name.chars().all(|c| c.is_alphanumeric() || c == '_' || c == '$') || name.is_empty() {
            bail!("{what}: `rename` is a name, got `{name}`");
        }
        actions.push(Action::RenameTo(name.to_owned()));
    }
    if disable {
        actions.push(Action::Disable);
    }
    if let Some(wrap) = wrap {
        let guard = wrap.downcast_ref::<GuardValue>().ok_or_else(|| {
            anyhow!("{what}: `wrap` takes preprocessor_if() or gn_if(), got `{wrap}`")
        })?;
        actions.push(Action::Guard(guard.0.clone()));
    }
    if let Some(code) = before_return {
        actions.push(Action::BeforeReturn(code.to_owned()));
    }
    if remove && actions.len() > 1 {
        bail!("{what}: a scope removed takes nothing else");
    }
    Ok(actions)
}

/// The call, adding its `add_argument` at `position` among its arguments,
/// from 0, rather than after the last.
fn with_argument_position(eval: &Evaluator, mut node: Node, position: Option<i32>) -> Result<Node> {
    let Some(position) = position else {
        return Ok(node);
    };
    let what = node.decl.kind.as_str();
    let position = usize::try_from(position)
        .map_err(|_| anyhow!("{what}: `argument_position` counts from 0"))?;
    let index = node
        .decl
        .actions
        .iter()
        .position(|a| matches!(a, Action::AddArgument(_)))
        .ok_or_else(|| anyhow!("{what}: `argument_position` places `add_argument`"))?;
    let Action::AddArgument(argument) = node.decl.actions[index].clone() else {
        unreachable!("found above");
    };
    let action = Action::InsertArgument { argument, position };
    node.decl.actions[index] = action.clone();
    registry(eval).nodes.borrow_mut()[node.id].actions[index] = action;
    Ok(node)
}

/// The node, with `extra` actions besides those it was declared with.
fn with_actions(eval: &Evaluator, mut node: Node, extra: Vec<Action>) -> Result<Node> {
    if extra.is_empty() {
        return Ok(node);
    }
    node.decl.actions.extend(extra.iter().cloned());
    registry(eval).nodes.borrow_mut()[node.id].actions.extend(extra);
    Ok(node)
}

fn checked(pattern: Pattern) -> Result<PatternValue> {
    crate::text::compile(&pattern)?;
    Ok(PatternValue(pattern))
}

#[starlark_module]
fn text_members(builder: &mut GlobalsBuilder) {
    /// The file as text, for one with no grammar or what no grammar
    /// reaches. `prepend` adds lines at its top, `append` at its end.
    fn file<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions = body_actions(prepend, append);
        declare(eval, Kind::TextFile, "", actions, &children.items)
    }

    /// A line within the enclosing scope, by its text, whitespace aside.
    /// `insert_before` and `insert_after` add lines around it at its
    /// indentation, `replace` replaces it and `remove` removes it.
    #[allow(clippy::too_many_arguments)]
    fn line<'v>(
        #[starlark(require = pos)] text: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = around(insert_before, insert_after);
        if let Some(code) = replace {
            actions.push(Action::ReplaceStatement(code.to_owned()));
        }
        actions.extend(shared_actions("text.line", remove, None, false, None, None)?);
        let text = text.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::TextLine, &text, actions, &children.items)?;
        with_nth(eval, node, nth)
    }

    /// The lines within the enclosing scope from one holding `start` to the
    /// next holding `end`. `prepend` adds lines after the first, `append`
    /// before the last; `remove` removes them all.
    #[allow(clippy::too_many_arguments)]
    fn region<'v>(
        #[starlark(require = pos)] start: &str,
        #[starlark(require = pos)] end: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = body_actions(prepend, append);
        actions.extend(shared_actions("text.region", remove, None, false, None, None)?);
        let mut node = declare(eval, Kind::TextRegion, start, actions, &children.items)?;
        node.decl.qualifier = Some(end.to_owned());
        registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
        with_nth(eval, node, nth)
    }
}

#[starlark_module]
fn re_members(builder: &mut GlobalsBuilder) {
    /// A regular expression, in the syntax of Rust's `regex` crate, or of
    /// `fancy-regex` with `fancy = True`.
    fn pattern(
        #[starlark(require = pos)] source: &str,
        #[starlark(require = named, default = false)] dotall: bool,
        #[starlark(require = named, default = false)] multiline: bool,
        #[starlark(require = named, default = false)] fancy: bool,
    ) -> anyhow::Result<PatternValue> {
        checked(Pattern { source: source.to_owned(), dotall, multiline, fancy })
    }

    /// A regex matching `text` literally.
    fn literal(#[starlark(require = pos)] text: &str) -> anyhow::Result<PatternValue> {
        checked(Pattern {
            source: regex::escape(text),
            dotall: false,
            multiline: false,
            fancy: false,
        })
    }

    /// Replaces each match of `pattern` within the enclosing scope, or the
    /// whole file at the top level. `expect` is the number of matches, or
    /// "1+" for at least one.
    fn r#match<'v>(
        #[starlark(require = pos)] pattern: Value<'v>,
        #[starlark(require = named)] replace: &str,
        #[starlark(require = named)] expect: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let pattern = pattern
            .downcast_ref::<PatternValue>()
            .ok_or_else(|| {
                anyhow!("re.match: expected re.pattern() or re.literal(), got `{pattern}`")
            })?
            .0
            .clone();
        let expect = match expect {
            None => Expect::Exactly(1),
            Some(value) if value.unpack_str() == Some("1+") => Expect::AtLeastOne,
            Some(value) => match value.unpack_i32() {
                Some(n) if n > 0 => Expect::Exactly(n as u32),
                _ => bail!("re.match: `expect` is a positive count or \"1+\", got `{value}`"),
            },
        };
        let name = pattern.source.clone();
        let action = Action::Regex { pattern, replace: replace.to_owned(), expect };
        declare(eval, Kind::Regex, &name, vec![action], &[])
    }
}

/// A Starlark value as the GN value it sets: a bool, an int, a string (as
/// a GN string), or a list of those.
fn gn_value(value: Value) -> Result<GnValue> {
    fn scalar(value: Value) -> Result<String> {
        if let Some(b) = value.unpack_bool() {
            return Ok(b.to_string());
        }
        if let Some(i) = value.unpack_i32() {
            return Ok(i.to_string());
        }
        if let Some(s) = value.unpack_str() {
            return Ok(format!("\"{}\"", s.replace('"', "\\\"").replace('$', "\\$")));
        }
        bail!("gn.target: `set` takes bools, ints, strings or lists of them, got `{value}`")
    }
    match UnpackListOrTuple::<Value>::unpack_value(value).ok().flatten() {
        Some(list) if value.unpack_str().is_none() => {
            Ok(GnValue::List(list.items.into_iter().map(scalar).collect::<Result<_>>()?))
        }
        _ => Ok(GnValue::Scalar(scalar(value)?)),
    }
}

/// A string, or a list of strings, as `[]`.
fn strings<'v>(what: &str, field: &str, value: Option<Value<'v>>) -> Result<Vec<String>> {
    let Some(value) = value else {
        return Ok(Vec::new());
    };
    if let Some(text) = value.unpack_str() {
        return Ok(vec![text.to_owned()]);
    }
    Ok(UnpackListOrTuple::<&str>::unpack_value(value)
        .ok()
        .flatten()
        .ok_or_else(|| anyhow!("{what}: `{field}` is a string or a list of strings"))?
        .items
        .into_iter()
        .map(str::to_owned)
        .collect())
}

/// The lists a GN action adds to: `{list: value}`, where a value may be a
/// list of values, added in order.
fn list_values<'v>(
    what: &str,
    dict: Option<DictRef<'v>>,
    make: fn(String, String) -> Action,
) -> Result<Vec<Action>> {
    let mut actions = Vec::new();
    for (list, value) in dict.iter().flat_map(|d| d.iter()) {
        let list = list
            .unpack_str()
            .ok_or_else(|| anyhow!("{what}: list names are strings, got `{list}`"))?;
        let values: Vec<String> = match value.unpack_str() {
            Some(value) => vec![value.to_owned()],
            None => UnpackListOrTuple::<&str>::unpack_value(value)
                .ok()
                .flatten()
                .ok_or_else(|| anyhow!("{what}: `{list}` takes a value or a list of values"))?
                .items
                .into_iter()
                .map(str::to_owned)
                .collect(),
        };
        actions.extend(values.into_iter().map(|value| make(list.to_owned(), value)));
    }
    Ok(actions)
}

#[starlark_module]
fn gn_members(builder: &mut GlobalsBuilder) {
    /// A GN target, by the name it is declared with (`target_name` inside a
    /// template). `type` names the call declaring it, e.g. `source_set`, for
    /// a name declared more than once. `add` adds each value to its list,
    /// after the list's assignment or as a new one; `extend` appends at the
    /// end of the body, for a list defined elsewhere. `retype` declares it
    /// with another call, e.g. `component`.
    // One parameter per keyword argument the scope takes.
    #[allow(clippy::too_many_arguments)]
    fn target<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] r#type: Option<&str>,
        #[starlark(require = named)] add: Option<DictRef<'v>>,
        #[starlark(require = named)] extend: Option<DictRef<'v>>,
        #[starlark(require = named)] append: Option<Value<'v>>,
        #[starlark(require = named)] insert: Option<DictRef<'v>>,
        #[starlark(require = named)] set: Option<DictRef<'v>>,
        #[starlark(require = named)] remove: Option<Value<'v>>,
        #[starlark(require = named)] retype: Option<&str>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions =
            list_values("gn.target", add, |list, value| Action::AddToList { list, value })?;
        if let Some(function) = retype {
            actions.push(Action::Retype(function.to_owned()));
        }
        actions.extend(list_values("gn.target", insert, |list, value| Action::InsertIntoList {
            list,
            value,
        })?);
        actions.extend(list_values("gn.target", extend, |list, value| Action::ExtendList {
            list,
            value,
        })?);
        for code in strings("gn.target", "append", append)? {
            actions.push(Action::AppendCode(code));
        }
        for (name, value) in set.iter().flat_map(|d| d.iter()) {
            let name = name
                .unpack_str()
                .ok_or_else(|| anyhow!("gn.target: attribute names are strings"))?
                .to_owned();
            actions.push(Action::SetAttribute { name, value: gn_value(value)? });
        }
        for name in strings("gn.target", "remove", remove)? {
            actions.push(Action::RemoveAttribute(name));
        }
        let mut node = declare(eval, Kind::GnTarget, name, actions, &children.items)?;
        node.decl.qualifier = r#type.map(str::to_owned);
        registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
        let shared = shared_actions("gn.target", false, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A `template()`, by name, for the targets it declares.
    #[allow(clippy::too_many_arguments)]
    fn template<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = declare(eval, Kind::GnTemplate, name, vec![], &children.items)?;
        let shared = shared_actions("gn.template", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// An `if` block, by its condition, whitespace aside: directly in the
    /// enclosing target, or anywhere within the enclosing template or
    /// condition, or the file. `add` adds each value at the end of a
    /// target's block, which is created after the list's assignment if the
    /// target has none. `set_condition` replaces the condition, in each of
    /// `expect` blocks; `add_and` and `add_or` extend it.
    #[allow(clippy::too_many_arguments)]
    fn condition<'v>(
        #[starlark(require = pos)] condition: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add: Option<DictRef<'v>>,
        #[starlark(require = named)] set_condition: Option<&str>,
        #[starlark(require = named)] add_and: Option<&str>,
        #[starlark(require = named)] add_or: Option<&str>,
        #[starlark(require = named)] expect: Option<Value<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions =
            list_values("gn.condition", add, |list, value| Action::AddToList { list, value })?;
        match (set_condition, expect) {
            (Some(value), expect) => actions.push(Action::SetCondition {
                value: value.to_owned(),
                expect: expect_count("gn.condition", expect)?,
            }),
            (None, Some(_)) => {
                bail!("gn.condition: `expect` counts the blocks `set_condition` sets")
            }
            (None, None) => {}
        }
        if let Some(clause) = add_and {
            actions.push(Action::AddAnd(clause.to_owned()));
        }
        if let Some(clause) = add_or {
            actions.push(Action::AddOr(clause.to_owned()));
        }
        let condition = condition.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::GnCondition, &condition, actions, &children.items)?;
        let shared = shared_actions("gn.condition", remove, None, false, wrap, None)?;
        with_actions(eval, node, shared)
    }

    /// A list variable the file assigns at the top level: `add` appends
    /// each value after the assignment, `subtract` removes each. With
    /// `imported = True`, an import supplies it, and values are appended
    /// after the last import.
    fn variable<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] add: Option<Value<'v>>,
        #[starlark(require = named)] subtract: Option<Value<'v>>,
        #[starlark(require = named, default = false)] imported: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions: Vec<Action> = strings("gn.variable", "add", add)?
            .into_iter()
            .map(|value| Action::AddToList { list: name.to_owned(), value })
            .collect();
        let subtract = strings("gn.variable", "subtract", subtract)?;
        if imported && !subtract.is_empty() {
            bail!("gn.variable: an imported variable can only be added to");
        }
        actions.extend(
            subtract
                .into_iter()
                .map(|value| Action::SubtractFromList { list: name.to_owned(), value }),
        );
        let mut node = declare(eval, Kind::GnVariable, name, actions, &[])?;
        if imported {
            node.decl.qualifier = Some("imported".to_owned());
            registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
        }
        Ok(node)
    }

    /// The file's imports. `add` imports each `.gni` at the top of the file.
    fn imports<'v>(
        #[starlark(require = named)] add: UnpackListOrTuple<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions = add.items.into_iter().map(|path| Action::Import(path.to_owned())).collect();
        declare(eval, Kind::GnImports, "", actions, &[])
    }
}

#[starlark_module]
fn py_members(builder: &mut GlobalsBuilder) {
    /// Loads Brave's override of the file before its `__main__` guard, or
    /// at its end: its `chromium_src` counterpart, or `file`, a workspace
    /// path.
    fn inline_chromium_src_override<'v>(
        #[starlark(require = named)] file: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        if file == Some("") {
            bail!("py.inline_chromium_src_override: `file` is empty");
        }
        let action = Action::InlineOverride(file.map(str::to_owned));
        declare(eval, Kind::PyOverride, "", vec![action], &[])
    }

    /// The file's imports. `add` lists import statements, written in full,
    /// inserted in order after the last at the top level.
    fn imports<'v>(
        #[starlark(require = named)] add: Value<'v>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let statements = strings("py.imports", "add", Some(add))?;
        if statements.is_empty() {
            bail!("py.imports: `add` lists no import");
        }
        declare(eval, Kind::PyImports, "", vec![Action::AddImports(statements)], &[])
    }

    /// A class, at the top level or in the enclosing class. `insert_before`
    /// and `insert_after` add definitions around it; `add_decorator`
    /// decorates it.
    #[allow(clippy::too_many_arguments)]
    fn r#type<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] add_decorator: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = py_definition_actions("py.type", None, append, add_decorator)?;
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::PyType, name, actions, &children.items)?;
        let shared = shared_actions("py.type", remove, rename, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A function at the top level. `prepend` inserts statements at the
    /// start of its body, after its docstring, `append` at its end;
    /// `insert_before` and `insert_after` add definitions around it;
    /// `add_decorator` decorates it.
    #[allow(clippy::too_many_arguments)]
    fn function<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] add_decorator: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = py_definition_actions("py.function", prepend, append, add_decorator)?;
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::PyFunction, name, actions, &children.items)?;
        let shared = shared_actions("py.function", remove, rename, disable, None, before_return)?;
        with_actions(eval, node, shared)
    }

    /// A method of the enclosing class; as `py.function`, with `nth` for
    /// a property's getter and setter.
    #[allow(clippy::too_many_arguments)]
    fn method<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] add_decorator: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = py_definition_actions("py.method", prepend, append, add_decorator)?;
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::PyMethod, name, actions, &children.items)?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("py.method", remove, rename, disable, None, before_return)?;
        with_actions(eval, node, shared)
    }

    /// An assignment, augmented or not, by its target as written: at the
    /// top level, or within the enclosing scope; `where_element`, an
    /// element of what it assigns, tells assignments apart. `set` replaces
    /// its value; the element arguments edit the list, tuple, set or dict
    /// it assigns.
    #[allow(clippy::too_many_arguments)]
    fn assignment<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] where_element: Option<&str>,
        #[starlark(require = named)] set: Option<&str>,
        #[starlark(require = named)] prepend_element: Option<Value<'v>>,
        #[starlark(require = named)] append_element: Option<Value<'v>>,
        #[starlark(require = named)] remove_element: Option<Value<'v>>,
        #[starlark(require = named)] replace_element: Option<DictRef<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        if let Some(value) = set {
            actions.push(Action::SetValue(value.to_owned()));
        }
        let prepended = strings("py.assignment", "prepend_element", prepend_element)?;
        if !prepended.is_empty() {
            actions.push(Action::PrependElements(prepended));
        }
        actions.extend(element_actions(
            "py.assignment",
            append_element,
            remove_element,
            replace_element,
        )?);
        actions.extend(around(insert_before, insert_after));
        let name = name.split_whitespace().collect::<Vec<_>>().join(" ");
        let mut node = declare(eval, Kind::PyAssignment, &name, actions, &children.items)?;
        if let Some(element) = where_element {
            node.decl.qualifier = Some(element.split_whitespace().collect::<Vec<_>>().join(" "));
            registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
        }
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("py.assignment", remove, None, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A call within the enclosing scope, by its callee as written;
    /// `where_arg`, an argument as written, tells calls apart.
    /// `add_argument` adds one after its last; `remove` removes the
    /// statement holding it.
    #[allow(clippy::too_many_arguments)]
    fn call<'v>(
        #[starlark(require = pos)] callee: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] where_arg: Option<&str>,
        #[starlark(require = named)] add_argument: Option<&str>,
        #[starlark(require = named)] replace_callee: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] disable: bool,
        #[starlark(require = named)] argument_position: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut node = call_scope(
            eval,
            Kind::PyCall,
            callee,
            &children.items,
            where_arg,
            add_argument,
            replace_callee,
            insert_before,
            insert_after,
            None,
        )?;
        if remove {
            if !node.decl.actions.is_empty() {
                bail!("py.call: a call removed takes no other action");
            }
            node.decl.actions.push(Action::Remove);
            registry(eval).nodes.borrow_mut()[node.id].actions.push(Action::Remove);
        }
        let node = with_nth(eval, node, nth)?;
        let node = with_argument_position(eval, node, argument_position)?;
        let shared = shared_actions("py.call", false, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A key of a dict literal within the enclosing scope, quoted or not.
    /// `set` replaces its value, and the element arguments edit the list it
    /// holds; `insert_after` adds entries, each `key: value`, after it.
    #[allow(clippy::too_many_arguments)]
    fn dict_key<'v>(
        #[starlark(require = pos)] key: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] set: Option<&str>,
        #[starlark(require = named)] append_element: Option<Value<'v>>,
        #[starlark(require = named)] remove_element: Option<Value<'v>>,
        #[starlark(require = named)] replace_element: Option<DictRef<'v>>,
        #[starlark(require = named)] insert_after: Option<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        if let Some(value) = set {
            actions.push(Action::SetValue(value.to_owned()));
        }
        actions.extend(element_actions(
            "py.dict_key",
            append_element,
            remove_element,
            replace_element,
        )?);
        let entries = strings("py.dict_key", "insert_after", insert_after)?;
        if !entries.is_empty() {
            actions.push(Action::InsertElementsAfter(entries));
        }
        let node = declare(eval, Kind::PyDictKey, key, actions, &children.items)?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("py.dict_key", remove, None, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A dict literal in a list within the enclosing scope, by the value of
    /// its `key`, `'name'` unless given: a `DEPS` hook, for one.
    #[allow(clippy::too_many_arguments)]
    fn entry<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] key: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut node = declare(eval, Kind::PyEntry, name, Vec::new(), &children.items)?;
        if let Some(key) = key {
            node.decl.qualifier = Some(key.to_owned());
            registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
        }
        let shared = shared_actions("py.entry", remove, None, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// An `if` within the enclosing scope, by its condition, whitespace
    /// aside. `add_or` and `add_and` extend the condition; `prepend` adds
    /// statements to its branch.
    #[allow(clippy::too_many_arguments)]
    fn condition<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_or: Option<&str>,
        #[starlark(require = named)] add_and: Option<&str>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = condition_scope(
            eval,
            Kind::PyCondition,
            expr,
            &children.items,
            add_or,
            add_and,
            prepend,
            insert_before,
            insert_after,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("py.condition", remove, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }

    /// The file's `if __name__ == '__main__':`. `prepend` adds statements
    /// at the start of its branch; `insert_before` code above it.
    fn main_guard<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        if let Some(code) = prepend {
            actions.push(Action::Prepend(code.to_owned()));
        }
        actions.extend(around(insert_before, None));
        declare(eval, Kind::PyMainGuard, "", actions, &children.items)
    }

    /// A statement within the enclosing scope, by its text or the start of
    /// it, whitespace aside. `replace` replaces it, `remove` removes its
    /// lines.
    #[allow(clippy::too_many_arguments)]
    fn statement<'v>(
        #[starlark(require = pos)] text: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = statement_scope(
            eval,
            Kind::PyStatement,
            "py.statement",
            text,
            &children.items,
            insert_before,
            insert_after,
            replace,
            remove,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("py.statement", false, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }
}

/// What a Python definition's body and decorator arguments ask for.
fn py_definition_actions(
    what: &str,
    prepend: Option<&str>,
    append: Option<&str>,
    add_decorator: Option<&str>,
) -> Result<Vec<Action>> {
    let mut actions = Vec::new();
    if let Some(code) = prepend {
        actions.push(Action::Prepend(code.to_owned()));
    }
    if let Some(code) = append {
        actions.push(Action::Append(vec![code.to_owned()]));
    }
    if let Some(decorator) = add_decorator {
        let decorator = decorator.trim_start_matches('@');
        if decorator.is_empty() {
            bail!("{what}: `add_decorator` is empty");
        }
        actions.push(Action::AddDecorator(format!("@{decorator}")));
    }
    Ok(actions)
}

/// The members `add_members` adds, after the member `after` names.
fn ts_members_action<'v>(
    what: &str,
    add_members: Option<Value<'v>>,
    after: Option<&str>,
) -> Result<Vec<Action>> {
    let members = strings(what, "add_members", add_members)?;
    match (members.is_empty(), after) {
        (true, Some(_)) => bail!("{what}: `after` places `add_members`' members"),
        (true, None) => Ok(Vec::new()),
        (false, after) => Ok(vec![Action::AddMembers { members, after: after.map(str::to_owned) }]),
    }
}

/// Elements as `append_element`, `remove_element` and `replace_element`
/// edit them, in that order of application.
fn element_actions<'v>(
    what: &str,
    append_element: Option<Value<'v>>,
    remove_element: Option<Value<'v>>,
    replace_element: Option<DictRef<'v>>,
) -> Result<Vec<Action>> {
    let mut actions = Vec::new();
    let mut replaced = Vec::new();
    for (old, new) in replace_element.iter().flat_map(|d| d.iter()) {
        let (Some(old), Some(new)) = (old.unpack_str(), new.unpack_str()) else {
            bail!("{what}: `replace_element` maps elements to their replacements");
        };
        replaced.push((old.to_owned(), new.to_owned()));
    }
    if !replaced.is_empty() {
        actions.push(Action::ReplaceElements(replaced));
    }
    let removed = strings(what, "remove_element", remove_element)?;
    if !removed.is_empty() {
        actions.push(Action::RemoveElements(removed));
    }
    let appended = strings(what, "append_element", append_element)?;
    if !appended.is_empty() {
        actions.push(Action::AppendElements(appended));
    }
    Ok(actions)
}

#[starlark_module]
fn ts_members(builder: &mut GlobalsBuilder) {
    /// The file's imports. `add` lists import statements, written in full,
    /// inserted in order above the file's first statement. `add_named` maps
    /// modules to names joining the named imports from each, or imported in
    /// a statement of their own.
    fn imports<'v>(
        #[starlark(require = named)] add: Option<Value<'v>>,
        #[starlark(require = named)] add_named: Option<DictRef<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        let statements = strings("ts.imports", "add", add)?;
        if !statements.is_empty() {
            actions.push(Action::AddImports(statements));
        }
        let mut named = Vec::new();
        for (module, names) in add_named.iter().flat_map(|d| d.iter()) {
            let Some(module) = module.unpack_str() else {
                bail!("ts.imports: `add_named` maps modules to names");
            };
            let names = strings("ts.imports", "add_named", Some(names))?;
            if names.is_empty() {
                bail!("ts.imports: `add_named` imports no name from `{module}`");
            }
            named.push((module.to_owned(), names));
        }
        if !named.is_empty() {
            actions.push(Action::AddNamedImports(named));
        }
        if actions.is_empty() {
            bail!("ts.imports: neither `add` nor `add_named` given");
        }
        declare(eval, Kind::TsImports, "", actions, &[])
    }

    /// A class, exported or not. `add_members` adds members, written in
    /// full, after the member `after` names or at the end of its body.
    #[allow(clippy::too_many_arguments)]
    fn r#type<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_members: Option<Value<'v>>,
        #[starlark(require = named)] after: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions = ts_members_action("ts.type", add_members, after)?;
        let node = declare(eval, Kind::TsType, name, actions, &children.items)?;
        let shared = shared_actions("ts.type", remove, rename, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// An interface, exported or not; `add_members` as for `ts.type`.
    #[allow(clippy::too_many_arguments)]
    fn interface<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] add_members: Option<Value<'v>>,
        #[starlark(require = named)] after: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions = ts_members_action("ts.interface", add_members, after)?;
        if actions.is_empty() {
            bail!("ts.interface: no `add_members` given");
        }
        let node = declare(eval, Kind::TsInterface, name, actions, &[])?;
        let shared = shared_actions("ts.interface", remove, rename, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A method of the enclosing class, a getter or static among them;
    /// `nth` tells a getter and its setter apart. `prepend` inserts code at
    /// the start of its body, `append` at its end;
    /// `insert_before` and `insert_after` add members around it.
    #[allow(clippy::too_many_arguments)]
    fn method<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = body_actions(prepend, append);
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::TsMethod, name, actions, &children.items)?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("ts.method", remove, rename, disable, None, before_return)?;
        with_actions(eval, node, shared)
    }

    /// The object the enclosing class's `static get properties()` returns,
    /// Polymer's or Lit's. `add` maps property names to their declarations,
    /// added after its last.
    fn properties<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add: Option<DictRef<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut properties = Vec::new();
        for (name, spec) in add.iter().flat_map(|d| d.iter()) {
            let (Some(name), Some(spec)) = (name.unpack_str(), spec.unpack_str()) else {
                bail!("ts.properties: `add` maps property names to declarations");
            };
            properties.push(format!("{name}: {spec}"));
        }
        let actions = if properties.is_empty() {
            Vec::new()
        } else {
            vec![Action::AppendElements(properties)]
        };
        declare(eval, Kind::TsProperties, "", actions, &children.items)
    }

    /// An enum, exported or not. `add_entries` adds entries, `NAME` or
    /// `NAME = value`, after its last.
    #[allow(clippy::too_many_arguments)]
    fn r#enum<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] add_entries: Value<'v>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let entries = entries("ts.enum", Some(add_entries))?;
        if entries.is_empty() {
            bail!("ts.enum: `add_entries` lists no entry");
        }
        let action = Action::AddEntries { entries, last: None };
        let node = declare(eval, Kind::TsEnum, name, vec![action], &[])?;
        let shared = shared_actions("ts.enum", remove, rename, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A variable, by the name it declares, within the enclosing scope.
    /// `append_element`, `remove_element` and `replace_element` edit the
    /// array or object it is initialised with, as elements are written.
    #[allow(clippy::too_many_arguments)]
    fn variable<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] append_element: Option<Value<'v>>,
        #[starlark(require = named)] remove_element: Option<Value<'v>>,
        #[starlark(require = named)] replace_element: Option<DictRef<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions =
            element_actions("ts.variable", append_element, remove_element, replace_element)?;
        let node = declare(eval, Kind::TsVariable, name, actions, &children.items)?;
        let shared = shared_actions("ts.variable", remove, rename, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A function declaration, exported or not; `prepend` and `append` as
    /// for `ts.method`.
    #[allow(clippy::too_many_arguments)]
    fn function<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions = body_actions(prepend, append);
        let node = declare(eval, Kind::TsFunction, name, actions, &children.items)?;
        let shared = shared_actions("ts.function", remove, rename, disable, None, before_return)?;
        with_actions(eval, node, shared)
    }

    /// A key of an object literal within the enclosing scope, quoted or
    /// not. `set` replaces its value; `insert_after` adds entries, each
    /// `key: value`, after it.
    #[allow(clippy::too_many_arguments)]
    fn object_key<'v>(
        #[starlark(require = pos)] key: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] set: Option<&str>,
        #[starlark(require = named)] insert_after: Option<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        if let Some(value) = set {
            actions.push(Action::SetValue(value.to_owned()));
        }
        let entries = strings("ts.object_key", "insert_after", insert_after)?;
        if !entries.is_empty() {
            actions.push(Action::InsertElementsAfter(entries));
        }
        let node = declare(eval, Kind::TsObjectKey, key, actions, &children.items)?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("ts.object_key", remove, None, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A call within the enclosing scope, by its callee as written, e.g.
    /// `customElements.define`; `where_arg`, an argument as written, tells
    /// calls apart. `remove = True` removes the statement holding it;
    /// `insert_before` and `insert_after` add statements around it.
    #[allow(clippy::too_many_arguments)]
    fn call<'v>(
        #[starlark(require = pos)] callee: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] where_arg: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] add_argument: Option<&str>,
        #[starlark(require = named)] replace_callee: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] disable: bool,
        #[starlark(require = named)] argument_position: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut node = call_scope(
            eval,
            Kind::TsCall,
            callee,
            &children.items,
            where_arg,
            add_argument,
            replace_callee,
            insert_before,
            insert_after,
            None,
        )?;
        if remove {
            if !node.decl.actions.is_empty() {
                bail!("ts.call: a call removed takes no other action");
            }
            node.decl.actions.push(Action::Remove);
            registry(eval).nodes.borrow_mut()[node.id].actions.push(Action::Remove);
        }
        let node = with_nth(eval, node, nth)?;
        let node = with_argument_position(eval, node, argument_position)?;
        let shared = shared_actions("ts.call", false, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A statement within the enclosing scope, by its text or the start of
    /// it, whitespace aside. `replace` replaces it, `remove` removes its
    /// lines.
    #[allow(clippy::too_many_arguments)]
    fn statement<'v>(
        #[starlark(require = pos)] text: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = statement_scope(
            eval,
            Kind::TsStatement,
            "ts.statement",
            text,
            &children.items,
            insert_before,
            insert_after,
            replace,
            remove,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("ts.statement", false, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }
}

#[starlark_module]
fn json5_members(builder: &mut GlobalsBuilder) {
    /// The entry of a list whose `name` is `name`, e.g. a Blink runtime
    /// feature. `set` sets fields it has to JSON5 values, as written.
    /// `set_runtime_feature_state`, `"enabled"` or `"disabled"`, forces the
    /// state of the `base::Feature` the feature generates. `remove` removes
    /// the entry, with its comma.
    fn entry<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] set: Option<DictRef<'v>>,
        #[starlark(require = named)] set_runtime_feature_state: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        for (field, value) in set.iter().flat_map(|d| d.iter()) {
            let (Some(field), Some(value)) = (field.unpack_str(), value.unpack_str()) else {
                bail!("json5.entry: `set` maps field names to values, as written");
            };
            actions.push(Action::SetField { name: field.to_owned(), value: value.to_owned() });
        }
        if let Some(state) = set_runtime_feature_state {
            if !matches!(state, "enabled" | "disabled") {
                bail!("json5.entry: `set_runtime_feature_state` is \"enabled\" or \"disabled\"");
            }
            actions.push(Action::SetRuntimeFeatureState(state.to_owned()));
        }
        actions.extend(shared_actions("json5.entry", remove, None, false, None, None)?);
        if actions.is_empty() {
            bail!("json5.entry: none of `set`, `set_runtime_feature_state` and `remove` given");
        }
        declare(eval, Kind::Json5Entry, name, actions, &[])
    }

    /// The list the file's top-level object holds under `key`. `prepend`
    /// inserts elements at its start, after the comments opening it;
    /// `append` at its end. Each element is written without its comma.
    fn list<'v>(
        #[starlark(require = pos)] key: &str,
        #[starlark(require = named)] prepend: Option<Value<'v>>,
        #[starlark(require = named)] append: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        let prepend = strings("json5.list", "prepend", prepend)?;
        if !prepend.is_empty() {
            actions.push(Action::PrependElements(prepend));
        }
        let append = strings("json5.list", "append", append)?;
        if !append.is_empty() {
            actions.push(Action::AppendElements(append));
        }
        if actions.is_empty() {
            bail!("json5.list: neither `prepend` nor `append` given");
        }
        declare(eval, Kind::Json5List, key, actions, &[])
    }
}

const MODIFIERS: &[&str] = &[
    "abstract",
    "static",
    "final",
    "transient",
    "volatile",
    "synchronized",
    "native",
    "strictfp",
    "default",
    "sealed",
    "non-sealed",
];

/// The actions the modifier arguments of a Java scope ask for.
fn modifier_actions<'v>(
    what: &str,
    visibility: Option<&str>,
    add: Option<Value<'v>>,
    drop: Option<Value<'v>>,
) -> Result<Vec<Action>> {
    let mut actions = Vec::new();
    if let Some(visibility) = visibility {
        if !matches!(visibility, "public" | "protected" | "private" | "package") {
            bail!("{what}: `visibility` is \"public\", \"protected\", \"private\" or \"package\"");
        }
        actions.push(Action::SetVisibility(visibility.to_owned()));
    }
    for (field, values) in [("add_modifiers", add), ("drop_modifiers", drop)] {
        let values = strings(what, field, values)?;
        if let Some(unknown) = values.iter().find(|m| !MODIFIERS.contains(&m.as_str())) {
            bail!("{what}: `{unknown}` is not a modifier; access is set with `visibility`");
        }
        if values.is_empty() {
            continue;
        }
        actions.push(match field {
            "add_modifiers" => Action::AddModifiers(values),
            _ => Action::DropModifiers(values),
        });
    }
    Ok(actions)
}

/// The actions the annotation arguments of a Java scope ask for.
fn annotation_actions<'v>(
    what: &str,
    add: Option<Value<'v>>,
    remove: Option<Value<'v>>,
) -> Result<Vec<Action>> {
    let mut actions = Vec::new();
    for annotation in strings(what, "add_annotation", add)? {
        let annotation = annotation.trim_start_matches('@');
        if annotation.is_empty() {
            bail!("{what}: `add_annotation` is empty");
        }
        actions.push(Action::AddAnnotation(format!("@{annotation}")));
    }
    for annotation in strings(what, "remove_annotation", remove)? {
        actions.push(Action::RemoveAnnotation(annotation.trim_start_matches('@').to_owned()));
    }
    Ok(actions)
}

/// Enum or `@IntDef` entries: `NAME`, or `NAME = value`.
fn entries<'v>(what: &str, add_entries: Option<Value<'v>>) -> Result<Vec<String>> {
    let entries = strings(what, "add_entries", add_entries)?;
    let name = regex::Regex::new(r"^[A-Za-z_]\w*").expect("valid");
    if let Some(bad) = entries.iter().find(|e| !name.is_match(e)) {
        bail!("{what}: `{bad}` is not an entry");
    }
    Ok(entries)
}

/// The statements a function or method's body arguments ask for: `prepend`
/// at its start, `append` at its end.
fn body_actions(prepend: Option<&str>, append: Option<&str>) -> Vec<Action> {
    let mut actions = Vec::new();
    if let Some(code) = prepend {
        actions.push(Action::Prepend(code.to_owned()));
    }
    if let Some(code) = append {
        actions.push(Action::Append(vec![code.to_owned()]));
    }
    actions
}

/// Tells a C++ overload apart by its parameters' types, as
/// `cxx::parameter_types` reads them.
fn with_signature(eval: &Evaluator, mut node: Node, signature: Option<&str>) -> Result<Node> {
    if let Some(signature) = signature {
        node.decl.qualifier = Some(crate::cxx::parameter_types(signature));
        registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
    }
    Ok(node)
}

/// Picks out the `nth` of a scope's matches within its parent, from 1.
fn with_nth(eval: &Evaluator, mut node: Node, nth: Option<i32>) -> Result<Node> {
    if let Some(nth) = nth {
        if nth < 1 {
            bail!("{}: `nth` counts matches from 1", node.decl.kind.as_str());
        }
        node.decl.nth = Some(nth as u32);
        registry(eval).nodes.borrow_mut()[node.id].nth = node.decl.nth;
    }
    Ok(node)
}

/// The statements to insert around a Java scope's statement.
fn around(before: Option<&str>, after: Option<&str>) -> Vec<Action> {
    let mut actions = Vec::new();
    if let Some(code) = before {
        actions.push(Action::InsertBefore(code.to_owned()));
    }
    if let Some(code) = after {
        actions.push(Action::InsertAfter(code.to_owned()));
    }
    actions
}

/// Qualifies a Java method or constructor scope by its parameter types.
fn qualify_by_params(eval: &Evaluator, mut node: Node, params: Option<Value>) -> Result<Node> {
    if let Some(params) = params {
        let types = UnpackListOrTuple::<&str>::unpack_value(params)
            .ok()
            .flatten()
            .ok_or_else(|| anyhow!("`params` lists the parameter types"))?;
        node.decl.qualifier = Some(types.items.join(", "));
        registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
    }
    Ok(node)
}

#[starlark_module]
fn java_members(builder: &mut GlobalsBuilder) {
    /// The file's imports. `add` imports each name, e.g.
    /// `"org.chromium.Foo"` or `"static org.chromium.Foo.bar"`, where
    /// google-java-format orders it; `remove` removes imports.
    fn imports<'v>(
        #[starlark(require = named)] add: Option<Value<'v>>,
        #[starlark(require = named)] remove: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        let add = strings("java.imports", "add", add)?;
        if !add.is_empty() {
            actions.push(Action::AddImports(add));
        }
        let remove = strings("java.imports", "remove", remove)?;
        if !remove.is_empty() {
            actions.push(Action::RemoveImports(remove));
        }
        if actions.is_empty() {
            bail!("java.imports: neither `add` nor `remove` given");
        }
        declare(eval, Kind::JavaImports, "", actions, &[])
    }

    /// A class, interface, enum, record or annotation type, nested in the
    /// type it is declared in. `prepend` and `append` add members at the
    /// start and end of its body.
    #[allow(clippy::too_many_arguments)]
    fn r#type<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] visibility: Option<&str>,
        #[starlark(require = named)] add_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] drop_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] extends: Option<&str>,
        #[starlark(require = named)] add_implements: Option<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = modifier_actions("java.type", visibility, add_modifiers, drop_modifiers)?;
        actions.extend(annotation_actions("java.type", add_annotation, remove_annotation)?);
        if let Some(base) = extends {
            actions.push(Action::SetExtends(base.to_owned()));
        }
        let interfaces = strings("java.type", "add_implements", add_implements)?;
        if !interfaces.is_empty() {
            actions.push(Action::AddImplements(interfaces));
        }
        if let Some(code) = prepend {
            actions.push(Action::Prepend(code.to_owned()));
        }
        if let Some(code) = append {
            actions.push(Action::Append(vec![code.to_owned()]));
        }
        let node = declare(eval, Kind::JavaType, name, actions, &children.items)?;
        let shared = shared_actions("java.type", remove, rename, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A method of the enclosing type; `params` lists its parameter types,
    /// as written, to tell overloads apart. `prepend` inserts code at the
    /// start of its body, `append` at its end.
    #[allow(clippy::too_many_arguments)]
    fn method<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] params: Option<Value<'v>>,
        #[starlark(require = named)] visibility: Option<&str>,
        #[starlark(require = named)] add_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] drop_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named)] rename_to_impl: Option<&str>,
        #[starlark(require = named)] wrapper: Option<&str>,
        #[starlark(require = named)] impl_visibility: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions =
            modifier_actions("java.method", visibility, add_modifiers, drop_modifiers)?;
        actions.extend(annotation_actions("java.method", add_annotation, remove_annotation)?);
        actions.extend(body_actions(prepend, append));
        match (rename_to_impl, wrapper) {
            (Some(impl_name), Some(wrapper)) => {
                if let Some(v) = impl_visibility
                    && !matches!(v, "public" | "protected" | "private" | "package")
                {
                    bail!("java.method: `impl_visibility` is an access, or \"package\"");
                }
                actions.push(Action::RenameToImpl {
                    name: impl_name.to_owned(),
                    wrapper: wrapper.to_owned(),
                    visibility: impl_visibility.map(str::to_owned),
                });
            }
            (None, None) if impl_visibility.is_none() => {}
            _ => bail!("java.method: `rename_to_impl` and `wrapper` go together, with an optional `impl_visibility`"),
        }
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::JavaMethod, name, actions, &children.items)?;
        let node = qualify_by_params(eval, node, params)?;
        let shared = shared_actions("java.method", remove, rename, disable, None, before_return)?;
        with_actions(eval, node, shared)
    }

    /// A constructor of the enclosing type; `params` as for `java.method`.
    /// `prepend` inserts code after any `super(...)` or `this(...)` call
    /// opening it.
    #[allow(clippy::too_many_arguments)]
    fn constructor<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] params: Option<Value<'v>>,
        #[starlark(require = named)] visibility: Option<&str>,
        #[starlark(require = named)] add_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] drop_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] before_return: Option<&str>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions =
            modifier_actions("java.constructor", visibility, add_modifiers, drop_modifiers)?;
        actions.extend(annotation_actions("java.constructor", add_annotation, remove_annotation)?);
        actions.extend(body_actions(prepend, append));
        let node = declare(eval, Kind::JavaConstructor, "", actions, &children.items)?;
        let node = qualify_by_params(eval, node, params)?;
        let shared =
            shared_actions("java.constructor", remove, None, disable, None, before_return)?;
        with_actions(eval, node, shared)
    }

    /// A field of the enclosing type. `set_value` sets the value it is
    /// initialised with.
    #[allow(clippy::too_many_arguments)]
    fn field<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] visibility: Option<&str>,
        #[starlark(require = named)] add_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] drop_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] set_value: Option<&str>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions =
            modifier_actions("java.field", visibility, add_modifiers, drop_modifiers)?;
        actions.extend(annotation_actions("java.field", add_annotation, remove_annotation)?);
        if let Some(value) = set_value {
            actions.push(Action::SetValue(value.to_owned()));
        }
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::JavaField, name, actions, &children.items)?;
        let shared = shared_actions("java.field", remove, rename, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A call within the enclosing scope, by its callee as written:
    /// `"setVisibility"`, on any object, or `"linkGroup.add"`. `where_arg`,
    /// an argument as written, tells calls apart. `insert_before` and
    /// `insert_after` add statements around the statement holding it.
    #[allow(clippy::too_many_arguments)]
    fn call<'v>(
        #[starlark(require = pos)] callee: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] where_arg: Option<&str>,
        #[starlark(require = named)] add_argument: Option<&str>,
        #[starlark(require = named)] replace_callee: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] disable: bool,
        #[starlark(require = named)] argument_position: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = call_scope(
            eval,
            Kind::JavaCall,
            callee,
            &children.items,
            where_arg,
            add_argument,
            replace_callee,
            insert_before,
            insert_after,
            None,
        )?;
        let node = with_nth(eval, node, nth)?;
        let node = with_argument_position(eval, node, argument_position)?;
        let shared = shared_actions("java.call", false, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A statement within the enclosing scope, by its text or the start of
    /// it, whitespace aside. `replace` replaces it, `remove` removes its
    /// lines.
    #[allow(clippy::too_many_arguments)]
    fn statement<'v>(
        #[starlark(require = pos)] text: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = statement_scope(
            eval,
            Kind::JavaStatement,
            "java.statement",
            text,
            &children.items,
            insert_before,
            insert_after,
            replace,
            remove,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("java.statement", false, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }

    /// An `if` within the enclosing scope, by its condition, whitespace
    /// aside. `add_or` and `add_and` extend the condition; `prepend` adds
    /// statements to its branch.
    #[allow(clippy::too_many_arguments)]
    fn condition<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_or: Option<&str>,
        #[starlark(require = named)] add_and: Option<&str>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = condition_scope(
            eval,
            Kind::JavaCondition,
            expr,
            &children.items,
            add_or,
            add_and,
            prepend,
            insert_before,
            insert_after,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("java.condition", remove, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }

    /// The array or `List.of(...)`-style call a variable or field named
    /// `var` is initialised with. `append_element` adds elements at its end,
    /// `remove_element` removes elements and `replace_element` replaces them
    /// where they are, by their text.
    fn initialiser<'v>(
        #[starlark(require = pos)] var: &str,
        #[starlark(require = named)] append_element: Option<Value<'v>>,
        #[starlark(require = named)] remove_element: Option<Value<'v>>,
        #[starlark(require = named)] replace_element: Option<DictRef<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        initialiser_scope(
            eval,
            Kind::JavaInitialiser,
            "java.initialiser",
            var,
            append_element,
            remove_element,
            replace_element,
        )
    }

    /// A `switch` within the enclosing scope, by what it switches on.
    /// `add_case` adds cases, written as code in the switch's style, at its
    /// top; one block or a list of them.
    #[allow(clippy::too_many_arguments)]
    fn switch<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_case: Option<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named, default = false)] disable: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node =
            switch_scope(eval, Kind::JavaSwitch, "java.switch", expr, &children.items, add_case)?;
        let node = with_nth(eval, node, nth)?;
        let shared = shared_actions("java.switch", remove, None, disable, None, None)?;
        with_actions(eval, node, shared)
    }

    /// A case of the enclosing switch, by one of its labels, or
    /// `"default"`. `add_entries` adds labels sharing its body; `prepend`
    /// adds statements after its labels.
    #[allow(clippy::too_many_arguments)]
    fn case<'v>(
        #[starlark(require = pos)] label: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let node = case_scope(
            eval,
            Kind::JavaCase,
            "java.case",
            label,
            &children.items,
            add_entries,
            prepend,
            false,
        )?;
        let shared = shared_actions("java.case", remove, None, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// An annotation on the enclosing declaration, by its name, e.g.
    /// `"VisibleForTesting"`. `remove` removes it; `replace` replaces it,
    /// arguments and all.
    fn annotation<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] replace: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions = match (remove, replace) {
            (true, Some(_)) => bail!("java.annotation: give `remove` or `replace`, not both"),
            (true, None) => vec![Action::Remove],
            (false, Some(code)) => vec![Action::ReplaceStatement(code.to_owned())],
            (false, None) => Vec::new(),
        };
        let name = name.trim_start_matches('@');
        declare(eval, Kind::JavaAnnotation, name, actions, &children.items)
    }

    /// The enclosing type's `static { ... }` block. `prepend` and `append`
    /// add statements at its start and end.
    #[allow(clippy::too_many_arguments)]
    fn static_block<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        if let Some(code) = prepend {
            actions.push(Action::Prepend(code.to_owned()));
        }
        if let Some(code) = append {
            actions.push(Action::Append(vec![code.to_owned()]));
        }
        let node = declare(eval, Kind::JavaStaticBlock, "", actions, &children.items)?;
        let shared = shared_actions("java.static_block", remove, None, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// An enum, nested in the type it is declared in. `add_entries` appends
    /// constants, e.g. `"BRAVE"` or `"BRAVE(3)"`, after its last one.
    #[allow(clippy::too_many_arguments)]
    fn r#enum<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named)] visibility: Option<&str>,
        #[starlark(require = named)] add_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] drop_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = modifier_actions("java.enum", visibility, add_modifiers, drop_modifiers)?;
        actions.extend(annotation_actions("java.enum", add_annotation, remove_annotation)?);
        let added = entries("java.enum", add_entries)?;
        if !added.is_empty() {
            actions.push(Action::AddEntries { entries: added, last: None });
        }
        let node = declare(eval, Kind::JavaEnum, name, actions, &children.items)?;
        let shared = shared_actions("java.enum", remove, rename, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// An `@IntDef` annotation type. `add_entries` adds constants,
    /// `"BRAVE"` or `"BRAVE = 100"`, to it and to its `@IntDef` list; with a
    /// `NUM_ENTRIES`, they take its value onwards and it follows them.
    #[allow(clippy::too_many_arguments)]
    fn intdef<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named)] visibility: Option<&str>,
        #[starlark(require = named)] add_modifiers: Option<Value<'v>>,
        #[starlark(require = named)] drop_modifiers: Option<Value<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions =
            modifier_actions("java.intdef", visibility, add_modifiers, drop_modifiers)?;
        let added = entries("java.intdef", add_entries)?;
        if !added.is_empty() {
            actions.push(Action::AddEntries { entries: added, last: None });
        }
        let node = declare(eval, Kind::JavaIntDef, name, actions, &children.items)?;
        let shared = shared_actions("java.intdef", remove, rename, false, None, None)?;
        with_actions(eval, node, shared)
    }

    /// An anonymous class instantiating `type`, within the enclosing
    /// method, constructor or field; `args`, its constructor arguments as
    /// written, tells several apart. `prepend` and `append` add members.
    fn anonymous<'v>(
        #[starlark(require = pos)] r#type: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] args: Option<&str>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        if let Some(code) = prepend {
            actions.push(Action::Prepend(code.to_owned()));
        }
        if let Some(code) = append {
            actions.push(Action::Append(vec![code.to_owned()]));
        }
        let mut node = declare(eval, Kind::JavaAnonymous, r#type, actions, &children.items)?;
        if let Some(args) = args {
            node.decl.qualifier = Some(args.split_whitespace().collect::<Vec<_>>().join(" "));
            registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
        }
        Ok(node)
    }

    /// The sites constructing `type` within the enclosing scope, or the
    /// file: `new Type(...)` and `Type::new`. `replace` constructs another
    /// type there instead. `expect` is the number of sites, or "1+".
    fn construction<'v>(
        #[starlark(require = pos)] r#type: &str,
        #[starlark(require = named)] replace: &str,
        #[starlark(require = named)] expect: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        construction_scope(
            eval,
            Kind::JavaConstruction,
            "java.construction",
            r#type,
            Some(replace),
            None,
            expect,
        )
    }
}

/// What a statement scope takes, in any language: its statements around
/// it, and its replacement or removal.
#[allow(clippy::too_many_arguments)]
fn statement_scope<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    what: &str,
    text: &str,
    children: &[Value<'v>],
    insert_before: Option<&str>,
    insert_after: Option<&str>,
    replace: Option<&str>,
    remove: bool,
) -> Result<Node> {
    let mut actions = around(insert_before, insert_after);
    match (replace, remove) {
        (Some(_), true) => bail!("{what}: give `replace` or `remove`, not both"),
        (Some(code), false) => actions.push(Action::ReplaceStatement(code.to_owned())),
        (None, true) => actions.push(Action::Remove),
        (None, false) => {}
    }
    let text = text.split_whitespace().collect::<Vec<_>>().join(" ");
    declare(eval, kind, &text, actions, children)
}

/// What a condition scope takes, in any language.
#[allow(clippy::too_many_arguments)]
fn condition_scope<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    expr: &str,
    children: &[Value<'v>],
    add_or: Option<&str>,
    add_and: Option<&str>,
    prepend: Option<&str>,
    insert_before: Option<&str>,
    insert_after: Option<&str>,
) -> Result<Node> {
    let mut actions = Vec::new();
    if let Some(clause) = add_or {
        actions.push(Action::AddOr(clause.to_owned()));
    }
    if let Some(clause) = add_and {
        actions.push(Action::AddAnd(clause.to_owned()));
    }
    if let Some(code) = prepend {
        actions.push(Action::Prepend(code.to_owned()));
    }
    actions.extend(around(insert_before, insert_after));
    let expr = expr.split_whitespace().collect::<Vec<_>>().join(" ");
    declare(eval, kind, &expr, actions, children)
}

/// What a call scope takes, in any language; `where_arg` qualifies it.
#[allow(clippy::too_many_arguments)]
fn call_scope<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    callee: &str,
    children: &[Value<'v>],
    where_arg: Option<&str>,
    add_argument: Option<&str>,
    replace_callee: Option<&str>,
    insert_before: Option<&str>,
    insert_after: Option<&str>,
    wrap: Option<&str>,
) -> Result<Node> {
    let mut actions = Vec::new();
    if let Some(format) = wrap {
        if !format.contains("{}") {
            bail!("{}: `wrap` puts the call in place of its `{{}}`", kind.as_str());
        }
        actions.push(Action::Wrap(format.to_owned()));
    }
    if let Some(argument) = add_argument {
        actions.push(Action::AddArgument(argument.to_owned()));
    }
    if let Some(callee) = replace_callee {
        actions.push(Action::ReplaceCallee(callee.to_owned()));
    }
    actions.extend(around(insert_before, insert_after));
    let mut node = declare(eval, kind, callee, actions, children)?;
    if let Some(argument) = where_arg {
        node.decl.qualifier = Some(argument.split_whitespace().collect::<Vec<_>>().join(" "));
        registry(eval).nodes.borrow_mut()[node.id].qualifier = node.decl.qualifier.clone();
    }
    Ok(node)
}

/// What an initialiser scope takes, in any language.
fn initialiser_scope<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    what: &str,
    var: &str,
    append_element: Option<Value<'v>>,
    remove_element: Option<Value<'v>>,
    replace_element: Option<DictRef<'v>>,
) -> Result<Node> {
    let mut actions = Vec::new();
    let mut replaced = Vec::new();
    for (old, new) in replace_element.iter().flat_map(|d| d.iter()) {
        let (Some(old), Some(new)) = (old.unpack_str(), new.unpack_str()) else {
            bail!("{what}: `replace_element` maps elements to their replacements");
        };
        replaced.push((old.to_owned(), new.to_owned()));
    }
    if !replaced.is_empty() {
        actions.push(Action::ReplaceElements(replaced));
    }
    let removed = strings(what, "remove_element", remove_element)?;
    if !removed.is_empty() {
        actions.push(Action::RemoveElements(removed));
    }
    let appended = strings(what, "append_element", append_element)?;
    if !appended.is_empty() {
        actions.push(Action::AppendElements(appended));
    }
    if actions.is_empty() {
        bail!("{what}: no `append_element`, `remove_element` or `replace_element` given");
    }
    declare(eval, kind, var, actions, &[])
}

/// What a switch scope takes, in any language: `add_case`, the code of
/// cases added at its top.
fn switch_scope<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    what: &str,
    expr: &str,
    children: &[Value<'v>],
    add_case: Option<Value<'v>>,
) -> Result<Node> {
    let cases = strings(what, "add_case", add_case)?;
    let actions = if cases.is_empty() { Vec::new() } else { vec![Action::AddCases(cases)] };
    let expr = expr.split_whitespace().collect::<Vec<_>>().join(" ");
    declare(eval, kind, &expr, actions, children)
}

/// What a case scope takes, in any language.
#[allow(clippy::too_many_arguments)]
fn case_scope<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    what: &str,
    label: &str,
    children: &[Value<'v>],
    add_entries: Option<Value<'v>>,
    prepend: Option<&str>,
    remove: bool,
) -> Result<Node> {
    let mut actions = Vec::new();
    if remove {
        if add_entries.is_some() || prepend.is_some() {
            bail!("{what}: a case removed takes nothing else");
        }
        actions.push(Action::Remove);
    }
    let labels = strings(what, "add_entries", add_entries)?;
    if !labels.is_empty() {
        actions.push(Action::AddLabels(labels));
    }
    if let Some(code) = prepend {
        actions.push(Action::Prepend(code.to_owned()));
    }
    declare(eval, kind, label, actions, children)
}

/// What a construction scope takes, in any language.
fn construction_scope<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    what: &str,
    r#type: &str,
    replace: Option<&str>,
    factory: Option<&str>,
    expect: Option<Value<'v>>,
) -> Result<Node> {
    let expect = match expect {
        None => Expect::AtLeastOne,
        Some(value) if value.unpack_str() == Some("1+") => Expect::AtLeastOne,
        Some(value) => match value.unpack_i32() {
            Some(n) if n > 0 => Expect::Exactly(n as u32),
            _ => bail!("{what}: `expect` is a positive count or \"1+\", got `{value}`"),
        },
    };
    let action = match (replace, factory) {
        (Some(with), None) => {
            Action::ReplaceConstruction { with: with.to_owned(), expect, factory: false }
        }
        (None, Some(with)) => {
            Action::ReplaceConstruction { with: with.to_owned(), expect, factory: true }
        }
        _ => bail!("{what}: give `replace` or `factory`"),
    };
    declare(eval, kind, r#type, vec![action], &[])
}

/// How many times `expect` says a scope matches: a positive count, or
/// `"1+"`; once if not given.
fn expect_count(what: &str, expect: Option<Value>) -> Result<Expect> {
    match expect {
        None => Ok(Expect::Exactly(1)),
        Some(value) if value.unpack_str() == Some("1+") => Ok(Expect::AtLeastOne),
        Some(value) => match value.unpack_i32() {
            Some(n) if n > 0 => Ok(Expect::Exactly(n as u32)),
            _ => bail!("{what}: `expect` is a positive count or \"1+\", got `{value}`"),
        },
    }
}

/// An anchor's node: `code` beside the line holding `anchor`.
fn anchored<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    anchor: Value<'v>,
    code: &str,
    after: bool,
) -> Result<Node> {
    let pattern = match (anchor.unpack_str(), anchor.downcast_ref::<PatternValue>()) {
        (Some(text), _) => {
            checked(Pattern {
                source: regex::escape(text),
                dotall: false,
                multiline: false,
                fancy: false,
            })?
            .0
        }
        (None, Some(pattern)) => pattern.0.clone(),
        _ => bail!("an anchor is text or re.pattern(), got `{anchor}`"),
    };
    let name = pattern.source.clone();
    let action = Action::AnchorCode { pattern, code: code.to_owned(), after };
    declare(eval, Kind::Anchor, &name, vec![action], &[])
}

#[starlark_module]
fn plaster_globals(builder: &mut GlobalsBuilder) {
    /// `text` as a snippet of code, for any argument taking code: written in
    /// triple quotes on lines of their own, at the indentation of the
    /// plaster, it loses those lines and the indentation its lines share.
    /// Blank lines it opens or ends with set it apart.
    fn snippet(#[starlark(require = pos)] text: &str) -> anyhow::Result<String> {
        Ok(crate::code::snippet(text))
    }

    /// A guard for `wrap`: `#if condition` ... `#endif` around C++ code.
    fn preprocessor_if(#[starlark(require = pos)] condition: &str) -> anyhow::Result<GuardValue> {
        Ok(GuardValue(crate::decl::Guard::Preprocessor(condition.to_owned())))
    }

    /// A guard for `wrap`: `if (condition) { ... }` around GN code.
    fn gn_if(#[starlark(require = pos)] condition: &str) -> anyhow::Result<GuardValue> {
        Ok(GuardValue(crate::decl::Guard::Gn(condition.to_owned())))
    }

    /// Replaces each whole token `old` within the enclosing scope, or the
    /// file, with `new`, strings and comments aside; at least once.
    fn replace_token<'v>(
        #[starlark(require = pos)] old: &str,
        #[starlark(require = pos)] new: &str,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let name = |t: &str| {
            !t.is_empty()
                && !t.starts_with(|c: char| c.is_ascii_digit())
                && t.chars().all(|c| c.is_alphanumeric() || c == '_' || c == '$')
        };
        if !name(old) || !name(new) {
            bail!("replace_token: `{old}` and `{new}` are each one token");
        }
        declare(eval, Kind::Token, old, vec![Action::ReplaceToken(new.to_owned())], &[])
    }

    /// Code on lines before the line holding `anchor`, a literal or an
    /// `re.pattern`, unique within the enclosing scope, at its indentation.
    fn insert_before<'v>(
        #[starlark(require = pos)] anchor: Value<'v>,
        #[starlark(require = pos)] code: &str,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        anchored(eval, anchor, code, false)
    }

    /// Code on lines after the line holding `anchor`; as `insert_before`.
    fn insert_after<'v>(
        #[starlark(require = pos)] anchor: Value<'v>,
        #[starlark(require = pos)] code: &str,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        anchored(eval, anchor, code, true)
    }
}

fn globals() -> Globals {
    GlobalsBuilder::standard()
        .with(plaster_globals)
        .with_namespace("cxx", cxx_members)
        .with_namespace("re", re_members)
        .with_namespace("gn", gn_members)
        .with_namespace("py", py_members)
        .with_namespace("ts", ts_members)
        .with_namespace("json5", json5_members)
        .with_namespace("java", java_members)
        .with_namespace("text", text_members)
        .build()
}

/// Evaluates the plaster file `filename` and returns its top-level
/// declarations, in declaration order. Whether they form a valid graph is
/// `Graph::build`'s to check.
pub fn evaluate(filename: &str, source: String) -> Result<Vec<Decl>> {
    let lines = source.lines().map(str::to_owned).collect();
    let ast =
        AstModule::parse(filename, source, &plaster_dialect()).map_err(|e| e.into_anyhow())?;
    let globals = globals();
    let registry = Registry { lines, ..Registry::default() };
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
