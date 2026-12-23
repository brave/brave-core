// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The `gn` namespace: GN targets, templates, conditions, imports and
//! variables.

use anyhow::{anyhow, bail};
use starlark::environment::GlobalsBuilder;
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::values::dict::DictRef;
use starlark::values::list_or_tuple::UnpackListOrTuple;
use starlark::values::tuple::UnpackTuple;
use starlark::values::Value;

use crate::decl::{Action, GnKind, Kind, Qualifier};

use super::keywords::{
    codes, expect_count, gn_value, list_values, positional, qualify, strings, with_actions,
    Positional, SharedKeywords,
};
use super::values::Verb;
use super::{declare, Node};

#[starlark_module]
pub(super) fn gn_members(builder: &mut GlobalsBuilder) {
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
    /// **Add a dependency.**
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
    /// **Insert a dependency where `gn format` sorts it.**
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
    /// **Declare the target with another call.**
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
    ///
    /// **Extend a list the target does not assign.**
    ///
    /// ```python
    /// # `set_defaults` supplies the configs; add Brave's.
    /// gn.target("browser", extend = {"configs": '"//brave/build/config:brave"'})
    /// ```
    ///
    /// ```gn upstream
    /// set_defaults("source_set") {
    ///   configs = [ "//build/config:default" ]
    /// }
    ///
    /// source_set("browser") {
    ///   sources = [ "browser.cc" ]
    /// }
    /// ```
    ///
    /// **Replace an attribute and remove another.**
    ///
    /// ```python
    /// # Name the installer Brave's, and let release builds use it.
    /// gn.target("installer", set = {"output_name": "brave_installer"}, remove = "testonly")
    /// ```
    ///
    /// ```gn upstream
    /// executable("installer") {
    ///   sources = [ "installer.cc" ]
    ///   output_name = "chrome_installer"
    ///   testonly = true
    /// }
    /// ```
    ///
    /// **Close the target's body with extra code.**
    ///
    /// ```python
    /// # Brave's code includes its own headers.
    /// gn.target("browser", append = 'include_dirs = [ "//brave" ]')
    /// ```
    ///
    /// ```gn upstream
    /// source_set("browser") {
    ///   sources = [ "browser.cc" ]
    /// }
    /// ```
    ///
    /// **Surround the target with a guard.**
    ///
    /// ```python
    /// # Brave builds the updater on Windows only.
    /// gn.target("updater", wrap = gn_if("is_win"))
    /// ```
    ///
    /// ```gn upstream
    /// source_set("updater") {
    ///   sources = [ "updater.cc" ]
    /// }
    /// ```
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
        for code in codes("gn.target", "append", append)? {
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
        let node = declare(eval, Kind::Gn(GnKind::Target), name, actions, &children.items)?;
        let node = qualify(eval, node, r#type.map(|t| Qualifier::TargetType(t.to_owned())));
        let shared = SharedKeywords { wrap, ..Default::default() }.actions("gn.target")?;
        with_actions(eval, node, shared)
    }

    /// A `template()`, by name, for the targets it declares.
    ///
    /// Matches the template's body. `gn.target` scopes nest in it for the
    /// targets it declares, usually named `target_name`, and `gn.condition`
    /// scopes and regexes for its body.
    ///
    /// - `name`: the template's name, as `template()` declares it.
    /// - `remove()`: removes the template, with the comments directly above it.
    /// - `wrap`: a guard, `gn_if(...)`, surrounding the template.
    ///
    /// Examples:
    ///
    /// **Reach a target and condition inside a template.**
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
    /// **Remove a template.**
    ///
    /// ```python
    /// # Brave has no Chrome Labs bundles.
    /// gn.template("chrome_labs_bundle", remove())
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
    ///
    /// **Surround the template with a guard.**
    ///
    /// ```python
    /// # Only Android builds use the bundle template.
    /// gn.template("android_bundle", wrap = gn_if("is_android"))
    /// ```
    ///
    /// ```gn upstream
    /// template("android_bundle") {
    ///   bundle_data(target_name) {
    ///     sources = invoker.sources
    ///   }
    /// }
    /// ```
    fn template<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("gn.template", &children.items, &[Verb::Remove])?;
        let node = declare(eval, Kind::Gn(GnKind::Template), name, vec![], &children)?;
        let shared =
            SharedKeywords { remove, wrap, ..Default::default() }.actions("gn.template")?;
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
    /// - `remove()`: removes the block, its `if` line with it.
    /// - `wrap`: a guard, `gn_if(...)`, surrounding the block.
    ///
    /// Examples:
    ///
    /// **Replace the condition of blocks.**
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
    /// **Extend a condition with `&&`.**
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
    ///
    /// **Extend a condition with `||`.**
    ///
    /// ```python
    /// # Desktop Chrome OS builds the media router too.
    /// gn.condition("is_linux", add_or = "is_chromeos")
    /// ```
    ///
    /// ```gn upstream
    /// source_set("router") {
    ///   sources = [ "router.cc" ]
    ///   if (is_linux) {
    ///     sources += [ "router_linux.cc" ]
    ///   }
    /// }
    /// ```
    ///
    /// **Add to a list in a target's block.**
    ///
    /// ```python
    /// gn.target(
    ///     "router",
    ///     # Brave's Android dependency.
    ///     gn.condition("is_android", add = {"deps": "//brave/android:base"}),
    /// )
    /// ```
    ///
    /// ```gn upstream
    /// source_set("router") {
    ///   sources = [ "router.cc" ]
    ///   if (is_android) {
    ///     sources += [ "router_android.cc" ]
    ///   }
    /// }
    /// ```
    ///
    /// **Surround a block with a guard.**
    ///
    /// ```python
    /// # Brave builds the Aura code on Linux only.
    /// gn.condition("use_aura", wrap = gn_if("is_linux"))
    /// ```
    ///
    /// ```gn upstream
    /// source_set("views") {
    ///   sources = [ "views.cc" ]
    /// }
    ///
    /// if (use_aura) {
    ///   source_set("aura") {
    ///     sources = [ "aura.cc" ]
    ///   }
    /// }
    /// ```
    fn condition<'v>(
        #[starlark(require = pos)] condition: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add: Option<DictRef<'v>>,
        #[starlark(require = named)] set_condition: Option<&str>,
        #[starlark(require = named)] add_and: Option<&str>,
        #[starlark(require = named)] add_or: Option<&str>,
        #[starlark(require = named)] expect: Option<Value<'v>>,
        #[starlark(require = named)] wrap: Option<Value<'v>>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("gn.condition", &children.items, &[Verb::Remove])?;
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
        let node = declare(eval, Kind::Gn(GnKind::Condition), &condition, actions, &children)?;
        let shared =
            SharedKeywords { remove, wrap, ..Default::default() }.actions("gn.condition")?;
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
    /// **Add to a list and subtract from it.**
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
    /// **Add to a list an import supplies.**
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
        let node = declare(eval, Kind::Gn(GnKind::Variable), name, actions, &[])?;
        let node = qualify(eval, node, imported.then_some(Qualifier::Imported));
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
    /// **Import a `.gni`.**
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
        declare(eval, Kind::Gn(GnKind::Imports), "", actions, &[])
    }
}
