// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The `json5` namespace: JSON5 lists and their entries.

use anyhow::bail;
use starlark::environment::GlobalsBuilder;
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::values::dict::DictRef;
use starlark::values::tuple::UnpackTuple;
use starlark::values::Value;

use crate::decl::{Action, Elements, Json5Kind, Kind};

use super::keywords::{positional, strings, Positional, SharedKeywords};
use super::values::{RuntimeState, RuntimeStateValue, Verb};
use super::{declare, Node};
use starlark::values::ValueTyped;

#[starlark_module]
pub(super) fn json5_members(builder: &mut GlobalsBuilder) {
    const ENABLED: RuntimeStateValue = RuntimeStateValue(RuntimeState::Enabled);
    const DISABLED: RuntimeStateValue = RuntimeStateValue(RuntimeState::Disabled);

    /// The entry of a list whose `name` is `name`.
    ///
    /// Matches an object in a list of the file whose `name` field is `name`,
    /// e.g. a Blink runtime enabled feature.
    ///
    /// - `name`: the value of the entry's `name` field.
    /// - `set`: maps fields to JSON5 values, as written, each replacing the
    ///   field's value, or added after the entry's last field.
    /// - `set_runtime_feature_state`: `json5.ENABLED` or `json5.DISABLED`,
    ///   forcing the state of the `base::Feature` the feature generates.
    /// - `remove()`: removes the entry, with its comma.
    ///
    /// Examples:
    ///
    /// **Set a field.**
    ///
    /// ```python
    /// # Ship the feature on by default.
    /// json5.entry("AIChat", set = {"status": '"stable"'})
    /// ```
    ///
    /// ```json5 upstream
    /// {
    ///   data: [
    ///     {
    ///       name: "AIChat",
    ///       status: "test",
    ///     },
    ///   ],
    /// }
    /// ```
    ///
    /// **Remove an entry.**
    ///
    /// ```python
    /// # Brave has no Chrome Labs.
    /// json5.entry("ChromeLabs", remove())
    /// ```
    ///
    /// ```json5 upstream
    /// {
    ///   data: [
    ///     {
    ///       name: "AIChat",
    ///       status: "stable",
    ///     },
    ///     {
    ///       name: "ChromeLabs",
    ///       status: "stable",
    ///     },
    ///   ],
    /// }
    /// ```
    ///
    /// **Force a feature's state.**
    ///
    /// ```python
    /// # Brave ships the feature, whatever the runtime flag says.
    /// json5.entry("AIChat", set_runtime_feature_state = json5.ENABLED)
    /// ```
    ///
    /// ```json5 upstream
    /// {
    ///   data: [
    ///     {
    ///       name: "AIChat",
    ///       status: "test",
    ///     },
    ///   ],
    /// }
    /// ```
    fn entry<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] set: Option<DictRef<'v>>,
        #[starlark(require = named)] set_runtime_feature_state: Option<
            ValueTyped<'v, RuntimeStateValue>,
        >,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("json5.entry", &children.items, &[Verb::Remove])?;
        let mut actions = Vec::new();
        for (field, value) in set.iter().flat_map(|d| d.iter()) {
            let (Some(field), Some(value)) = (field.unpack_str(), value.unpack_str()) else {
                bail!("json5.entry: `set` maps field names to values, as written");
            };
            actions.push(Action::SetField { name: field.to_owned(), value: value.to_owned() });
        }
        if let Some(state) = set_runtime_feature_state {
            let status = state.as_ref().0.status().to_owned();
            actions.push(Action::SetRuntimeFeatureState(status));
        }
        actions.extend(SharedKeywords { remove, ..Default::default() }.actions("json5.entry")?);
        if actions.is_empty() {
            bail!("json5.entry: none of `set`, `set_runtime_feature_state` and `remove` given");
        }
        declare(eval, Kind::Json5(Json5Kind::Entry), name, actions, &children)
    }

    /// The list the file's top-level object holds under `key`.
    ///
    /// Matches the list value of `key` in the file's top-level object.
    ///
    /// - `key`: the key holding the list.
    /// - `prepend`: an element, or a list of them, inserted at the list's
    ///   start, after the comments opening it.
    /// - `append`: an element, or a list of them, added at the list's end.
    ///
    /// Each element is written without its comma, which the list's style adds.
    ///
    /// Examples:
    ///
    /// **Append an element to a list.**
    ///
    /// ```python
    /// # Brave's features, after upstream's.
    /// json5.list("data", append = ['{ name: "BraveShields", status: "stable" }'])
    /// ```
    ///
    /// ```json5 upstream
    /// {
    ///   data: [
    ///     { name: "AIChat", status: "stable" },
    ///   ],
    /// }
    /// ```
    ///
    /// **Prepend an element to a list.**
    ///
    /// ```python
    /// # Brave's features come first.
    /// json5.list("data", prepend = '{ name: "BraveShields", status: "stable" }')
    /// ```
    ///
    /// ```json5 upstream
    /// {
    ///   data: [
    ///     { name: "AIChat", status: "stable" },
    ///   ],
    /// }
    /// ```
    fn list<'v>(
        #[starlark(require = pos)] key: &str,
        #[starlark(require = named)] prepend: Option<Value<'v>>,
        #[starlark(require = named)] append: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        let prepend = strings("json5.list", "prepend", prepend)?;
        if !prepend.is_empty() {
            actions.push(Action::Elements(Elements::Prepend(prepend)));
        }
        let append = strings("json5.list", "append", append)?;
        if !append.is_empty() {
            actions.push(Action::Elements(Elements::Append(append)));
        }
        if actions.is_empty() {
            bail!("json5.list: neither `prepend` nor `append` given");
        }
        declare(eval, Kind::Json5(Json5Kind::List), key, actions, &[])
    }
}
