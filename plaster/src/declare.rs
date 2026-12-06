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
            prepend.map(|code| vec![Action::Prepend(code.to_owned())]).unwrap_or_default();
        let expr = expr.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::Else, &expr, actions, &children.items)?;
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
    /// - `remove`: removes the loop's lines, with the comments directly above
    ///   them.
    /// - `disable`: keeps the loop but leaves it out of the build, within `#if
    ///   0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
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

    /// A Views `BEGIN_METADATA ... END_METADATA` block, by its class.
    ///
    /// Matches the metadata block of `class`, read from the text. Regexes
    /// nest in it.
    ///
    /// - `class`: the class the block declares metadata for.
    /// - `append`: lines, one or a list, added ahead of `END_METADATA`, e.g.
    ///   `ADD_PROPERTY_METADATA(...)`.
    /// - `move_to_end`: moves the block to the end of the file, where a
    ///   declaration after it no longer trips the parser.
    ///
    /// Examples:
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
    /// ```python
    /// # The function after the block trips ast-grep, so the block goes last.
    /// cxx.metadata("HorizontalTabStripRegionViewNew", move_to_end = True)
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

    /// A `static_assert`, by what its condition contains.
    ///
    /// Matches a `static_assert` within the enclosing scope whose condition
    /// contains `containing`, whitespace aside.
    ///
    /// - `containing`: text its condition contains.
    /// - `adjust`: added to the integer it compares, written `N + adjust` so
    ///   upstream's number stays visible.
    /// - `remove`: removes the assertion's lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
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

    /// A namespace, by name.
    ///
    /// Matches a namespace by its name, `"a::b"` for a nested one; `""` is the
    /// anonymous namespace. Types, functions, features, preprocessor branches
    /// and code nest in it, matching within its body.
    ///
    /// - `name`: the namespace's name, or `""` for the anonymous one.
    /// - `remove`: removes the namespace's lines, its closing comment included.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.namespace(
    ///     "",
    ///     # Move it out, where Brave's rules can call it.
    ///     cxx.function("CanonicalizeHostForMatching", move_out = True),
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
    /// - `remove`: removes the statement's lines.
    /// - `nth`: which of several matching statements, counting from 1.
    /// - `disable`: keeps the statement but leaves it out of the build, within
    ///   `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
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
    /// - `remove`: removes the `if`'s lines.
    /// - `disable`: keeps the `if` but leaves it out of the build, within `#if
    ///   0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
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
    /// - `disable`: keeps the call's statement but leaves it out of the build,
    ///   within `#if 0`.
    ///
    /// Examples:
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
    /// - `remove`: removes the switch's lines.
    /// - `disable`: keeps the switch but leaves it out of the build, within
    ///   `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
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

    /// A case of the enclosing switch, by its label.
    ///
    /// Matches the case of the enclosing `cxx.switch` labelled `label`, or
    /// `"default"`. Code scopes nest in it.
    ///
    /// - `label`: the case's label as written, or `"default"`.
    /// - `add_entries`: labels, one or a list, added to fall through to the
    ///   case.
    /// - `prepend`: statements inserted after its label.
    /// - `remove`: removes the case's lines.
    ///
    /// Examples:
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
        declare(eval, Kind::Closure, var, actions, &children.items)
    }

    /// A data member of the enclosing type, by name.
    ///
    /// Matches a data member of the enclosing `cxx.type`.
    ///
    /// - `name`: the member's name.
    /// - `set_value`: its default member initialiser.
    /// - `insert_before`: members inserted on lines before it.
    /// - `insert_after`: members inserted on lines after it.
    /// - `drop_const`: drops `const` from it.
    /// - `remove`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.type(
    ///     "TranslateBubbleView",
    ///     # Brave's subclass sets the model itself.
    ///     cxx.field("model_", drop_const = True),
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
    /// - `drop_final`: drops `final`, so it can be subclassed.
    /// - `change_base`: a dict mapping base classes to their replacements.
    /// - `remove`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Brave's subclass reuses the name and reaches its privates.
    /// cxx.type(
    ///     "TestLauncher",
    ///     # The subclass overrides it.
    ///     cxx.method("OnTestFinished", make_virtual = True),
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
    /// - `drop_final`: drops `final`, so it can be subclassed.
    /// - `change_base`: a dict mapping base classes to their replacements.
    /// - `remove`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Brave's subclass extends the parameters.
    /// cxx.struct("CreateParams", drop_final = True)
    /// ```
    ///
    /// ```cpp upstream
    /// struct CreateParams final {
    ///   bool incognito = false;
    /// };
    /// ```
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
    /// - `drop_final`: drops `final`, so it can be subclassed.
    /// - `change_base`: a dict mapping base classes to their replacements.
    /// - `remove`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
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
        declare(eval, Kind::Name, name, vec![Action::Rename(rename.to_owned())], &[])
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
    /// - `move_out`: moves it, with the comments above it, out of its namespace
    ///   to just after it.
    /// - `remove`: removes its lines, with the comments directly above them.
    /// - `rename`: renames it, and every code token of its name in the file.
    /// - `disable`: keeps it but leaves it out of the build, within `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    /// - `before_return`: statements inserted before each `return` of its body,
    ///   those of lambdas aside.
    ///
    /// Examples:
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

    /// The `BASE_FEATURE` defining a feature.
    ///
    /// Matches the `BASE_FEATURE` of `name`, and known wrapper macros, at the
    /// top level, in a namespace or in a preprocessor branch.
    ///
    /// - `name`: the feature's C++ name, e.g. `kChromeLabs`.
    /// - `set_default`: overrides its default state, e.g.
    ///   `"base::FEATURE_DISABLED_BY_DEFAULT"`, making it a
    ///   `BASE_OVERRIDDEN_FEATURE`.
    /// - `expect`: how many definitions `set_default` sets, one per `#if`
    ///   branch.
    /// - `remove`: removes its definition's lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Brave turns the feature off.
    /// cxx.feature("kChromeLabs", set_default = "base::FEATURE_DISABLED_BY_DEFAULT")
    /// ```
    ///
    /// ```cpp upstream
    /// BASE_FEATURE(kChromeLabs, base::FEATURE_ENABLED_BY_DEFAULT);
    /// ```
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
    /// - `remove`: removes its lines.
    ///
    /// Examples:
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

    /// A member function declared in the enclosing type.
    ///
    /// Matches the declaration of `name` in the enclosing `cxx.type`;
    /// `signature` picks an overload, or `expect` covers several.
    ///
    /// - `name`: the method's name; a destructor's is `"~Foo"`.
    /// - `signature`: its parameters' types, names and defaults aside, to pick
    ///   an overload.
    /// - `make_virtual`: makes it virtual.
    /// - `expect`: how many overloads `make_virtual` changes.
    /// - `drop_const`: drops its `const`.
    /// - `remove`: removes its lines.
    /// - `rename`: renames it, and every code token of its name in the file,
    ///   members' uses included.
    /// - `disable`: keeps it but leaves it out of the build, within `#if 0`.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.type(
    ///     "TabStripModel",
    ///     # BraveTabStripModel overrides it.
    ///     cxx.method("SelectNextTab", make_virtual = True),
    ///     # Brave's override takes the flags.
    ///     cxx.method("Navigate", signature = "const GURL&, int", make_virtual = True),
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

    /// A constructor declared in the enclosing type.
    ///
    /// Matches a constructor declared in the enclosing `cxx.type`; `nth` picks
    /// one of several. Out of line, a constructor is
    /// `cxx.function("Foo::Foo")`.
    ///
    /// - `nth`: which of several constructors, counting from 1.
    /// - `remove`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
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

    /// The destructor declared in the enclosing type.
    ///
    /// Matches the destructor declared in the enclosing `cxx.type`. Out of
    /// line, it is `cxx.function("Foo::~Foo")`.
    ///
    /// - `make_virtual`: makes it virtual, for a subclass.
    /// - `remove`: removes its lines.
    /// - `wrap`: a guard, `preprocessor_if(...)`, its lines are surrounded
    ///   with.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.type(
    ///     "DraggingTabsSession",
    ///     # Brave's subclass is deleted through the base.
    ///     cxx.destructor(make_virtual = True),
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

    /// An access section of the enclosing type.
    ///
    /// Matches the first `public:`, `protected:` or `private:` of the
    /// enclosing `cxx.type`. A protected section it lacks is created before
    /// the private one.
    ///
    /// - `access`: `"public"`, `"protected"` or `"private"`.
    /// - `prepend`: members inserted at the start of the section.
    /// - `append`: members inserted at its end, one block or a list of them,
    ///   before the next section or the closing brace.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.type(
    ///     "TestLauncher",
    ///     # The hook BraveTestLauncher implements.
    ///     cxx.section("protected", prepend = "virtual void OnBraveTestFinished() {}"),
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
    /// The file as text, for a file with no grammar, or code no grammar
    /// reaches.
    ///
    /// Binds the whole file. `text.line` and `text.region` scopes, regexes and
    /// the shared children such as `replace_token` and `insert_after` nest in
    /// it.
    ///
    /// - `prepend`: code, as lines at the top of the file.
    /// - `append`: code, as lines at the end of the file.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Exempt Brave's vendored code from the unsafe-buffers checks.
    /// text.file(append = snippet("""
    ///
    ///     -brave/third_party/argon2/
    ///     -brave/third_party/bip39wally-core-native/
    /// """))
    /// ```
    ///
    /// ```text upstream
    /// -third_party/abseil-cpp/
    /// -third_party/boringssl/
    /// ```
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
    ///
    /// Matches each line whose text, its whitespace collapsed, is `text`; it
    /// must match once, or `nth` picks one.
    ///
    /// - `text`: the line's text.
    /// - `insert_before`: code, as lines before the line, at its indentation.
    /// - `insert_after`: code, as lines after the line, at its indentation.
    /// - `replace`: code replacing the line, at its indentation.
    /// - `remove`: removes the line.
    /// - `nth`: which of the matching lines, from 1.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Brave's paths come first.
    /// text.line("-third_party/abseil-cpp/", insert_before = "-brave/third_party/argon2/")
    /// ```
    ///
    /// ```text upstream
    /// -third_party/abseil-cpp/
    /// -third_party/boringssl/
    /// ```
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

    /// The lines from one holding `start` to the next holding `end`.
    ///
    /// Matches from the line holding `start` to the next line holding `end`
    /// within the enclosing scope. `text.line` scopes, regexes and the shared
    /// children nest in it.
    ///
    /// - `start`: text the region's first line holds.
    /// - `end`: text its last line holds.
    /// - `prepend`: code, as lines after the first line.
    /// - `append`: code, as lines before the last line, at the indentation of
    ///   the lines within.
    /// - `remove`: removes the region's lines.
    /// - `nth`: which of the matching regions, from 1.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Ignore Brave's vendored crates.
    /// text.region(
    ///     "ignore = [",
    ///     "]",
    ///     append = snippet("""
    ///         "brave/third_party/",
    ///         "brave/tools/crates/vendor/",
    ///     """),
    /// )
    /// ```
    ///
    /// ```text upstream
    /// edition = "2024"
    ///
    /// ignore = [
    ///   "third_party/rust/",
    ///   "tools/crates/vendor/",
    /// ]
    /// ```
    ///
    /// ```python
    /// text.region(
    ///     "#if !BUILDFLAG(IS_ANDROID)",
    ///     "#endif",
    ///     # Make PRODUCT_VERSION available on Android too.
    ///     text.line("#if !BUILDFLAG(IS_ANDROID)", remove = True),
    ///     # Its closing directive goes with it.
    ///     text.line("#endif", remove = True),
    /// )
    /// ```
    ///
    /// ```text upstream
    /// #define PRODUCT_NAME "@PRODUCT_FULLNAME@"
    /// #if !BUILDFLAG(IS_ANDROID)
    /// #define PRODUCT_VERSION "@MAJOR@.@MINOR@.@BUILD@.@PATCH@"
    /// #endif
    /// ```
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
    /// A regular expression, for `re.match` or an anchor.
    ///
    /// Written in the syntax of Rust's `regex` crate, or with `fancy`, of
    /// `fancy-regex`, for lookaround and backreferences. It is compiled when
    /// the plaster is evaluated, so an invalid one fails with its location.
    ///
    /// - `source`: the regular expression.
    /// - `dotall`: whether `.` also matches a line break.
    /// - `multiline`: whether `^` and `$` match at each line's start and end.
    /// - `fancy`: whether to use `fancy-regex`, for lookaround or
    ///   backreferences.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Show brave:// for internal tab URLs.
    /// re.match(re.pattern(r"(document\.createTextNode\(')chrome://('\))"), replace = "${1}brave://${2}")
    /// ```
    ///
    /// ```cpp upstream
    /// void Show() {
    ///   ShowText("document.createTextNode('chrome://')");
    /// }
    /// ```
    fn pattern(
        #[starlark(require = pos)] source: &str,
        #[starlark(require = named, default = false)] dotall: bool,
        #[starlark(require = named, default = false)] multiline: bool,
        #[starlark(require = named, default = false)] fancy: bool,
    ) -> anyhow::Result<PatternValue> {
        checked(Pattern { source: source.to_owned(), dotall, multiline, fancy })
    }

    /// A regular expression matching `text` exactly.
    ///
    /// The text is escaped, so it matches only itself.
    ///
    /// - `text`: the text to match.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Use Brave's bundle identifier for the nightly channel.
    /// re.match(
    ///     re.literal('MAC_BROWSER_BUNDLE_IDENTIFIER_STRING ".canary"'),
    ///     replace = 'MAC_BROWSER_BUNDLE_IDENTIFIER_STRING ".nightly"',
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// #define BUNDLE_ID MAC_BROWSER_BUNDLE_IDENTIFIER_STRING ".canary"
    /// ```
    fn literal(#[starlark(require = pos)] text: &str) -> anyhow::Result<PatternValue> {
        checked(Pattern {
            source: regex::escape(text),
            dotall: false,
            multiline: false,
            fancy: false,
        })
    }

    /// Replaces each match of a pattern within the enclosing scope.
    ///
    /// The fallback when no scope or action expresses the edit: it searches
    /// only its scope's pristine text, or the whole file at the top level, so
    /// scoping it in the narrowest scope keeps it from matching elsewhere.
    ///
    /// - `pattern`: what to match, `re.pattern(...)` or `re.literal(...)`.
    /// - `replace`: the replacement, with `${1}` or `$name` expanded to the
    ///   match's groups and `$$` for a dollar sign.
    /// - `expect`: how many matches there must be, a count or `"1+"`; once if
    ///   not given.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.function(
    ///     "GetTopLevelRoute",
    ///     # Brave's top level route is GET_STARTED.
    ///     re.match(re.literal("routes.PEOPLE;"), replace = "routes.GET_STARTED;"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// Route GetTopLevelRoute() {
    ///   return routes.PEOPLE;
    /// }
    /// ```
    ///
    /// ```python
    /// # Every `return` of the helper reports to Brave.
    /// re.match(re.pattern(r"return (\w+);"), replace = "return brave::Report(${1});", expect = "1+")
    /// ```
    ///
    /// ```cpp upstream
    /// int Count(const List& list) {
    ///   if (list.empty()) {
    ///     return none;
    ///   }
    ///   return total;
    /// }
    /// ```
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
    /// A GN target, by the name it is declared with.
    ///
    /// Matches the body of the call declaring the target,
    /// `source_set("browser")` or `component(target_name)` inside a template,
    /// outside templates anywhere in the file and inside a `gn.template` only
    /// there. `gn.condition` scopes nest in it for its `if` blocks, and regexes
    /// for its body's text.
    ///
    /// - `name`: the name the target is declared with, as a string or an
    ///   expression such as `target_name`.
    /// - `type`: the call declaring it, e.g. `"source_set"`, which tells apart
    ///   targets of one name.
    /// - `add`: maps lists to a GN expression, or a list of them, each appended
    ///   with `+=` after the list's assignment, or as a new assignment.
    /// - `extend`: as `add`, at the end of the body, for a list the target does
    ///   not assign, such as one `set_defaults` defines.
    /// - `insert`: maps lists to a label, or a list of them, each placed in the
    ///   list literal where `gn format` sorts it, or in a new assignment where
    ///   the style guide orders it.
    /// - `set`: maps attributes to their values, bools, ints, strings or lists
    ///   of them, replacing any assignment.
    /// - `remove`: an attribute, or a list of them, whose assignments are
    ///   removed.
    /// - `append`: code, or a list of blocks, closing the body.
    /// - `retype`: declares the target with another call, e.g. `"component"`.
    /// - `wrap`: a guard, `gn_if(...)`, surrounding the target.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Depend on Brave's additions to the browser.
    /// gn.target("browser", add = {"deps": "brave_browser_deps"})
    /// ```
    ///
    /// ```gn upstream
    /// source_set("browser") {
    ///   sources = [ "browser.cc" ]
    ///   deps = [ "//base" ]
    /// }
    /// ```
    ///
    /// ```python
    /// # Keep Brave's public dependency sorted among upstream's.
    /// gn.target(
    ///     "browser",
    ///     # Brave's Android-only dependencies.
    ///     gn.condition("is_android", add = {"deps": "brave_android_deps"}),
    ///     insert = {"public_deps": "//brave/browser:core"},
    /// )
    /// ```
    ///
    /// ```gn upstream
    /// source_set("browser") {
    ///   sources = [ "browser.cc" ]
    ///   public_deps = [
    ///     "//base",
    ///     "//components/prefs",
    ///   ]
    ///   deps = [ "//ui/base" ]
    ///   if (is_android) {
    ///     deps += [ "//chrome/android:base" ]
    ///   }
    /// }
    /// ```
    ///
    /// ```python
    /// # Build the common permissions code as a component.
    /// gn.target("permissions_common", type = "source_set", retype = "component")
    /// ```
    ///
    /// ```gn upstream
    /// source_set("permissions_common") {
    ///   sources = [ "permission_util.cc" ]
    /// }
    /// ```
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
    ///
    /// Matches the template's body. `gn.target` scopes nest in it for the
    /// targets it declares, usually named `target_name`, and `gn.condition`
    /// scopes and regexes for its body.
    ///
    /// - `name`: the template's name, as `template()` declares it.
    /// - `remove`: removes the template, with the comments directly above it.
    /// - `wrap`: a guard, `gn_if(...)`, surrounding the template.
    ///
    /// Examples:
    ///
    /// ```python
    /// gn.template(
    ///     "generate_mini_installer",
    ///     gn.target(
    ///         "target_name",
    ///         # Let callers add deps to the installer.
    ///         gn.condition("defined(invoker.extra_deps)", add = {"deps": "invoker.extra_deps"}),
    ///         type = "executable",
    ///     ),
    /// )
    /// ```
    ///
    /// ```gn upstream
    /// template("generate_mini_installer") {
    ///   executable(target_name) {
    ///     sources = [ "mini_installer.cc" ]
    ///     deps = [ ":lib" ]
    ///     if (defined(invoker.extra_deps)) {
    ///       sources += [ "extra.cc" ]
    ///     }
    ///   }
    /// }
    /// ```
    ///
    /// ```python
    /// # Brave has no Chrome Labs bundles.
    /// gn.template("chrome_labs_bundle", remove = True)
    /// ```
    ///
    /// ```gn upstream
    /// template("chrome_labs_bundle") {
    ///   bundle_data(target_name) {
    ///     sources = invoker.sources
    ///   }
    /// }
    ///
    /// source_set("browser") {
    ///   sources = [ "browser.cc" ]
    /// }
    /// ```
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

    /// An `if` block, by its condition, whitespace aside.
    ///
    /// Directly in the enclosing `gn.target`, it is one of the target's own
    /// blocks, created after the list's assignment when the target has none and
    /// `add` needs it. At the top level, or in a `gn.template` or another
    /// condition, it is any `if` within it. Regexes nest in it for its block.
    ///
    /// - `condition`: the condition, as written between the parentheses.
    /// - `add`: maps lists to a GN expression, or a list of them, appended at
    ///   the end of a target's block.
    /// - `set_condition`: replaces the condition, in each of `expect` blocks.
    /// - `add_and`: extends the condition with `&& clause`, parenthesising
    ///   either side as precedence needs.
    /// - `add_or`: extends the condition with `|| clause`.
    /// - `expect`: how many blocks `set_condition` sets, a count or `"1+"`.
    /// - `remove`: removes the block, its `if` line with it.
    /// - `wrap`: a guard, `gn_if(...)`, surrounding the block.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Build the Android extension enums with the core.
    /// gn.condition(
    ///     "enable_desktop_android_extensions",
    ///     set_condition = "is_android && enable_extensions_core",
    ///     expect = 2,
    /// )
    /// ```
    ///
    /// ```gn upstream
    /// if (enable_desktop_android_extensions) {
    ///   sources = [ "android_extensions.cc" ]
    /// }
    ///
    /// source_set("enums") {
    ///   if (enable_desktop_android_extensions) {
    ///     sources = [ "extension_enums.cc" ]
    ///   }
    /// }
    /// ```
    ///
    /// ```python
    /// # Leave the mDNS API out on mobile Android.
    /// gn.condition("enable_service_discovery", add_and = "(!is_android || is_desktop_android)")
    /// ```
    ///
    /// ```gn upstream
    /// source_set("api") {
    ///   sources = [ "api.cc" ]
    ///   if (enable_service_discovery) {
    ///     sources += [ "mdns_api.cc" ]
    ///   }
    /// }
    /// ```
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

    /// A list variable the file assigns at the top level.
    ///
    /// Matches the top-level assignment of `name`, or with `imported`, the
    /// file's last `import()`, for a variable an import supplies.
    ///
    /// - `name`: the variable's name.
    /// - `add`: a GN expression, or a list of them, each appended with `+=`
    ///   after the assignment.
    /// - `subtract`: a GN expression, or a list of them, each removed with `-=`
    ///   after the assignment.
    /// - `imported`: whether an import supplies the variable, so values follow
    ///   the last import.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Add Brave's sources and drop upstream's stub.
    /// gn.variable("chrome_java_sources", add = "brave_java_sources", subtract = '[ "Stub.java" ]')
    /// ```
    ///
    /// ```gn upstream
    /// chrome_java_sources = [
    ///   "java/src/org/chromium/chrome/browser/Main.java",
    ///   "Stub.java",
    /// ]
    /// ```
    ///
    /// ```python
    /// # An import supplies `locales`.
    /// gn.variable("locales", add = "brave_locales", imported = True)
    /// ```
    ///
    /// ```gn upstream
    /// import("//build/config/locales.gni")
    ///
    /// source_set("strings") {
    ///   sources = [ "strings.cc" ]
    /// }
    /// ```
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

    /// The file's imports, which `add` extends.
    ///
    /// Imports go above the file's first statement, joining any imports there,
    /// or apart from code by a blank line. An import the file has already is a
    /// conflict.
    ///
    /// - `add`: each `.gni` to import, by its source-absolute path.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Define the Brave source lists.
    /// gn.imports(add = ["//brave/components/permissions/sources.gni"])
    /// ```
    ///
    /// ```gn upstream
    /// import("//build/config/features.gni")
    ///
    /// source_set("permissions") {
    ///   sources = [ "permission_manager.cc" ]
    /// }
    /// ```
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
    /// Loads Brave's override of the file before its `__main__` guard.
    ///
    /// Inserts the code loading Brave's `chromium_src` override of the file:
    /// before its last top-level `if __name__ == '__main__':`, so the override
    /// applies before `main()` runs, or at the end of a file without one. A
    /// file already loading its override is a conflict.
    ///
    /// - `file`: the override to load, a workspace path such as
    ///   `//brave/chromium_src/chrome/installer/mac/signing/pipeline.py`; the
    ///   file's own `chromium_src` counterpart if not given.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Load the Brave chromium_src override.
    /// py.inline_chromium_src_override()
    /// ```
    ///
    /// ```python upstream
    /// def main():
    ///     return 0
    ///
    ///
    /// if __name__ == '__main__':
    ///     sys.exit(main())
    /// ```
    ///
    /// ```python
    /// # Load Brave's override of the signing pipeline.
    /// py.inline_chromium_src_override(file = "//brave/chromium_src/chrome/installer/mac/signing/pipeline.py")
    /// ```
    ///
    /// ```python upstream
    /// def sign_all(config):
    ///     return config
    ///
    ///
    /// if __name__ == '__main__':
    ///     sign_all(None)
    /// ```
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

    /// The file's imports.
    ///
    /// Adds import statements after the last import at the top level of the
    /// file, or ahead of its first statement but a docstring if it has none. An
    /// import already present is a conflict.
    ///
    /// - `add`: an import statement, or a list of them, written in full and
    ///   inserted in order.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Brave's helpers for the signing steps it adds.
    /// py.imports(add = "from signing import brave_steps")
    /// ```
    ///
    /// ```python upstream
    /// import os
    /// from signing import commands
    ///
    ///
    /// def sign_all(config):
    ///     commands.run(config)
    /// ```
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

    /// A class, at the top level or in the enclosing class.
    ///
    /// Matches a class by its name, decorated or not. Methods, nested classes,
    /// code scopes and regexes nest in it.
    ///
    /// - `name`: the class's name.
    /// - `insert_before`: definitions inserted before the class, above its
    ///   decorators and comments, set apart as PEP 8 sets them.
    /// - `insert_after`: definitions inserted after the class.
    /// - `add_decorator`: a decorator added nearest the `class` line, with or
    ///   without its `@`.
    /// - `append`: code inserted at the end of the class body.
    /// - `remove`: removes the class's lines, with the comment lines directly
    ///   above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// ```python
    /// py.type(
    ///     "InstallerConfig",
    ///     # Add `package_and_channel` field to `InstallerConfig`.
    ///     py.assignment("include_setuid_sandbox", insert_after = 'package_and_channel: str = ""'),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// @dataclasses.dataclass
    /// class InstallerConfig:
    ///     channel: str = ""
    ///     include_setuid_sandbox: bool = True
    /// ```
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

    /// A function at the top level of the file.
    ///
    /// Matches a function by its name, decorated or not. Code scopes,
    /// assignments and regexes nest in it.
    ///
    /// - `name`: the function's name.
    /// - `prepend`: code inserted at the start of the body, after its
    ///   docstring.
    /// - `append`: code inserted at the end of the body.
    /// - `insert_before`: definitions inserted before the function, above its
    ///   decorators and comments, set apart by two blank lines.
    /// - `insert_after`: definitions inserted after the function.
    /// - `add_decorator`: a decorator added nearest the `def` line, with or
    ///   without its `@`.
    /// - `remove`: removes the function's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    /// - `before_return`: code inserted on lines before each `return` of the
    ///   body, those of nested functions aside.
    /// - `disable`: comments the function's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// ```python
    /// py.function(
    ///     "gen_changelog",
    ///     # Omit the channel suffix from the changelog doc directory on stable.
    ///     py.statement(
    ///         "gzlog_dir.mkdir(parents=True, exist_ok=True)",
    ///         insert_before = snippet("""
    ///             if config.channel == "stable":
    ///                 gzlog_dir = (config.staging_dir / f"usr/share/doc/{config.info_vars['PACKAGE']}")
    ///         """),
    ///     ),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// def gen_changelog(config):
    ///     gzlog_dir = config.staging_dir / "usr/share/doc"
    ///     gzlog_dir.mkdir(parents=True, exist_ok=True)
    ///     gzlog = gzlog_dir / "changelog.gz"
    /// ```
    ///
    /// ```python
    /// # Flush Brave's logs before each exit code.
    /// py.function("main", before_return = "brave_logging.flush()")
    /// ```
    ///
    /// ```python upstream
    /// def main(args):
    ///     if not args:
    ///         return 1
    ///     run(args)
    ///     return 0
    /// ```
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

    /// A method of the enclosing class.
    ///
    /// Matches a method of the enclosing `py.type` by its name, decorated or
    /// not. A property's getter and setter share a name; `nth` tells them
    /// apart. Code scopes, assignments and regexes nest in it.
    ///
    /// - `name`: the method's name.
    /// - `prepend`: code inserted at the start of the body, after its
    ///   docstring.
    /// - `append`: code inserted at the end of the body.
    /// - `insert_before`: definitions inserted before the method, above its
    ///   decorators and comments, set apart by a blank line.
    /// - `insert_after`: definitions inserted after the method.
    /// - `add_decorator`: a decorator added nearest the `def` line, with or
    ///   without its `@`.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `remove`: removes the method's lines, with the comment lines directly
    ///   above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    /// - `before_return`: code inserted on lines before each `return` of the
    ///   body, those of nested functions aside.
    /// - `disable`: comments the method's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// ```python
    /// py.type(
    ///     "InstallerConfig",
    ///     py.method(
    ///         "get_icon_artifacts",
    ///         # Use Brave's channel icon suffixes for Brave brandings.
    ///         py.condition('self.branding == "google_chrome"', insert_after = 'icon_suffix = BRAVE_ICON_SUFFIXES.get(self.channel, "")'),
    ///     ),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// class InstallerConfig:
    ///     def get_icon_artifacts(self):
    ///         icon_suffix = ""
    ///         if self.branding == "google_chrome":
    ///             if self.channel == "beta":
    ///                 icon_suffix = "_beta"
    ///
    ///         icon_sizes = [16, 24, 32]
    ///         return icon_sizes
    /// ```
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

    /// An assignment, augmented or annotated or not, by its target.
    ///
    /// Matches an assignment by its target as written: at the top level of the
    /// file, or within the enclosing scope. An annotated one's target is its
    /// name alone. `where_element` tells assignments of one target apart by an
    /// element of what they assign; `nth` takes one of several. Its element
    /// arguments edit the list, tuple, set or dict it assigns, comments aside.
    /// Dict keys, entries and regexes nest in it.
    ///
    /// - `name`: the target as written, e.g. `cmd` or `self.channel`.
    /// - `where_element`: an element, as written, of the list, tuple, set or
    ///   dict the assignment must assign.
    /// - `set`: an expression replacing the value assigned.
    /// - `prepend_element`: an element, or a list of them, added at the start,
    ///   ahead of the comments opening the list, as those describe its first
    ///   elements.
    /// - `append_element`: an element, or a list of them, added after the last,
    ///   in the list's trailing comma style.
    /// - `remove_element`: an element, or a list of them, removed by their
    ///   text, whitespace aside.
    /// - `replace_element`: a dict mapping elements to the elements replacing
    ///   them.
    /// - `insert_before`: statements inserted before the assignment's
    ///   statement.
    /// - `insert_after`: statements inserted after it.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `remove`: removes the assignment's lines, with the comment lines
    ///   directly above them.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Ignore d8/r8 warnings coming from Brave classes.
    /// py.assignment("DEFAULT_IGNORE_WARNINGS", prepend_element = "r'.Brave'")
    /// ```
    ///
    /// ```python upstream
    /// DEFAULT_IGNORE_WARNINGS = (
    ///     # Warnings from R8's version check.
    ///     r'Running R8 version main',
    /// )
    /// ```
    ///
    /// ```python
    /// py.function(
    ///     "_OptimizeWithR8",
    ///     # Never pass --map-id-template to R8.
    ///     py.assignment("cmd", where_element = "'--map-id-template'", remove_element = [
    ///         "'--map-id-template'",
    ///         "f'{options.source_file} ({options.package_name})'",
    ///     ]),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// def _OptimizeWithR8(options):
    ///     cmd = [
    ///         'r8',
    ///         '--map-id-template',
    ///         f'{options.source_file} ({options.package_name})',
    ///         '--source-file-template',
    ///         options.source_file,
    ///     ]
    ///     return cmd
    /// ```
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

    /// A call within the enclosing scope, by its callee as written.
    ///
    /// Matches calls by their callee, e.g. `parser.add_option`, whitespace
    /// aside: anywhere in the file at the top level, or within the enclosing
    /// scope. `where_arg` tells calls of one callee apart; `nth` takes one of
    /// several. Dict keys, entries and regexes nest in it.
    ///
    /// - `callee`: the callee as written, e.g. `parser.add_option`.
    /// - `where_arg`: an argument, as written, the call must have.
    /// - `add_argument`: an argument added after the last, or at
    ///   `argument_position`.
    /// - `replace_callee`: a callee calling instead, with the same arguments.
    /// - `insert_before`: statements inserted before the statement holding the
    ///   call.
    /// - `insert_after`: statements inserted after the statement holding the
    ///   call.
    /// - `remove`: removes the statement holding the call. It takes no other
    ///   action.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `disable`: comments the call's statement's lines out, keeping their
    ///   text.
    /// - `argument_position`: the position, counting from 0, at which
    ///   `add_argument` inserts its argument, instead of after the last.
    ///
    /// Examples:
    ///
    /// ```python
    /// py.function(
    ///     "_ParseOptions",
    ///     # Add `--skip_signing` CLI option for Brave installer builds.
    ///     py.call("parser.add_option", where_arg = "'-v'", insert_after = "parser.add_option('--skip_signing', action='store_true', default=False)"),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// def _ParseOptions():
    ///     parser = optparse.OptionParser()
    ///     parser.add_option(
    ///         '-v', '--verbose', action='store_true', dest='verbose', default=False
    ///     )
    ///     return parser.parse_args()
    /// ```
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

    /// A key of a dict literal within the enclosing scope.
    ///
    /// Matches a pair of a dict literal by its key, quoted or not: anywhere in
    /// the file at the top level, or within the enclosing scope. `DEPS`,
    /// `resource_ids.spec` and `.pyl` files are dict literals. Its element
    /// arguments edit the list its value is. Dict keys, entries and regexes
    /// nest in it.
    ///
    /// - `key`: the key, without quotes.
    /// - `set`: an expression replacing the key's value.
    /// - `append_element`: an element, or a list of them, added after the last
    ///   of the value's list.
    /// - `remove_element`: an element, or a list of them, removed from the
    ///   value's list by their text.
    /// - `replace_element`: a dict mapping elements of the value's list to the
    ///   elements replacing them.
    /// - `insert_after`: an entry, `key: value`, or a list of them, added after
    ///   the key; their later lines take the key's indentation.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `remove`: removes the key, with its value and the comma after it.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Register brave_strings.grd alongside chromium_strings.grd.
    /// py.dict_key("chrome/app/chromium_strings.grd", insert_after = [
    ///     '"chrome/app/brave_strings.grd": {\n  "messages": [800],\n}',
    /// ])
    /// ```
    ///
    /// ```python upstream
    /// {
    ///   "chrome/app/chromium_strings.grd": {
    ///     "messages": [800],
    ///   },
    ///   "chrome/app/generated_resources.grd": {
    ///     "messages": [1000],
    ///   },
    /// }
    /// ```
    ///
    /// ```python
    /// py.dict_key(
    ///     "<(SHARED_INTERMEDIATE_DIR)/chrome/browser/resources/history/resources.grd",
    ///     # Grow the reserved id range, since Brave adds its own includes.
    ///     py.dict_key("sizes", py.dict_key("includes", replace_element = {"60": "63"})),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// {
    ///   "<(SHARED_INTERMEDIATE_DIR)/chrome/browser/resources/history/resources.grd": {
    ///     "META": {"sizes": {"includes": [60]}},
    ///     "includes": [4040],
    ///   },
    /// }
    /// ```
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

    /// A dict literal in a list, by the value of its `name` key.
    ///
    /// Matches a dict, an element of a list or tuple within the enclosing
    /// scope, whose `key`, `'name'` unless given, has the value `name`: a
    /// `DEPS` hook, for one. Dict keys and regexes nest in it.
    ///
    /// - `name`: the value the dict's key has, without quotes.
    /// - `key`: the key whose value tells the dicts apart; `name` if not given.
    /// - `remove`: removes the dict, with the comma after it.
    ///
    /// Examples:
    ///
    /// ```python
    /// py.assignment(
    ///     "hooks",
    ///     py.entry(
    ///         "mac_toolchain",
    ///         # Disable the mac_toolchain hook: Brave downloads its own toolchain.
    ///         py.dict_key("condition", set = "'False'"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// hooks = [
    ///   {
    ///     'name': 'mac_toolchain',
    ///     'pattern': '.',
    ///     'condition': 'checkout_mac',
    ///   },
    /// ]
    /// ```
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

    /// An `if` within the enclosing scope, by its condition.
    ///
    /// Matches an `if` by its condition, whitespace aside: anywhere in the file
    /// at the top level, or within the enclosing scope. `nth` takes one of
    /// several. Code scopes and regexes nest in it.
    ///
    /// - `expr`: the condition as written.
    /// - `add_or`: an expression the condition is extended with, as `or expr`,
    ///   parenthesising either side that would bind differently.
    /// - `add_and`: an expression the condition is extended with, as `and
    ///   expr`, likewise.
    /// - `prepend`: statements inserted at the start of its branch.
    /// - `insert_before`: statements inserted before the `if`.
    /// - `insert_after`: statements inserted after the whole `if`, at its
    ///   indentation.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `remove`: removes the `if`'s lines, with the comment lines directly
    ///   above them.
    /// - `disable`: comments the `if`'s lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// ```python
    /// py.type(
    ///     "InstallerConfig",
    ///     py.method(
    ///         "get_icon_artifacts",
    ///         # Use Brave's channel icon suffixes for Brave brandings.
    ///         py.condition('self.branding == "google_chrome"', insert_after = 'icon_suffix = BRAVE_ICON_SUFFIXES.get(self.channel, "")'),
    ///     ),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// class InstallerConfig:
    ///     def get_icon_artifacts(self):
    ///         icon_suffix = ""
    ///         if self.branding == "google_chrome":
    ///             if self.channel == "beta":
    ///                 icon_suffix = "_beta"
    ///
    ///         icon_sizes = [16, 24, 32]
    ///         return icon_sizes
    /// ```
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

    /// The file's `if __name__ == '__main__':`.
    ///
    /// Matches the top-level `__main__` guard, either way round and possibly
    /// parenthesised. Code scopes and regexes nest in it.
    ///
    /// - `prepend`: statements inserted at the start of its branch.
    /// - `insert_before`: code inserted above the guard.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Set up Brave's environment before main runs.
    /// py.main_guard(prepend = "brave_utils.setup()")
    /// ```
    ///
    /// ```python upstream
    /// def main():
    ///     return 0
    ///
    ///
    /// if __name__ == '__main__':
    ///     sys.exit(main())
    /// ```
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

    /// A statement within the enclosing scope, by its text or its start.
    ///
    /// Matches a statement whose text starts with `text`, whitespace aside:
    /// anywhere in the file at the top level, or within the enclosing scope.
    /// `nth` takes one of several. Code scopes and regexes nest in it.
    ///
    /// - `text`: the statement's text, or the start of it.
    /// - `insert_before`: statements inserted before it, at its indentation.
    /// - `insert_after`: statements inserted after it.
    /// - `replace`: code replacing the statement.
    /// - `remove`: removes the statement's lines, with the comment lines
    ///   directly above them.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `disable`: comments the statement's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// ```python
    /// py.function(
    ///     "gen_changelog",
    ///     # Omit the channel suffix from the changelog doc directory on stable.
    ///     py.statement(
    ///         "gzlog_dir.mkdir(parents=True, exist_ok=True)",
    ///         insert_before = snippet("""
    ///             if config.channel == "stable":
    ///                 gzlog_dir = (config.staging_dir / f"usr/share/doc/{config.info_vars['PACKAGE']}")
    ///         """),
    ///     ),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// def gen_changelog(config):
    ///     gzlog_dir = config.staging_dir / "usr/share/doc"
    ///     gzlog_dir.mkdir(parents=True, exist_ok=True)
    ///     gzlog = gzlog_dir / "changelog.gz"
    /// ```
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
    /// The file's import statements.
    ///
    /// Adds imports to a TypeScript file: whole statements above its first
    /// statement, joining an import block or set apart from code by a blank
    /// line, and names joining the named imports from a module.
    ///
    /// - `add`: an import statement, or a list of them, written in full and
    ///   inserted in order. An import already present is a conflict.
    /// - `add_named`: a dict mapping each module to a name, or a list of names,
    ///   added to its `{...}` named imports; a module not imported yet gets an
    ///   import statement of its own.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Load Brave's routes so the router can add Brave's sections.
    /// ts.imports(add = "import addBraveRoutes from './brave_routes.js';")
    /// ```
    ///
    /// ```ts upstream
    /// import {Route, Router} from './router.js';
    ///
    /// export function createRoutes() {}
    /// ```
    ///
    /// ```python
    /// # Import Lit's empty template value for the custom image row.
    /// ts.imports(add_named = {"//resources/lit/v3_0/lit.rollup.js": "nothing"})
    /// ```
    ///
    /// ```ts upstream
    /// import {html} from '//resources/lit/v3_0/lit.rollup.js';
    ///
    /// export function getHtml() {
    ///   return html`<div></div>`;
    /// }
    /// ```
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

    /// A class, at the top level of the file, exported or not.
    ///
    /// Matches a class or abstract class by its name. Methods, the `static get
    /// properties()` object, code scopes and regexes nest in it.
    ///
    /// - `name`: the class's name, e.g. `SettingsSyncControlsElement`.
    /// - `add_members`: a member, or a list of them, written in full: added
    ///   after the member `after` names, or at the end of the class body. A
    ///   blank line a member opens with sets it apart.
    /// - `after`: the name of the member `add_members` goes after.
    /// - `remove`: removes the class's lines, with the comment lines directly
    ///   above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// ```python
    /// ts.type(
    ///     "TabSearchItemElement",
    ///     ts.method(
    ///         "dataChanged_",
    ///         # Display the brave:// scheme instead of chrome:// for internal tabs.
    ///         re.match(re.pattern(r"(document\.createTextNode\(')chrome://('\))"), replace = "${1}brave://${2}"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export class TabSearchItemElement extends CrLitElement {
    ///   private dataChanged_() {
    ///     if (protocol === 'chrome:') {
    ///       this.$.secondaryTextInner.prepend(document.createTextNode('chrome://'));
    ///     }
    ///   }
    /// }
    /// ```
    ///
    /// ```python
    /// # A handler for Brave's toggle, at the end of the class.
    /// ts.type(
    ///     "SyncControlsElement",
    ///     add_members = [snippet("""
    ///
    ///         private onAiChatToggle_() {
    ///           this.syncPrefs!.aiChatSynced = !this.syncPrefs!.aiChatSynced;
    ///         }
    ///     """)],
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export class SyncControlsElement extends CrLitElement {
    ///   static override get properties() {
    ///     return {syncPrefs: {type: Object}};
    ///   }
    ///
    ///   protected onSyncAllChange_() {
    ///     this.syncPrefs!.syncAllDataTypes = true;
    ///   }
    /// }
    /// ```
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

    /// An interface, at the top level of the file, exported or not.
    ///
    /// Matches an interface by its name, to add members to it.
    ///
    /// - `name`: the interface's name, e.g. `SyncPrefs`.
    /// - `add_members`: a member, or a list of them, written in full with their
    ///   `;`, added after the member `after` names, or at the end of the
    ///   interface. One of `add_members`, `remove` and `rename` is given.
    /// - `after`: the name of the member `add_members` goes after.
    /// - `remove`: removes the interface's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Add the AI Chat flags to SyncPrefs, alongside the other data types'.
    /// ts.interface(
    ///     "SyncPrefs",
    ///     add_members = [
    ///         "aiChatManaged: boolean;",
    ///         "aiChatRegistered: boolean;",
    ///         "aiChatSynced: boolean;",
    ///     ],
    ///     after = "wifiConfigurationsSynced",
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export interface SyncPrefs {
    ///   typedUrlsSynced: boolean;
    ///   wifiConfigurationsSynced: boolean;
    ///   explicitPassphraseTime?: string;
    /// }
    /// ```
    #[allow(clippy::too_many_arguments)]
    fn interface<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] add_members: Option<Value<'v>>,
        #[starlark(require = named)] after: Option<&str>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let mut actions = ts_members_action("ts.interface", add_members, after)?;
        actions.extend(shared_actions("ts.interface", remove, rename, false, None, None)?);
        if actions.is_empty() {
            bail!("ts.interface: none of `add_members`, `remove` and `rename` given");
        }
        declare(eval, Kind::TsInterface, name, actions, &[])
    }

    /// A method of the enclosing class, a getter or a static one among them.
    ///
    /// Matches a method of the enclosing `ts.type` by its name. A getter and
    /// its setter share a name; `nth` tells them apart. Code scopes, object
    /// keys and regexes nest in it.
    ///
    /// - `name`: the method's name, e.g. `connectedCallback`.
    /// - `prepend`: code inserted at the start of the body.
    /// - `append`: code inserted at the end of the body.
    /// - `insert_before`: members inserted before the method, above its doc
    ///   comment, at its indentation.
    /// - `insert_after`: members inserted after the method.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `remove`: removes the method's lines, with the comment lines directly
    ///   above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    /// - `before_return`: code inserted on lines before each `return` of the
    ///   body, those of nested functions and arrow functions aside. A `return`
    ///   sharing its line, or held by an `if` or `else` without braces, is a
    ///   conflict.
    /// - `disable`: comments the method's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// ```python
    /// ts.type(
    ///     "SettingsSyncControlsElement",
    ///     # Let toggles follow "Sync everything" when there is no sync status.
    ///     ts.method(
    ///         "disableTypeCheckBox_",
    ///         prepend = snippet("""
    ///             if (!this.syncStatus || !this.syncPrefs) {
    ///               return !!this.syncPrefs?.syncAllDataTypes;
    ///             }
    ///         """),
    ///     ),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export class SettingsSyncControlsElement extends CrLitElement {
    ///   protected disableTypeCheckBox_(dataTypeManaged: boolean): boolean {
    ///     if (dataTypeManaged) {
    ///       return true;
    ///     }
    ///     return false;
    ///   }
    /// }
    /// ```
    ///
    /// ```python
    /// ts.type(
    ///     "SettingsScreen",
    ///     # Hide the Account settings section.
    ///     ts.method(
    ///         "isSettingVisible",
    ///         prepend = snippet("""
    ///             if (setting.uiDescriptor.category === Common.Settings.SettingCategory.ACCOUNT) {
    ///               return false;
    ///             }
    ///         """),
    ///     ),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export class SettingsScreen extends UI.Widget.VBox {
    ///   static isSettingVisible(setting: Setting): boolean {
    ///     return setting.visible;
    ///   }
    /// }
    /// ```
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

    /// The object the enclosing class's `static get properties()` returns.
    ///
    /// Matches the object a Polymer `static get properties()` or a Lit `static
    /// override get properties()` returns, in the enclosing `ts.type`. Object
    /// keys and regexes nest in it.
    ///
    /// - `add`: a dict mapping each property's name to its declaration, added
    ///   after the last property.
    ///
    /// Examples:
    ///
    /// ```python
    /// ts.type(
    ///     "SettingsSyncControlsElement",
    ///     # Declare the AI Chat sync toggle's reactive properties.
    ///     ts.properties(add = {
    ///         "isAiChatSyncEnabled_": "{type: Boolean}",
    ///         "aiChatCheckboxLabel_": "{type: String}",
    ///     }),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export class SettingsSyncControlsElement extends CrLitElement {
    ///   static override get properties() {
    ///     return {
    ///       syncPrefs: {type: Object},
    ///     };
    ///   }
    /// }
    /// ```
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

    /// An enum, at the top level of the file, exported or not.
    ///
    /// Matches an enum by its name, to add entries after its last, in its
    /// trailing comma style.
    ///
    /// - `name`: the enum's name, e.g. `UserSelectableType`.
    /// - `add_entries`: an entry, `NAME` or `NAME = value`, or a list of them,
    ///   added after the last entry. One of `add_entries`, `remove` and
    ///   `rename` is given.
    /// - `remove`: removes the enum's lines, with the comment lines directly
    ///   above them. A removed enum takes nothing else, so it cannot be
    ///   combined with `add_entries`.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Append AI_CHAT, mirroring the C++ UserSelectableType.
    /// ts.enum("UserSelectableType", add_entries = ["AI_CHAT = 14"])
    /// ```
    ///
    /// ```ts upstream
    /// export enum UserSelectableType {
    ///   BOOKMARKS = 0,
    ///   PREFERENCES = 1,
    ///   COOKIES = 13
    /// }
    /// ```
    #[allow(clippy::too_many_arguments)]
    fn r#enum<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named, default = false)] remove: bool,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let entries = entries("ts.enum", add_entries)?;
        let mut actions = match entries.is_empty() {
            true => Vec::new(),
            false => vec![Action::AddEntries { entries, last: None }],
        };
        actions.extend(shared_actions("ts.enum", remove, rename, false, None, None)?);
        if actions.is_empty() {
            bail!("ts.enum: none of `add_entries`, `remove` and `rename` given");
        }
        declare(eval, Kind::TsEnum, name, actions, &[])
    }

    /// A `const`, `let` or `var` declaration within the enclosing scope.
    ///
    /// Matches a variable by the name it declares: anywhere in the file at the
    /// top level, or within the enclosing method, function, call or statement.
    /// Its element arguments edit the array or object it is initialised with.
    /// Object keys and regexes nest in it.
    ///
    /// - `name`: the name the variable declares.
    /// - `append_element`: an element, or a list of them, as written, added
    ///   after the last, in the list's trailing comma style.
    /// - `remove_element`: an element, or a list of them, removed by their
    ///   text, whitespace aside.
    /// - `replace_element`: a dict mapping elements to the elements replacing
    ///   them.
    /// - `remove`: removes the declaration's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Cache aiChatSynced with the other per-type prefs when "Sync All" is on.
    /// ts.variable("syncPrefsIndividualDataTypes", append_element = "'aiChatSynced'")
    /// ```
    ///
    /// ```ts upstream
    /// export const syncPrefsIndividualDataTypes: string[] = [
    ///   'appsSynced',
    ///   'wifiConfigurationsSynced',
    /// ];
    /// ```
    ///
    /// ```python
    /// # Add Brave's site-settings categories to the category default prefs.
    /// ts.variable("CATEGORY_DEFAULT_SYNTHETIC_PREFS", append_element = [
    ///     "'autoplay'",
    ///     "'braveOpenAIChat'",
    /// ])
    /// ```
    ///
    /// ```ts upstream
    /// const CATEGORY_DEFAULT_SYNTHETIC_PREFS: string[] = [
    ///   'ads',
    ///   'ar',
    /// ];
    /// ```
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

    /// A function declaration at the top level of the file, exported or not.
    ///
    /// Matches a function declaration by its name. Code scopes, object keys and
    /// regexes nest in it.
    ///
    /// - `name`: the function's name, e.g. `createRoutes`.
    /// - `prepend`: code inserted at the start of the body.
    /// - `append`: code inserted at the end of the body.
    /// - `remove`: removes the function's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    /// - `before_return`: code inserted on lines before each `return` of the
    ///   body, those of nested functions and arrow functions aside. A `return`
    ///   sharing its line, or held by an `if` or `else` without braces, is a
    ///   conflict.
    /// - `disable`: comments the function's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// ```python
    /// ts.function(
    ///     "createRoutes",
    ///     # Wire Brave's routes into the router `createRoutes()` builds.
    ///     ts.statement("return r as unknown as SettingsRoutes;", insert_before = "addBraveRoutes(r);"),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// function createRoutes(): SettingsRoutes {
    ///   const r: Partial<SettingsRoutes> = {};
    ///   r.BASIC = new Route('/');
    ///   return r as unknown as SettingsRoutes;
    /// }
    /// ```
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

    /// A key of an object literal within the enclosing scope.
    ///
    /// Matches a pair of an object literal by its key, quoted or not: anywhere
    /// in the file at the top level, or within the enclosing scope. Object keys
    /// and regexes nest in it.
    ///
    /// - `key`: the key, without quotes.
    /// - `set`: an expression replacing the key's value.
    /// - `insert_after`: an entry, `key: value`, or a list of them, added after
    ///   the key, in the object's trailing comma style; their later lines take
    ///   the key's indentation.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `remove`: removes the key, with its value and the comma after it.
    ///
    /// Examples:
    ///
    /// ```python
    /// ts.function(
    ///     "getSyncAllPrefs",
    ///     # Add the AI Chat flags to the getSyncAllPrefs() test fixture.
    ///     ts.object_key("wifiConfigurationsSynced", insert_after = [
    ///         "aiChatManaged: false",
    ///         "aiChatRegistered: true",
    ///         "aiChatSynced: true",
    ///     ]),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export function getSyncAllPrefs(): SyncPrefs {
    ///   return {
    ///     typedUrlsSynced: true,
    ///     wifiConfigurationsSynced: true,
    ///   };
    /// }
    /// ```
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

    /// A call within the enclosing scope, by its callee as written.
    ///
    /// Matches calls by their callee, e.g. `customElements.define` or
    /// `this.addEventListener`, whitespace aside: anywhere in the file at the
    /// top level, or within the enclosing scope. `where_arg` tells calls of one
    /// callee apart; `nth` takes one of several. Object keys and regexes nest
    /// in it.
    ///
    /// - `callee`: the callee as written, e.g. `customElements.define`.
    /// - `where_arg`: an argument, as written, the call must have.
    /// - `remove`: removes the statement holding the call. It takes no other
    ///   action.
    /// - `add_argument`: an argument added after the last, or at
    ///   `argument_position`.
    /// - `replace_callee`: a callee calling instead, with the same arguments.
    /// - `insert_before`: statements inserted before the statement holding the
    ///   call.
    /// - `insert_after`: statements inserted after the statement holding the
    ///   call.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `disable`: comments the call's statement's lines out, keeping their
    ///   text.
    /// - `argument_position`: the position, counting from 0, at which
    ///   `add_argument` inserts its argument, instead of after the last.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Leave the element registration to Brave's override.
    /// ts.call("customElements.define", where_arg = "SettingsPeoplePageElement", remove = True)
    /// ```
    ///
    /// ```ts upstream
    /// export class SettingsPeoplePageElement extends CrLitElement {}
    ///
    /// declare global {
    ///   interface HTMLElementTagNameMap {
    ///     'settings-people-page': SettingsPeoplePageElement;
    ///   }
    /// }
    ///
    /// customElements.define(SettingsPeoplePageElement.is, SettingsPeoplePageElement);
    /// ```
    ///
    /// ```python
    /// ts.type(
    ///     "AppElement",
    ///     ts.method(
    ///         "connectedCallback",
    ///         # Listen passively, as Brave's scroll handling expects.
    ///         ts.call("this.addEventListener", add_argument = "{passive: true}"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export class AppElement extends CrLitElement {
    ///   override connectedCallback() {
    ///     super.connectedCallback();
    ///     this.addEventListener('scroll', this.onScroll_);
    ///   }
    /// }
    /// ```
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

    /// A statement within the enclosing scope, by its text or its start.
    ///
    /// Matches a statement whose text starts with `text`, whitespace aside:
    /// anywhere in the file at the top level, or within the enclosing scope.
    /// `nth` takes one of several. Object keys and regexes nest in it.
    ///
    /// - `text`: the statement's text, or the start of it.
    /// - `insert_before`: statements inserted before it, at its indentation.
    /// - `insert_after`: statements inserted after it.
    /// - `replace`: code replacing the statement.
    /// - `remove`: removes the statement's lines, with the comment lines
    ///   directly above them.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `disable`: comments the statement's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// ```python
    /// ts.function(
    ///     "createRoutes",
    ///     # Wire Brave's routes into the router `createRoutes()` builds.
    ///     ts.statement("return r as unknown as SettingsRoutes;", insert_before = "addBraveRoutes(r);"),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// function createRoutes(): SettingsRoutes {
    ///   const r: Partial<SettingsRoutes> = {};
    ///   r.BASIC = new Route('/');
    ///   return r as unknown as SettingsRoutes;
    /// }
    /// ```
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
    /// The entry of a list whose `name` is `name`.
    ///
    /// Matches an object in a list of the file whose `name` field is `name`,
    /// e.g. a Blink runtime enabled feature.
    ///
    /// - `name`: the value of the entry's `name` field.
    /// - `set`: maps fields to JSON5 values, as written, each replacing the
    ///   field's value, or added after the entry's last field.
    /// - `set_runtime_feature_state`: `"enabled"` or `"disabled"`, forcing the
    ///   state of the `base::Feature` the feature generates.
    /// - `remove`: removes the entry, with its comma.
    ///
    /// Examples:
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
    /// ```python
    /// # Brave has no Chrome Labs.
    /// json5.entry("ChromeLabs", remove = True)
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
    /// The file's imports, with names added or removed.
    ///
    /// Binds the file's import block. Each name added is placed where
    /// google-java-format orders it: static imports first, then Android, third
    /// party, Chromium and Java, joining its group or opening one apart by a
    /// blank line. A name already imported, or one removed but not imported, is
    /// a conflict.
    ///
    /// - `add`: a name, or a list of them, to import, as `"org.chromium.Foo"`
    ///   or `"static org.chromium.Foo.bar"`.
    /// - `remove`: a name, or a list of them, whose import is removed, written
    ///   as for `add`.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Brave's feature list holds the flags this file reads.
    /// java.imports(add = ["org.chromium.chrome.browser.flags.BraveFeatureList"])
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar;
    ///
    /// import org.chromium.base.Log;
    /// import org.chromium.chrome.browser.flags.ChromeFeatureList;
    ///
    /// public class ToolbarManager {
    ///     void update() {
    ///         Log.i(TAG, "update");
    ///     }
    /// }
    /// ```
    ///
    /// ```python
    /// # Brave reads its own preferences rather than upstream's helper.
    /// java.imports(
    ///     add = "org.chromium.chrome.browser.preferences.BravePref",
    ///     remove = "org.chromium.chrome.browser.preferences.ChromePreferenceKeys",
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar;
    ///
    /// import org.chromium.base.Log;
    /// import org.chromium.chrome.browser.preferences.ChromePreferenceKeys;
    ///
    /// public class ToolbarManager {
    ///     void update() {
    ///         Log.i(TAG, "update");
    ///     }
    /// }
    /// ```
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

    /// A class, interface, enum, record or annotation type, by its name.
    ///
    /// Binds a type declared at the top level, or within the enclosing type
    /// when nested in a `java.type` or `java.enum`. Its members and code nest
    /// in it: `java.method`, `java.field`, `java.constructor`,
    /// `java.static_block`, `java.annotation`, nested types and the code
    /// scopes.
    ///
    /// - `name`: the type's simple name, as declared.
    /// - `visibility`: its access: `"public"`, `"protected"`, `"private"` or
    ///   `"package"` for none.
    /// - `add_modifiers`: modifiers to add, such as `"abstract"`, placed where
    ///   Java orders them.
    /// - `drop_modifiers`: modifiers to drop, such as `"final"`, so a Brave
    ///   class can extend it.
    /// - `extends`: the class it extends instead, or extends if it extends
    ///   none.
    /// - `add_implements`: an interface, or a list of them, it implements as
    ///   well.
    /// - `prepend`: members inserted at the start of its body.
    /// - `append`: members inserted at the end of its body.
    /// - `add_annotation`: an annotation, or a list of them, added on its own
    ///   line above it, `@` optional.
    /// - `remove_annotation`: the name of an annotation, or a list of them, to
    ///   remove from it.
    /// - `remove`: removes the type, with the comments directly above it.
    /// - `rename`: renames the type and every code token of its name in the
    ///   file.
    ///
    /// Examples:
    ///
    /// ```python
    /// # BraveToolbarManager extends it, so it cannot be final.
    /// java.type("ToolbarManager", drop_modifiers = "final")
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar;
    ///
    /// public final class ToolbarManager {
    ///     void update() {}
    /// }
    /// ```
    ///
    /// ```python
    /// java.type(
    ///     "TileGroup",
    ///     # Track whether a pending tile-data update was user-triggered.
    ///     java.type(
    ///         "PendingChanges",
    ///         prepend = snippet("""
    ///             /** Whether the most recently stored update was user-triggered. */
    ///             public boolean isUserTriggered;
    ///         """),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.suggestions.tile;
    ///
    /// public class TileGroup {
    ///     private static class PendingChanges {
    ///         public boolean dataChanged;
    ///     }
    /// }
    /// ```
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

    /// A method of the enclosing type, by its name.
    ///
    /// Binds a method declared directly in the enclosing `java.type`,
    /// `java.enum` or `java.anonymous`; `params` tells overloads apart. Code
    /// scopes nest in it: statements, calls, conditions, switches and the rest.
    ///
    /// - `name`: the method's name.
    /// - `params`: its parameter types as written, a list such as `["Context",
    ///   "int"]`, for an overloaded method.
    /// - `visibility`: its access: `"public"`, `"protected"`, `"private"` or
    ///   `"package"` for none.
    /// - `add_modifiers`: modifiers to add, placed where Java orders them.
    /// - `drop_modifiers`: modifiers to drop, such as `"final"` or `"static"`.
    /// - `prepend`: statements inserted at the start of its body.
    /// - `append`: statements inserted at the end of its body.
    /// - `add_annotation`: an annotation, or a list of them, added above it,
    ///   `@` optional.
    /// - `remove_annotation`: the name of an annotation, or a list of them, to
    ///   remove from it.
    /// - `rename_to_impl`: renames it, so `wrapper` can take its place; goes
    ///   with `wrapper`.
    /// - `wrapper`: the body of a method of the original's signature, put where
    ///   it was, which calls the renamed one.
    /// - `impl_visibility`: the renamed method's access, if not the original's;
    ///   needs `rename_to_impl`.
    /// - `insert_before`: members inserted before it, at its indentation.
    /// - `insert_after`: members inserted after it, at its indentation.
    /// - `remove`: removes the method, with the comments directly above it.
    /// - `rename`: renames the method and every code token of its name in the
    ///   file.
    /// - `before_return`: statements inserted before each `return` of its body,
    ///   those of nested lambdas and classes aside.
    /// - `disable`: comments the method out, keeping its text.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarManager",
    ///     # BraveToolbarManager overrides it.
    ///     java.method("updateButtonVisibility", visibility = "protected", drop_modifiers = "final"),
    ///     # Brave keeps the home button hidden on the NTP.
    ///     java.method(
    ///         "isHomeButtonEnabled",
    ///         prepend = snippet("""
    ///             if (BraveToolbarManager.isNtp(mActivityTabProvider.get())) {
    ///                 return false;
    ///             }
    ///         """),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar;
    ///
    /// public class ToolbarManager {
    ///     private final void updateButtonVisibility() {
    ///         mHomeButton.setVisibility(View.VISIBLE);
    ///     }
    ///
    ///     boolean isHomeButtonEnabled() {
    ///         return HomepageManager.isHomepageEnabled();
    ///     }
    /// }
    /// ```
    ///
    /// ```python
    /// java.type(
    ///     "AppMenuPropertiesDelegateImpl",
    ///     # Brave filters the menu Chromium builds.
    ///     java.method(
    ///         "buildMenuModelItems",
    ///         params = ["AppMenuDelegate"],
    ///         rename_to_impl = "buildMenuModelItemsChromium",
    ///         wrapper = "return BraveAppMenuPropertiesDelegate.filter(buildMenuModelItemsChromium(delegate));",
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.app.appmenu;
    ///
    /// public class AppMenuPropertiesDelegateImpl {
    ///     public MVCListAdapter.ModelList buildMenuModelItems(AppMenuDelegate delegate) {
    ///         MVCListAdapter.ModelList modelList = new MVCListAdapter.ModelList();
    ///         return modelList;
    ///     }
    /// }
    /// ```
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

    /// A constructor of the enclosing type.
    ///
    /// Binds a constructor declared in the enclosing `java.type` or
    /// `java.enum`; `params` tells several apart. Code inserted at its start
    /// goes after any `super(...)` or `this(...)` call opening it. Code scopes
    /// nest in it.
    ///
    /// - `params`: its parameter types as written, a list such as
    ///   `["Context"]`, for a type with several constructors.
    /// - `visibility`: its access: `"public"`, `"protected"`, `"private"` or
    ///   `"package"` for none.
    /// - `add_modifiers`: modifiers to add, placed where Java orders them.
    /// - `drop_modifiers`: modifiers to drop.
    /// - `prepend`: statements inserted at the start of its body, after any
    ///   `super(...)` or `this(...)`.
    /// - `append`: statements inserted at the end of its body.
    /// - `add_annotation`: an annotation, or a list of them, added above it,
    ///   `@` optional.
    /// - `remove_annotation`: the name of an annotation, or a list of them, to
    ///   remove from it.
    /// - `remove`: removes the constructor, with the comments directly above
    ///   it.
    /// - `before_return`: statements inserted before each `return` of its body.
    /// - `disable`: comments the constructor out, keeping its text.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "BottomBarCoordinator",
    ///     # BraveBottomBarCoordinator constructs it from its own package.
    ///     java.constructor(
    ///         visibility = "protected",
    ///         append = "BraveBottomBarCoordinator.onCreated(this);",
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.ui.bottombar;
    ///
    /// public class BottomBarCoordinator {
    ///     BottomBarCoordinator(Context context) {
    ///         mContext = context;
    ///     }
    /// }
    /// ```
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

    /// A field of the enclosing type, by its name.
    ///
    /// Binds a field declared directly in the enclosing `java.type`,
    /// `java.enum` or `java.anonymous`. Code scopes nest in it, such as
    /// `java.initialiser` for the value it is initialised with.
    ///
    /// - `name`: the field's name.
    /// - `visibility`: its access: `"public"`, `"protected"`, `"private"` or
    ///   `"package"` for none.
    /// - `add_modifiers`: modifiers to add, placed where Java orders them.
    /// - `drop_modifiers`: modifiers to drop, such as `"final"`.
    /// - `set_value`: the value it is initialised with, replacing upstream's or
    ///   added if it has none.
    /// - `add_annotation`: an annotation, or a list of them, added inline
    ///   before it, `@` optional.
    /// - `remove_annotation`: the name of an annotation, or a list of them, to
    ///   remove from it.
    /// - `insert_before`: members inserted before it, at its indentation.
    /// - `insert_after`: members inserted after it, at its indentation.
    /// - `remove`: removes the field, with the comments directly above it.
    /// - `rename`: renames the field and every code token of its name in the
    ///   file.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarPhone",
    ///     # BraveToolbarPhone sets the NTP colour after construction.
    ///     java.field("mToolbarBackgroundColorForNtp", visibility = "protected", drop_modifiers = "final"),
    ///     # Brave shows the location bar from the start.
    ///     java.field("mUrlFocusChangeInProgress", set_value = "false"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar.top;
    ///
    /// public class ToolbarPhone {
    ///     private final int mToolbarBackgroundColorForNtp;
    ///     private boolean mUrlFocusChangeInProgress = true;
    /// }
    /// ```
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

    /// A call within the enclosing scope, by its callee as written.
    ///
    /// Binds a method call within the enclosing scope, or the file. A bare
    /// callee such as `"setVisibility"` matches the method on any object;
    /// `"linkGroup.add"` matches it on that object only. `where_arg` and `nth`
    /// tell several calls apart. Statements inserted around it go around the
    /// innermost statement holding it.
    ///
    /// - `callee`: the method called, as written: `"name"` or `"object.name"`.
    /// - `where_arg`: an argument of the call, as written, whitespace aside, to
    ///   tell calls apart.
    /// - `add_argument`: an argument added after the last, or at
    ///   `argument_position`.
    /// - `replace_callee`: the method called instead, with the same arguments.
    /// - `insert_before`: statements inserted before the statement holding the
    ///   call.
    /// - `insert_after`: statements inserted after the statement holding the
    ///   call.
    /// - `nth`: which of the calls matching within the enclosing scope, from 1.
    /// - `disable`: comments the statement holding the call out.
    /// - `argument_position`: where `add_argument` goes among the arguments,
    ///   from 0.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "ChromeContextMenuPopulator",
    ///     java.method(
    ///         "buildContextMenu",
    ///         # Offer Copy Clean Link after Copy Link Address.
    ///         java.call(
    ///             "linkGroup.add",
    ///             where_arg = "createListItem(Item.COPY_LINK_ADDRESS)",
    ///             insert_after = "linkGroup.add(createListItem(Item.COPY_CLEAN_LINK));",
    ///         ),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.contextmenu;
    ///
    /// public class ChromeContextMenuPopulator {
    ///     public List<ModelList> buildContextMenu() {
    ///         ModelList linkGroup = new ModelList();
    ///         linkGroup.add(createListItem(Item.COPY_LINK_ADDRESS));
    ///         linkGroup.add(createListItem(Item.COPY_LINK_TEXT));
    ///         return groups;
    ///     }
    /// }
    /// ```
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

    /// A statement within the enclosing scope, by its text or the start of it.
    ///
    /// Binds a statement within the enclosing scope, matched by its text or the
    /// start of it, whitespace aside; `nth` tells several apart. Scopes nest in
    /// it, such as a `java.call` it holds.
    ///
    /// - `text`: the statement as written, or its start, whitespace aside.
    /// - `insert_before`: statements inserted before it, at its indentation.
    /// - `insert_after`: statements inserted after it, at its indentation.
    /// - `replace`: code replacing the statement.
    /// - `remove`: removes the statement's lines; not with `replace`.
    /// - `nth`: which of the statements matching within the enclosing scope,
    ///   from 1.
    /// - `disable`: comments the statement out, keeping its text.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "TileGroup",
    ///     java.method(
    ///         "onSiteSuggestionsAvailable",
    ///         # Record isUserTriggered on PendingChanges for loadTiles() to use.
    ///         java.statement(
    ///             "mPendingChanges.siteSuggestions = new ArrayList<>(siteSuggestions);",
    ///             insert_after = "mPendingChanges.isUserTriggered = isUserTriggered;",
    ///         ),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.suggestions.tile;
    ///
    /// public class TileGroup {
    ///     public void onSiteSuggestionsAvailable(List<SiteSuggestion> siteSuggestions, boolean isUserTriggered) {
    ///         mPendingChanges.siteSuggestions = new ArrayList<>(siteSuggestions);
    ///         loadTiles();
    ///     }
    /// }
    /// ```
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

    /// An `if` within the enclosing scope, by its condition.
    ///
    /// Binds an `if` statement within the enclosing scope whose condition is
    /// `expr`, whitespace aside; `nth` tells several apart. Extending the
    /// condition parenthesises either side where precedence needs it. Scopes
    /// nest in its branch.
    ///
    /// - `expr`: the condition, without its parentheses, whitespace aside.
    /// - `add_or`: an expression the condition is extended with, as `|| expr`.
    /// - `add_and`: an expression the condition is extended with, as `&& expr`.
    /// - `prepend`: statements inserted at the start of its branch.
    /// - `insert_before`: statements inserted before the `if`, at its
    ///   indentation.
    /// - `insert_after`: statements inserted after the `if`, at its
    ///   indentation.
    /// - `nth`: which of the conditions matching within the enclosing scope,
    ///   from 1.
    /// - `remove`: removes the `if`, with the comments directly above it.
    /// - `disable`: comments the `if` out, keeping its text.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "MultiWindowUtils",
    ///     java.method(
    ///         "isMoveToOtherWindowSupported",
    ///         # Brave gates moving tabs on its own multi-window preference.
    ///         java.condition(
    ///             "!isMultiInstanceApi31Enabled()",
    ///             add_or = "!BraveMultiWindowUtils.isEnabled()",
    ///         ),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.multiwindow;
    ///
    /// public class MultiWindowUtils {
    ///     public boolean isMoveToOtherWindowSupported(Activity activity) {
    ///         if (!isMultiInstanceApi31Enabled()) {
    ///             return false;
    ///         }
    ///         return true;
    ///     }
    /// }
    /// ```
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

    /// The array or `List.of(...)` a variable or field is initialised with.
    ///
    /// Binds the array initialiser, or the call such as `List.of(...)`, that
    /// the variable or field `var` is initialised with, within the enclosing
    /// scope. Elements are found by their text, whitespace aside. Added
    /// elements follow the last in the list's trailing comma style; removing an
    /// element takes the comma before it.
    ///
    /// - `var`: the name of the variable or field initialised.
    /// - `append_element`: an element, or a list of them, added after the last.
    /// - `remove_element`: an element, or a list of them, removed, by its text.
    /// - `replace_element`: a dict mapping elements to their replacements,
    ///   replaced where they are.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "ChromeContextMenuItem",
    ///     # Brave's Copy Clean Link item has a menu id of its own.
    ///     java.initialiser("MENU_IDS", append_element = "R.id.contextmenu_copy_clean_link"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.contextmenu;
    ///
    /// public class ChromeContextMenuItem {
    ///     private static final int[] MENU_IDS = {
    ///         R.id.contextmenu_open_in_new_tab,
    ///         R.id.contextmenu_copy_link_address,
    ///     };
    /// }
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
            Kind::JavaInitialiser,
            "java.initialiser",
            var,
            append_element,
            remove_element,
            replace_element,
        )
    }

    /// A `switch` within the enclosing scope, by what it switches on.
    ///
    /// Binds a `switch` statement or expression within the enclosing scope
    /// whose selector is `expr`, whitespace aside; `nth` tells several apart.
    /// Cases added go at its top, where no case falls into them; they are
    /// checked to be cases alone, written in the switch's style (`case X:` or
    /// `case X ->`), with labels the switch lacks. `java.case` nests in it.
    ///
    /// - `expr`: what it switches on, without its parentheses, whitespace
    ///   aside.
    /// - `add_case`: the cases added, as code: a `snippet`, or a list of them.
    /// - `nth`: which of the switches matching within the enclosing scope, from
    ///   1.
    /// - `remove`: removes the switch, with the comments directly above it.
    /// - `disable`: comments the switch out, keeping its text.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "BottomBarView",
    ///     java.method(
    ///         "getIconForAction",
    ///         # Brave's bookmark action has an icon of its own.
    ///         java.switch(
    ///             "actionId",
    ///             add_case = snippet("""
    ///                 case ActionId.BRAVE_BOOKMARK:
    ///                     return R.drawable.brave_bookmark;
    ///             """),
    ///         ),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.ui.bottombar;
    ///
    /// public class BottomBarView {
    ///     int getIconForAction(int actionId) {
    ///         switch (actionId) {
    ///             case ActionId.HOME:
    ///                 return R.drawable.home;
    ///             default:
    ///                 return 0;
    ///         }
    ///     }
    /// }
    /// ```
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

    /// A case of the enclosing switch, by one of its labels.
    ///
    /// Binds the case group of the enclosing `java.switch` that holds the label
    /// `label`, or the default case for `"default"`. Labels added share its
    /// body: on lines of their own in a `case X:` switch, in its list in a
    /// `case X ->` one. Scopes nest in its statements.
    ///
    /// - `label`: one of the case's labels as written, such as
    ///   `"ActionId.GLIC"`, or `"default"`.
    /// - `add_entries`: a label, or a list of them, sharing the case's body.
    /// - `prepend`: statements inserted after its labels; a `case X ->` case
    ///   has none to precede.
    /// - `remove`: removes the case group; nothing else goes with it.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "BottomBarView",
    ///     java.method(
    ///         "getContainerForAction",
    ///         java.switch(
    ///             "actionId",
    ///             # Brave's bookmark slot sits in GLIC's container.
    ///             java.case("ActionId.GLIC", add_entries = "ActionId.BRAVE_BOOKMARK"),
    ///         ),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.ui.bottombar;
    ///
    /// public class BottomBarView {
    ///     View getContainerForAction(int actionId) {
    ///         switch (actionId) {
    ///             case ActionId.GLIC:
    ///                 return mGlicContainer;
    ///             default:
    ///                 return null;
    ///         }
    ///     }
    /// }
    /// ```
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

    /// An annotation on the enclosing declaration, by its name.
    ///
    /// Binds an annotation among the modifiers of the enclosing `java.type`,
    /// `java.enum`, `java.intdef`, `java.method`, `java.constructor` or
    /// `java.field`, marker or with arguments. Regexes nest in it, to edit its
    /// arguments.
    ///
    /// - `name`: the annotation's name, such as `"VisibleForTesting"`, `@`
    ///   optional.
    /// - `remove`: removes the annotation, with its line if it has one to
    ///   itself.
    /// - `replace`: the annotation, arguments and all, that replaces it; not
    ///   with `remove`.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarManager",
    ///     java.method(
    ///         "updateButtonVisibility",
    ///         # BraveToolbarManager calls it outside tests.
    ///         java.annotation("VisibleForTesting", remove = True),
    ///     ),
    ///     java.field(
    ///         "mVariant",
    ///         # Brave adds a third toolbar variant.
    ///         java.annotation("IntRange", replace = "@IntRange(from = 0, to = 3)"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar;
    ///
    /// public class ToolbarManager {
    ///     @VisibleForTesting
    ///     void updateButtonVisibility() {
    ///         mHomeButton.setVisibility(View.VISIBLE);
    ///     }
    ///
    ///     @IntRange(from = 0, to = 2) private int mVariant;
    /// }
    /// ```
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

    /// The enclosing type's `static { ... }` block.
    ///
    /// Binds the static initialiser of the enclosing `java.type` or
    /// `java.enum`. Code scopes nest in it.
    ///
    /// - `prepend`: statements inserted at the start of the block.
    /// - `append`: statements inserted at the end of the block.
    /// - `remove`: removes the block, with the comments directly above it.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "ChromeFeatureList",
    ///     # Register Brave's cached flags alongside upstream's.
    ///     java.static_block(append = "BraveFeatureList.registerCachedFlags();"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.flags;
    ///
    /// public class ChromeFeatureList {
    ///     static {
    ///         registerCachedFlags();
    ///     }
    /// }
    /// ```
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

    /// An enum, by its name, with constants added after its last.
    ///
    /// Binds an enum declared at the top level, or within the enclosing
    /// `java.type` or `java.enum`. Constants added follow the last, in the
    /// enum's style. Members nest in it, as in a `java.type`.
    ///
    /// - `name`: the enum's simple name.
    /// - `add_entries`: a constant, or a list of them, added after the last,
    ///   such as `"BRAVE"` or `"BRAVE(3)"`.
    /// - `visibility`: its access: `"public"`, `"protected"`, `"private"` or
    ///   `"package"` for none.
    /// - `add_modifiers`: modifiers to add, placed where Java orders them.
    /// - `drop_modifiers`: modifiers to drop.
    /// - `add_annotation`: an annotation, or a list of them, added above it,
    ///   `@` optional.
    /// - `remove_annotation`: the name of an annotation, or a list of them, to
    ///   remove from it.
    /// - `remove`: removes the enum, with the comments directly above it.
    /// - `rename`: renames the enum and every code token of its name in the
    ///   file.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "SearchEngineAdapter",
    ///     # Brave lists its private-window engines in a section of their own.
    ///     java.enum("Section", add_entries = ["BRAVE_PRIVATE", "BRAVE_DEFAULT"]),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.search_engines.settings;
    ///
    /// public class SearchEngineAdapter {
    ///     enum Section {
    ///         PREPOPULATED,
    ///         RECENT
    ///     }
    /// }
    /// ```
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

    /// An `@IntDef` annotation type, with constants added to it and its list.
    ///
    /// Binds an `@interface` annotated with `@IntDef`, at the top level or
    /// within the enclosing `java.type`. Constants added are declared in it and
    /// listed in its `@IntDef`; with a `NUM_ENTRIES` constant they take its
    /// value onwards, and it is re-pointed past them. Members nest in it.
    ///
    /// - `name`: the annotation type's name, such as `"Action"`.
    /// - `add_entries`: a constant, or a list of them, as `"BRAVE"` or `"BRAVE
    ///   = 100"`.
    /// - `visibility`: its access: `"public"`, `"protected"`, `"private"` or
    ///   `"package"` for none.
    /// - `add_modifiers`: modifiers to add, placed where Java orders them.
    /// - `drop_modifiers`: modifiers to drop.
    /// - `remove`: removes the annotation type, with the comments directly
    ///   above it.
    /// - `rename`: renames it and every code token of its name in the file.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "ChromeContextMenuPopulator",
    ///     java.type(
    ///         "ContextMenuUma",
    ///         # Register COPY_CLEAN_LINK at the end of the Action @IntDef list.
    ///         java.intdef("Action", add_entries = "COPY_CLEAN_LINK"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.contextmenu;
    ///
    /// public class ChromeContextMenuPopulator {
    ///     static class ContextMenuUma {
    ///         @IntDef({Action.OPEN_IN_NEW_TAB, Action.COPY_LINK_ADDRESS, Action.NUM_ENTRIES})
    ///         @Retention(RetentionPolicy.SOURCE)
    ///         public @interface Action {
    ///             int OPEN_IN_NEW_TAB = 0;
    ///             int COPY_LINK_ADDRESS = 1;
    ///             int NUM_ENTRIES = 2;
    ///         }
    ///     }
    /// }
    /// ```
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

    /// An anonymous class instantiating a type, within the enclosing scope.
    ///
    /// Binds a `new Type(...) { ... }` within the enclosing method, constructor
    /// or field; `args`, its constructor arguments as written, tells several
    /// apart. Its methods and fields nest in it.
    ///
    /// - `type`: the type the class instantiates, as written after `new`.
    /// - `args`: its constructor arguments as written, without the parentheses.
    /// - `prepend`: members inserted at the start of its body.
    /// - `append`: members inserted at the end of its body.
    ///
    /// Examples:
    ///
    /// ```python
    /// java.type(
    ///     "TabListEditorManager",
    ///     java.method(
    ///         "createTabListEditor",
    ///         java.anonymous(
    ///             "TabListEditorController",
    ///             # Brave closes the editor when the tab model changes.
    ///             java.method("handleBackPress", prepend = "BraveTabListEditor.onBackPress();"),
    ///         ),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tasks.tab_management;
    ///
    /// public class TabListEditorManager {
    ///     void createTabListEditor() {
    ///         mController = new TabListEditorController() {
    ///             @Override
    ///             public boolean handleBackPress() {
    ///                 return hide();
    ///             }
    ///         };
    ///     }
    /// }
    /// ```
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

    /// The sites constructing a type, with another type constructed instead.
    ///
    /// Binds each `new Type(...)` and `Type::new` within the enclosing scope,
    /// or the file. The type is replaced at each; a qualified name needs no
    /// import.
    ///
    /// - `type`: the type constructed, as written.
    /// - `replace`: the type constructed instead.
    /// - `expect`: the number of sites, or `"1+"` for at least one, the
    ///   default.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Instantiate Brave's tile interaction delegate, which adds items to the
    /// # tile long-press context menu.
    /// java.construction("TileInteractionDelegateImpl", replace = "BraveTileInteractionDelegateImpl")
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.suggestions.tile;
    ///
    /// public class TileGroupDelegateImpl {
    ///     TileInteractionDelegate createInteractionDelegate(Tile tile) {
    ///         return new TileInteractionDelegateImpl(mContext, tile);
    ///     }
    /// }
    /// ```
    ///
    /// ```python
    /// java.type(
    ///     "TabSwitcherPaneCoordinator",
    ///     java.method(
    ///         "createTabListCoordinator",
    ///         # Brave's tab list coordinator draws its own tab cards.
    ///         java.construction("TabListCoordinator", replace = "BraveTabListCoordinator", expect = 1),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tasks.tab_management;
    ///
    /// public class TabSwitcherPaneCoordinator {
    ///     void createTabListCoordinator() {
    ///         mTabListCoordinator = new TabListCoordinator(mContext, mModel);
    ///     }
    /// }
    /// ```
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
    /// Code written as a block, for any argument taking code.
    ///
    /// Written in triple quotes on lines of their own, at the plaster's
    /// indentation, the block loses its opening line break, its closing line of
    /// blanks and the indentation its lines share, so it reads as the code it
    /// inserts. A blank line it opens or ends with sets the code apart. A plain
    /// string is taken as written.
    ///
    /// - `text`: the code, as a triple-quoted block.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.function(
    ///     "SyncPrefs::GetPrefNameForType",
    ///     # Brave's AI Chat type uses its own pref.
    ///     cxx.switch(
    ///         "type",
    ///         add_case = snippet("""
    ///             case UserSelectableType::kAIChat:
    ///               return prefs::internal::kSyncAIChat;
    ///         """),
    ///     ),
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
    fn snippet(#[starlark(require = pos)] text: &str) -> anyhow::Result<String> {
        Ok(crate::code::snippet(text))
    }

    /// A guard for `wrap`, surrounding C++ code with `#if` and `#endif`.
    ///
    /// The code is surrounded with `#if condition` and `#endif  // condition`
    /// on lines of their own.
    ///
    /// - `condition`: the preprocessor condition.
    ///
    /// Examples:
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
    ///   Show(profile);
    /// }
    /// ```
    fn preprocessor_if(#[starlark(require = pos)] condition: &str) -> anyhow::Result<GuardValue> {
        Ok(GuardValue(crate::decl::Guard::Preprocessor(condition.to_owned())))
    }

    /// A guard for `wrap`, surrounding GN code with an `if` block.
    ///
    /// The code is surrounded with `if (condition) {` and `}`, and indented one
    /// level further.
    ///
    /// - `condition`: the GN condition.
    ///
    /// Examples:
    ///
    /// ```python
    /// # Brave builds these sources on Android only.
    /// gn.target("android_only", wrap = gn_if("is_android"))
    /// ```
    ///
    /// ```gn upstream
    /// source_set("browser") {
    ///   sources = [ "browser.cc" ]
    /// }
    ///
    /// source_set("android_only") {
    ///   sources = [ "android.cc" ]
    /// }
    /// ```
    fn gn_if(#[starlark(require = pos)] condition: &str) -> anyhow::Result<GuardValue> {
        Ok(GuardValue(crate::decl::Guard::Gn(condition.to_owned())))
    }

    /// Replaces each code token `old` within the enclosing scope with `new`.
    ///
    /// Tokens are read as the file's grammar reads them, so strings and
    /// comments are left alone; a file with no grammar has whole words
    /// replaced. It must replace at least one.
    ///
    /// - `old`: the token to replace, one identifier.
    /// - `new`: the token to put in its place.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.function(
    ///     "RegisterSchemes",
    ///     # Register Brave's scheme in place of chrome:// for WebUI.
    ///     replace_token("kChromeUIScheme", "kBraveUIScheme"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void RegisterSchemes() {
    ///   url::AddStandardScheme(content::kChromeUIScheme, url::SCHEME_WITH_HOST);
    ///   url::AddSecureScheme(content::kChromeUIScheme);
    /// }
    /// ```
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

    /// Code on lines before the line holding an anchor.
    ///
    /// The anchor must match once within the enclosing scope; the code goes on
    /// lines of its own before the anchor's line, at its indentation.
    ///
    /// - `anchor`: the text, or an `re.pattern(...)`, the line holds.
    /// - `code`: the code to insert.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.function(
    ///     "RegisterSchemes",
    ///     # Brave's scheme comes first.
    ///     insert_before("url::AddStandardScheme(content::kChromeUIScheme", "url::AddStandardScheme(kBraveScheme, url::SCHEME_WITH_HOST);"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void RegisterSchemes() {
    ///   url::AddStandardScheme(content::kChromeUIScheme, url::SCHEME_WITH_HOST);
    /// }
    /// ```
    fn insert_before<'v>(
        #[starlark(require = pos)] anchor: Value<'v>,
        #[starlark(require = pos)] code: &str,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        anchored(eval, anchor, code, false)
    }

    /// Code on lines after the line holding an anchor.
    ///
    /// As `insert_before`, with the code after the anchor's line.
    ///
    /// - `anchor`: the text, or an `re.pattern(...)`, the line holds.
    /// - `code`: the code to insert.
    ///
    /// Examples:
    ///
    /// ```python
    /// cxx.function(
    ///     "RegisterSchemes",
    ///     # Register brave:// alongside the WebUI schemes.
    ///     insert_after("// Register the WebUI schemes.", "url::AddStandardScheme(kBraveScheme, url::SCHEME_WITH_HOST);"),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void RegisterSchemes() {
    ///   // Register the WebUI schemes.
    ///   url::AddStandardScheme(content::kChromeUIScheme, url::SCHEME_WITH_HOST);
    /// }
    /// ```
    fn insert_after<'v>(
        #[starlark(require = pos)] anchor: Value<'v>,
        #[starlark(require = pos)] code: &str,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        anchored(eval, anchor, code, true)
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
