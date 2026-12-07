// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The languages plaster has a vocabulary for, and what matching and editing
//! a file of each needs to know: the grammar ast-grep parses it with, how
//! its comments open, and the node kinds the shared vocabulary looks for.

use std::borrow::Cow;

use allocative::Allocative;

/// A language plaster has a vocabulary for. Files of no language can only be
/// edited as text.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum Language {
    /// C++, and Objective-C++ as far as the C++ grammar reads it.
    Cxx,
    /// Java.
    Java,
    /// TypeScript, of WebUI sources.
    TypeScript,
    /// Python, and the Python literals gclient and grit read.
    Python,
    /// GN build files and their `.gni` imports.
    Gn,
    /// JSON5, as Blink's feature lists are written.
    Json5,
}

impl Language {
    /// The language of `file`, an upstream path, if it has one.
    pub fn of(file: &str) -> Option<Language> {
        let base = file.rsplit_once('/').map_or(file, |(_, base)| base);
        if matches!(base, "DEPS" | "resource_ids.spec") {
            return Some(Language::Python);
        }
        match base.rsplit_once('.').map_or("", |(_, extension)| extension) {
            "h" | "cc" | "cpp" | "mm" => Some(Language::Cxx),
            "gn" | "gni" => Some(Language::Gn),
            "py" | "pyl" => Some(Language::Python),
            "ts" => Some(Language::TypeScript),
            "json5" => Some(Language::Json5),
            "java" => Some(Language::Java),
            _ => None,
        }
    }

    /// The ast-grep language id of the grammar its files are parsed with.
    pub fn grammar(self) -> &'static str {
        match self {
            Language::Cxx => "cpp",
            Language::Java => "java",
            Language::TypeScript => "typescript",
            Language::Python => "python",
            Language::Gn => "gn",
            // JSON5 is close enough to JavaScript object literals.
            Language::Json5 => "javascript",
        }
    }

    /// What a line comment opens with.
    pub fn line_comment(self) -> &'static str {
        match self {
            Language::Python | Language::Gn => "#",
            _ => "//",
        }
    }

    /// What each line of a comment opens with, block comments' included.
    pub fn comment_starts(self) -> &'static [&'static str] {
        match self {
            Language::Python | Language::Gn => &["#"],
            _ => &["//", "/*", "*"],
        }
    }

    /// The text of `source` the grammar parses: for C++, with the macros it
    /// cannot read blanked, offsets kept.
    pub fn parse_text(self, source: &str) -> Cow<'_, str> {
        match self {
            Language::Cxx => Cow::Owned(crate::lang::cxx::blank::for_parsing(source)),
            _ => Cow::Borrowed(source),
        }
    }

    /// The kinds of node a code token, a name as code spells it, may be.
    pub fn token_kinds(self) -> &'static [&'static str] {
        match self {
            Language::Cxx => {
                &["type_identifier", "namespace_identifier", "identifier", "field_identifier"]
            }
            Language::Java => &["identifier", "type_identifier"],
            Language::TypeScript => &[
                "identifier",
                "property_identifier",
                "type_identifier",
                "shorthand_property_identifier",
                "shorthand_property_identifier_pattern",
            ],
            Language::Python | Language::Gn | Language::Json5 => &["identifier"],
        }
    }

    /// The kind of node a call's argument list is.
    pub fn argument_list_kind(self) -> &'static str {
        match self {
            Language::TypeScript => "arguments",
            _ => "argument_list",
        }
    }

    /// The kinds of node a function's body may hold functions of its own
    /// in, whose returns are not its own; none for a language without
    /// returns.
    pub fn nested_function_kinds(self) -> Option<&'static [&'static str]> {
        match self {
            Language::Cxx => Some(&["lambda_expression"]),
            Language::Java => Some(&["lambda_expression", "class_body"]),
            Language::TypeScript => Some(&[
                "arrow_function",
                "function_expression",
                "function_declaration",
                "generator_function_declaration",
                "method_definition",
                "class_body",
            ]),
            Language::Python => Some(&["function_definition", "lambda"]),
            Language::Gn | Language::Json5 => None,
        }
    }

    /// Whether a statement's body is its indentation, as Python's is,
    /// rather than braces.
    pub fn indents_blocks(self) -> bool {
        self == Language::Python
    }
}

#[cfg(test)]
mod tests {
    use super::Language;

    #[test]
    fn files_have_their_language() {
        assert_eq!(Language::of("chrome/browser/foo.cc"), Some(Language::Cxx));
        assert_eq!(Language::of("DEPS"), Some(Language::Python));
        assert_eq!(Language::of("tools/gritsettings/resource_ids.spec"), Some(Language::Python));
        assert_eq!(Language::of("base/BUILD.gn"), Some(Language::Gn));
        assert_eq!(Language::of("build/config/unsafe_buffers_paths.txt"), None);
    }
}
