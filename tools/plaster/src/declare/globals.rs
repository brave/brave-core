// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The top-level helpers: `snippet`, guards, anchors and the shared token
//! scope.

use anyhow::bail;
use starlark::environment::GlobalsBuilder;
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::values::Value;

use crate::decl::{Action, Kind, Shared};

use super::scopes::anchored;
use super::values::{GuardValue, Verb, VerbValue};
use super::{declare, Node};

#[starlark_module]
pub(super) fn plaster_globals(builder: &mut GlobalsBuilder) {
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
    /// **Put multi-line code in an argument.**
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

    /// Removes the scope it is passed to.
    ///
    /// Passed among a scope's nested scopes, it removes the scope: for most,
    /// its lines with the comment lines directly above them; for a call or a
    /// statement, the statement. Each scope that takes it says what it
    /// removes. A scope removed takes nothing else.
    ///
    /// Examples:
    ///
    /// **Remove a declaration.**
    ///
    /// ```python
    /// cxx.type(
    ///     "Browser",
    ///     # Brave's tab strip replaces upstream's.
    ///     cxx.method("CreateTabStrip", remove()),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// class Browser {
    ///  public:
    ///   void CreateTabStrip();
    ///   void Show();
    /// };
    /// ```
    fn remove() -> anyhow::Result<VerbValue> {
        Ok(VerbValue(Verb::Remove))
    }

    /// Keeps the scope it is passed to out of the build, its lines kept.
    ///
    /// Passed among a scope's nested scopes, it comments its lines out, or for
    /// C++, surrounds them with `#if 0` and `#endif`.
    ///
    /// Examples:
    ///
    /// **Comment a statement out.**
    ///
    /// ```python
    /// cxx.function(
    ///     "ShowProfile",
    ///     # Brave shows its own welcome page.
    ///     cxx.statement("ShowWelcome(profile);", disable()),
    /// )
    /// ```
    ///
    /// ```cpp upstream
    /// void ShowProfile(Profile* profile) {
    ///   ShowWelcome(profile);
    ///   Show(profile);
    /// }
    /// ```
    fn disable() -> anyhow::Result<VerbValue> {
        Ok(VerbValue(Verb::Disable))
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
    /// **Guard a statement with a preprocessor condition.**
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
    /// **Guard a GN target.**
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
    /// **Replace a token in a function.**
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
        declare(
            eval,
            Kind::Token,
            old,
            vec![Action::Shared(Shared::ReplaceToken(new.to_owned()))],
            &[],
        )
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
    /// **Insert code before a statement.**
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
    /// **Insert code after a statement.**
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
