// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The `java` namespace: Java scopes and their actions.

use anyhow::{bail, Result};
use starlark::environment::GlobalsBuilder;
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::values::dict::DictRef;
use starlark::values::tuple::UnpackTuple;
use starlark::values::Value;

use crate::code::collapse;
use crate::decl::{Action, Code, JavaKind, JavaModifier, Kind, Qualifier, Statement, Visibility};

use super::keywords::{
    around, body_actions, entries, listed, positional, qualify, qualify_by_params, strings,
    with_actions, with_argument_position, with_nth, OneOrMany, Positional, SharedKeywords,
};
use super::scopes::{
    call_scope, case_scope, condition_scope, construction_scope, initialiser_scope,
    statement_scope, switch_scope,
};
use super::values::{JavaModifierValue, Verb, VisibilityValue};
use super::{declare, Node};
use starlark::values::ValueTyped;

/// The actions the modifier arguments of a Java scope ask for.
pub(super) fn modifier_actions<'v>(
    visibility: Option<ValueTyped<'v, VisibilityValue>>,
    add: Option<OneOrMany<'v, JavaModifierValue>>,
    drop: Option<OneOrMany<'v, JavaModifierValue>>,
) -> Result<Vec<Action>> {
    let mut actions = Vec::new();
    if let Some(visibility) = visibility {
        actions.push(Action::SetVisibility(visibility.as_ref().0));
    }
    let add: Vec<JavaModifier> = listed(add).into_iter().map(|m| m.0).collect();
    if !add.is_empty() {
        actions.push(Action::AddModifiers(add));
    }
    let drop: Vec<JavaModifier> = listed(drop).into_iter().map(|m| m.0).collect();
    if !drop.is_empty() {
        actions.push(Action::DropModifiers(drop));
    }
    Ok(actions)
}

/// The actions the annotation arguments of a Java scope ask for.
pub(super) fn annotation_actions<'v>(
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

#[starlark_module]
pub(super) fn java_members(builder: &mut GlobalsBuilder) {
    const ABSTRACT: JavaModifierValue = JavaModifierValue(JavaModifier::Abstract);
    const STATIC: JavaModifierValue = JavaModifierValue(JavaModifier::Static);
    const FINAL: JavaModifierValue = JavaModifierValue(JavaModifier::Final);
    const TRANSIENT: JavaModifierValue = JavaModifierValue(JavaModifier::Transient);
    const VOLATILE: JavaModifierValue = JavaModifierValue(JavaModifier::Volatile);
    const SYNCHRONIZED: JavaModifierValue = JavaModifierValue(JavaModifier::Synchronized);
    const NATIVE: JavaModifierValue = JavaModifierValue(JavaModifier::Native);
    const STRICTFP: JavaModifierValue = JavaModifierValue(JavaModifier::Strictfp);
    const DEFAULT: JavaModifierValue = JavaModifierValue(JavaModifier::Default);
    const SEALED: JavaModifierValue = JavaModifierValue(JavaModifier::Sealed);
    const NON_SEALED: JavaModifierValue = JavaModifierValue(JavaModifier::NonSealed);
    const PUBLIC: VisibilityValue = VisibilityValue(Visibility::Public);
    const PROTECTED: VisibilityValue = VisibilityValue(Visibility::Protected);
    const PRIVATE: VisibilityValue = VisibilityValue(Visibility::Private);
    const PACKAGE: VisibilityValue = VisibilityValue(Visibility::Package);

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
    /// **Add an import.**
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
    /// **Add one import and remove another.**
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
        declare(eval, Kind::Java(JavaKind::Imports), "", actions, &[])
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
    /// - `visibility`: its access: `java.PUBLIC`, `java.PROTECTED`,
    ///   `java.PRIVATE`, or `java.PACKAGE` for none.
    /// - `add`: a modifier, or a list of them, to add, such as `java.ABSTRACT`,
    ///   placed where Java orders them.
    /// - `drop`: a modifier, or a list of them, to drop, such as `java.FINAL`,
    ///   so a Brave class can extend it.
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
    /// - `remove()`: removes the type, with the comments directly above it.
    /// - `rename`: renames the type and every code token of its name in the
    ///   file.
    ///
    /// Examples:
    ///
    /// **Drop a modifier.**
    ///
    /// ```python
    /// # BraveToolbarManager extends it, so it cannot be final.
    /// java.type("ToolbarManager", drop = java.FINAL)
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
    /// **Prepend a member to a nested type.**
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
    ///
    /// **Widen a class and make it abstract.**
    ///
    /// ```python
    /// # BraveToolbarManager lives in another package and fills in update().
    /// java.type("ToolbarManager", visibility = java.PUBLIC, add = java.ABSTRACT)
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar;
    ///
    /// class ToolbarManager {
    ///     void update() {}
    /// }
    /// ```
    ///
    /// **Extend another class and implement an interface.**
    ///
    /// ```python
    /// # Brave's layout adds the Brave rewards widget and observes it.
    /// java.type(
    ///     "NewTabPageLayout",
    ///     extends = "BraveNewTabPageLayout",
    ///     add_implements = "BraveRewardsObserver",
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.ntp;
    ///
    /// public class NewTabPageLayout extends LinearLayout {
    ///     void update() {}
    /// }
    /// ```
    ///
    /// **Append a member.**
    ///
    /// ```python
    /// # Remember whether the vertical tab strip is on.
    /// java.type("TabStripCoordinator", append = "private boolean mBraveVerticalTabs;")
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tabs;
    ///
    /// public class TabStripCoordinator {
    ///     private final TabModel mModel;
    /// }
    /// ```
    ///
    /// **Add and remove annotations.**
    ///
    /// ```python
    /// # Brave's subclass relies on nullness checking, which upstream turned off.
    /// java.type(
    ///     "TabSwitcherPane",
    ///     add_annotation = "NullMarked",
    ///     remove_annotation = "NullUnmarked",
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tasks.tab_management;
    ///
    /// @NullUnmarked
    /// public class TabSwitcherPane {
    ///     void show() {}
    /// }
    /// ```
    ///
    /// **Rename a type.**
    ///
    /// ```python
    /// # The class is replaced by Brave's, which keeps upstream's name for itself.
    /// java.type("TabGroupUtils", rename = "ChromiumTabGroupUtils")
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tabmodel;
    ///
    /// public class TabGroupUtils {
    ///     public static TabGroupUtils create() {
    ///         return new TabGroupUtils();
    ///     }
    /// }
    /// ```
    fn r#type<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] visibility: Option<ValueTyped<'v, VisibilityValue>>,
        #[starlark(require = named)] add: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] extends: Option<&str>,
        #[starlark(require = named)] add_implements: Option<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("java.type", &children.items, &[Verb::Remove])?;
        let mut actions = modifier_actions(visibility, add, drop)?;
        actions.extend(annotation_actions("java.type", add_annotation, remove_annotation)?);
        if let Some(base) = extends {
            actions.push(Action::SetExtends(base.to_owned()));
        }
        let interfaces = strings("java.type", "add_implements", add_implements)?;
        if !interfaces.is_empty() {
            actions.push(Action::AddImplements(interfaces));
        }
        if let Some(code) = prepend {
            actions.push(Action::Prepend(Code::new(code)));
        }
        if let Some(code) = append {
            actions.push(Action::Append(vec![Code::new(code)]));
        }
        let node = declare(eval, Kind::Java(JavaKind::Type), name, actions, &children)?;
        let shared =
            SharedKeywords { remove, rename, ..Default::default() }.actions("java.type")?;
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
    /// - `visibility`: its access: `java.PUBLIC`, `java.PROTECTED`,
    ///   `java.PRIVATE`, or `java.PACKAGE` for none.
    /// - `add`: a modifier, or a list of them, to add, placed where Java orders
    ///   them.
    /// - `drop`: a modifier, or a list of them, to drop, such as `java.FINAL`
    ///   or `java.STATIC`.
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
    /// - `remove()`: removes the method, with the comments directly above it.
    /// - `rename`: renames the method and every code token of its name in the
    ///   file.
    /// - `before_return`: statements inserted before each `return` of its body,
    ///   those of nested lambdas and classes aside.
    /// - `disable()`: comments the method out, keeping its text.
    ///
    /// Examples:
    ///
    /// **Change access, drop a modifier and prepend to a body.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarManager",
    ///     # BraveToolbarManager overrides it.
    ///     java.method("updateButtonVisibility", visibility = java.PROTECTED, drop = java.FINAL),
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
    /// **Wrap a method.**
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
    ///
    /// **Add a modifier and append to a body.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarManager",
    ///     # Brave calls it from a background thread, then records the change.
    ///     java.method(
    ///         "onTabChanged",
    ///         add = java.SYNCHRONIZED,
    ///         append = "BraveToolbarManager.onTabChanged();",
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar;
    ///
    /// public class ToolbarManager {
    ///     void onTabChanged() {
    ///         mHomeButton.update();
    ///     }
    /// }
    /// ```
    ///
    /// **Add and remove annotations.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarManager",
    ///     # Brave's native code calls it, and it is no longer only for tests.
    ///     java.method(
    ///         "updateButtonVisibility",
    ///         add_annotation = "CalledByNative",
    ///         remove_annotation = "VisibleForTesting",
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
    /// }
    /// ```
    ///
    /// **Rename a method and its callers.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarManager",
    ///     # Brave defines shouldShowButton() itself, so upstream's gets another name.
    ///     java.method("shouldShowButton", rename = "shouldShowChromiumButton"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar;
    ///
    /// public class ToolbarManager {
    ///     boolean shouldShowButton() {
    ///         return mButtonEnabled;
    ///     }
    ///
    ///     void update() {
    ///         mHomeButton.setVisible(shouldShowButton());
    ///     }
    /// }
    /// ```
    ///
    /// **Give the renamed method its own access.**
    ///
    /// ```python
    /// java.type(
    ///     "AppMenuPropertiesDelegateImpl",
    ///     # Brave's subclass calls the upstream logic from its own override.
    ///     java.method(
    ///         "shouldShowIconRow",
    ///         rename_to_impl = "shouldShowIconRowChromium",
    ///         impl_visibility = java.PROTECTED,
    ///         wrapper = "return BraveAppMenuPropertiesDelegate.shouldShowIconRow();",
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.app.appmenu;
    ///
    /// public class AppMenuPropertiesDelegateImpl {
    ///     public boolean shouldShowIconRow() {
    ///         return !mIsTablet;
    ///     }
    /// }
    /// ```
    ///
    /// **Insert statements before each return.**
    ///
    /// ```python
    /// java.type(
    ///     "TabModelSelectorImpl",
    ///     # Report every result of the count, not only the last.
    ///     java.method("getTabCount", before_return = "BraveStats.recordTabCount(count);"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tabmodel;
    ///
    /// public class TabModelSelectorImpl {
    ///     int getTabCount() {
    ///         int count = mModel.getCount();
    ///         if (count == 0) {
    ///             return 0;
    ///         }
    ///         return count;
    ///     }
    /// }
    /// ```
    fn method<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] params: Option<Value<'v>>,
        #[starlark(require = named)] visibility: Option<ValueTyped<'v, VisibilityValue>>,
        #[starlark(require = named)] add: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named)] rename_to_impl: Option<&str>,
        #[starlark(require = named)] wrapper: Option<&str>,
        #[starlark(require = named)] impl_visibility: Option<ValueTyped<'v, VisibilityValue>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("java.method", &children.items, &[Verb::Remove, Verb::Disable])?;
        let mut actions = modifier_actions(visibility, add, drop)?;
        actions.extend(annotation_actions("java.method", add_annotation, remove_annotation)?);
        actions.extend(body_actions(prepend, append));
        match (rename_to_impl, wrapper) {
            (Some(impl_name), Some(wrapper)) => {
                actions.push(Action::RenameToImpl {
                    name: impl_name.to_owned(),
                    wrapper: Code::new(wrapper),
                    visibility: impl_visibility.map(|v| v.as_ref().0),
                });
            }
            (None, None) if impl_visibility.is_none() => {}
            _ => bail!("java.method: `rename_to_impl` and `wrapper` go together, with an optional `impl_visibility`"),
        }
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::Java(JavaKind::Method), name, actions, &children)?;
        let node = qualify_by_params(eval, node, params)?;
        let shared =
            SharedKeywords { remove, rename, disable, before_return, ..Default::default() }
                .actions("java.method")?;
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
    /// - `visibility`: its access: `java.PUBLIC`, `java.PROTECTED`,
    ///   `java.PRIVATE`, or `java.PACKAGE` for none.
    /// - `prepend`: statements inserted at the start of its body, after any
    ///   `super(...)` or `this(...)`.
    /// - `append`: statements inserted at the end of its body.
    /// - `add_annotation`: an annotation, or a list of them, added above it,
    ///   `@` optional.
    /// - `remove_annotation`: the name of an annotation, or a list of them, to
    ///   remove from it.
    /// - `remove()`: removes the constructor, with the comments directly above
    ///   it.
    /// - `before_return`: statements inserted before each `return` of its body.
    /// - `disable()`: comments the constructor out, keeping its text.
    ///
    /// Examples:
    ///
    /// **Change access and append a statement.**
    ///
    /// ```python
    /// java.type(
    ///     "BottomBarCoordinator",
    ///     # BraveBottomBarCoordinator constructs it from its own package.
    ///     java.constructor(
    ///         visibility = java.PROTECTED,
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
    ///
    /// **Tell constructors apart by their parameters.**
    ///
    /// ```python
    /// java.type(
    ///     "TabStripCoordinator",
    ///     # Only the constructor Brave's subclass reaches through super() records it.
    ///     java.constructor(params = ["Context", "int"], prepend = "BraveStats.recordCreated();"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tabs;
    ///
    /// public class TabStripCoordinator {
    ///     TabStripCoordinator(Context context) {
    ///         this(context, 0);
    ///     }
    ///
    ///     TabStripCoordinator(Context context, int mode) {
    ///         mContext = context;
    ///     }
    /// }
    /// ```
    ///
    /// **Add and remove annotations.**
    ///
    /// ```python
    /// java.type(
    ///     "TabStripCoordinator",
    ///     # Brave builds it through dependency injection.
    ///     java.constructor(add_annotation = "Inject", remove_annotation = "Deprecated"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tabs;
    ///
    /// public class TabStripCoordinator {
    ///     @Deprecated
    ///     TabStripCoordinator(Context context) {
    ///         mContext = context;
    ///     }
    /// }
    /// ```
    ///
    /// **Insert statements before each return.**
    ///
    /// ```python
    /// java.type(
    ///     "TabStripCoordinator",
    ///     # Count the constructions that leave early.
    ///     java.constructor(before_return = "BraveStats.recordSkipped();"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tabs;
    ///
    /// public class TabStripCoordinator {
    ///     TabStripCoordinator(Context context) {
    ///         if (context == null) {
    ///             return;
    ///         }
    ///         mContext = context;
    ///     }
    /// }
    /// ```
    ///
    /// **Prepend after `super(...)`.**
    ///
    /// ```python
    /// java.type(
    ///     "TabStripCoordinator",
    ///     # Brave's setup needs the base class built first.
    ///     java.constructor(prepend = "BraveStripSetup.init(this);"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.tabs;
    ///
    /// public class TabStripCoordinator extends StripCoordinatorBase {
    ///     TabStripCoordinator(Context context) {
    ///         super(context);
    ///         mContext = context;
    ///     }
    /// }
    /// ```
    fn constructor<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] params: Option<Value<'v>>,
        #[starlark(require = named)] visibility: Option<ValueTyped<'v, VisibilityValue>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named)] before_return: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("java.constructor", &children.items, &[Verb::Remove, Verb::Disable])?;
        let mut actions = modifier_actions(visibility, None, None)?;
        actions.extend(annotation_actions("java.constructor", add_annotation, remove_annotation)?);
        actions.extend(body_actions(prepend, append));
        let node = declare(eval, Kind::Java(JavaKind::Constructor), "", actions, &children)?;
        let node = qualify_by_params(eval, node, params)?;
        let shared = SharedKeywords { remove, disable, before_return, ..Default::default() }
            .actions("java.constructor")?;
        with_actions(eval, node, shared)
    }

    /// A field of the enclosing type, by its name.
    ///
    /// Binds a field declared directly in the enclosing `java.type`,
    /// `java.enum` or `java.anonymous`. Code scopes nest in it, such as
    /// `java.initialiser` for the value it is initialised with.
    ///
    /// - `name`: the field's name.
    /// - `visibility`: its access: `java.PUBLIC`, `java.PROTECTED`,
    ///   `java.PRIVATE`, or `java.PACKAGE` for none.
    /// - `add`: a modifier, or a list of them, to add, placed where Java orders
    ///   them.
    /// - `drop`: a modifier, or a list of them, to drop, such as `java.FINAL`.
    /// - `set_value`: the value it is initialised with, replacing upstream's or
    ///   added if it has none.
    /// - `add_annotation`: an annotation, or a list of them, added inline
    ///   before it, `@` optional.
    /// - `remove_annotation`: the name of an annotation, or a list of them, to
    ///   remove from it.
    /// - `insert_before`: members inserted before it, at its indentation.
    /// - `insert_after`: members inserted after it, at its indentation.
    /// - `remove()`: removes the field, with the comments directly above it.
    /// - `rename`: renames the field and every code token of its name in the
    ///   file.
    ///
    /// Examples:
    ///
    /// **Change access and modifiers, and set a value.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarPhone",
    ///     # BraveToolbarPhone sets the NTP colour after construction.
    ///     java.field("mToolbarBackgroundColorForNtp", visibility = java.PROTECTED, drop = java.FINAL),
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
    ///
    /// **Add a modifier.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarPhone",
    ///     # Brave reads it from another thread.
    ///     java.field("mUrlFocusChangeInProgress", add = java.VOLATILE),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar.top;
    ///
    /// public class ToolbarPhone {
    ///     private boolean mUrlFocusChangeInProgress;
    /// }
    /// ```
    ///
    /// **Add and remove annotations.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarPhone",
    ///     # Brave's tests no longer reach it, and its nullness is now checked.
    ///     java.field("mLocationBar", add_annotation = "Nullable", remove_annotation = "VisibleForTesting"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar.top;
    ///
    /// public class ToolbarPhone {
    ///     @VisibleForTesting LocationBar mLocationBar;
    /// }
    /// ```
    ///
    /// **Rename a field and its uses.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarPhone",
    ///     # Brave declares a field of this name in its subclass.
    ///     java.field("mHomeButton", rename = "mChromiumHomeButton"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar.top;
    ///
    /// public class ToolbarPhone {
    ///     private ImageButton mHomeButton;
    ///
    ///     void update() {
    ///         mHomeButton.setVisibility(View.VISIBLE);
    ///     }
    /// }
    /// ```
    fn field<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] visibility: Option<ValueTyped<'v, VisibilityValue>>,
        #[starlark(require = named)] add: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] set_value: Option<&str>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("java.field", &children.items, &[Verb::Remove])?;
        let mut actions = modifier_actions(visibility, add, drop)?;
        actions.extend(annotation_actions("java.field", add_annotation, remove_annotation)?);
        if let Some(value) = set_value {
            actions.push(Action::SetValue(value.to_owned()));
        }
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::Java(JavaKind::Field), name, actions, &children)?;
        let shared =
            SharedKeywords { remove, rename, ..Default::default() }.actions("java.field")?;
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
    /// - `disable()`: comments the statement holding the call out.
    /// - `argument_position`: where `add_argument` goes among the arguments,
    ///   from 0.
    ///
    /// Examples:
    ///
    /// **Insert a statement after a call matched by an argument.**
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
    ///
    /// **Add an argument.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarPhone",
    ///     java.method(
    ///         "update",
    ///         # Tell the button it is shown in Brave's theme.
    ///         java.call("setButtonTheme", add_argument = "BraveTheme.DEFAULT"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar.top;
    ///
    /// public class ToolbarPhone {
    ///     void update() {
    ///         setButtonTheme(mHomeButton);
    ///     }
    /// }
    /// ```
    ///
    /// **Add an argument at a position.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarPhone",
    ///     java.method(
    ///         "update",
    ///         # The theme comes before the flag the button is created with.
    ///         java.call("createButton", add_argument = "BraveTheme.DEFAULT", argument_position = 1),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar.top;
    ///
    /// public class ToolbarPhone {
    ///     void update() {
    ///         mHomeButton = createButton(mContext, true);
    ///     }
    /// }
    /// ```
    ///
    /// **Call another method instead.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarPhone",
    ///     java.method(
    ///         "update",
    ///         # Brave's version also records the visibility.
    ///         java.call("setVisibility", replace_callee = "setBraveVisibility"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar.top;
    ///
    /// public class ToolbarPhone {
    ///     void update() {
    ///         mHomeButton.setVisibility(View.VISIBLE);
    ///     }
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
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named)] argument_position: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, disable, .. } =
            positional("java.call", &children.items, &[Verb::Disable])?;
        let node = call_scope(
            eval,
            Kind::Java(JavaKind::Call),
            callee,
            &children,
            where_arg,
            add_argument,
            replace_callee,
            insert_before,
            insert_after,
            None,
        )?;
        let node = with_nth(eval, node, nth)?;
        let node = with_argument_position(eval, node, argument_position)?;
        let shared = SharedKeywords { disable, ..Default::default() }.actions("java.call")?;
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
    /// - `remove()`: removes the statement's lines; not with `replace`.
    /// - `nth`: which of the statements matching within the enclosing scope,
    ///   from 1.
    /// - `disable()`: comments the statement out, keeping its text.
    ///
    /// Examples:
    ///
    /// **Insert a statement after another.**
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
    ///
    /// **Replace a statement.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarPhone",
    ///     java.method(
    ///         "update",
    ///         # Brave's colour helper picks the background.
    ///         java.statement(
    ///             "mBackground = Color.WHITE;",
    ///             replace = "mBackground = BraveColors.toolbarBackground(mContext);",
    ///         ),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.toolbar.top;
    ///
    /// public class ToolbarPhone {
    ///     void update() {
    ///         mBackground = Color.WHITE;
    ///     }
    /// }
    /// ```
    fn statement<'v>(
        #[starlark(require = pos)] text: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("java.statement", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = statement_scope(
            eval,
            Kind::Java(JavaKind::Statement),
            "java.statement",
            text,
            &children,
            insert_before,
            insert_after,
            replace,
            remove,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = SharedKeywords { disable, ..Default::default() }.actions("java.statement")?;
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
    /// - `remove()`: removes the `if`, with the comments directly above it.
    /// - `disable()`: comments the `if` out, keeping its text.
    ///
    /// Examples:
    ///
    /// **Extend a condition with `||`.**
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
    ///
    /// **Extend a condition with `&&`.**
    ///
    /// ```python
    /// java.type(
    ///     "MultiWindowUtils",
    ///     java.method(
    ///         "canEnterMultiWindow",
    ///         # Brave only allows it when its own setting agrees.
    ///         java.condition("isMultiWindowSupported()", add_and = "BraveMultiWindowUtils.isEnabled()"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.multiwindow;
    ///
    /// public class MultiWindowUtils {
    ///     boolean canEnterMultiWindow() {
    ///         if (isMultiWindowSupported()) {
    ///             return true;
    ///         }
    ///         return false;
    ///     }
    /// }
    /// ```
    ///
    /// **Prepend to the branch.**
    ///
    /// ```python
    /// java.type(
    ///     "MultiWindowUtils",
    ///     java.method(
    ///         "canEnterMultiWindow",
    ///         # Record the check before upstream's branch acts on it.
    ///         java.condition("isMultiWindowSupported()", prepend = "BraveStats.recordMultiWindowCheck();"),
    ///     ),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.multiwindow;
    ///
    /// public class MultiWindowUtils {
    ///     boolean canEnterMultiWindow() {
    ///         if (isMultiWindowSupported()) {
    ///             return true;
    ///         }
    ///         return false;
    ///     }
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
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("java.condition", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = condition_scope(
            eval,
            Kind::Java(JavaKind::Condition),
            expr,
            &children,
            add_or,
            add_and,
            prepend,
            insert_before,
            insert_after,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared =
            SharedKeywords { remove, disable, ..Default::default() }.actions("java.condition")?;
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
    /// **Append an element.**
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
    ///
    /// **Remove an element.**
    ///
    /// ```python
    /// java.type(
    ///     "ChromeContextMenuItem",
    ///     # Brave has no "open in new tab" item here.
    ///     java.initialiser("MENU_IDS", remove_element = "R.id.contextmenu_open_in_new_tab"),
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
    ///
    /// **Replace an element.**
    ///
    /// ```python
    /// java.type(
    ///     "ChromeContextMenuItem",
    ///     # Brave's item takes the copy-link slot.
    ///     java.initialiser(
    ///         "MENU_IDS",
    ///         replace_element = {"R.id.contextmenu_copy_link_address": "R.id.contextmenu_copy_clean_link"},
    ///     ),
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
            Kind::Java(JavaKind::Initialiser),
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
    /// - `remove()`: removes the switch, with the comments directly above it.
    /// - `disable()`: comments the switch out, keeping its text.
    ///
    /// Examples:
    ///
    /// **Add a case.**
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
    fn switch<'v>(
        #[starlark(require = pos)] expr: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_case: Option<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("java.switch", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = switch_scope(
            eval,
            Kind::Java(JavaKind::Switch),
            "java.switch",
            expr,
            &children,
            add_case,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared =
            SharedKeywords { remove, disable, ..Default::default() }.actions("java.switch")?;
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
    /// - `remove()`: removes the case group; nothing else goes with it.
    ///
    /// Examples:
    ///
    /// **Add a label to a case.**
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
    ///
    /// **Prepend to a case's statements.**
    ///
    /// ```python
    /// java.type(
    ///     "BottomBarView",
    ///     java.method(
    ///         "getContainerForAction",
    ///         java.switch(
    ///             "actionId",
    ///             # Record the action before upstream returns its container.
    ///             java.case("ActionId.GLIC", prepend = "BraveStats.recordGlic();"),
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
    fn case<'v>(
        #[starlark(require = pos)] label: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("java.case", &children.items, &[Verb::Remove])?;
        let node = case_scope(
            eval,
            Kind::Java(JavaKind::Case),
            "java.case",
            label,
            &children,
            add_entries,
            prepend,
            false,
        )?;
        let shared = SharedKeywords { remove, ..Default::default() }.actions("java.case")?;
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
    /// - `remove()`: removes the annotation, with its line if it has one to
    ///   itself.
    /// - `replace`: the annotation, arguments and all, that replaces it; not
    ///   with `remove`.
    ///
    /// Examples:
    ///
    /// **Remove an annotation, or replace one.**
    ///
    /// ```python
    /// java.type(
    ///     "ToolbarManager",
    ///     java.method(
    ///         "updateButtonVisibility",
    ///         # BraveToolbarManager calls it outside tests.
    ///         java.annotation("VisibleForTesting", remove()),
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
        #[starlark(require = named)] replace: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("java.annotation", &children.items, &[Verb::Remove])?;
        let actions = match (remove, replace) {
            (true, Some(_)) => bail!("java.annotation: give `remove` or `replace`, not both"),
            (true, None) => vec![Action::Statement(Statement::Remove)],
            (false, Some(code)) => vec![Action::Statement(Statement::Replace(Code::new(code)))],
            (false, None) => Vec::new(),
        };
        let name = name.trim_start_matches('@');
        declare(eval, Kind::Java(JavaKind::Annotation), name, actions, &children)
    }

    /// The enclosing type's `static { ... }` block.
    ///
    /// Binds the static initialiser of the enclosing `java.type` or
    /// `java.enum`. Code scopes nest in it.
    ///
    /// - `prepend`: statements inserted at the start of the block.
    /// - `append`: statements inserted at the end of the block.
    /// - `remove()`: removes the block, with the comments directly above it.
    ///
    /// Examples:
    ///
    /// **Append to the static block.**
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
    ///
    /// **Prepend to the static block.**
    ///
    /// ```python
    /// java.type(
    ///     "ChromeFeatureList",
    ///     # Brave's flags must be known before upstream's are cached.
    ///     java.static_block(prepend = "BraveFeatureList.registerFlags();"),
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
    fn static_block<'v>(
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("java.static_block", &children.items, &[Verb::Remove])?;
        let mut actions = Vec::new();
        if let Some(code) = prepend {
            actions.push(Action::Prepend(Code::new(code)));
        }
        if let Some(code) = append {
            actions.push(Action::Append(vec![Code::new(code)]));
        }
        let node = declare(eval, Kind::Java(JavaKind::StaticBlock), "", actions, &children)?;
        let shared =
            SharedKeywords { remove, ..Default::default() }.actions("java.static_block")?;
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
    /// - `visibility`: its access: `java.PUBLIC`, `java.PROTECTED`,
    ///   `java.PRIVATE`, or `java.PACKAGE` for none.
    /// - `add`: a modifier, or a list of them, to add, placed where Java orders
    ///   them.
    /// - `drop`: a modifier, or a list of them, to drop.
    /// - `add_annotation`: an annotation, or a list of them, added above it,
    ///   `@` optional.
    /// - `remove_annotation`: the name of an annotation, or a list of them, to
    ///   remove from it.
    /// - `remove()`: removes the enum, with the comments directly above it.
    /// - `rename`: renames the enum and every code token of its name in the
    ///   file.
    ///
    /// Examples:
    ///
    /// **Add constants.**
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
    ///
    /// **Change an enum's access and drop a modifier.**
    ///
    /// ```python
    /// java.type(
    ///     "SearchEngineAdapter",
    ///     # Brave's adapter reads the sections, so the enum cannot stay private.
    ///     java.enum("Section", visibility = java.PROTECTED, drop = java.STATIC),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.search_engines.settings;
    ///
    /// public class SearchEngineAdapter {
    ///     private static enum Section {
    ///         PREPOPULATED,
    ///         RECENT
    ///     }
    /// }
    /// ```
    ///
    /// **Add a modifier.**
    ///
    /// ```python
    /// java.type(
    ///     "SearchEngineAdapter",
    ///     # Brave's sections hold floating-point weights.
    ///     java.enum("Section", add = java.STRICTFP),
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
    ///
    /// **Add and remove annotations.**
    ///
    /// ```python
    /// java.type(
    ///     "SearchEngineAdapter",
    ///     # Brave's native code reads the sections.
    ///     java.enum("Section", add_annotation = "JniIgnoreNatives", remove_annotation = "Deprecated"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.search_engines.settings;
    ///
    /// public class SearchEngineAdapter {
    ///     @Deprecated
    ///     enum Section {
    ///         PREPOPULATED,
    ///         RECENT
    ///     }
    /// }
    /// ```
    ///
    /// **Rename an enum and its uses.**
    ///
    /// ```python
    /// java.type(
    ///     "SearchEngineAdapter",
    ///     # Brave defines its own Section.
    ///     java.enum("Section", rename = "ChromiumSection"),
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
    ///
    ///     Section mSection = Section.RECENT;
    /// }
    /// ```
    fn r#enum<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named)] visibility: Option<ValueTyped<'v, VisibilityValue>>,
        #[starlark(require = named)] add: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] add_annotation: Option<Value<'v>>,
        #[starlark(require = named)] remove_annotation: Option<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("java.enum", &children.items, &[Verb::Remove])?;
        let mut actions = modifier_actions(visibility, add, drop)?;
        actions.extend(annotation_actions("java.enum", add_annotation, remove_annotation)?);
        let added = entries("java.enum", add_entries)?;
        if !added.is_empty() {
            actions.push(Action::AddEntries { entries: added, last: None });
        }
        let node = declare(eval, Kind::Java(JavaKind::Enum), name, actions, &children)?;
        let shared =
            SharedKeywords { remove, rename, ..Default::default() }.actions("java.enum")?;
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
    /// - `visibility`: its access: `java.PUBLIC`, `java.PROTECTED`,
    ///   `java.PRIVATE`, or `java.PACKAGE` for none.
    /// - `add`: a modifier, or a list of them, to add, placed where Java orders
    ///   them.
    /// - `drop`: a modifier, or a list of them, to drop.
    /// - `remove()`: removes the annotation type, with the comments directly
    ///   above it.
    /// - `rename`: renames it and every code token of its name in the file.
    ///
    /// Examples:
    ///
    /// **Add a constant.**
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
    ///
    /// **Change an annotation type's access.**
    ///
    /// ```python
    /// java.type(
    ///     "ContextMenuUma",
    ///     # Brave's code outside the package reads the actions.
    ///     java.intdef("Action", visibility = java.PUBLIC),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.contextmenu;
    ///
    /// class ContextMenuUma {
    ///     @IntDef({Action.OPEN_IN_NEW_TAB})
    ///     @interface Action {
    ///         int OPEN_IN_NEW_TAB = 0;
    ///     }
    /// }
    /// ```
    ///
    /// **Add and drop modifiers.**
    ///
    /// ```python
    /// java.type(
    ///     "ContextMenuUma",
    ///     # Brave's list needs no explicit static.
    ///     java.intdef("Action", drop = java.STATIC),
    ///     # Brave's source list is strict about floating point.
    ///     java.intdef("Source", add = java.STRICTFP),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.contextmenu;
    ///
    /// class ContextMenuUma {
    ///     @IntDef({Action.OPEN_IN_NEW_TAB})
    ///     static @interface Action {
    ///         int OPEN_IN_NEW_TAB = 0;
    ///     }
    ///
    ///     @IntDef({Source.LINK})
    ///     @interface Source {
    ///         int LINK = 0;
    ///     }
    /// }
    /// ```
    ///
    /// **Rename an annotation type and its uses.**
    ///
    /// ```python
    /// java.type(
    ///     "ContextMenuUma",
    ///     # Brave defines its own Action list.
    ///     java.intdef("Action", rename = "ChromiumAction"),
    /// )
    /// ```
    ///
    /// ```java upstream
    /// package org.chromium.chrome.browser.contextmenu;
    ///
    /// class ContextMenuUma {
    ///     @IntDef({Action.OPEN_IN_NEW_TAB})
    ///     @interface Action {
    ///         int OPEN_IN_NEW_TAB = 0;
    ///     }
    /// }
    /// ```
    fn intdef<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named)] visibility: Option<ValueTyped<'v, VisibilityValue>>,
        #[starlark(require = named)] add: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] drop: Option<OneOrMany<'v, JavaModifierValue>>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("java.intdef", &children.items, &[Verb::Remove])?;
        let mut actions = modifier_actions(visibility, add, drop)?;
        let added = entries("java.intdef", add_entries)?;
        if !added.is_empty() {
            actions.push(Action::AddEntries { entries: added, last: None });
        }
        let node = declare(eval, Kind::Java(JavaKind::IntDef), name, actions, &children)?;
        let shared =
            SharedKeywords { remove, rename, ..Default::default() }.actions("java.intdef")?;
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
    /// **Prepend to a method of an anonymous class.**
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
    ///
    /// **Tell anonymous classes apart by their arguments.**
    ///
    /// ```python
    /// java.type(
    ///     "TabListEditorManager",
    ///     java.method(
    ///         "createTabListEditor",
    ///         # Only the controller built for the tab group editor is Brave's.
    ///         java.anonymous(
    ///             "TabListEditorController",
    ///             # Close the editor when the user goes back.
    ///             java.method("handleBackPress", prepend = "BraveTabListEditor.onBackPress();"),
    ///             args = "mGroupModel",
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
    ///         mController = new TabListEditorController(mModel) {
    ///             public boolean handleBackPress() {
    ///                 return hide();
    ///             }
    ///         };
    ///         mGroupController = new TabListEditorController(mGroupModel) {
    ///             public boolean handleBackPress() {
    ///                 return hide();
    ///             }
    ///         };
    ///     }
    /// }
    /// ```
    ///
    /// **Append a member.**
    ///
    /// ```python
    /// java.type(
    ///     "TabListEditorManager",
    ///     java.method(
    ///         "createTabListEditor",
    ///         # Brave's editor remembers whether it was shown.
    ///         java.anonymous("TabListEditorController", append = "private boolean mBraveShown;"),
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
            actions.push(Action::Prepend(Code::new(code)));
        }
        if let Some(code) = append {
            actions.push(Action::Append(vec![Code::new(code)]));
        }
        let node =
            declare(eval, Kind::Java(JavaKind::Anonymous), r#type, actions, &children.items)?;
        let node = qualify(eval, node, args.map(|a| Qualifier::Argument(collapse(a))));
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
    /// **Replace the constructed type.**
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
    /// **Require exactly one site.**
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
            Kind::Java(JavaKind::Construction),
            "java.construction",
            r#type,
            Some(replace),
            None,
            expect,
        )
    }
}
