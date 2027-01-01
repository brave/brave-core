// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The `py` namespace: Python scopes and their actions.

use anyhow::{bail, Result};
use starlark::environment::GlobalsBuilder;
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::values::dict::DictRef;
use starlark::values::tuple::UnpackTuple;
use starlark::values::Value;

use crate::code::collapse;
use crate::decl::{Action, Code, Elements, Kind, PyKind, Qualifier, Statement};

use super::keywords::{
    around, positional, qualify, strings, with_actions, with_argument_position, with_nth,
    Positional, SharedKeywords,
};
use super::scopes::{call_scope, condition_scope, statement_scope};
use super::ts::element_actions;
use super::values::Verb;
use super::{actions_of, declare, Node};

#[starlark_module]
pub(super) fn py_members(builder: &mut GlobalsBuilder) {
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
    /// **Load the override beside the file.**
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
    /// **Load a named override.**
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
        declare(eval, Kind::Py(PyKind::Override), "", vec![action], &[])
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
    /// **Add an import.**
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
        declare(eval, Kind::Py(PyKind::Imports), "", vec![Action::AddImports(statements)], &[])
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
    /// - `remove()`: removes the class's lines, with the comment lines directly
    ///   above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    ///
    /// Examples:
    ///
    /// **Add a field after another.**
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
    ///
    /// **Add a decorator.**
    ///
    /// ```python
    /// # Order versions, as Brave compares them.
    /// py.type("Version", add_decorator = "functools.total_ordering")
    /// ```
    ///
    /// ```python upstream
    /// class Version:
    ///     def __init__(self, major):
    ///         self.major = major
    /// ```
    ///
    /// **Add code at the end of a class.**
    ///
    /// ```python
    /// # Name the channel Brave builds for.
    /// py.type("Version", append = 'BRAVE_CHANNEL = "release"')
    /// ```
    ///
    /// ```python upstream
    /// class Version:
    ///     def __init__(self, major):
    ///         self.major = major
    /// ```
    ///
    /// **Rename a class.**
    ///
    /// ```python
    /// # Use Brave's signer class throughout the file.
    /// py.type("Signer", rename = "BraveSigner")
    /// ```
    ///
    /// ```python upstream
    /// class Signer:
    ///     pass
    ///
    ///
    /// def sign(config):
    ///     return Signer().run(config)
    /// ```
    fn r#type<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] add_decorator: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] rename: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("py.type", &children.items, &[Verb::Remove])?;
        let mut actions = py_definition_actions("py.type", None, append, add_decorator)?;
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::Py(PyKind::Type), name, actions, &children)?;
        let shared = SharedKeywords { remove, rename, ..Default::default() }.actions("py.type")?;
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
    /// - `remove()`: removes the function's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    /// - `before_return`: code inserted on lines before each `return` of the
    ///   body, those of nested functions aside.
    /// - `disable()`: comments the function's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// **Insert code before a statement.**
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
    /// **Add code before each return.**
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
    ///
    /// **Add code at the start, after the docstring.**
    ///
    /// ```python
    /// # Set up Brave's logging before the work starts.
    /// py.function("sign_all", prepend = "brave_logging.setup()")
    /// ```
    ///
    /// ```python upstream
    /// def sign_all(config):
    ///     """Signs every part."""
    ///     run(config)
    /// ```
    ///
    /// **Add code at the end.**
    ///
    /// ```python
    /// # Flush Brave's logs once the work is done.
    /// py.function("sign_all", append = "brave_logging.flush()")
    /// ```
    ///
    /// ```python upstream
    /// def sign_all(config):
    ///     """Signs every part."""
    ///     run(config)
    /// ```
    ///
    /// **Add a decorator.**
    ///
    /// ```python
    /// # Trace the signing steps.
    /// py.function("sign_all", add_decorator = "brave_logging.traced")
    /// ```
    ///
    /// ```python upstream
    /// def sign_all(config):
    ///     """Signs every part."""
    ///     run(config)
    /// ```
    ///
    /// **Rename a function.**
    ///
    /// ```python
    /// # Brave signs more than Chromium does.
    /// py.function("sign_all", rename = "brave_sign_all")
    /// ```
    ///
    /// ```python upstream
    /// def sign_all(config):
    ///     """Signs every part."""
    ///     run(config)
    ///
    ///
    /// def main(config):
    ///     sign_all(config)
    /// ```
    fn function<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] add_decorator: Option<&str>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("py.function", &children.items, &[Verb::Remove, Verb::Disable])?;
        let mut actions = py_definition_actions("py.function", prepend, append, add_decorator)?;
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::Py(PyKind::Function), name, actions, &children)?;
        let shared =
            SharedKeywords { remove, rename, disable, before_return, ..Default::default() }
                .actions("py.function")?;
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
    /// - `remove()`: removes the method's lines, with the comment lines
    ///   directly above them.
    /// - `rename`: renames the declaration and every code token of its name in
    ///   the file, as a `chromium_src` `#define` would.
    /// - `before_return`: code inserted on lines before each `return` of the
    ///   body, those of nested functions aside.
    /// - `disable()`: comments the method's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// **Insert a statement in a method.**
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
    ///
    /// **Add code at the start.**
    ///
    /// ```python
    /// # Reject Brave's unsupported parts early.
    /// py.type("Signer", py.method("sign", prepend = "brave_utils.check(part)"))
    /// ```
    ///
    /// ```python upstream
    /// class Signer:
    ///     def sign(self, part):
    ///         if not part:
    ///             return None
    ///         self.run(part)
    ///         return part
    /// ```
    ///
    /// **Add code at the end.**
    ///
    /// ```python
    /// # Record the signed part.
    /// py.type("Signer", py.method("sign", append = "brave_logging.record(part)"))
    /// ```
    ///
    /// ```python upstream
    /// class Signer:
    ///     def sign(self, part):
    ///         if not part:
    ///             return None
    ///         self.run(part)
    ///         return part
    /// ```
    ///
    /// **Add a decorator.**
    ///
    /// ```python
    /// # Trace the signing step.
    /// py.type("Signer", py.method("sign", add_decorator = "brave_logging.traced"))
    /// ```
    ///
    /// ```python upstream
    /// class Signer:
    ///     def sign(self, part):
    ///         if not part:
    ///             return None
    ///         self.run(part)
    ///         return part
    /// ```
    ///
    /// **Rename a method.**
    ///
    /// ```python
    /// # Brave's signer also notarises.
    /// py.type("Signer", py.method("sign", rename = "sign_and_notarise"))
    /// ```
    ///
    /// ```python upstream
    /// class Signer:
    ///     def sign(self, part):
    ///         if not part:
    ///             return None
    ///         self.run(part)
    ///         return part
    /// ```
    ///
    /// **Add code before each return.**
    ///
    /// ```python
    /// # Flush Brave's logs before the method returns.
    /// py.type("Signer", py.method("sign", before_return = "brave_logging.flush()"))
    /// ```
    ///
    /// ```python upstream
    /// class Signer:
    ///     def sign(self, part):
    ///         if not part:
    ///             return None
    ///         self.run(part)
    ///         return part
    /// ```
    fn method<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] add_decorator: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        #[starlark(require = named)] rename: Option<&str>,
        #[starlark(require = named)] before_return: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, disable } =
            positional("py.method", &children.items, &[Verb::Remove, Verb::Disable])?;
        let mut actions = py_definition_actions("py.method", prepend, append, add_decorator)?;
        actions.extend(around(insert_before, insert_after));
        let node = declare(eval, Kind::Py(PyKind::Method), name, actions, &children)?;
        let node = with_nth(eval, node, nth)?;
        let shared =
            SharedKeywords { remove, rename, disable, before_return, ..Default::default() }
                .actions("py.method")?;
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
    /// - `remove()`: removes the assignment's lines, with the comment lines
    ///   directly above them.
    ///
    /// Examples:
    ///
    /// **Prepend an element.**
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
    /// **Remove elements of a list.**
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
    ///
    /// **Replace the value assigned.**
    ///
    /// ```python
    /// # Brave's version.
    /// py.assignment("VERSION", set = "'1.2.3'")
    /// ```
    ///
    /// ```python upstream
    /// VERSION = '1.0.0'
    /// ```
    ///
    /// **Append an element.**
    ///
    /// ```python
    /// # Sign Brave's app too.
    /// py.assignment("SIGNED_PARTS", append_element = "'brave.app'")
    /// ```
    ///
    /// ```python upstream
    /// SIGNED_PARTS = [
    ///     'chrome.app',
    /// ]
    /// ```
    ///
    /// **Replace an element.**
    ///
    /// ```python
    /// # Build the brave target instead of chrome.
    /// py.assignment("TARGETS", replace_element = {"'chrome'": "'brave'"})
    /// ```
    ///
    /// ```python upstream
    /// TARGETS = ['chrome', 'chromedriver']
    /// ```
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
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("py.assignment", &children.items, &[Verb::Remove])?;
        let mut actions = Vec::new();
        if let Some(value) = set {
            actions.push(Action::SetValue(value.to_owned()));
        }
        let prepended = strings("py.assignment", "prepend_element", prepend_element)?;
        if !prepended.is_empty() {
            actions.push(Action::Elements(Elements::Prepend(prepended)));
        }
        actions.extend(element_actions(
            "py.assignment",
            append_element,
            remove_element,
            replace_element,
        )?);
        actions.extend(around(insert_before, insert_after));
        let name = name.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::Py(PyKind::Assignment), &name, actions, &children)?;
        let node = qualify(eval, node, where_element.map(|e| Qualifier::Element(collapse(e))));
        let node = with_nth(eval, node, nth)?;
        let shared = SharedKeywords { remove, ..Default::default() }.actions("py.assignment")?;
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
    /// - `remove()`: removes the statement holding the call. It takes no other
    ///   action.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `disable()`: comments the call's statement's lines out, keeping their
    ///   text.
    /// - `argument_position`: the position, counting from 0, at which
    ///   `add_argument` inserts its argument, instead of after the last.
    ///
    /// Examples:
    ///
    /// **Insert a statement after a call.**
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
    ///
    /// **Add an argument.**
    ///
    /// ```python
    /// # Fail the build when signing fails.
    /// py.call("subprocess.run", add_argument = "check=True")
    /// ```
    ///
    /// ```python upstream
    /// def sign(path):
    ///     subprocess.run(['sign', path])
    /// ```
    ///
    /// **Add an argument at a position.**
    ///
    /// ```python
    /// # Run signing in the build directory.
    /// py.call("subprocess.run", add_argument = "cwd=build_dir", argument_position = 1)
    /// ```
    ///
    /// ```python upstream
    /// def sign(path):
    ///     subprocess.run(['sign', path], check=True)
    /// ```
    ///
    /// **Replace the callee.**
    ///
    /// ```python
    /// # Brave's runner logs the command.
    /// py.call("os.system", replace_callee = "brave_utils.run")
    /// ```
    ///
    /// ```python upstream
    /// def sign(path):
    ///     os.system('sign ' + path)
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
            positional("py.call", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = call_scope(
            eval,
            Kind::Py(PyKind::Call),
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
            bail!("py.call: a call removed takes no other action");
        }
        let remove = remove.then_some(Action::Statement(Statement::Remove));
        let node = with_actions(eval, node, remove.into_iter().collect())?;
        let node = with_nth(eval, node, nth)?;
        let node = with_argument_position(eval, node, argument_position)?;
        let shared = SharedKeywords { disable, ..Default::default() }.actions("py.call")?;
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
    /// - `remove()`: removes the key, with its value and the comma after it.
    ///
    /// Examples:
    ///
    /// **Add an entry after a key.**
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
    /// **Replace an element of a list.**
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
    ///
    /// **Replace a key's value.**
    ///
    /// ```python
    /// # Brave's config version.
    /// py.dict_key("version", set = "'2'")
    /// ```
    ///
    /// ```python upstream
    /// {
    ///   'version': '1',
    ///   'name': 'brave',
    /// }
    /// ```
    ///
    /// **Append to a key's list.**
    ///
    /// ```python
    /// # Depend on Brave's core.
    /// py.dict_key("deps", append_element = "'//brave:core'")
    /// ```
    ///
    /// ```python upstream
    /// {
    ///   'deps': ['//chrome:browser'],
    /// }
    /// ```
    ///
    /// **Remove from a key's list.**
    ///
    /// ```python
    /// # Brave does not build the old installer.
    /// py.dict_key("deps", remove_element = "'//chrome:old_installer'")
    /// ```
    ///
    /// ```python upstream
    /// {
    ///   'deps': ['//chrome:browser', '//chrome:old_installer'],
    /// }
    /// ```
    fn dict_key<'v>(
        #[starlark(require = pos)] key: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] set: Option<&str>,
        #[starlark(require = named)] append_element: Option<Value<'v>>,
        #[starlark(require = named)] remove_element: Option<Value<'v>>,
        #[starlark(require = named)] replace_element: Option<DictRef<'v>>,
        #[starlark(require = named)] insert_after: Option<Value<'v>>,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("py.dict_key", &children.items, &[Verb::Remove])?;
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
        let node = declare(eval, Kind::Py(PyKind::DictKey), key, actions, &children)?;
        let node = with_nth(eval, node, nth)?;
        let shared = SharedKeywords { remove, ..Default::default() }.actions("py.dict_key")?;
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
    /// - `remove()`: removes the dict, with the comma after it.
    ///
    /// Examples:
    ///
    /// **Set a key of a hook.**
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
    ///
    /// **Tell dicts apart by another key.**
    ///
    /// ```python
    /// py.assignment(
    ///     "hooks",
    ///     py.entry(
    ///         "src/third_party/foo",
    ///         # Brave builds foo on every platform.
    ///         py.dict_key("condition", set = "'True'"),
    ///         key = "path",
    ///     ),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// hooks = [
    ///   {
    ///     'path': 'src/third_party/foo',
    ///     'condition': 'checkout_linux',
    ///   },
    /// ]
    /// ```
    fn entry<'v>(
        #[starlark(require = pos)] name: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] key: Option<&str>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("py.entry", &children.items, &[Verb::Remove])?;
        let node = declare(eval, Kind::Py(PyKind::Entry), name, Vec::new(), &children)?;
        let node = qualify(eval, node, key.map(|k| Qualifier::Key(k.to_owned())));
        let shared = SharedKeywords { remove, ..Default::default() }.actions("py.entry")?;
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
    /// - `remove()`: removes the `if`'s lines, with the comment lines directly
    ///   above them.
    /// - `disable()`: comments the `if`'s lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// **Insert a statement in an `if`.**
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
    ///
    /// **Extend a condition with `or`.**
    ///
    /// ```python
    /// # Treat Brave's channel as stable too.
    /// py.condition("config.channel == 'stable'", add_or = "config.channel == 'brave'")
    /// ```
    ///
    /// ```python upstream
    /// def pick_channel(config):
    ///     if config.channel == 'stable':
    ///         return 'release'
    ///     return config.channel
    /// ```
    ///
    /// **Extend a condition with `and`.**
    ///
    /// ```python
    /// # Skip dry runs.
    /// py.condition("config.channel == 'stable'", add_and = "not config.dry_run")
    /// ```
    ///
    /// ```python upstream
    /// def pick_channel(config):
    ///     if config.channel == 'stable':
    ///         return 'release'
    ///     return config.channel
    /// ```
    ///
    /// **Add code at the start of a branch.**
    ///
    /// ```python
    /// # Log the stable channel.
    /// py.condition("config.channel == 'stable'", prepend = "brave_logging.info('stable')")
    /// ```
    ///
    /// ```python upstream
    /// def pick_channel(config):
    ///     if config.channel == 'stable':
    ///         return 'release'
    ///     return config.channel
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
            positional("py.condition", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = condition_scope(
            eval,
            Kind::Py(PyKind::Condition),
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
            SharedKeywords { remove, disable, ..Default::default() }.actions("py.condition")?;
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
    /// **Run code first in the guard.**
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
            actions.push(Action::Prepend(Code::new(code)));
        }
        actions.extend(around(insert_before, None));
        declare(eval, Kind::Py(PyKind::MainGuard), "", actions, &children.items)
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
    /// - `remove()`: removes the statement's lines, with the comment lines
    ///   directly above them.
    /// - `nth`: which of several matches in the enclosing scope to take,
    ///   counting from 1.
    /// - `disable()`: comments the statement's lines out, keeping their text.
    ///
    /// Examples:
    ///
    /// **Insert code before a statement.**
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
    /// **Replace a statement.**
    ///
    /// ```python
    /// py.function(
    ///     "pick",
    ///     # Brave builds its own channel.
    ///     py.statement("channel = 'stable'", replace = "channel = 'brave'"),
    /// )
    /// ```
    ///
    /// ```python upstream
    /// def pick():
    ///     channel = 'stable'
    ///     return channel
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
            positional("py.statement", &children.items, &[Verb::Remove, Verb::Disable])?;
        let node = statement_scope(
            eval,
            Kind::Py(PyKind::Statement),
            "py.statement",
            text,
            &children,
            insert_before,
            insert_after,
            replace,
            remove,
        )?;
        let node = with_nth(eval, node, nth)?;
        let shared = SharedKeywords { disable, ..Default::default() }.actions("py.statement")?;
        with_actions(eval, node, shared)
    }
}

/// What a Python definition's body and decorator arguments ask for.
pub(super) fn py_definition_actions(
    what: &str,
    prepend: Option<&str>,
    append: Option<&str>,
    add_decorator: Option<&str>,
) -> Result<Vec<Action>> {
    let mut actions = Vec::new();
    if let Some(code) = prepend {
        actions.push(Action::Prepend(Code::new(code)));
    }
    if let Some(code) = append {
        actions.push(Action::Append(vec![Code::new(code)]));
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
