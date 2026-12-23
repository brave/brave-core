// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The `re` namespace: regexes, the fallback matcher.

use anyhow::{anyhow, bail};
use starlark::environment::GlobalsBuilder;
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::values::{Value, ValueLike};

use crate::decl::{Action, Expect, Kind, Pattern};

use super::values::{checked, PatternValue};
use super::{declare, Node};

#[starlark_module]
pub(super) fn re_members(builder: &mut GlobalsBuilder) {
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
    /// **Match a pattern.**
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
    ///
    /// **Match across lines.**
    ///
    /// ```python
    /// # Wrap the unsafe block in Brave's guard.
    /// re.match(re.pattern(r"unsafe \{.*?\}", dotall = True), replace = "BRAVE_UNSAFE_BEGIN", expect = 1)
    /// ```
    ///
    /// ```cxx upstream
    /// void Run() {
    ///   unsafe {
    ///     Call();
    ///   }
    /// }
    /// ```
    ///
    /// **Anchor at each line.**
    ///
    /// ```python
    /// # Every include of the header moves to Brave's.
    /// re.match(re.pattern(r"^#include \"chrome/browser/ui/(.*)\"$", multiline = True), replace = '#include "brave/browser/ui/${1}"', expect = "1+")
    /// ```
    ///
    /// ```cxx upstream
    /// #include "chrome/browser/ui/browser.h"
    /// #include "chrome/browser/ui/tabs.h"
    /// ```
    ///
    /// **Use lookaround or backreferences.**
    ///
    /// ```python
    /// # Rename the repeated name, written twice.
    /// re.match(re.pattern(r"(\w+)::\1", fancy = True), replace = "Brave${1}::Brave${1}")
    /// ```
    ///
    /// ```cxx upstream
    /// Shell::Shell() {}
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
    /// **Match text exactly.**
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
    /// **Match within a function.**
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
    /// **Replace every match.**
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
