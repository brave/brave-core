// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The copy of a C++ source that scopes are matched against: macros
//! tree-sitter cannot parse are blanked with spaces, byte for byte, so
//! offsets into it are offsets into the source.

use std::ops::Range;
use std::sync::LazyLock;

use fancy_regex::Regex as FancyRegex;
use regex::Regex;

/// `class MODULES_EXPORT Foo`: tree-sitter reads the macro as the name.
static EXPORT_MACRO: LazyLock<Regex> = LazyLock::new(|| {
    Regex::new(r"\b(?:class|struct)\s+([A-Z][A-Z0-9_]*_EXPORT(?:\s*\([^()]*\))?)\s+[A-Za-z_]")
        .expect("valid")
});

/// `#if` and its kin, which have no node in e.g. a base-specifier list.
static CONDITIONAL: LazyLock<Regex> = LazyLock::new(|| {
    Regex::new(r"(?m)^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif|else|endif)\b.*$").expect("valid")
});

static DIRECTIVE_LINE: LazyLock<Regex> =
    LazyLock::new(|| Regex::new(r"(?m)^[ \t]*#.*$").expect("valid"));

static RAW_STRING: LazyLock<FancyRegex> = LazyLock::new(|| {
    FancyRegex::new(r#"(?s)(?:u8|u|U|L)?R"([^"\\()\s]{0,16})\(.*?\)\1""#).expect("valid")
});

const STRING: &str = r#"(?<![A-Za-z0-9_])"(?:[^"\\]|\\.)*""#;
const MACRO: &str = r"[A-Za-z_]\w*(?:\([^()]*\))?";

/// `"Skia/" STRINGIZE(SK_MILESTONE)`, and the macro ahead of a string.
static MACRO_AFTER_STRING: LazyLock<FancyRegex> =
    LazyLock::new(|| FancyRegex::new(&format!("{STRING}[ \\t]+({MACRO})")).expect("valid"));
static MACRO_BEFORE_STRING: LazyLock<FancyRegex> =
    LazyLock::new(|| FancyRegex::new(&format!("({MACRO})[ \\t]+{STRING}")).expect("valid"));

/// `METADATA_HEADER(Foo, views::View)`, a macro call with no `;` in a class
/// body.
static METADATA_HEADER: LazyLock<Regex> = LazyLock::new(|| {
    Regex::new(r"METADATA_HEADER\(\s*([\w:]+)\s*(?:,\s*([\w:]+)\s*)?\)").expect("valid")
});

/// `BEGIN_METADATA(Foo, views::View) ... END_METADATA` at namespace scope.
static BEGIN_METADATA: LazyLock<Regex> = LazyLock::new(|| {
    Regex::new(r"(?s)BEGIN_METADATA\(\s*([\w:]+)\s*(?:,\s*([\w:]+)\s*)?\)(.*?)END_METADATA")
        .expect("valid")
});

/// Blanks `source`'s macros for parsing.
pub fn for_parsing(source: &str) -> String {
    let mut blanks: Vec<Range<usize>> = Vec::new();
    for found in EXPORT_MACRO.captures_iter(source) {
        blanks.push(found.get(1).expect("group").range());
    }
    blanks.extend(CONDITIONAL.find_iter(source).map(|m| m.range()));
    let opaque: Vec<Range<usize>> = DIRECTIVE_LINE
        .find_iter(source)
        .map(|m| m.range())
        .chain(RAW_STRING.find_iter(source).filter_map(Result::ok).map(|m| m.range()))
        .collect();
    for pattern in [&*MACRO_AFTER_STRING, &*MACRO_BEFORE_STRING] {
        for found in pattern.captures_iter(source).filter_map(Result::ok) {
            let whole = found.get(0).expect("match").range();
            if !opaque.iter().any(|o| o.start < whole.end && whole.start < o.end) {
                blanks.push(found.get(1).expect("group").range());
            }
        }
    }
    // `using Foo, views::View;`, padded to the macro's length, declares
    // nothing a matcher looks for but parses as a declaration.
    let mut declarations = Vec::new();
    for found in METADATA_HEADER.captures_iter(source) {
        declarations.push(using(source, &found, found.get(0).expect("match").end()));
    }
    for found in BEGIN_METADATA.captures_iter(source) {
        let body = found.get(3).expect("group");
        declarations.push(using(source, &found, body.start()));
        blanks.push(body.start()..found.get(0).expect("match").end());
    }
    let mut text = blank(source, &blanks);
    for (at, declaration) in declarations {
        text.replace_range(at..at + declaration.len(), &declaration);
    }
    text
}

/// The `using` declaration replacing a metadata macro's head, which ends at
/// `end`, keeping its names where they are.
fn using(source: &str, found: &regex::Captures, end: usize) -> (usize, String) {
    let whole = found.get(0).expect("match");
    let name = found.get(1).expect("group");
    let mut text = format!("{:<width$}", "using ", width = name.start() - whole.start());
    text.push_str(name.as_str());
    let mut last = name.end();
    if let Some(base) = found.get(2) {
        text.push_str(&format!("{:<width$}", ",", width = base.start() - name.end()));
        text.push_str(base.as_str());
        last = base.end();
    }
    text.push_str(&format!("{:<width$}", ";", width = end - last));
    debug_assert!(source[whole.start()..end].len() == text.len());
    (whole.start(), text)
}

/// Replaces every character in `ranges` but line breaks with spaces, as many
/// as its bytes.
fn blank(source: &str, ranges: &[Range<usize>]) -> String {
    let mut bytes = source.as_bytes().to_vec();
    for range in ranges {
        for (offset, c) in source[range.clone()].char_indices() {
            if c != '\n' {
                let at = range.start + offset;
                bytes[at..at + c.len_utf8()].fill(b' ');
            }
        }
    }
    String::from_utf8(bytes).expect("spaces keep it UTF-8")
}
