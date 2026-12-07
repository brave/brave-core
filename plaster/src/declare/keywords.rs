// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The keyword arguments many scopes share, read into actions and qualifiers.

use anyhow::{anyhow, bail, Result};
use either::Either;
use starlark::eval::Evaluator;
use starlark::values::dict::DictRef;
use starlark::values::list_or_tuple::UnpackListOrTuple;
use starlark::values::UnpackValue;
use starlark::values::{StarlarkValue, Value, ValueLike, ValueTyped};

use crate::decl::{Action, Code, Expect, GnValue, Qualifier, Shared, Statement};

use super::values::{GuardValue, Verb, VerbValue};
use super::{actions_of, amend, Node};

/// The keyword arguments every scope shares, of those a scope takes: each
/// left at its default where the scope does not take it.
#[derive(Default)]
pub(super) struct SharedKeywords<'a, 'v> {
    /// `remove`: delete the scope.
    pub(super) remove: bool,
    /// `rename`: rename the declaration and its tokens.
    pub(super) rename: Option<&'a str>,
    /// `disable`: keep the scope's lines out of the build.
    pub(super) disable: bool,
    /// `wrap`: surround the scope with a guard.
    pub(super) wrap: Option<Value<'v>>,
    /// `before_return`: code before each `return` of the body.
    pub(super) before_return: Option<&'a str>,
}

impl SharedKeywords<'_, '_> {
    /// The actions the keywords ask for, for the scope `what`.
    pub(super) fn actions(self, what: &str) -> Result<Vec<Action>> {
        let mut actions = Vec::new();
        if self.remove {
            actions.push(Action::Shared(Shared::Delete));
        }
        if let Some(name) = self.rename {
            if !name.chars().all(|c| c.is_alphanumeric() || c == '_' || c == '$') || name.is_empty()
            {
                bail!("{what}: `rename` is a name, got `{name}`");
            }
            actions.push(Action::Shared(Shared::RenameTo(name.to_owned())));
        }
        if self.disable {
            actions.push(Action::Shared(Shared::Disable));
        }
        if let Some(wrap) = self.wrap {
            let guard = wrap.downcast_ref::<GuardValue>().ok_or_else(|| {
                anyhow!("{what}: `wrap` takes preprocessor_if() or gn_if(), got `{wrap}`")
            })?;
            actions.push(Action::Shared(Shared::Guard(guard.0.clone())));
        }
        if let Some(code) = self.before_return {
            actions.push(Action::Shared(Shared::BeforeReturn(Code::new(code))));
        }
        if self.remove && actions.len() > 1 {
            bail!("{what}: a scope removed takes nothing else");
        }
        Ok(actions)
    }
}

/// The call, adding its `add_argument` at `position` among its arguments,
/// from 0, rather than after the last.
pub(super) fn with_argument_position(
    eval: &Evaluator,
    node: Node,
    position: Option<i32>,
) -> Result<Node> {
    let Some(position) = position else {
        return Ok(node);
    };
    let what = node.kind.as_str();
    let position = usize::try_from(position)
        .map_err(|_| anyhow!("{what}: `argument_position` counts from 0"))?;
    let (index, argument) = actions_of(eval, &node)
        .into_iter()
        .enumerate()
        .find_map(|(index, action)| match action {
            Action::AddArgument(argument) => Some((index, argument)),
            _ => None,
        })
        .ok_or_else(|| anyhow!("{what}: `argument_position` places `add_argument`"))?;
    Ok(amend(eval, node, |decl| {
        decl.actions[index] = Action::Shared(Shared::InsertArgument { argument, position })
    }))
}

/// The node, with `extra` actions besides those it was declared with.
pub(super) fn with_actions(eval: &Evaluator, node: Node, extra: Vec<Action>) -> Result<Node> {
    Ok(amend(eval, node, |decl| decl.actions.extend(extra)))
}

/// The node, told apart from others of its name by `qualifier`, if any.
pub(super) fn qualify(eval: &Evaluator, node: Node, qualifier: Option<Qualifier>) -> Node {
    match qualifier {
        Some(qualifier) => amend(eval, node, |decl| decl.qualifier = Some(qualifier)),
        None => node,
    }
}

/// A Starlark value as the GN value it sets: a bool, an int, a string (as
/// a GN string), or a list of those.
pub(super) fn gn_value(value: Value) -> Result<GnValue> {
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
pub(super) fn strings<'v>(
    what: &str,
    field: &str,
    value: Option<Value<'v>>,
) -> Result<Vec<String>> {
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

/// Code, or a list of code, as `[]`.
pub(super) fn codes<'v>(what: &str, field: &str, value: Option<Value<'v>>) -> Result<Vec<Code>> {
    Ok(strings(what, field, value)?.into_iter().map(Code::new).collect())
}

/// The lists a GN action adds to: `{list: value}`, where a value may be a
/// list of values, added in order.
pub(super) fn list_values<'v>(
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

/// Enum or `@IntDef` entries: `NAME`, or `NAME = value`.
pub(super) fn entries<'v>(what: &str, add_entries: Option<Value<'v>>) -> Result<Vec<String>> {
    let entries = strings(what, "add_entries", add_entries)?;
    let name = regex::Regex::new(r"^[A-Za-z_]\w*").expect("valid");
    if let Some(bad) = entries.iter().find(|e| !name.is_match(e)) {
        bail!("{what}: `{bad}` is not an entry");
    }
    Ok(entries)
}

/// The statements a function or method's body arguments ask for: `prepend`
/// at its start, `append` at its end.
pub(super) fn body_actions(prepend: Option<&str>, append: Option<&str>) -> Vec<Action> {
    let mut actions = Vec::new();
    if let Some(code) = prepend {
        actions.push(Action::Prepend(Code::new(code)));
    }
    if let Some(code) = append {
        actions.push(Action::Append(vec![Code::new(code)]));
    }
    actions
}

/// Tells a C++ overload apart by its parameters' types, as
/// `cxx::parameter_types` reads them.
pub(super) fn with_signature(
    eval: &Evaluator,
    node: Node,
    signature: Option<&str>,
) -> Result<Node> {
    let types = signature.map(crate::lang::cxx::parameter_types);
    Ok(qualify(eval, node, types.map(Qualifier::Parameters)))
}

/// Picks out the `nth` of a scope's matches within its parent, from 1.
pub(super) fn with_nth(eval: &Evaluator, node: Node, nth: Option<i32>) -> Result<Node> {
    let Some(nth) = nth else {
        return Ok(node);
    };
    let nth = u32::try_from(nth)
        .ok()
        .filter(|&n| n >= 1)
        .ok_or_else(|| anyhow!("{}: `nth` counts matches from 1", node.kind.as_str()))?;
    Ok(amend(eval, node, |decl| decl.nth = Some(nth)))
}

/// The statements to insert around a Java scope's statement.
pub(super) fn around(before: Option<&str>, after: Option<&str>) -> Vec<Action> {
    let mut actions = Vec::new();
    if let Some(code) = before {
        actions.push(Action::Statement(Statement::InsertBefore(Code::new(code))));
    }
    if let Some(code) = after {
        actions.push(Action::Statement(Statement::InsertAfter(Code::new(code))));
    }
    actions
}

/// Qualifies a Java method or constructor scope by its parameter types.
pub(super) fn qualify_by_params(
    eval: &Evaluator,
    node: Node,
    params: Option<Value>,
) -> Result<Node> {
    let Some(params) = params else {
        return Ok(node);
    };
    let types = UnpackListOrTuple::<&str>::unpack_value(params)
        .ok()
        .flatten()
        .ok_or_else(|| anyhow!("`params` lists the parameter types"))?;
    Ok(qualify(eval, node, Some(Qualifier::Parameters(types.items.join(", ")))))
}

/// How many times `expect` says a scope matches: a positive count, or
/// `"1+"`; once if not given.
pub(super) fn expect_count(what: &str, expect: Option<Value>) -> Result<Expect> {
    match expect {
        None => Ok(Expect::Exactly(1)),
        Some(value) if value.unpack_str() == Some("1+") => Ok(Expect::AtLeastOne),
        Some(value) => match value.unpack_i32() {
            Some(n) if n > 0 => Ok(Expect::Exactly(n as u32)),
            _ => bail!("{what}: `expect` is a positive count or \"1+\", got `{value}`"),
        },
    }
}

/// One constant of type `V`, or a list of them, as a keyword that takes
/// several, such as `add`, is given.
pub(super) type OneOrMany<'v, V> = Either<ValueTyped<'v, V>, UnpackListOrTuple<ValueTyped<'v, V>>>;

/// The constants `value` names, none if it is not given.
pub(super) fn listed<'v, V: StarlarkValue<'v>>(value: Option<OneOrMany<'v, V>>) -> Vec<&'v V> {
    match value {
        None => Vec::new(),
        Some(Either::Left(one)) => vec![one.as_ref()],
        Some(Either::Right(many)) => many.items.into_iter().map(|v| v.as_ref()).collect(),
    }
}

/// What a scope's positional arguments hold: the scopes nested in it, and
/// the verbs acting on it.
pub(super) struct Positional<'v> {
    /// The nested scopes, in order.
    pub(super) scopes: Vec<Value<'v>>,
    /// Whether `remove()` is among them.
    pub(super) remove: bool,
    /// Whether `disable()` is among them.
    pub(super) disable: bool,
}

/// Splits `args`, `what`'s positional arguments, into the scopes nested in
/// it and its verbs, each one of the `verbs` it takes.
pub(super) fn positional<'v>(
    what: &str,
    args: &[Value<'v>],
    verbs: &[Verb],
) -> Result<Positional<'v>> {
    let mut found = Positional { scopes: Vec::new(), remove: false, disable: false };
    for &arg in args {
        let Some(verb) = arg.downcast_ref::<VerbValue>() else {
            found.scopes.push(arg);
            continue;
        };
        if !verbs.contains(&verb.0) {
            bail!("{what}: takes no `{verb}`");
        }
        let given = match verb.0 {
            Verb::Remove => &mut found.remove,
            Verb::Disable => &mut found.disable,
        };
        if std::mem::replace(given, true) {
            bail!("{what}: `{verb}` is given twice");
        }
    }
    Ok(found)
}
