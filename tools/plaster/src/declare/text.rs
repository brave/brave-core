// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The `text` namespace: files, lines and regions as text.

use starlark::environment::GlobalsBuilder;
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::values::tuple::UnpackTuple;
use starlark::values::Value;

use crate::decl::{Action, Code, Kind, Qualifier, Statement, TextKind};

use super::keywords::{
    around, body_actions, positional, qualify, with_nth, Positional, SharedKeywords,
};
use super::values::Verb;
use super::{declare, Node};

#[starlark_module]
pub(super) fn text_members(builder: &mut GlobalsBuilder) {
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
    /// **Append lines to the file.**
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
    ///
    /// **Prepend lines to the file.**
    ///
    /// ```python
    /// # Brave's rule comes first.
    /// text.file(prepend = "# Brave's exemptions.")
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
        declare(eval, Kind::Text(TextKind::File), "", actions, &children.items)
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
    /// - `remove()`: removes the line.
    /// - `nth`: which of the matching lines, from 1.
    ///
    /// Examples:
    ///
    /// **Insert a line before another.**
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
    ///
    /// **Replace a line.**
    ///
    /// ```python
    /// # Brave's copy of the library is vendored in its own directory.
    /// text.line("-third_party/boringssl/", replace = "-brave/third_party/boringssl/")
    /// ```
    ///
    /// ```text upstream
    /// -third_party/abseil-cpp/
    /// -third_party/boringssl/
    /// ```
    fn line<'v>(
        #[starlark(require = pos)] text: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] insert_before: Option<&str>,
        #[starlark(require = named)] insert_after: Option<&str>,
        #[starlark(require = named)] replace: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("text.line", &children.items, &[Verb::Remove])?;
        let mut actions = around(insert_before, insert_after);
        if let Some(code) = replace {
            actions.push(Action::Statement(Statement::Replace(Code::new(code))));
        }
        actions.extend(SharedKeywords { remove, ..Default::default() }.actions("text.line")?);
        let text = text.split_whitespace().collect::<Vec<_>>().join(" ");
        let node = declare(eval, Kind::Text(TextKind::Line), &text, actions, &children)?;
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
    /// - `remove()`: removes the region's lines.
    /// - `nth`: which of the matching regions, from 1.
    ///
    /// Examples:
    ///
    /// **Append lines to a region.**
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
    /// **Remove lines within a region.**
    ///
    /// ```python
    /// text.region(
    ///     "#if !BUILDFLAG(IS_ANDROID)",
    ///     "#endif",
    ///     # Make PRODUCT_VERSION available on Android too.
    ///     text.line("#if !BUILDFLAG(IS_ANDROID)", remove()),
    ///     # Its closing directive goes with it.
    ///     text.line("#endif", remove()),
    /// )
    /// ```
    ///
    /// ```text upstream
    /// #define PRODUCT_NAME "@PRODUCT_FULLNAME@"
    /// #if !BUILDFLAG(IS_ANDROID)
    /// #define PRODUCT_VERSION "@MAJOR@.@MINOR@.@BUILD@.@PATCH@"
    /// #endif
    /// ```
    ///
    /// **Prepend lines to a region.**
    ///
    /// ```python
    /// # Brave's ignored paths come first.
    /// text.region("ignore = [", "]", prepend = '"brave/third_party/",')
    /// ```
    ///
    /// ```text upstream
    /// edition = "2024"
    ///
    /// ignore = [
    ///   "third_party/rust/",
    /// ]
    /// ```
    fn region<'v>(
        #[starlark(require = pos)] start: &str,
        #[starlark(require = pos)] end: &str,
        #[starlark(args)] children: UnpackTuple<Value<'v>>,
        #[starlark(require = named)] prepend: Option<&str>,
        #[starlark(require = named)] append: Option<&str>,
        #[starlark(require = named)] nth: Option<i32>,
        eval: &mut Evaluator<'v, '_, '_>,
    ) -> anyhow::Result<Node> {
        let Positional { scopes: children, remove, .. } =
            positional("text.region", &children.items, &[Verb::Remove])?;
        let mut actions = body_actions(prepend, append);
        actions.extend(SharedKeywords { remove, ..Default::default() }.actions("text.region")?);
        let node = declare(eval, Kind::Text(TextKind::Region), start, actions, &children)?;
        let node = qualify(eval, node, Some(Qualifier::End(end.to_owned())));
        with_nth(eval, node, nth)
    }
}
