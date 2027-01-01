// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The `cxx` namespace: C++ scopes and their actions.

use anyhow::{anyhow, bail, Result};
use starlark::environment::GlobalsBuilder;
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::values::dict::DictRef;
use starlark::values::list_or_tuple::UnpackListOrTuple;
use starlark::values::tuple::UnpackTuple;
use starlark::values::UnpackValue;
use starlark::values::Value;

use crate::decl::{Action, Code, CxxKind, Elements, Expect, Kind, Qualifier};

use super::keywords::{
    around, codes, positional, qualify, strings, with_actions, with_argument_position, with_nth,
    with_signature, Positional, SharedKeywords,
};
use super::keywords::{listed, OneOrMany};
use super::scopes::{
    call_scope, case_scope, condition_scope, construction_scope, initialiser_scope,
    statement_scope, switch_scope,
};
use super::values::{
    Access, AccessValue, AnonymousValue, CxxModifier, CxxModifierValue, Destination,
    DestinationValue, FeatureDefault, FeatureDefaultValue, Verb,
};
use super::{declare, Node};
use either::Either;
use starlark::values::ValueTyped;

/// A class-like scope: `cxx.type`, `cxx.struct` or `cxx.union`.
/// What a type's head and members are changed by.
pub(super) struct TypeEdits<'a, 'v> {
    rename: Option<&'a str>,
    friend: Option<Value<'v>>,
    friend_test: Option<Value<'v>>,
    drop_final: bool,
    change_base: Option<DictRef<'v>>,
}

/// Whether `what`'s `move` moves it, to `allowed`, the one place it can go.
fn destination<'v>(
    what: &str,
    to: Option<ValueTyped<'v, DestinationValue>>,
    allowed: Destination,
) -> Result<bool> {
    match to.map(|to| to.as_ref().0) {
        None => Ok(false),
        Some(to) if to == allowed => Ok(true),
        Some(to) => bail!(
            "{what}: `move` takes {}, not {}",
            DestinationValue(allowed),
            DestinationValue(to)
        ),
    }
}

/// Whether a type's `drop` drops `final`, the only modifier it takes.
fn drop_final<'v>(what: &str, drop: Option<OneOrMany<'v, CxxModifierValue>>) -> Result<bool> {
    Ok(!cxx_modifiers(what, "drop", drop, &[CxxModifier::Final])?.is_empty())
}

/// The C++ modifiers `value` names, for `what`'s keyword `field`, each one
/// of those `allowed`.
fn cxx_modifiers<'v>(
    what: &str,
    field: &str,
    value: Option<OneOrMany<'v, CxxModifierValue>>,
    allowed: &[CxxModifier],
) -> Result<Vec<CxxModifier>> {
    let given: Vec<CxxModifier> = listed(value).into_iter().map(|v| v.0).collect();
    if let Some(&other) = given.iter().find(|m| !allowed.contains(m)) {
        let allowed: Vec<String> =
            allowed.iter().map(|&m| CxxModifierValue(m).to_string()).collect();
        let other = CxxModifierValue(other);
        bail!("{what}: `{field}` takes {}, not {other}", allowed.join(" or "));
    }
    Ok(given)
}

pub(super) fn declare_type<'v>(
    eval: &mut Evaluator<'v, '_, '_>,
    kind: Kind,
    name: &str,
    children: &[Value<'v>],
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
    declare(eval, kind, name, actions, children)
}

#[starlark_module]
pub(super) fn cxx_members(builder: &mut GlobalsBuilder) {
    const ANONYMOUS: AnonymousValue = AnonymousValue;
    const AFTER_NAMESPACE: DestinationValue = DestinationValue(Destination::AfterNamespace);
    const END_OF_FILE: DestinationValue = DestinationValue(Destination::EndOfFile);
    const VIRTUAL: CxxModifierValue = CxxModifierValue(CxxModifier::Virtual);
    const FINAL: CxxModifierValue = CxxModifierValue(CxxModifier::Final);
    const CONST: CxxModifierValue = CxxModifierValue(CxxModifier::Const);
    const PUBLIC: AccessValue = AccessValue(Access::Public);
    const PROTECTED: AccessValue = AccessValue(Access::Protected);
    const PRIVATE: AccessValue = AccessValue(Access::Private);
    const ENABLED_BY_DEFAULT: FeatureDefaultValue = FeatureDefaultValue(FeatureDefault::Enabled);
    const DISABLED_BY_DEFAULT: FeatureDefaultValue = FeatureDefaultValue(FeatureDefault::Disabled);

    /// The `else` branch of the `if` with a condition.
    ///
    /// Matches the `else` of the `if` whose condition is `expr`, whitespace
    /// aside, within the enclosing scope. Code scopes nest in it, matching
    /// within the branch only.
    ///
    /// - `expr`: the `if`'s condition as written, without its parentheses.
    /// - `prepend`: statements inserted at the start of the branch.
    /// - `nth`: which of several matching branches, counting from 1.
    ///
    /// Examples:
    ///
    /// **Prepend a statement to an `else` branch.**
    ///
    /// ```python
    /// cxx.function(
    ///     "ProfileManager::GetLastUsedProfileDir",
    ///     # Fall back on Brave's default profile directory.
    ///     cxx.else_of("!local_state", prepend = "brave::RecordProfileFallback();"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// base::FilePath ProfileManager::GetLastUsedProfileDir(PrefService* local_state) {
    ///   if (!local_state) {
    ///     return base::FilePath();
    ///   } else {
    ///     return local_state->GetFilePath(prefs::kProfileLastUsed);
    ///   }
    /// }
    /// ```
    fn else_of<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let actions =
            prepend.map(|code| vec![Action::Prepend(Code::new(code))]).unwrap_or_default();
        let expr = expr.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::Cxx(CxxKind::Else), &expr, actions, &children.items)?;
        with_nth(eval, node, nth)
    }

    /// A `for` or `while` loop, by its header.
    ///
    /// Matches a `for`, range `for` or `while` loop within the enclosing scope
    /// by what its parentheses hold, whitespace aside: `"int i = 0; i < n;
    /// ++i"`, `"const auto& tab : tabs"` or `"!done"`. Code scopes nest in it,
    /// matching within its body.
    ///
    /// - `header`: what the loop's parentheses hold.
    /// - `prepend`: statements inserted at the start of its body.
    /// - `insert_before`: statements inserted on lines before the loop.
    /// - `insert_after`: statements inserted on lines after the loop.
    /// - `nth`: which of several matching loops, counting from 1.
    /// - `remove()`: removes the loop's lines, with the comments directly above
    ///   them.
    /// - `disable()`: keeps the loop but leaves it out of the build, within
    ///   `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Prepend a statement to a loop's body.**
    ///
    /// ```python
    /// cxx.function(
    ///     "TabStripModel::CloseAllTabs",
    ///     # Skip the tabs Brave keeps open on close.
    ///     cxx.loop("int i = count() - 1; i >= 0; --i", prepend = "if (brave::IsPinnedAcrossWindows(i)) continue;"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void TabStripModel::CloseAllTabs() {
    ///   for (int i = count() - 1; i >= 0; --i) {
    ///     CloseWebContentsAt(i, TabCloseTypes::CLOSE_NONE);
    ///   }
    /// }
    /// ```
    ///
    /// **Guard a loop with `wrap`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "TabStripModel::CloseAllTabs",
    ///     # Android closes its tabs elsewhere.
    ///     cxx.loop("int i = count() - 1; i >= 0; --i", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)")),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void TabStripModel::CloseAllTabs() {
    ///   for (int i = count() - 1; i >= 0; --i) {
    ///     CloseWebContentsAt(i, TabCloseTypes::CLOSE_NONE);
    ///   }
    /// }
    /// ```
    fn r#loop<'v>(
        #[starlark(require = pos)] header: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("cxx.loop", &children.items, &[Verb::Remove, Verb::Disable])?;
        let mut actions =
            prepend.map(|code| vec![Action::Prepend(Code::new(code))]).unwrap_or_default();
        actions.extend(around(insert_before, insert_after));
        let header = header.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::Cxx(CxxKind::Loop), &header, actions, &children)?;
        let node = with_nth(eval, node, nth)?;
        let shared =
            SharedKeywords { remove, disable, wrap, ..Default::default() }.actions("cxx.loop")?;
        with_actions(eval, node, shared)
    }

    /// A branch of a preprocessor conditional, by its condition.
    ///
    /// Matches an `#if` or `#elif` branch by its condition, whitespace and
    /// continued lines aside, read from the text. The branch runs from its
    /// directive to the next directive of its conditional. Scopes read from
    /// the text and features nest in it.
    ///
    /// - `condition`: the branch's condition as written after `#if` or `#elif`.
    /// - `set_condition`: replaces the condition, and the `#else` and `#endif`
    ///   comments naming it.
    /// - `add_or`: extends the condition with `|| clause`.
    /// - `add_and`: extends the condition with `&& clause`, parenthesising
    ///   either side where needed.
    /// - `expect`: how many branches `set_condition` sets: a count, or `"1+"`.
    /// - `nth`: which of several matching branches, counting from 1.
    ///
    /// Examples:
    ///
    /// **Replace a condition with `set_condition`.**
    ///
    /// ```python
    /// # Build the updater on Brave's official builds, not only branded ones.
    /// cxx.pp_if("BUILDFLAG(GOOGLE_CHROME_BRANDING)", set_condition = "defined(OFFICIAL_BUILD)")
    /// ```
    ///
    /// ```cpp upstream
    /// #if BUILDFLAG(GOOGLE_CHROME_BRANDING)
    /// #include "chrome/updater/updater.h"
    /// #endif  // BUILDFLAG(GOOGLE_CHROME_BRANDING)
    /// ```
    ///
    /// **Extend a condition with `add_or`.**
    ///
    /// ```python
    /// # Brave's Linux builds take the desktop path too.
    /// cxx.pp_if("BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)", add_or = "BUILDFLAG(IS_LINUX)")
    /// ```
    ///
    /// ```cpp upstream
    /// #if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
    /// #include "chrome/browser/ui/desktop_shortcuts.h"
    /// #endif  // BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
    /// ```
    ///
    /// **Narrow a condition with `add_and`.**
    ///
    /// ```python
    /// # Brave's desktop code is not built for Android.
    /// cxx.pp_if("BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_WIN)", add_and = "!BUILDFLAG(IS_ANDROID)")
    /// ```
    ///
    /// ```cpp upstream
    /// #if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_WIN)
    /// #include "chrome/browser/ui/desktop_shortcuts.h"
    /// #endif  // BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_WIN)
    /// ```
    ///
    /// **Set the condition of every branch matching with `expect`.**
    ///
    /// ```python
    /// # Both includes follow Brave's branding.
    /// cxx.pp_if("BUILDFLAG(GOOGLE_CHROME_BRANDING)", set_condition = "BUILDFLAG(BRAVE_BRANDING)", expect = 2)
    /// ```
    ///
    /// ```cpp upstream
    /// #if BUILDFLAG(GOOGLE_CHROME_BRANDING)
    /// #include "chrome/updater/updater.h"
    /// #endif  // BUILDFLAG(GOOGLE_CHROME_BRANDING)
    ///
    /// #if BUILDFLAG(GOOGLE_CHROME_BRANDING)
    /// #include "chrome/updater/branding.h"
    /// #endif  // BUILDFLAG(GOOGLE_CHROME_BRANDING)
    /// ```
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
        let node = declare(eval, Kind::Cxx(CxxKind::PpIf), &condition, actions, &children.items)?;
        with_nth(eval, node, nth)
    }

    /// An X-macro list, by the name its `#define` defines.
    ///
    /// Matches the `#define` of `name` whose continued lines are the entries
    /// of a list, read from the text. Entries are added a line each, continued
    /// as the list's other lines are.
    ///
    /// - `name`: the macro the list is defined as.
    /// - `prepend`: entries, one or a list, added at the start of the list.
    /// - `append`: entries, one or a list, added at the end of the list.
    ///
    /// Examples:
    ///
    /// **Append an entry to an X-macro list.**
    ///
    /// ```python
    /// # Register Brave's actions with the others.
    /// cxx.macro_list("CHROME_COMMON_ACTION_IDS", append = ["E(kActionBraveSidebar, IDC_TOGGLE_SIDEBAR)"])
    /// ```
    ///
    /// ```cpp upstream
    /// #define CHROME_COMMON_ACTION_IDS \
    ///   E(kActionNewTab, IDC_NEW_TAB) \
    ///   E(kActionCloseTab, IDC_CLOSE_TAB)
    /// ```
    ///
    /// **Add entries at the start of a list with `prepend`.**
    ///
    /// ```python
    /// # Brave's action comes first.
    /// cxx.macro_list("CHROME_COMMON_ACTION_IDS", prepend = "E(kActionBraveSidebar, IDC_TOGGLE_SIDEBAR)")
    /// ```
    ///
    /// ```cpp upstream
    /// #define CHROME_COMMON_ACTION_IDS \
    ///   E(kActionNewTab, IDC_NEW_TAB) \
    ///   E(kActionCloseTab, IDC_CLOSE_TAB)
    /// ```
    fn macro_list<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] prepend: Option<Value<'v>>,
        #[starlark(require = named)] append: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = Vec::new();
        let prepended = strings("cxx.macro_list", "prepend", prepend)?;
        if !prepended.is_empty() {
            actions.push(Action::Elements(Elements::Prepend(prepended)));
        }
        let appended = strings("cxx.macro_list", "append", append)?;
        if !appended.is_empty() {
            actions.push(Action::Elements(Elements::Append(appended)));
        }
        if actions.is_empty() {
            bail!("cxx.macro_list: neither `prepend` nor `append` given");
        }
        declare(eval, Kind::Cxx(CxxKind::MacroList), name, actions, &[])
    }

    /// A Views `BEGIN_METADATA ... END_METADATA` block, by its class.
    ///
    /// Matches the metadata block of `class`, read from the text. Regexes
    /// nest in it.
    ///
    /// - `class`: the class the block declares metadata for.
    /// - `append`: lines, one or a list, added ahead of `END_METADATA`, e.g.
    ///   `ADD_PROPERTY_METADATA(...)`.
    /// - `move`: `cxx.END_OF_FILE` moves the block to the end of the file,
    ///   where a declaration after it no longer trips the parser.
    ///
    /// Examples:
    ///
    /// **Append a property to a metadata block.**
    ///
    /// ```python
    /// # Declare the property Brave's subclass reads.
    /// cxx.metadata("TabStrip", append = "ADD_PROPERTY_METADATA(bool, BraveVerticalLayout)")
    /// ```
    ///
    /// ```cpp upstream
    /// BEGIN_METADATA(TabStrip)
    /// ADD_PROPERTY_METADATA(int, TabCount)
    /// END_METADATA
    /// ```
    ///
    /// **Move a metadata block to the end of the file.**
    ///
    /// ```python
    /// # The function after the block trips ast-grep, so the block goes last.
    /// cxx.metadata("HorizontalTabStripRegionViewNew", move = cxx.END_OF_FILE)
    /// ```
    ///
    /// ```cpp upstream
    /// BEGIN_METADATA(HorizontalTabStripRegionViewNew)
    /// END_METADATA
    ///
    /// std::unique_ptr<views::View> CreateHorizontalTabStripRegionView(
    ///     BrowserView* browser_view) {
    ///   return std::make_unique<HorizontalTabStripRegionView>(browser_view);
    /// }
    /// ```
    fn metadata<'v>(
        #[starlark(require = pos)] class: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] append: Option<Value<'v>>,
        #[starlark(require = named)] r#move: Option<ValueTyped<'v, DestinationValue>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let move_to_end = destination("cxx.metadata", r#move, Destination::EndOfFile)?;
        let lines = strings("cxx.metadata", "append", append)?;
        let mut actions = if lines.is_empty() {
            Vec::new()
        } else {
            vec![Action::Elements(Elements::Append(lines))]
        };
        if move_to_end {
            actions.push(Action::MoveToEnd);
        }
        declare(eval, Kind::Cxx(CxxKind::Metadata), class, actions, &children.items)
    }

    /// A `static_assert`, by what its condition contains.
    ///
    /// Matches a `static_assert` within the enclosing scope whose condition
    /// contains `containing`, whitespace aside.
    ///
    /// - `containing`: text its condition contains.
    /// - `adjust`: added to the integer it compares, written `N + adjust` so
    ///   upstream's number stays visible.
    /// - `remove()`: removes the assertion's lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Adjust the number a `static_assert` compares.**
    ///
    /// ```python
    /// # Brave adds one data type of its own.
    /// cxx.static_assert("== syncer::GetNumDataTypes()", adjust = 1)
    /// ```
    ///
    /// ```cpp upstream
    /// static_assert(42 == syncer::GetNumDataTypes(),
    ///               "Update the data types below.");
    /// ```
    ///
    /// **Guard an assertion with `wrap`.**
    ///
    /// ```python
    /// # The count only holds where Brave adds no types.
    /// cxx.static_assert("== syncer::GetNumDataTypes()", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)"))
    /// ```
    ///
    /// ```cpp upstream
    /// static_assert(42 == syncer::GetNumDataTypes(),
    ///               "Update the data types below.");
    /// ```
    fn static_assert<'v>(
        #[starlark(require = pos)] containing: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] adjust: Option<i32>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.static_assert", &children.items, &[Verb::Remove])?;
        let actions = match adjust {
            Some(0) => bail!("cxx.static_assert: `adjust` by 0 changes nothing"),
            Some(by) => vec![Action::Adjust(by.into())],
            None => Vec::new(),
        };
        let containing = containing.split_whitespace().collect::<Vec<_>>().join(" ");
        let node =
            declare(eval, Kind::Cxx(CxxKind::StaticAssert), &containing, actions, &children)?;
        let shared =
            SharedKeywords { remove, wrap, ..Default::default() }.actions("cxx.static_assert")?;
        with_actions(eval, node, shared)
    }

    /// A namespace, by name.
    ///
    /// Matches a namespace by its name, `"a::b"` for a nested one, or the
    /// anonymous namespace. Types, functions, features, preprocessor branches
    /// and code nest in it, matching within its body.
    ///
    /// - `name`: the namespace's name, or `cxx.ANONYMOUS` for the anonymous
    ///   one.
    /// - `remove()`: removes the namespace's lines, its closing comment
    ///   included.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Move a function out of the anonymous namespace.**
    ///
    /// ```python
    /// cxx.namespace(
    ///     cxx.ANONYMOUS,
    ///     # Move it out, where Brave's rules can call it.
    ///     cxx.function("CanonicalizeHostForMatching", move = cxx.AFTER_NAMESPACE),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// namespace {
    ///
    /// // Returns |path| with the trailing wildcard stripped if one existed.
    /// std::string_view StripTrailingWildcard(std::string_view path) {
    ///   return base::TrimString(path, "*", base::TRIM_TRAILING);
    /// }
    ///
    /// // Removes trailing dot(s) from |host_piece| if any.
    /// std::string_view CanonicalizeHostForMatching(std::string_view host_piece) {
    ///   return base::TrimString(host_piece, ".", base::TRIM_TRAILING);
    /// }
    ///
    /// }  // namespace
    /// ```
    ///
    /// **Guard a namespace with `wrap`.**
    ///
    /// ```python
    /// # The namespace only exists on desktop.
    /// cxx.namespace("tab_search", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)"))
    /// ```
    ///
    /// ```cpp upstream
    /// namespace tab_search {
    ///
    /// void Show();
    ///
    /// }  // namespace tab_search
    /// ```
    fn namespace<'v>(
        #[starlark(require = pos)] name: Either<ValueTyped<'v, AnonymousValue>, &str>,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.namespace", &children.items, &[Verb::Remove])?;
        let name = match name {
            Either::Left(_) => "",
            Either::Right("") => bail!("cxx.namespace: the anonymous namespace is `cxx.ANONYMOUS`"),
            Either::Right(name) => name,
        };
        let node = declare(eval, Kind::Cxx(CxxKind::Namespace), name, Vec::new(), &children)?;
        let shared =
            SharedKeywords { remove, wrap, ..Default::default() }.actions("cxx.namespace")?;
        with_actions(eval, node, shared)
    }

    /// A statement, by its text or the start of it.
    ///
    /// Matches a statement within the enclosing scope whose text starts with
    /// `text`, whitespace aside; it must match once, or `nth` picks one. Code
    /// scopes nest in it.
    ///
    /// - `text`: the statement's text, or the start of it.
    /// - `insert_before`: statements inserted on lines before it, at its
    ///   indentation.
    /// - `insert_after`: statements inserted on lines after it.
    /// - `replace`: code replacing the statement.
    /// - `remove()`: removes the statement's lines.
    /// - `nth`: which of several matching statements, counting from 1.
    /// - `disable()`: keeps the statement but leaves it out of the build,
    ///   within `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Insert a statement before another with `insert_before`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "CreateRoutes",
    ///     # Wire Brave's routes into the router.
    ///     cxx.statement("return r;", insert_before = "AddBraveRoutes(r);"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// SettingsRoutes CreateRoutes() {
    ///   SettingsRoutes r;
    ///   AddPrivacyRoutes(r);
    ///   return r;
    /// }
    /// ```
    ///
    /// **Guard a statement with `wrap`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "ShowProfile",
    ///     # Only builds with extensions initialise them.
    ///     cxx.statement("InitializeExtensions(profile);", wrap = preprocessor_if("BUILDFLAG(ENABLE_EXTENSIONS)")),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void ShowProfile(Profile* profile) {
    ///   InitializeExtensions(profile);
    ///   OpenWindow(profile);
    /// }
    /// ```
    ///
    /// **Replace a statement with `replace`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "ShowProfile",
    ///     # Brave opens its own window.
    ///     cxx.statement("OpenWindow(profile);", replace = "brave::OpenWindow(profile);"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void ShowProfile(Profile* profile) {
    ///   OpenWindow(profile);
    /// }
    /// ```
    fn statement<'v>(
        #[starlark(require = pos)] text: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("cxx.statement", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = statement_scope(
            eval,
            Kind::Cxx(CxxKind::Statement),
            "cxx.statement",
            text,
            &children,
            insert_before,
            insert_after,
            replace,
            remove,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared =
            SharedKeywords { disable, wrap, ..Default::default() }.actions("cxx.statement")?;
        with_actions(eval, node, shared)
    }

    /// An `if`, by its condition.
    ///
    /// Matches an `if` within the enclosing scope by its condition, whitespace
    /// aside. Code scopes nest in it, matching within the `if`.
    ///
    /// - `expr`: the condition as written, without its parentheses.
    /// - `add_or`: extends the condition with `|| clause`.
    /// - `add_and`: extends the condition with `&& clause`, parenthesising
    ///   either side where needed.
    /// - `prepend`: statements inserted at the start of its branch.
    /// - `insert_before`: statements inserted on lines before the `if`.
    /// - `insert_after`: statements inserted on lines after the `if`.
    /// - `nth`: which of several matching conditions, counting from 1.
    /// - `remove()`: removes the `if`'s lines.
    /// - `disable()`: keeps the `if` but leaves it out of the build, within
    ///   `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Extend an `if` condition with `add_or`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "ShouldShowWhatsNew",
    ///     # Brave shows its own What's New.
    ///     cxx.condition("!profile", add_or = "brave::IsWhatsNewDisabled()"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// bool ShouldShowWhatsNew(Profile* profile) {
    ///   if (!profile) {
    ///     return false;
    ///   }
    ///   return whats_new::IsEnabled();
    /// }
    /// ```
    ///
    /// **Narrow a condition with `add_and`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "ShouldShowWhatsNew",
    ///     # Brave's What's New is on by default.
    ///     cxx.condition("whats_new::IsEnabled()", add_and = "!brave::IsWhatsNewDisabled()"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// bool ShouldShowWhatsNew(Profile* profile) {
    ///   if (whats_new::IsEnabled()) {
    ///     return profile->IsRegularProfile();
    ///   }
    ///   return false;
    /// }
    /// ```
    ///
    /// **Insert statements at the start of the branch with `prepend`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "ShouldShowWhatsNew",
    ///     # Count the profiles that skip it.
    ///     cxx.condition("!profile", prepend = "brave::RecordNoProfile();"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// bool ShouldShowWhatsNew(Profile* profile) {
    ///   if (!profile) {
    ///     return false;
    ///   }
    ///   return whats_new::IsEnabled();
    /// }
    /// ```
    ///
    /// **Guard an `if` with `wrap`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "ShowProfile",
    ///     # Only builds with extensions check them.
    ///     cxx.condition("profile->HasExtensions()", wrap = preprocessor_if("BUILDFLAG(ENABLE_EXTENSIONS)")),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void ShowProfile(Profile* profile) {
    ///   if (profile->HasExtensions()) {
    ///     InitializeExtensions(profile);
    ///   }
    ///   OpenWindow(profile);
    /// }
    /// ```
    fn condition<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_or: Option<&str>,
        #[starlark(require = named)] add_and: Option<&str>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("cxx.condition", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = condition_scope(
            eval,
            Kind::Cxx(CxxKind::Condition),
            expr,
            &children,
            add_or,
            add_and,
            prepend,
            insert_before,
            insert_after,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = SharedKeywords { remove, disable, wrap, ..Default::default() }
            .actions("cxx.condition")?;
        with_actions(eval, node, shared)
    }

    /// A call, by its callee as written.
    ///
    /// Matches a call within the enclosing scope by its callee: `"Foo"`,
    /// `"obj->Method"` or `"base::Bind"`; `where_arg` and `nth` tell calls
    /// apart. Statement edits apply to the statement holding the call.
    ///
    /// - `callee`: the callee as written.
    /// - `where_arg`: an argument the call has, as written, telling calls
    ///   apart.
    /// - `add_argument`: an argument added after the last, or at
    ///   `argument_position`.
    /// - `argument_position`: where `add_argument` goes among the arguments,
    ///   from 0.
    /// - `replace_callee`: calls this instead, with the same arguments.
    /// - `insert_before`: statements inserted on lines before the call's
    ///   statement.
    /// - `insert_after`: statements inserted on lines after the call's
    ///   statement.
    /// - `wrap`: a format, `"f({})"`, the call is put in place of the `{}` of.
    /// - `nth`: which of several matching calls, counting from 1.
    /// - `disable()`: keeps the call's statement but leaves it out of the
    ///   build, within `#if 0`.
    ///
    /// Examples:
    ///
    /// **Add an argument with `add_argument`, and wrap a call with `wrap`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "RegisterSchemes",
    ///     # Brave's bubble takes its delegate first.
    ///     cxx.call("ShowWhatsNewBubble", add_argument = "brave::WhatsNewDelegate()", argument_position = 0),
    ///     # Brave draws its own icon size.
    ///     cxx.call("GetCustomGraphicSize", wrap = "brave::AdjustSize({})"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void RegisterSchemes() {
    ///   ShowWhatsNewBubble(browser, url);
    ///   gfx::Size size = GetCustomGraphicSize();
    /// }
    /// ```
    ///
    /// **Tell calls apart by an argument, and call another function with
    /// `replace_callee`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "ShowSettings",
    ///     # Brave opens its own page in place of the privacy one.
    ///     cxx.call("OpenPage", where_arg = "chrome::kPrivacyPageURL", replace_callee = "brave::OpenPage"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void ShowSettings(Browser* browser) {
    ///   OpenPage(browser, chrome::kPrivacyPageURL);
    ///   OpenPage(browser, chrome::kAboutPageURL);
    /// }
    /// ```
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
        #[starlark(require = named)] argument_position: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, disable, .. } =
            positional("cxx.call", &children.items, &[Verb::Disable])?;
        let node = call_scope(
            eval,
            Kind::Cxx(CxxKind::Call),
            callee,
            &children,
            where_arg,
            add_argument,
            replace_callee,
            insert_before,
            insert_after,
            wrap,
        )?;
        let node = with_nth(eval, node, nth)?;
        let node = with_argument_position(eval, node, argument_position)?;
        let shared = SharedKeywords { disable, ..Default::default() }.actions("cxx.call")?;
        with_actions(eval, node, shared)
    }

    /// The sites constructing a type.
    ///
    /// Matches each `std::make_unique<Type>(...)` and its kin, and each
    /// `new Type(...)`, within the enclosing scope or the file.
    ///
    /// - `type`: the type constructed, as written.
    /// - `replace`: the type constructed there instead.
    /// - `factory`: a function called in place of `std::make_unique<Type>`,
    ///   with the same arguments.
    /// - `expect`: how many sites there are: a count, or `"1+"`.
    ///
    /// Examples:
    ///
    /// **Replace the type constructed.**
    ///
    /// ```python
    /// cxx.function(
    ///     "CreateTabStrip",
    ///     # Construct Brave's tab strip.
    ///     cxx.construction("TabStrip", replace = "BraveTabStrip"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// std::unique_ptr<TabStrip> CreateTabStrip(Browser* browser) {
    ///   return std::make_unique<TabStrip>(browser);
    /// }
    /// ```
    ///
    /// **Call a factory in place of `std::make_unique` with `factory`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "CreateTabStrip",
    ///     # Brave's factory picks the vertical or horizontal strip.
    ///     cxx.construction("TabStrip", factory = "brave::MakeTabStrip"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// std::unique_ptr<TabStrip> CreateTabStrip(Browser* browser) {
    ///   return std::make_unique<TabStrip>(browser);
    /// }
    /// ```
    ///
    /// **Replace the type at every site with `expect`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "CreateTabStrips",
    ///     # Both strips are Brave's.
    ///     cxx.construction("TabStrip", replace = "BraveTabStrip", expect = 2),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void CreateTabStrips(Browser* browser) {
    ///   strip_ = std::make_unique<TabStrip>(browser);
    ///   pinned_strip_ = std::make_unique<TabStrip>(browser);
    /// }
    /// ```
    fn construction<'v>(
        #[starlark(require = pos)] r#type: &str,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named)] factory: Option<&str>,
        #[starlark(require = named)] expect: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        construction_scope(
            eval,
            Kind::Cxx(CxxKind::Construction),
            "cxx.construction",
            r#type,
            replace,
            factory,
            expect,
        )
    }

    /// A `switch`, by what it switches on.
    ///
    /// Matches a `switch` within the enclosing scope by its condition,
    /// whitespace aside. Cases nest in it.
    ///
    /// Cases added with `add_case` are written as code in the switch's style
    /// and go at its top, where no case falls into them. They are checked to
    /// be cases alone, with labels the switch lacks, not ending in labels
    /// without statements.
    ///
    /// - `expr`: what the switch switches on, without the parentheses.
    /// - `add_case`: cases added at its top, as code: one `snippet` or a list
    ///   of them.
    /// - `nth`: which of several matching switches, counting from 1.
    /// - `remove()`: removes the switch's lines.
    /// - `disable()`: keeps the switch but leaves it out of the build, within
    ///   `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Add a case to a switch with `add_case`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "SyncPrefs::GetPrefNameForType",
    ///     # Brave's AI Chat type keeps its own pref.
    ///     cxx.switch("type", add_case = snippet("""
    ///         case UserSelectableType::kAIChat:
    ///           return prefs::internal::kSyncAIChat;
    ///     """)),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// const char* SyncPrefs::GetPrefNameForType(UserSelectableType type) {
    ///   switch (type) {
    ///     case UserSelectableType::kBookmarks:
    ///       return prefs::internal::kSyncBookmarks;
    ///   }
    ///   NOTREACHED();
    /// }
    /// ```
    ///
    /// **Guard a `switch` with `wrap`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "SyncPrefs::GetPrefNameForType",
    ///     # Android syncs through its own prefs.
    ///     cxx.switch("type", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)")),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// const char* SyncPrefs::GetPrefNameForType(UserSelectableType type) {
    ///   switch (type) {
    ///     case UserSelectableType::kBookmarks:
    ///       return prefs::internal::kSyncBookmarks;
    ///   }
    ///   NOTREACHED();
    /// }
    /// ```
    fn switch<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_case: Option<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("cxx.switch", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = switch_scope(
            eval,
            Kind::Cxx(CxxKind::Switch),
            "cxx.switch",
            expr,
            &children,
            add_case,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared =
            SharedKeywords { remove, disable, wrap, ..Default::default() }.actions("cxx.switch")?;
        with_actions(eval, node, shared)
    }

    /// A case of the enclosing switch, by its label.
    ///
    /// Matches the case of the enclosing `cxx.switch` labelled `label`, or
    /// `"default"`. Code scopes nest in it.
    ///
    /// - `label`: the case's label as written, or `"default"`.
    /// - `add_entries`: labels, one or a list, added to fall through to the
    ///   case.
    /// - `prepend`: statements inserted after its label.
    /// - `remove()`: removes the case's lines.
    ///
    /// Examples:
    ///
    /// **Fall another label through to a case with `add_entries`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "DataTypeTracker::IsBlocked",
    ///     cxx.switch(
    ///         "data_type",
    ///         # AI Chat conversations are handled as suppressions are.
    ///         cxx.case("AUTOFILL_ENTITY_SUPPRESSION", add_entries = "AI_CHAT_CONVERSATION"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// bool DataTypeTracker::IsBlocked(DataType data_type) {
    ///   switch (data_type) {
    ///     case AUTOFILL_ENTITY_SUPPRESSION:
    ///       return true;
    ///     default:
    ///       return false;
    ///   }
    /// }
    /// ```
    ///
    /// **Insert statements after a case's label with `prepend`.**
    ///
    /// ```python
    /// cxx.function(
    ///     "DataTypeTracker::IsBlocked",
    ///     cxx.switch(
    ///         "data_type",
    ///         # Record the types Brave does not know.
    ///         cxx.case("default", prepend = "brave::RecordUnknownDataType(data_type);"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// bool DataTypeTracker::IsBlocked(DataType data_type) {
    ///   switch (data_type) {
    ///     case AUTOFILL_ENTITY_SUPPRESSION:
    ///       return true;
    ///     default:
    ///       return false;
    ///   }
    /// }
    /// ```
    fn case<'v>(
        #[starlark(require = pos)] label: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.case", &children.items, &[Verb::Remove])?;
        case_scope(
            eval,
            Kind::Cxx(CxxKind::Case),
            "cxx.case",
            label,
            &children,
            add_entries,
            prepend,
            remove,
        )
    }

    /// The braced list a variable is initialised with.
    ///
    /// Matches the braced list the variable `var` is initialised with,
    /// directly or as a call's argument, e.g.
    /// `base::MakeFixedFlatMap<...>({...})`. Elements are matched by their
    /// text, whitespace aside.
    ///
    /// - `var`: the variable's name.
    /// - `append_element`: elements, one or a list, added after the last, in
    ///   the list's style.
    /// - `remove_element`: elements, one or a list, removed by their text.
    /// - `replace_element`: a dict mapping elements to their replacements.
    ///
    /// Examples:
    ///
    /// **Append elements to a braced list.**
    ///
    /// ```python
    /// # Allow Brave's schemes in the list.
    /// cxx.initialiser("kAllowedSchemes", append_element = ["kBraveUIScheme", "kIPFSScheme"])
    /// ```
    ///
    /// ```cpp upstream
    /// constexpr const char* kAllowedSchemes[] = {
    ///     url::kHttpScheme,
    ///     url::kHttpsScheme,
    /// };
    /// ```
    ///
    /// **Remove elements from a braced list with `remove_element`.**
    ///
    /// ```python
    /// # Brave does not allow plain HTTP.
    /// cxx.initialiser("kAllowedSchemes", remove_element = "url::kHttpScheme")
    /// ```
    ///
    /// ```cpp upstream
    /// constexpr const char* kAllowedSchemes[] = {
    ///     url::kHttpScheme,
    ///     url::kHttpsScheme,
    /// };
    /// ```
    ///
    /// **Replace elements of a braced list with `replace_element`.**
    ///
    /// ```python
    /// # Brave's scheme stands in for Chromium's.
    /// cxx.initialiser("kAllowedSchemes", replace_element = {"url::kHttpScheme": "kBraveUIScheme"})
    /// ```
    ///
    /// ```cpp upstream
    /// constexpr const char* kAllowedSchemes[] = {
    ///     url::kHttpScheme,
    ///     url::kHttpsScheme,
    /// };
    /// ```
    fn initialiser<'v>(
        #[starlark(require = pos)] var: &str,
        #[starlark(require = named)] append_element: Option<Value<'v>>,
        #[starlark(require = named)] remove_element: Option<Value<'v>>,
        #[starlark(require = named)] replace_element: Option<DictRef<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        initialiser_scope(
            eval,
            Kind::Cxx(CxxKind::Initialiser),
            "cxx.initialiser",
            var,
            append_element,
            remove_element,
            replace_element,
        )
    }

    /// The lambda a variable is initialised with.
    ///
    /// Matches the lambda the variable `var` is initialised with, within the
    /// enclosing scope. Code scopes nest in it.
    ///
    /// - `var`: the variable's name.
    /// - `add_capture`: captures, one or a list, added to its capture list,
    ///   e.g. `"&tab"`.
    ///
    /// Examples:
    ///
    /// **Add a capture to a lambda.**
    ///
    /// ```python
    /// cxx.function(
    ///     "TabStripModel::CloseTabs",
    ///     # The callback reads Brave's state.
    ///     cxx.closure("callback", add_capture = "&brave_state"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void TabStripModel::CloseTabs(base::span<int> indices) {
    ///   auto callback = [this](int index) {
    ///     CloseWebContentsAt(index);
    ///   };
    ///   std::ranges::for_each(indices, callback);
    /// }
    /// ```
    fn closure<'v>(
        #[starlark(require = pos)] var: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_capture: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let captures = strings("cxx.closure", "add_capture", add_capture)?;
        let actions =
            if captures.is_empty() { Vec::new() } else { vec![Action::AddCapture(captures)] };
        declare(eval, Kind::Cxx(CxxKind::Closure), var, actions, &children.items)
    }

    /// A data member of the enclosing type, by name.
    ///
    /// Matches a data member of the enclosing `cxx.type`.
    ///
    /// - `name`: the member's name.
    /// - `set_value`: its default member initialiser.
    /// - `insert_before`: members inserted on lines before it.
    /// - `insert_after`: members inserted on lines after it.
    /// - `drop`: `cxx.CONST` drops `const` from it.
    /// - `remove()`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Drop `const` from a field and set its initialiser.**
    ///
    /// ```python
    /// cxx.type(
    ///     "TranslateBubbleView",
    ///     # Brave's subclass sets the model itself.
    ///     cxx.field("model_", drop = cxx.CONST),
    ///     # Brave starts with the bubble collapsed.
    ///     cxx.field("is_expanded_", set_value = "false"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TranslateBubbleView : public views::BubbleDialogDelegateView {
    ///  private:
    ///   const raw_ptr<TranslateBubbleModel> model_;
    ///   bool is_expanded_ = true;
    /// };
    /// ```
    ///
    /// **Guard a member with `wrap`.**
    ///
    /// ```python
    /// cxx.type(
    ///     "TranslateBubbleView",
    ///     # Only desktop builds track the expansion.
    ///     cxx.field("is_expanded_", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)")),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TranslateBubbleView : public views::BubbleDialogDelegateView {
    ///  private:
    ///   bool is_expanded_ = true;
    /// };
    /// ```
    fn field<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] set_value: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, CxxModifierValue>>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.field", &children.items, &[Verb::Remove])?;
        let mut actions = Vec::new();
        if let Some(value) = set_value {
            actions.push(Action::SetValue(value.to_owned()));
        }
        actions.extend(around(insert_before, insert_after));
        if !cxx_modifiers("cxx.field", "drop", drop, &[CxxModifier::Const])?.is_empty() {
            actions.push(Action::DropConst);
        }
        let node = declare(eval, Kind::Cxx(CxxKind::Field), name, actions, &children)?;
        let shared = SharedKeywords { remove, wrap, ..Default::default() }.actions("cxx.field")?;
        with_actions(eval, node, shared)
    }

    /// A class, struct or union, by its upstream name.
    ///
    /// Matches the class, struct or union defined as `name`, at the top level,
    /// in a namespace or in its enclosing type. Methods, sections, fields,
    /// constructors, destructors, nested types and code nest in it.
    ///
    /// - `name`: its upstream name; nested types are scoped by their outer
    ///   type.
    /// - `rename`: renames it, and every code token of its name in the file, as
    ///   a `chromium_src` `#define` does.
    /// - `friend`: declarations, one or a list such as `"class BraveFoo"`,
    ///   befriending it.
    /// - `friend_test`: a `(suite, name)` pair, or a list of them, befriended
    ///   as `FRIEND_TEST_ALL_PREFIXES`.
    /// - `drop`: `cxx.FINAL` drops `final`, so it can be subclassed.
    /// - `change_base`: a dict mapping base classes to their replacements.
    /// - `remove()`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Rename a type, and befriend a Brave class.**
    ///
    /// ```python
    /// # Brave's subclass reuses the name and reaches its privates.
    /// cxx.type(
    ///     "TestLauncher",
    ///     # The subclass overrides it.
    ///     cxx.method("OnTestFinished", add = cxx.VIRTUAL),
    ///     rename = "TestLauncher_ChromiumImpl",
    ///     friend = "class BraveTestLauncher",
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TestLauncher {
    ///  public:
    ///   TestLauncher();
    ///   void OnTestFinished(const TestResult& result);
    ///
    ///  private:
    ///   bool Init();
    /// };
    /// ```
    ///
    /// **Drop `final` from a class with `drop`.**
    ///
    /// ```python
    /// # Brave subclasses it.
    /// cxx.type("TestLauncher", drop = cxx.FINAL)
    /// ```
    ///
    /// ```cpp upstream
    /// class TestLauncher final {
    ///  public:
    ///   TestLauncher();
    /// };
    /// ```
    ///
    /// **Befriend a test with `friend_test`.**
    ///
    /// ```python
    /// # Brave's test reads its privates.
    /// cxx.type("TestLauncher", friend_test = ("BraveTestLauncherTest", "ReadsState"))
    /// ```
    ///
    /// ```cpp upstream
    /// class TestLauncher {
    ///  public:
    ///   TestLauncher();
    ///
    ///  private:
    ///   bool Init();
    /// };
    /// ```
    ///
    /// **Replace a base class with `change_base`.**
    ///
    /// ```python
    /// # Brave's view adds its own behaviour.
    /// cxx.type("TabStripRegionView", change_base = {"views::View": "BraveView"})
    /// ```
    ///
    /// ```cpp upstream
    /// class TabStripRegionView : public views::View {
    ///  public:
    ///   TabStripRegionView();
    /// };
    /// ```
    ///
    /// **Guard a type with `wrap`.**
    ///
    /// ```python
    /// # Android has no use for it.
    /// cxx.type("TabStripModel", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)"))
    /// ```
    ///
    /// ```cpp upstream
    /// class TabStripModel {
    ///  public:
    ///   int count() const;
    /// };
    /// ```
    fn r#type<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] friend: Option<Value<'v>>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, CxxModifierValue>>,
        #[starlark(require = named)] friend_test: Option<Value<'v>>,
        #[starlark(require = named)] change_base: Option<DictRef<'v>>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.type", &children.items, &[Verb::Remove])?;
        let node = declare_type(
            eval,
            Kind::Cxx(CxxKind::Type),
            name,
            &children,
            TypeEdits {
                rename,
                friend,
                friend_test,
                drop_final: drop_final("cxx.type", drop)?,
                change_base,
            },
        )?;
        let shared = SharedKeywords { remove, wrap, ..Default::default() }.actions("cxx.type")?;
        with_actions(eval, node, shared)
    }

    /// A struct, by its upstream name.
    ///
    /// Matches the struct defined as `name`, at the top level, in a namespace
    /// or in its enclosing type. Methods, sections, fields, constructors,
    /// destructors, nested types and code nest in it.
    ///
    /// - `name`: its upstream name; nested types are scoped by their outer
    ///   type.
    /// - `rename`: renames it, and every code token of its name in the file, as
    ///   a `chromium_src` `#define` does.
    /// - `friend`: declarations, one or a list such as `"class BraveFoo"`,
    ///   befriending it.
    /// - `friend_test`: a `(suite, name)` pair, or a list of them, befriended
    ///   as `FRIEND_TEST_ALL_PREFIXES`.
    /// - `drop`: `cxx.FINAL` drops `final`, so it can be subclassed.
    /// - `change_base`: a dict mapping base classes to their replacements.
    /// - `remove()`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Drop `final` from a struct.**
    ///
    /// ```python
    /// # Brave's subclass extends the parameters.
    /// cxx.struct("CreateParams", drop = cxx.FINAL)
    /// ```
    ///
    /// ```cpp upstream
    /// struct CreateParams final {
    ///   bool incognito = false;
    /// };
    /// ```
    ///
    /// **Rename a struct with `rename`.**
    ///
    /// ```python
    /// # Brave's subclass reuses the name.
    /// cxx.struct("CreateParams", rename = "CreateParams_ChromiumImpl")
    /// ```
    ///
    /// ```cpp upstream
    /// struct CreateParams {
    ///   bool incognito = false;
    /// };
    /// ```
    ///
    /// **Befriend a class with `friend`.**
    ///
    /// ```python
    /// # Brave's factory fills it in.
    /// cxx.struct("CreateParams", friend = "class BraveBrowserFactory")
    /// ```
    ///
    /// ```cpp upstream
    /// struct CreateParams {
    ///  private:
    ///   bool incognito = false;
    /// };
    /// ```
    ///
    /// **Befriend a test with `friend_test`.**
    ///
    /// ```python
    /// # Brave's test builds it directly.
    /// cxx.struct("CreateParams", friend_test = ("BraveBrowserTest", "CreatesParams"))
    /// ```
    ///
    /// ```cpp upstream
    /// struct CreateParams {
    ///  private:
    ///   bool incognito = false;
    /// };
    /// ```
    ///
    /// **Replace a base class with `change_base`.**
    ///
    /// ```python
    /// # Brave's params carry its own fields.
    /// cxx.struct("CreateParams", change_base = {"BaseParams": "BraveParams"})
    /// ```
    ///
    /// ```cpp upstream
    /// struct CreateParams : public BaseParams {
    ///   bool incognito = false;
    /// };
    /// ```
    ///
    /// **Guard a struct with `wrap`.**
    ///
    /// ```python
    /// # Android has no use for it.
    /// cxx.struct("CreateParams", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)"))
    /// ```
    ///
    /// ```cpp upstream
    /// struct CreateParams {
    ///   bool incognito = false;
    /// };
    /// ```
    fn r#struct<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] friend: Option<Value<'v>>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, CxxModifierValue>>,
        #[starlark(require = named)] friend_test: Option<Value<'v>>,
        #[starlark(require = named)] change_base: Option<DictRef<'v>>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.struct", &children.items, &[Verb::Remove])?;
        let node = declare_type(
            eval,
            Kind::Cxx(CxxKind::Struct),
            name,
            &children,
            TypeEdits {
                rename,
                friend,
                friend_test,
                drop_final: drop_final("cxx.struct", drop)?,
                change_base,
            },
        )?;
        let shared = SharedKeywords { remove, wrap, ..Default::default() }.actions("cxx.struct")?;
        with_actions(eval, node, shared)
    }

    /// A union, by its upstream name.
    ///
    /// Matches the union defined as `name`, at the top level, in a namespace
    /// or in its enclosing type. Methods, sections, fields, constructors,
    /// destructors, nested types and code nest in it.
    ///
    /// - `name`: its upstream name; nested types are scoped by their outer
    ///   type.
    /// - `rename`: renames it, and every code token of its name in the file, as
    ///   a `chromium_src` `#define` does.
    /// - `friend`: declarations, one or a list such as `"class BraveFoo"`,
    ///   befriending it.
    /// - `friend_test`: a `(suite, name)` pair, or a list of them, befriended
    ///   as `FRIEND_TEST_ALL_PREFIXES`.
    /// - `drop`: `cxx.FINAL` drops `final`, so it can be subclassed.
    /// - `change_base`: a dict mapping base classes to their replacements.
    /// - `remove()`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Befriend a test with `friend_test`.**
    ///
    /// ```python
    /// # Brave's code reads the union from its test.
    /// cxx.union("Storage", friend_test = ("BraveStorageTest", "ReadsInline"))
    /// ```
    ///
    /// ```cpp upstream
    /// union Storage {
    ///  private:
    ///   int inline_value;
    ///   void* heap_value;
    /// };
    /// ```
    ///
    /// **Rename a union with `rename`.**
    ///
    /// ```python
    /// # Brave's union reuses the name.
    /// cxx.union("Storage", rename = "Storage_ChromiumImpl")
    /// ```
    ///
    /// ```cpp upstream
    /// union Storage {
    ///   int inline_value;
    ///   void* heap_value;
    /// };
    /// ```
    ///
    /// **Befriend a class with `friend`.**
    ///
    /// ```python
    /// # Brave's reader looks at both members.
    /// cxx.union("Storage", friend = "class BraveStorageReader")
    /// ```
    ///
    /// ```cpp upstream
    /// union Storage {
    ///  private:
    ///   int inline_value;
    ///   void* heap_value;
    /// };
    /// ```
    ///
    /// **Drop `final` from a union with `drop`.**
    ///
    /// ```python
    /// # Brave's code derives from it.
    /// cxx.union("Storage", drop = cxx.FINAL)
    /// ```
    ///
    /// ```cpp upstream
    /// union Storage final {
    ///   int inline_value;
    ///   void* heap_value;
    /// };
    /// ```
    ///
    /// **Replace a base class with `change_base`.**
    ///
    /// ```python
    /// # Brave's storage carries its own tag.
    /// cxx.union("Storage", change_base = {"BaseStorage": "BraveStorage"})
    /// ```
    ///
    /// ```cpp upstream
    /// union Storage : public BaseStorage {
    ///   int inline_value;
    ///   void* heap_value;
    /// };
    /// ```
    ///
    /// **Guard a union with `wrap`.**
    ///
    /// ```python
    /// # Android has no use for it.
    /// cxx.union("Payload", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)"))
    /// ```
    ///
    /// ```cpp upstream
    /// union Payload {
    ///   int number;
    ///   float real;
    /// };
    /// ```
    fn union<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] friend: Option<Value<'v>>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, CxxModifierValue>>,
        #[starlark(require = named)] friend_test: Option<Value<'v>>,
        #[starlark(require = named)] change_base: Option<DictRef<'v>>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.union", &children.items, &[Verb::Remove])?;
        let node = declare_type(
            eval,
            Kind::Cxx(CxxKind::Union),
            name,
            &children,
            TypeEdits {
                rename,
                friend,
                friend_test,
                drop_final: drop_final("cxx.union", drop)?,
                change_base,
            },
        )?;
        let shared = SharedKeywords { remove, wrap, ..Default::default() }.actions("cxx.union")?;
        with_actions(eval, node, shared)
    }

    /// Every code token spelling a name in the file.
    ///
    /// Matches each code token of `name` in the file, for a name used but not
    /// defined there: out-of-line definitions, forward declarations and uses.
    ///
    /// - `name`: the name's spelling.
    /// - `rename`: what each token is renamed to.
    ///
    /// Examples:
    ///
    /// **Rename every use of a name.**
    ///
    /// ```python
    /// # Defined by the class the header renames.
    /// cxx.name("TabStripModel", rename = "TabStripModel_ChromiumImpl")
    /// ```
    ///
    /// ```cpp upstream
    /// TabStripModel::TabStripModel(Profile* profile) : profile_(profile) {}
    ///
    /// int TabStripModel::count() const {
    ///   return contents_data_.size();
    /// }
    /// ```
    fn name<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] rename: &str,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        declare(eval, Kind::Cxx(CxxKind::Name), name, vec![Action::Rename(rename.to_owned())], &[])
    }

    /// A function's definition, by its name as written there.
    ///
    /// Matches the definition of `name`, a free function or `Class::Method`
    /// out of line, at the top level or in a namespace; `signature` picks an
    /// overload. Code scopes nest in it, matching within its body.
    ///
    /// `then` wraps the body in a lambda and runs code after it, so it runs
    /// after every `return`; `before` runs ahead of the lambda, where an early
    /// return in it skips `then`.
    ///
    /// - `name`: the function's name as written in its definition: `Foo` or
    ///   `Class::Method`.
    /// - `signature`: its parameters' types, names and defaults aside, e.g.
    ///   `"const GURL&, int"`, to pick an overload.
    /// - `prepend`: statements inserted as its first.
    /// - `before`: statements inserted ahead of the body `then` wraps.
    /// - `then`: statements run after the body, which is wrapped in a lambda.
    /// - `result_var`: the variable holding the body's result, for `then`.
    /// - `return_type`: the lambda's return type, when it is not the
    ///   function's.
    /// - `rename_to_impl`: renames the function to this, with `wrapper`.
    /// - `wrapper`: the body of a function of the original's signature put in
    ///   its place.
    /// - `move`: `cxx.AFTER_NAMESPACE` moves it, with the comments above it,
    ///   out of its namespace to just after it.
    /// - `remove()`: removes its lines, with the comments directly above them.
    /// - `rename`: renames it, and every code token of its name in the file.
    /// - `disable()`: keeps it but leaves it out of the build, within `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    /// - `before_return`: statements inserted before each `return` of its body,
    ///   those of lambdas aside.
    ///
    /// Examples:
    ///
    /// **Prepend to one overload picked by `signature`.**
    ///
    /// ```python
    /// # Brave rewrites the URL of the overload taking flags.
    /// cxx.function("Navigator::Navigate", signature = "const GURL&, int", prepend = "brave::RewriteURL(url);")
    /// ```
    ///
    /// ```cpp upstream
    /// void Navigator::Navigate(const GURL& url) {
    ///   Navigate(url, 0);
    /// }
    ///
    /// void Navigator::Navigate(const GURL& url, int flags) {
    ///   DoNavigate(url, flags);
    /// }
    /// ```
    ///
    /// **Run code after a function's body with `then`.**
    ///
    /// ```python
    /// # Register Brave's prefs after upstream's.
    /// cxx.function("RegisterProfilePrefs", then = "brave::RegisterProfilePrefs(registry);")
    /// ```
    ///
    /// ```cpp upstream
    /// void RegisterProfilePrefs(PrefRegistrySimple* registry) {
    ///   registry->RegisterBooleanPref(prefs::kShowHomeButton, false);
    /// }
    /// ```
    ///
    /// **Rename a function for a `chromium_src` override.**
    ///
    /// ```python
    /// # The chromium_src override calls upstream's under its new name.
    /// cxx.function("InitializeProfile", rename = "InitializeProfile_ChromiumImpl")
    /// ```
    ///
    /// ```cpp upstream
    /// void InitializeProfile(Profile* profile) {
    ///   InitializeExtensions(profile);
    /// }
    ///
    /// void ShowProfile(Profile* profile) {
    ///   InitializeProfile(profile);
    /// }
    /// ```
    ///
    /// **Run code ahead of the body with `before`, and after it with `then`.**
    ///
    /// ```python
    /// # Time the whole body, early returns included.
    /// cxx.function(
    ///     "ShowProfile",
    ///     before = "brave::ScopedTimer timer;",
    ///     then = "timer.Stop();",
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void ShowProfile(Profile* profile) {
    ///   if (!profile) {
    ///     return;
    ///   }
    ///   OpenWindow(profile);
    /// }
    /// ```
    ///
    /// **Name the result `then` sees with `result_var` and `return_type`.**
    ///
    /// ```python
    /// # Log what the function returns.
    /// cxx.function(
    ///     "IsBlocked",
    ///     then = "brave::LogBlocked(result);",
    ///     result_var = "result",
    ///     return_type = "bool",
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// bool IsBlocked(const GURL& url) {
    ///   return url.SchemeIs("brave") ? false : tracker_->IsBlocked(url);
    /// }
    /// ```
    ///
    /// **Put a wrapper in the function's place with `rename_to_impl` and
    /// `wrapper`.**
    ///
    /// ```python
    /// # Brave's check runs first, and upstream's body keeps its own name.
    /// cxx.function(
    ///     "ShouldShowWhatsNew",
    ///     rename_to_impl = "ShouldShowWhatsNewImpl",
    ///     wrapper = "return brave::ShouldShowWhatsNew() && ShouldShowWhatsNewImpl(profile);",
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// bool ShouldShowWhatsNew(Profile* profile) {
    ///   return whats_new::IsEnabled();
    /// }
    /// ```
    ///
    /// **Move a function out of its namespace with `move`.**
    ///
    /// ```python
    /// cxx.namespace(
    ///     cxx.ANONYMOUS,
    ///     # Brave's rules call it from outside.
    ///     cxx.function("StripTrailingWildcard", move = cxx.AFTER_NAMESPACE),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// namespace {
    ///
    /// std::string_view StripTrailingWildcard(std::string_view path) {
    ///   return base::TrimString(path, "*", base::TRIM_TRAILING);
    /// }
    ///
    /// }  // namespace
    /// ```
    ///
    /// **Guard a function with `wrap`.**
    ///
    /// ```python
    /// # Android has no tab search.
    /// cxx.function("OpenTabSearch", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)"))
    /// ```
    ///
    /// ```cpp upstream
    /// void OpenTabSearch(Browser* browser) {
    ///   browser->tab_search()->Show();
    /// }
    /// ```
    ///
    /// **Insert statements before every `return` with `before_return`.**
    ///
    /// ```python
    /// # Brave records each way out.
    /// cxx.function("ShowProfile", before_return = "brave::RecordShown(profile);")
    /// ```
    ///
    /// ```cpp upstream
    /// bool ShowProfile(Profile* profile) {
    ///   if (!profile) {
    ///     return false;
    ///   }
    ///   OpenWindow(profile);
    ///   return true;
    /// }
    /// ```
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
        #[starlark(require = named)] r#move: Option<ValueTyped<'v, DestinationValue>>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        #[starlark(require = named)] before_return: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("cxx.function", &children.items, &[Verb::Remove, Verb::Disable])?;
        if then.is_none() && (result_var.is_some() || return_type.is_some() || before.is_some()) {
            bail!("cxx.function: `before`, `result_var` and `return_type` need `then`");
        }
        // In the order their insertions after the body's `{` come: `before`,
        // then the wrapping lambda's head, then `prepend` inside it.
        let mut actions = Vec::new();
        if let Some(code) = before {
            actions.push(Action::Before(Code::new(code)));
        }
        if let Some(code) = then {
            actions.push(Action::Then {
                code: Code::new(code),
                result_var: result_var.map(str::to_owned),
                return_type: return_type.map(str::to_owned),
            });
        }
        actions.extend(prepend.map(|code| Action::Prepend(Code::new(code))));
        match (rename_to_impl, wrapper) {
            (Some(impl_name), Some(wrapper)) => actions.push(Action::RenameToImpl {
                name: impl_name.to_owned(),
                wrapper: Code::new(wrapper),
                visibility: None,
            }),
            (None, None) => {}
            _ => bail!("cxx.function: `rename_to_impl` and `wrapper` go together"),
        }
        if destination("cxx.function", r#move, Destination::AfterNamespace)? {
            actions.push(Action::MoveOut);
        }
        let node = declare(eval, Kind::Cxx(CxxKind::Function), name, actions, &children)?;
        let node = with_signature(eval, node, signature)?;
        let shared = SharedKeywords { remove, rename, disable, wrap, before_return }
            .actions("cxx.function")?;
        with_actions(eval, node, shared)
    }

    /// The `BASE_FEATURE` defining a feature.
    ///
    /// Matches the `BASE_FEATURE` of `name`, and known wrapper macros, at the
    /// top level, in a namespace or in a preprocessor branch.
    ///
    /// - `name`: the feature's C++ name, e.g. `kChromeLabs`.
    /// - `set_default`: overrides its default state, making it a
    ///   `BASE_OVERRIDDEN_FEATURE`: `cxx.ENABLED_BY_DEFAULT`,
    ///   `cxx.DISABLED_BY_DEFAULT`, or for a default per platform, the code it
    ///   becomes.
    /// - `expect`: how many definitions `set_default` sets, one per `#if`
    ///   branch.
    /// - `remove()`: removes its definition's lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Disable a feature by default.**
    ///
    /// ```python
    /// # Brave turns the feature off.
    /// cxx.feature("kChromeLabs", set_default = cxx.DISABLED_BY_DEFAULT)
    /// ```
    ///
    /// ```cpp upstream
    /// BASE_FEATURE(kChromeLabs, base::FEATURE_ENABLED_BY_DEFAULT);
    /// ```
    ///
    /// **Set the default of a feature defined once per platform with
    /// `expect`.**
    ///
    /// ```python
    /// # Brave turns the feature off on both platforms.
    /// cxx.feature("kTabHoverCards", set_default = cxx.DISABLED_BY_DEFAULT, expect = 2)
    /// ```
    ///
    /// ```cpp upstream
    /// #if BUILDFLAG(IS_MAC)
    /// BASE_FEATURE(kTabHoverCards, base::FEATURE_ENABLED_BY_DEFAULT);
    /// #else
    /// BASE_FEATURE(kTabHoverCards, base::FEATURE_ENABLED_BY_DEFAULT);
    /// #endif
    /// ```
    ///
    /// **Guard a feature's definition with `wrap`.**
    ///
    /// ```python
    /// # The feature only exists on desktop.
    /// cxx.feature("kTabHoverCards", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)"))
    /// ```
    ///
    /// ```cpp upstream
    /// BASE_FEATURE(kTabHoverCards, base::FEATURE_ENABLED_BY_DEFAULT);
    /// ```
    fn feature<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] set_default: Option<
            Either<ValueTyped<'v, FeatureDefaultValue>, &str>,
        >,
        #[starlark(require = named, default = 1)] expect: i32,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.feature", &children.items, &[Verb::Remove])?;
        if expect < 1 {
            bail!("cxx.feature: `expect` is the number of definitions, at least 1");
        }
        // A feature may be defined once per `#if` branch.
        let actions = match set_default {
            Some(value) => vec![Action::SetDefault {
                value: match value {
                    Either::Left(state) => state.as_ref().0.code().to_owned(),
                    Either::Right(code) => code.to_owned(),
                },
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
        let node = declare(eval, Kind::Cxx(CxxKind::Feature), name, actions, &children)?;
        let shared =
            SharedKeywords { remove, wrap, ..Default::default() }.actions("cxx.feature")?;
        with_actions(eval, node, shared)
    }

    /// The includes the file opens with.
    ///
    /// Matches the file's include preamble. Headers are placed where
    /// clang-format sorts them.
    ///
    /// - `add`: headers to include, paths or `<system>` headers, each where
    ///   clang-format sorts it.
    /// - `after`: code inserted after the leading directives, e.g. forward
    ///   declarations.
    ///
    /// Examples:
    ///
    /// **Add an include.**
    ///
    /// ```python
    /// # Brave's subclass is created here.
    /// cxx.includes(add = ["brave/browser/ui/views/tabs/brave_tab_strip.h"])
    /// ```
    ///
    /// ```cpp upstream
    /// #include "chrome/browser/ui/views/tabs/tab_strip.h"
    ///
    /// #include "base/logging.h"
    /// #include "chrome/browser/ui/browser.h"
    ///
    /// namespace {
    /// ```
    ///
    /// **Insert forward declarations after the includes with `after`.**
    ///
    /// ```python
    /// # Brave's subclass is only named by pointer here.
    /// cxx.includes(after = "class BraveTabStrip;")
    /// ```
    ///
    /// ```cpp upstream
    /// #include "chrome/browser/ui/views/tabs/tab_strip.h"
    ///
    /// #include "base/logging.h"
    /// #include "chrome/browser/ui/browser.h"
    ///
    /// namespace {
    /// ```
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
            actions.push(Action::AfterIncludes(Code::new(code)));
        }
        if actions.is_empty() {
            bail!("cxx.includes: neither `add` nor `after` given");
        }
        declare(eval, Kind::Cxx(CxxKind::Includes), "", actions, &[])
    }

    /// An enum, by name or by one of its entries.
    ///
    /// Matches a named enum, or with `containing`, an anonymous one by one of
    /// its entries, at the top level of the file.
    ///
    /// - `name`: the enum's name; left out for an anonymous one.
    /// - `containing`: an entry of the anonymous enum to match.
    /// - `add_entries`: entries, `NAME` or `NAME = value`, added after its
    ///   last.
    /// - `last`: the sentinel kept last, before which entries go; it is
    ///   re-pointed at the last one added if it carries a value.
    /// - `remove()`: removes its lines.
    ///
    /// Examples:
    ///
    /// **Add an entry before an enum's sentinel.**
    ///
    /// ```python
    /// # Brave's AI Chat type, before the count.
    /// cxx.enum("UserSelectableType", add_entries = ["kAIChat"], last = "kLastType")
    /// ```
    ///
    /// ```cpp upstream
    /// enum class UserSelectableType {
    ///   kBookmarks,
    ///   kPreferences,
    ///   kLastType = kPreferences
    /// };
    /// ```
    ///
    /// **Add an entry to an anonymous enum.**
    ///
    /// ```python
    /// # Brave's skip flag, among the anonymous ones.
    /// cxx.enum(containing = "kSkipDraw", add_entries = ["kSkipBraveShields = 1 << 2"])
    /// ```
    ///
    /// ```cpp upstream
    /// namespace {
    ///
    /// enum {
    ///   kSkipDraw = 1 << 0,
    ///   kSkipLayout = 1 << 1,
    /// };
    ///
    /// }  // namespace
    /// ```
    ///
    /// **Match an anonymous enum by one of its entries with `containing`, and
    /// add to it.**
    ///
    /// ```python
    /// # Brave's flag goes in the enum holding upstream's.
    /// cxx.enum(containing = "kSkipLayout", add_entries = ["kSkipBraveShields = 1 << 2"])
    /// ```
    ///
    /// ```cpp upstream
    /// namespace {
    ///
    /// enum {
    ///   kSkipDraw = 1 << 0,
    ///   kSkipLayout = 1 << 1,
    /// };
    ///
    /// }  // namespace
    /// ```
    fn r#enum<'v>(
        #[starlark(require = pos, default = "")] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Value<'v>,
        #[starlark(require = named)] last: Option<&str>,
        #[starlark(require = named)] containing: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.enum", &children.items, &[Verb::Remove])?;
        let entries = strings("cxx.enum", "add_entries", Some(add_entries))?;
        if entries.is_empty() {
            bail!("cxx.enum: `add_entries` lists no entry");
        }
        let action = Action::AddEntries { entries, last: last.map(str::to_owned) };
        if name.is_empty() && containing.is_none() {
            bail!("cxx.enum: give the enum's name, or `containing` for an anonymous one");
        }
        let node = declare(eval, Kind::Cxx(CxxKind::Enum), name, vec![action], &children)?;
        let node = qualify(eval, node, containing.map(|e| Qualifier::Entry(e.to_owned())));
        let shared = SharedKeywords { remove, ..Default::default() }.actions("cxx.enum")?;
        with_actions(eval, node, shared)
    }

    /// A member function declared in the enclosing type.
    ///
    /// Matches the declaration of `name` in the enclosing `cxx.type`;
    /// `signature` picks an overload, or `expect` covers several.
    ///
    /// - `name`: the method's name; a destructor's is `"~Foo"`.
    /// - `signature`: its parameters' types, names and defaults aside, to pick
    ///   an overload.
    /// - `add`: `cxx.VIRTUAL` makes it virtual.
    /// - `expect`: how many overloads `add = cxx.VIRTUAL` changes.
    /// - `drop`: `cxx.CONST` drops its `const`.
    /// - `remove()`: removes its lines.
    /// - `rename`: renames it, and every code token of its name in the file,
    ///   members' uses included.
    /// - `disable()`: keeps it but leaves it out of the build, within `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Make overloads virtual with `add`.**
    ///
    /// ```python
    /// cxx.type(
    ///     "TabStripModel",
    ///     # BraveTabStripModel overrides it.
    ///     cxx.method("SelectNextTab", add = cxx.VIRTUAL),
    ///     # Brave's override takes the flags.
    ///     cxx.method("Navigate", signature = "const GURL&, int", add = cxx.VIRTUAL),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TabStripModel {
    ///  public:
    ///   void SelectNextTab();
    ///   void Navigate(const GURL& url);
    ///   void Navigate(const GURL& url, int flags);
    /// };
    /// ```
    ///
    /// **Drop `const` from a method with `drop`.**
    ///
    /// ```python
    /// cxx.type(
    ///     "TabStripModel",
    ///     # Brave's override updates its own state.
    ///     cxx.method("GetActiveIndex", drop = cxx.CONST),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TabStripModel {
    ///  public:
    ///   int GetActiveIndex() const;
    /// };
    /// ```
    ///
    /// **Make every overload virtual with `expect`.**
    ///
    /// ```python
    /// cxx.type(
    ///     "TabStripModel",
    ///     # Brave overrides both overloads.
    ///     cxx.method("Navigate", add = cxx.VIRTUAL, expect = 2),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TabStripModel {
    ///  public:
    ///   void Navigate(const GURL& url);
    ///   void Navigate(const GURL& url, int flags);
    /// };
    /// ```
    ///
    /// **Guard a method with `wrap`.**
    ///
    /// ```python
    /// cxx.type(
    ///     "TabStripModel",
    ///     # Android has no tab groups.
    ///     cxx.method("CreateGroup", wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)")),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TabStripModel {
    ///  public:
    ///   void CreateGroup(const std::vector<int>& indices);
    /// };
    /// ```
    ///
    /// **Rename a method with `rename`.**
    ///
    /// ```python
    /// cxx.type(
    ///     "TabStripModel",
    ///     # Brave's subclass takes the name.
    ///     cxx.method("SelectNextTab", rename = "SelectNextTab_ChromiumImpl"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TabStripModel {
    ///  public:
    ///   void SelectNextTab();
    /// };
    /// ```
    fn method<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add: Option<OneOrMany<'v, CxxModifierValue>>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, CxxModifierValue>>,
        #[starlark(require = named)] expect: Option<i32>,
        #[starlark(require = named)] signature: Option<&str>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("cxx.method", &children.items, &[Verb::Remove, Verb::Disable])?;
        let make_virtual =
            !cxx_modifiers("cxx.method", "add", add, &[CxxModifier::Virtual])?.is_empty();
        let drop_const =
            !cxx_modifiers("cxx.method", "drop", drop, &[CxxModifier::Const])?.is_empty();
        let expect = match expect {
            None => Expect::Exactly(1),
            Some(n) if n > 0 && make_virtual => Expect::Exactly(n as u32),
            Some(n) if n > 0 => {
                bail!("cxx.method: `expect` counts the overloads `add = cxx.VIRTUAL` changes")
            }
            Some(_) => bail!("cxx.method: `expect` is the number of overloads, at least 1"),
        };
        let mut actions = if make_virtual { vec![Action::MakeVirtual { expect }] } else { vec![] };
        if drop_const {
            actions.push(Action::DropConst);
        }
        let node = declare(eval, Kind::Cxx(CxxKind::Method), name, actions, &children)?;
        let node = with_signature(eval, node, signature)?;
        let shared = SharedKeywords { remove, rename, disable, wrap, ..Default::default() }
            .actions("cxx.method")?;
        with_actions(eval, node, shared)
    }

    /// A constructor declared in the enclosing type.
    ///
    /// Matches a constructor declared in the enclosing `cxx.type`; `nth` picks
    /// one of several. Out of line, a constructor is
    /// `cxx.function("Foo::Foo")`.
    ///
    /// - `nth`: which of several constructors, counting from 1.
    /// - `remove()`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Guard a constructor with `wrap`.**
    ///
    /// ```python
    /// cxx.type(
    ///     "Foo",
    ///     # Only desktop builds construct Foo.
    ///     cxx.constructor(wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)")),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class Foo {
    ///  public:
    ///   Foo();
    ///   ~Foo();
    /// };
    /// ```
    fn constructor<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.constructor", &children.items, &[Verb::Remove])?;
        let node = declare(eval, Kind::Cxx(CxxKind::Constructor), "", Vec::new(), &children)?;
        let node = with_nth(eval, node, nth)?;
        let shared =
            SharedKeywords { remove, wrap, ..Default::default() }.actions("cxx.constructor")?;
        with_actions(eval, node, shared)
    }

    /// The destructor declared in the enclosing type.
    ///
    /// Matches the destructor declared in the enclosing `cxx.type`. Out of
    /// line, it is `cxx.function("Foo::~Foo")`.
    ///
    /// - `add`: `cxx.VIRTUAL` makes it virtual, for a subclass.
    /// - `remove()`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// **Make a destructor virtual.**
    ///
    /// ```python
    /// cxx.type(
    ///     "DraggingTabsSession",
    ///     # Brave's subclass is deleted through the base.
    ///     cxx.destructor(add = cxx.VIRTUAL),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class DraggingTabsSession {
    ///  public:
    ///   explicit DraggingTabsSession(Browser* browser);
    ///   ~DraggingTabsSession();
    /// };
    /// ```
    ///
    /// **Guard a destructor with `wrap`.**
    ///
    /// ```python
    /// cxx.type(
    ///     "DraggingTabsSession",
    ///     # The destructor is only declared where tabs can be dragged.
    ///     cxx.destructor(wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)")),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class DraggingTabsSession {
    ///  public:
    ///   explicit DraggingTabsSession(Browser* browser);
    ///   ~DraggingTabsSession();
    /// };
    /// ```
    fn destructor<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add: Option<OneOrMany<'v, CxxModifierValue>>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("cxx.destructor", &children.items, &[Verb::Remove])?;
        let make_virtual =
            !cxx_modifiers("cxx.destructor", "add", add, &[CxxModifier::Virtual])?.is_empty();
        let actions = if make_virtual {
            vec![Action::MakeVirtual { expect: Expect::Exactly(1) }]
        } else {
            vec![]
        };
        let node = declare(eval, Kind::Cxx(CxxKind::Destructor), "", actions, &children)?;
        let shared =
            SharedKeywords { remove, wrap, ..Default::default() }.actions("cxx.destructor")?;
        with_actions(eval, node, shared)
    }

    /// An access section of the enclosing type.
    ///
    /// Matches the first `public:`, `protected:` or `private:` of the
    /// enclosing `cxx.type`. A protected section it lacks is created before
    /// the private one.
    ///
    /// - `access`: `cxx.PUBLIC`, `cxx.PROTECTED` or `cxx.PRIVATE`.
    /// - `prepend`: members inserted at the start of the section.
    /// - `append`: members inserted at its end, one block or a list of them,
    ///   before the next section or the closing brace.
    ///
    /// Examples:
    ///
    /// **Add a hook to a protected section.**
    ///
    /// ```python
    /// cxx.type(
    ///     "TestLauncher",
    ///     # The hook BraveTestLauncher implements.
    ///     cxx.section(cxx.PROTECTED, prepend = "virtual void OnBraveTestFinished() {}"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TestLauncher {
    ///  public:
    ///   TestLauncher();
    ///
    ///  protected:
    ///   void OnTestFinished(const TestResult& result);
    /// };
    /// ```
    ///
    /// **Append members to the end of a section with `append`.**
    ///
    /// ```python
    /// cxx.type(
    ///     "TestLauncher",
    ///     # The state BraveTestLauncher keeps.
    ///     cxx.section(cxx.PRIVATE, append = "bool brave_state_ = false;"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class TestLauncher {
    ///  public:
    ///   TestLauncher();
    ///
    ///  private:
    ///   bool Init();
    /// };
    /// ```
    fn section<'v>(
        #[starlark(require = pos)] access: ValueTyped<'v, AccessValue>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let access = access.as_ref().0.keyword();
        let mut actions = Vec::new();
        if let Some(code) = prepend {
            actions.push(Action::Prepend(Code::new(code)));
        }
        if append.is_some() {
            actions.push(Action::Append(codes("cxx.section", "append", append)?));
        }
        declare(eval, Kind::Cxx(CxxKind::Section), access, actions, &[])
    }
}
