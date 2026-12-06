// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Edits to code that read alike across languages: statements, lists of
//! elements and conditions.

use std::ops::Range;

use crate::edit::{indent_lines, line_indent};

/// A regex matching `text` whatever whitespace separates its characters.
pub fn spaced(text: &str) -> String {
    let body: String = text
        .chars()
        .filter(|c| !c.is_whitespace())
        .map(|c| format!("{}\\s*", regex::escape(&c.to_string())))
        .collect();
    format!("^{}$", body.strip_suffix("\\s*").unwrap_or(&body))
}

/// A regex matching `(text)`, whitespace aside.
pub fn parenthesised(text: &str) -> String {
    let inner = spaced(text);
    format!("^\\(\\s*{}\\s*\\)$", &inner[1..inner.len() - 1])
}

/// The elements of the comma-separated list in `region`, each without the
/// blanks and comments around it.
pub fn list_elements(source: &str, region: Range<usize>) -> Vec<Range<usize>> {
    list_elements_in(source, region, "//")
}

/// `list_elements`, for a language whose line comments open with
/// `line_comment`; only `//` languages have block comments.
pub fn list_elements_in(
    source: &str,
    region: Range<usize>,
    line_comment: &str,
) -> Vec<Range<usize>> {
    let bytes = source.as_bytes();
    let mut elements = Vec::new();
    let (mut first, mut last) = (None, 0);
    let mut depth = 0usize;
    let mut i = region.start;
    while i < region.end {
        let c = bytes[i];
        let rest = &source[i..region.end];
        if rest.starts_with(line_comment) {
            i += rest.find('\n').unwrap_or(rest.len());
            continue;
        }
        if line_comment == "//" && rest.starts_with("/*") {
            i += rest.find("*/").map_or(rest.len(), |e| e + 2);
            continue;
        }
        match c {
            b'"' | b'\'' => {
                let mut j = i + 1;
                while j < region.end && bytes[j] != c {
                    j += if bytes[j] == b'\\' { 2 } else { 1 };
                }
                first.get_or_insert(i);
                last = (j + 1).min(region.end);
                i = last;
                continue;
            }
            b'(' | b'[' | b'{' => depth += 1,
            b')' | b']' | b'}' => depth = depth.saturating_sub(1),
            b',' if depth == 0 => {
                if let Some(start) = first.take() {
                    elements.push(start..last);
                }
                i += 1;
                continue;
            }
            _ => {}
        }
        if !c.is_ascii_whitespace() {
            first.get_or_insert(i);
            last = i + 1;
        }
        i += 1;
    }
    if let Some(start) = first {
        elements.push(start..last);
    }
    elements
}

/// `text` with its whitespace collapsed to single spaces.
pub fn collapse(text: &str) -> String {
    text.split_whitespace().collect::<Vec<_>>().join(" ")
}

/// Where the line holding `offset` starts.
pub fn line_start(source: &str, offset: usize) -> usize {
    source[..offset].rfind('\n').map_or(0, |i| i + 1)
}

/// Whether code precedes `offset` on its line.
pub fn follows_code(source: &str, offset: usize) -> bool {
    !source[line_start(source, offset)..offset].trim().is_empty()
}

/// Entries after `last`, the last of a comma-separated list: on its line if
/// the list is written on one, else each on a line of its own, in the list's
/// trailing comma style.
pub fn append_to_list(
    source: &str,
    last: &Range<usize>,
    entries: &[String],
) -> (Range<usize>, String) {
    let rest = &source[last.end..];
    let spaces = rest.len() - rest.trim_start_matches([' ', '\t']).len();
    let trailing = rest[spaces..].starts_with(',');
    if follows_code(source, last.start) && !trailing {
        let text: String = entries.iter().map(|e| format!(", {e}")).collect();
        return (last.end..last.end, text);
    }
    let indent = line_indent(source, last.start);
    if trailing {
        let text: String = entries.iter().map(|e| format!("\n{indent}{e},")).collect();
        let at = last.end + spaces + 1;
        (at..at, text)
    } else {
        let lines: Vec<String> = entries.iter().map(|e| format!("\n{indent}{e}")).collect();
        (last.end..last.end, format!(",{}", lines.join(",")))
    }
}

/// The span removing the element at `position`: with the comma and what lies
/// between it and the previous element, so neighbours removed together do
/// not overlap; the first takes the comma after it instead.
pub fn element_removal(elements: &[Range<usize>], position: usize) -> Range<usize> {
    match (position.checked_sub(1), elements.get(position + 1)) {
        (Some(previous), _) => elements[previous].end..elements[position].end,
        (None, Some(next)) => elements[position].start..next.start,
        (None, None) => elements[position].clone(),
    }
}

/// `condition`, parentheses included, extended with `joint clause`,
/// parenthesising either side that would otherwise bind differently.
pub fn extended_condition(
    source: &str,
    condition: &Range<usize>,
    joint: &str,
    clause: &str,
) -> (Range<usize>, String) {
    extended_expression(source, &(condition.start + 1..condition.end - 1), joint, clause)
}

/// `inner`, an expression, extended with `joint clause`, parenthesising
/// either side that would otherwise bind differently.
pub fn extended_expression(
    source: &str,
    inner: &Range<usize>,
    joint: &str,
    clause: &str,
) -> (Range<usize>, String) {
    let inner = inner.clone();
    let existing = source[inner.clone()].trim();
    let loose = |text: &str| {
        !enclosed(text) && (text.contains('?') || (joint == "&&" && text.contains("||")))
    };
    let clause = if loose(clause) { format!("({clause})") } else { clause.to_owned() };
    if loose(existing) {
        (inner, format!("({existing}) {joint} {clause}"))
    } else {
        let end = inner.start + source[inner.clone()].trim_end().len();
        (end..end, format!(" {joint} {clause}"))
    }
}

/// `code` as statements before or after `statement`, at its indent.
pub fn beside(
    source: &str,
    statement: &Range<usize>,
    code: &str,
    after: bool,
) -> (Range<usize>, String) {
    let code = indent_lines(code, line_indent(source, statement.start));
    if after {
        (statement.end..statement.end, format!("\n{code}"))
    } else {
        let at = line_start(source, statement.start);
        (at..at, format!("{code}\n"))
    }
}

/// `code` in place of `statement`, its later lines at the statement's indent.
pub fn replacement(source: &str, code: &str, statement: &Range<usize>) -> String {
    indent_lines(code, line_indent(source, statement.start)).trim_start().to_owned()
}

/// The span removing `statement`: its lines, when it has them to itself.
pub fn removal(source: &str, statement: &Range<usize>) -> Range<usize> {
    let rest = &source[statement.end..];
    let line_end = rest.find('\n').map_or(source.len(), |e| statement.end + e + 1);
    let alone =
        !follows_code(source, statement.start) && source[statement.end..line_end].trim().is_empty();
    if alone {
        line_start(source, statement.start)..line_end
    } else {
        statement.clone()
    }
}

/// The indent of the first line in `body`, a braced block, that is code.
pub fn inner_indent(source: &str, body: &Range<usize>) -> Option<String> {
    let inner = &source[body.start + 1..body.end - 1];
    inner
        .lines()
        .skip(1)
        .find(|l| {
            let line = l.trim_start();
            !line.is_empty()
                && !line.starts_with("//")
                && !line.starts_with("/*")
                && !line.starts_with('*')
        })
        .map(|l| l[..l.len() - l.trim_start().len()].to_owned())
}

/// `code` into `body`, the braced block of what starts at `owner`: at
/// `start`, an offset just inside it, or at its end. An empty body is
/// rewritten; `unit` indents code in one written on a line.
pub fn body_insertion(
    source: &str,
    owner: usize,
    body: &Range<usize>,
    code: &str,
    start: Option<usize>,
    unit: &str,
) -> (Range<usize>, String) {
    let outer = line_indent(source, owner).to_owned();
    let indent = inner_indent(source, body).unwrap_or_else(|| format!("{outer}{unit}"));
    let code = indent_lines(code, &indent);
    if source[body.start + 1..body.end - 1].trim().is_empty() {
        return (body.clone(), format!("{{\n{code}\n{outer}}}"));
    }
    if let Some(at) = start {
        return (at..at, format!("\n{code}"));
    }
    let close = body.end - 1;
    let start = line_start(source, close);
    if source[start..close].trim().is_empty() {
        (start - 1..start - 1, format!("\n{code}"))
    } else {
        (close..close, format!("\n{code}\n{outer}"))
    }
}

/// Whether `text` is one parenthesised expression, its parentheses matching.
fn enclosed(text: &str) -> bool {
    let text = text.trim();
    if !text.starts_with('(') {
        return false;
    }
    let mut depth = 0;
    for (i, c) in text.char_indices() {
        match c {
            '(' => depth += 1,
            ')' => {
                depth -= 1;
                if depth == 0 {
                    return i == text.len() - 1;
                }
            }
            _ => {}
        }
    }
    false
}

/// `text` as a snippet of code: without the line break it opens with and
/// the blank line it closes with, as triple quotes on lines of their own
/// frame it, and without the indentation its lines share. A blank line it
/// ends with is kept as one.
pub fn snippet(text: &str) -> String {
    let body = text.strip_prefix('\n').unwrap_or(text);
    let body = match body.rsplit_once('\n') {
        Some((body, closing)) if closing.chars().all(|c| c == ' ' || c == '\t') => body,
        _ => body,
    };
    let lines: Vec<&str> = body.split('\n').collect();
    let shared = lines
        .iter()
        .filter(|l| !l.trim().is_empty())
        .map(|l| l.len() - l.trim_start().len())
        .min()
        .unwrap_or(0);
    let mut code =
        lines.iter().map(|l| l.get(shared..).unwrap_or("")).collect::<Vec<_>>().join("\n");
    // A trailing line break is not a line, so a closing blank line takes two.
    if lines.len() > 1 && lines.last().is_some_and(|l| l.trim().is_empty()) {
        code.push('\n');
    }
    code
}

#[cfg(test)]
mod tests {
    use super::snippet;

    #[test]
    fn snippets_lose_their_framing_and_shared_indent() {
        assert_eq!(
            snippet("\n        if (x) {\n          y();\n        }\n    "),
            "if (x) {\n  y();\n}"
        );
        assert_eq!(snippet("  a;"), "a;");
    }

    #[test]
    fn blank_lines_around_a_snippet_are_kept() {
        assert_eq!(snippet("\n\n    a;\n\n    "), "\na;\n\n");
    }
}
