// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Scopes several languages declare alike: statements, conditions, calls,
//! initialisers, switches, cases, constructions and anchors.

use anyhow::{bail, Result};
use starlark::eval::Evaluator;
use starlark::values::dict::DictRef;
use starlark::values::{Value, ValueLike};

use crate::code::collapse;
use crate::decl::{Action, Code, Elements, Expect, Kind, Pattern, Qualifier, Statement, TextKind};

use super::keywords::{around, codes, qualify, strings};
use super::values::{checked, PatternValue};
use super::{declare, Node};

/// What a statement scope takes, in any language: its statements around
/// it, and its replacement or removal.
pub(super) fn statement_scope<'v>(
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
        (Some(code), false) => actions.push(Action::Statement(Statement::Replace(Code::new(code)))),
        (None, true) => actions.push(Action::Statement(Statement::Remove)),
        (None, false) => {}
    }
    let text = text.split_whitespace().collect::<Vec<_>>().join(" ");
    declare(eval, kind, &text, actions, children)
}

/// What a condition scope takes, in any language.
pub(super) fn condition_scope<'v>(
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
        actions.push(Action::Prepend(Code::new(code)));
    }
    actions.extend(around(insert_before, insert_after));
    let expr = expr.split_whitespace().collect::<Vec<_>>().join(" ");
    declare(eval, kind, &expr, actions, children)
}

/// What a call scope takes, in any language; `where_arg` qualifies it.
pub(super) fn call_scope<'v>(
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
    let node = declare(eval, kind, callee, actions, children)?;
    let node = qualify(eval, node, where_arg.map(|a| Qualifier::Argument(collapse(a))));
    Ok(node)
}

/// What an initialiser scope takes, in any language.
pub(super) fn initialiser_scope<'v>(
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
        actions.push(Action::Elements(Elements::Replace(replaced)));
    }
    let removed = strings(what, "remove_element", remove_element)?;
    if !removed.is_empty() {
        actions.push(Action::Elements(Elements::Remove(removed)));
    }
    let appended = strings(what, "append_element", append_element)?;
    if !appended.is_empty() {
        actions.push(Action::Elements(Elements::Append(appended)));
    }
    if actions.is_empty() {
        bail!("{what}: no `append_element`, `remove_element` or `replace_element` given");
    }
    declare(eval, kind, var, actions, &[])
}

/// What a switch scope takes, in any language: `add_case`, the code of
/// cases added at its top.
pub(super) fn switch_scope<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    what: &str,
    expr: &str,
    children: &[Value<'v>],
    add_case: Option<Value<'v>>,
) -> Result<Node> {
    let cases = codes(what, "add_case", add_case)?;
    let actions = if cases.is_empty() { Vec::new() } else { vec![Action::AddCases(cases)] };
    let expr = expr.split_whitespace().collect::<Vec<_>>().join(" ");
    declare(eval, kind, &expr, actions, children)
}

/// What a case scope takes, in any language.
pub(super) fn case_scope<'v>(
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
        actions.push(Action::Statement(Statement::Remove));
    }
    let labels = strings(what, "add_entries", add_entries)?;
    if !labels.is_empty() {
        actions.push(Action::AddLabels(labels));
    }
    if let Some(code) = prepend {
        actions.push(Action::Prepend(Code::new(code)));
    }
    declare(eval, kind, label, actions, children)
}

/// What a construction scope takes, in any language.
pub(super) fn construction_scope<'v>(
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

/// An anchor's node: `code` beside the line holding `anchor`.
pub(super) fn anchored<'v>(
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
    let action = Action::AnchorCode { pattern, code: Code::new(code), after };
    declare(eval, Kind::Text(TextKind::Anchor), &name, vec![action], &[])
}
