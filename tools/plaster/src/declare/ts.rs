// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The `ts` namespace: TypeScript scopes and their actions.

use anyhow::{bail, Result};
use starlark::environment::GlobalsBuilder;
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::values::dict::DictRef;
use starlark::values::tuple::UnpackTuple;
use starlark::values::Value;

use crate::decl::{Action, Elements, Kind, Statement, TsKind};

use super::keywords::{
    around, body_actions, codes, entries, positional, strings, with_actions,
    with_argument_position, with_nth, Positional, SharedKeywords,
};
use super::scopes::{call_scope, statement_scope};
use super::values::Verb;
use super::{actions_of, declare, Node};

/// The members `add_members` adds, after the member `after` names.
pub(super) fn ts_members_action<'v>(
    what: &str,
    add_members: Option<Value<'v>>,
    after: Option<&str>,
) -> Result<Vec<Action>> {
    let members = codes(what, "add_members", add_members)?;
    match (members.is_empty(), after) {
        (true, Some(_)) => bail!("{what}: `after` places `add_members`' members"),
        (true, None) => Ok(Vec::new()),
        (false, after) => Ok(vec![Action::AddMembers { members, after: after.map(str::to_owned) }]),
    }
}

/// Elements as `append_element`, `remove_element` and `replace_element`
/// edit them, in that order of application.
pub(super) fn element_actions<'v>(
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
    Ok(actions)
}

#[starlark_module]
pub(super) fn ts_members(builder: &mut GlobalsBuilder) {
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
    /// **Add an import statement.**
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
    /// **Add a name to a module's named imports.**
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
        declare(eval, Kind::Ts(TsKind::Imports), "", actions, &[])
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
    /// - `remove()`: removes the class's lines, with the comment lines directly
    ///   above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// **Edit a method of a class.**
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
    /// **Add a member at the end of the class.**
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
    ///
    /// **Add a member after another.**
    ///
    /// ```python
    /// # Put the toggle's handler right after the sync-all handler.
    /// ts.type(
    ///     "SyncControlsElement",
    ///     add_members = "protected onAiChatToggle_() {}",
    ///     after = "onSyncAllChange_",
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export class SyncControlsElement extends CrLitElement {
    ///   protected onSyncAllChange_() {}
    ///
    ///   protected onDone_() {}
    /// }
    /// ```
    ///
    /// **Rename a class.**
    ///
    /// ```python
    /// # Brave subclasses the element, so upstream's becomes its base.
    /// ts.type("SyncControlsElement", rename = "SyncControlsElementBase")
    /// ```
    ///
    /// ```ts upstream
    /// export class SyncControlsElement extends CrLitElement {}
    ///
    /// customElements.define('sync-controls', SyncControlsElement);
    /// ```
    fn r#type<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_members: Option<Value<'v>>,
        #[starlark(require = named)] after: Option<&str>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("ts.type", &children.items, &[Verb::Remove])?;
        let actions = ts_members_action("ts.type", add_members, after)?;
        let node = declare(eval, Kind::Ts(TsKind::Type), name, actions, &children)?;
        let shared = SharedKeywords { remove, rename, ..Default::default() }.actions("ts.type")?;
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
    /// - `remove()`: removes the interface's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// **Add members after a given member.**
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
    ///
    /// **Rename an interface.**
    ///
    /// ```python
    /// # Brave extends the interface, so upstream's becomes its base.
    /// ts.interface("SyncPrefs", rename = "SyncPrefsBase")
    /// ```
    ///
    /// ```ts upstream
    /// export interface SyncPrefs {
    ///   typedUrlsSynced: boolean;
    /// }
    ///
    /// export function getPrefs(): SyncPrefs {
    ///   return {typedUrlsSynced: true};
    /// }
    /// ```
    fn interface<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_members: Option<Value<'v>>,
        #[starlark(require = named)] after: Option<&str>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("ts.interface", &children.items, &[Verb::Remove])?;
        let mut actions = ts_members_action("ts.interface", add_members, after)?;
        actions.extend(
            SharedKeywords { remove, rename, ..Default::default() }.actions("ts.interface")?,
        );
        if actions.is_empty() {
            bail!("ts.interface: none of `add_members`, `remove` and `rename` given");
        }
        declare(eval, Kind::Ts(TsKind::Interface), name, actions, &children)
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
    /// - `remove()`: removes the method's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    /// - `before_return`: code inserted on lines before each `return` of the
    ///   body, those of nested functions and arrow functions aside. A `return`
    ///   sharing its line, or held by an `if` or `else` without braces, is a
    ///   conflict.
    /// - `disable()`: comments the method's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// **Insert code at the start of a method.**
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
    /// **Return early from a static method.**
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
    ///
    /// **Insert code at the end of a method.**
    ///
    /// ```python
    /// ts.type(
    ///     "AppElement",
    ///     # Register Brave's listeners once the element's own are.
    ///     ts.method("connectedCallback", append = "this.addBraveListeners_();"),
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
    ///
    /// **Rename a method.**
    ///
    /// ```python
    /// ts.type(
    ///     "AppElement",
    ///     # Brave's override calls upstream's method under another name.
    ///     ts.method("onScroll_", rename = "onScrollImpl_"),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export class AppElement extends CrLitElement {
    ///   private onScroll_() {}
    ///
    ///   override connectedCallback() {
    ///     this.addEventListener('scroll', this.onScroll_);
    ///   }
    /// }
    /// ```
    ///
    /// **Insert code before each `return` of a method.**
    ///
    /// ```python
    /// ts.type(
    ///     "SettingsScreen",
    ///     # Report the visibility Brave computes.
    ///     ts.method("isSettingVisible", before_return = "reportVisibility(setting);"),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// export class SettingsScreen extends UI.Widget.VBox {
    ///   isSettingVisible(setting: Setting): boolean {
    ///     if (!setting.visible) {
    ///       return false;
    ///     }
    ///     return true;
    ///   }
    /// }
    /// ```
    fn method<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("ts.method", &children.items, &[Verb::Remove, Verb::Disable])?;
        let mut actions = body_actions(prepend, append);
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::Ts(TsKind::Method), name, actions, &children)?;
        let node = with_nth(eval, node, nth)?;
        let shared =
            SharedKeywords { remove, rename, disable, before_return, ..Default::default() }
                .actions("ts.method")?;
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
    /// **Declare reactive properties.**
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
            vec![Action::Elements(Elements::Append(properties))]
        };
        declare(eval, Kind::Ts(TsKind::Properties), "", actions, &children.items)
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
    /// - `remove()`: removes the enum's lines, with the comment lines directly
    ///   above them. A removed enum takes nothing else, so it cannot be
    ///   combined with `add_entries`.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// **Add an entry.**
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
    ///
    /// **Rename an enum.**
    ///
    /// ```python
    /// # Brave extends the enum, so upstream's becomes its base.
    /// ts.enum("SyncState", rename = "SyncStateBase")
    /// ```
    ///
    /// ```ts upstream
    /// export enum SyncState {
    ///   OFF = 0,
    ///   ON = 1,
    /// }
    ///
    /// export const initial: SyncState = SyncState.OFF;
    /// ```
    fn r#enum<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] add_entries: Option<Value<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("ts.enum", &children.items, &[Verb::Remove])?;
        let entries = entries("ts.enum", add_entries)?;
        let mut actions = match entries.is_empty() {
            true => Vec::new(),
            false => vec![Action::AddEntries { entries, last: None }],
        };
        actions.extend(SharedKeywords { remove, rename, ..Default::default() }.actions("ts.enum")?);
        if actions.is_empty() {
            bail!("ts.enum: none of `add_entries`, `remove` and `rename` given");
        }
        declare(eval, Kind::Ts(TsKind::Enum), name, actions, &children)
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
    /// - `remove()`: removes the declaration's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// **Append an element to an array.**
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
    /// **Append several elements.**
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
    ///
    /// **Remove an element from an array.**
    ///
    /// ```python
    /// # Brave has no Apps sync.
    /// ts.variable("syncPrefsIndividualDataTypes", remove_element = "'appsSynced'")
    /// ```
    ///
    /// ```ts upstream
    /// export const syncPrefsIndividualDataTypes: string[] = [
    ///   'appsSynced',
    ///   'wifiConfigurationsSynced',
    /// ];
    /// ```
    ///
    /// **Replace an element of an array.**
    ///
    /// ```python
    /// # Brave syncs Wi-Fi through its own preference.
    /// ts.variable("syncPrefsIndividualDataTypes", replace_element = {"'wifiConfigurationsSynced'": "'braveWifiSynced'"})
    /// ```
    ///
    /// ```ts upstream
    /// export const syncPrefsIndividualDataTypes: string[] = [
    ///   'appsSynced',
    ///   'wifiConfigurationsSynced',
    /// ];
    /// ```
    ///
    /// **Rename a variable.**
    ///
    /// ```python
    /// # Brave's override builds the list that upstream's name held.
    /// ts.variable("syncPrefsIndividualDataTypes", rename = "syncPrefsIndividualDataTypesBase")
    /// ```
    ///
    /// ```ts upstream
    /// export const syncPrefsIndividualDataTypes: string[] = ['appsSynced'];
    ///
    /// export function count(): number {
    ///   return syncPrefsIndividualDataTypes.length;
    /// }
    /// ```
    fn variable<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] append_element: Option<Value<'v>>,
        #[starlark(require = named)] remove_element: Option<Value<'v>>,
        #[starlark(require = named)] replace_element: Option<DictRef<'v>>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("ts.variable", &children.items, &[Verb::Remove])?;
        let actions =
            element_actions("ts.variable", append_element, remove_element, replace_element)?;
        let node = declare(eval, Kind::Ts(TsKind::Variable), name, actions, &children)?;
        let shared =
            SharedKeywords { remove, rename, ..Default::default() }.actions("ts.variable")?;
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
    /// - `remove()`: removes the function's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    /// - `before_return`: code inserted on lines before each `return` of the
    ///   body, those of nested functions and arrow functions aside. A `return`
    ///   sharing its line, or held by an `if` or `else` without braces, is a
    ///   conflict.
    /// - `disable()`: comments the function's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// **Insert a statement in a function.**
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
    ///
    /// **Insert code at the start of a function.**
    ///
    /// ```python
    /// # Brave's routes need their registry first.
    /// ts.function("createRoutes", prepend = "registerBraveRoutes();")
    /// ```
    ///
    /// ```ts upstream
    /// function createRoutes(): SettingsRoutes {
    ///   const r: Partial<SettingsRoutes> = {};
    ///   return r as unknown as SettingsRoutes;
    /// }
    /// ```
    ///
    /// **Insert code at the end of a function.**
    ///
    /// ```python
    /// # Brave adds its routes once upstream's are built.
    /// ts.function("createRoutes", append = "addBraveRoutes(r);")
    /// ```
    ///
    /// ```ts upstream
    /// function createRoutes(): SettingsRoutes {
    ///   const r: Partial<SettingsRoutes> = {};
    ///   r.BASIC = new Route('/');
    ///   return r as unknown as SettingsRoutes;
    /// }
    /// ```
    ///
    /// **Insert code before each `return` of a function.**
    ///
    /// ```python
    /// # Brave adds its routes before the router is returned.
    /// ts.function("createRoutes", before_return = "addBraveRoutes(r);")
    /// ```
    ///
    /// ```ts upstream
    /// function createRoutes(): SettingsRoutes {
    ///   const r: Partial<SettingsRoutes> = {};
    ///   r.BASIC = new Route('/');
    ///   return r as unknown as SettingsRoutes;
    /// }
    /// ```
    ///
    /// **Rename a function.**
    ///
    /// ```python
    /// # Brave's own createRoutes() builds on upstream's.
    /// ts.function("createRoutes", rename = "createUpstreamRoutes")
    /// ```
    ///
    /// ```ts upstream
    /// export function createRoutes(): SettingsRoutes {
    ///   return new SettingsRoutes();
    /// }
    ///
    /// export const routes = createRoutes();
    /// ```
    fn function<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("ts.function", &children.items, &[Verb::Remove, Verb::Disable])?;
        let actions = body_actions(prepend, append);
        let node = declare(eval, Kind::Ts(TsKind::Function), name, actions, &children)?;
        let shared =
            SharedKeywords { remove, rename, disable, before_return, ..Default::default() }
                .actions("ts.function")?;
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
    /// - `remove()`: removes the key, with its value and the comma after it.
    ///
    /// Examples:
    ///
    /// **Add entries after a key.**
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
    ///
    /// **Replace a key's value.**
    ///
    /// ```python
    /// ts.function(
    ///     "getSyncAllPrefs",
    ///     # Brave leaves wifi configurations off by default.
    ///     ts.object_key("wifiConfigurationsSynced", set = "false"),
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
    fn object_key<'v>(
        #[starlark(require = pos)] key: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] set: Option<&str>,
        #[starlark(require = named)] insert_after: Option<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("ts.object_key", &children.items, &[Verb::Remove])?;
        let mut actions = Vec::new();
        if let Some(value) = set {
            actions.push(Action::SetValue(value.to_owned()));
        }
        let entries = strings("ts.object_key", "insert_after", insert_after)?;
        if !entries.is_empty() {
            actions.push(Action::InsertElementsAfter(entries));
        }
        let node = declare(eval, Kind::Ts(TsKind::ObjectKey), key, actions, &children)?;
        let node = with_nth(eval, node, nth)?;
        let shared = SharedKeywords { remove, ..Default::default() }.actions("ts.object_key")?;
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
    /// - `remove()`: removes the statement holding the call. It takes no other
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
    /// - `disable()`: comments the call's statement's lines out, keeping their
    ///   text.
    /// - `argument_position`: the position, counting from 0, at which
    ///   `add_argument` inserts its argument, instead of after the last.
    ///
    /// Examples:
    ///
    /// **Remove a call.**
    ///
    /// ```python
    /// # Leave the element registration to Brave's override.
    /// ts.call("customElements.define", remove(), where_arg = "SettingsPeoplePageElement")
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
    /// **Add an argument to a call.**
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
    ///
    /// **Replace the callee of a call.**
    ///
    /// ```python
    /// ts.function(
    ///     "register",
    ///     # Brave defines its elements with its own helper.
    ///     ts.call("customElements.define", replace_callee = "defineBraveElement"),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// function register() {
    ///   customElements.define('settings-page', SettingsPage);
    /// }
    /// ```
    ///
    /// **Add an argument at a position.**
    ///
    /// ```python
    /// ts.function(
    ///     "register",
    ///     # Brave's helper takes its options before the constructor.
    ///     ts.call("defineElement", add_argument = "{brave: true}", argument_position = 1),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// function register() {
    ///   defineElement('settings-page', SettingsPage);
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
        let Positional { scopes: children, remove, disable } =
            positional("ts.call", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = call_scope(
            eval,
            Kind::Ts(TsKind::Call),
            callee,
            &children,
            where_arg,
            add_argument,
            replace_callee,
            insert_before,
            insert_after,
            None,
        )?;
        if remove && !actions_of(eval, &node).is_empty() {
            bail!("ts.call: a call removed takes no other action");
        }
        let remove = remove.then_some(Action::Statement(Statement::Remove));
        let node = with_actions(eval, node, remove.into_iter().collect())?;
        let node = with_nth(eval, node, nth)?;
        let node = with_argument_position(eval, node, argument_position)?;
        let shared = SharedKeywords { disable, ..Default::default() }.actions("ts.call")?;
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
    /// - `remove()`: removes the statement's lines, with the comment lines
    ///   directly above them.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `disable()`: comments the statement's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// **Insert a statement before another.**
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
    ///
    /// **Replace a statement.**
    ///
    /// ```python
    /// ts.function(
    ///     "createRoutes",
    ///     # Brave's router replaces upstream's.
    ///     ts.statement("const r: Partial<SettingsRoutes> = {};", replace = "const r: Partial<SettingsRoutes> = createBraveRoutes();"),
    /// )
    /// ```
    ///
    /// ```ts upstream
    /// function createRoutes(): SettingsRoutes {
    ///   const r: Partial<SettingsRoutes> = {};
    ///   return r as unknown as SettingsRoutes;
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
            positional("ts.statement", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = statement_scope(
            eval,
            Kind::Ts(TsKind::Statement),
            "ts.statement",
            text,
            &children,
            insert_before,
            insert_after,
            replace,
            remove,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = SharedKeywords { disable, ..Default::default() }.actions("ts.statement")?;
        with_actions(eval, node, shared)
    }
}
