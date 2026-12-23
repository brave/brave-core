// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Edits to code that read alike across languages: statements, lists of
//! elements and conditions.

use std::collections::BTreeSet;

use crate::decl::Code;
use crate::lines::{follows_code, line_indent, line_start};
use crate::span::Span;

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
pub fn list_elements(source: &str, region: Span) -> Vec<Span> {
    list_elements_in(source, region, "//")
}

/// `list_elements`, for a language whose line comments open with
/// `line_comment`; only `//` languages have block comments.
pub fn list_elements_in(source: &str, region: Span, line_comment: &str) -> Vec<Span> {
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
                    elements.push(Span::new(start, last));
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
        elements.push(Span::new(start, last));
    }
    elements
}

/// `text` with its whitespace collapsed to single spaces.
pub fn collapse(text: &str) -> String {
    text.split_whitespace().collect::<Vec<_>>().join(" ")
}

/// Entries after `last`, the last of a comma-separated list: on its line if
/// the list is written on one, else each on a line of its own, in the list's
/// trailing comma style.
pub fn append_to_list(source: &str, last: Span, entries: &[String]) -> (Span, String) {
    let rest = &source[last.end..];
    let spaces = rest.len() - rest.trim_start_matches([' ', '\t']).len();
    let trailing = rest[spaces..].starts_with(',');
    if follows_code(source, last.start) && !trailing {
        let text: String = entries.iter().map(|e| format!(", {e}")).collect();
        return (Span::empty(last.end), text);
    }
    let indent = line_indent(source, last.start);
    if trailing {
        let text: String = entries.iter().map(|e| format!("\n{indent}{e},")).collect();
        let at = last.end + spaces + 1;
        (Span::empty(at), text)
    } else {
        let lines: Vec<String> = entries.iter().map(|e| format!("\n{indent}{e}")).collect();
        (Span::empty(last.end), format!(",{}", lines.join(",")))
    }
}

/// The spans removing the elements at `positions`, each with its comma: a run
/// starting at the first element takes the comma after it, and any other
/// element the comma and what lies between it and the previous element, so
/// that neighbours removed together do not overlap.
pub fn element_removals(elements: &[Span], positions: &BTreeSet<usize>) -> Vec<Span> {
    let leading = (0..elements.len()).take_while(|i| positions.contains(i)).count();
    let mut spans = Vec::new();
    if let Some(first) = elements.first().filter(|_| leading > 0) {
        spans.push(match elements.get(leading) {
            Some(kept) => Span::new(first.start, kept.start),
            None => Span::new(first.start, elements[elements.len() - 1].end),
        });
    }
    for &position in positions.range(leading..) {
        if let Some(previous) = position.checked_sub(1) {
            spans.push(Span::new(elements[previous].end, elements[position].end));
        }
    }
    spans
}

/// `condition`, parentheses included, extended with `joint clause`,
/// parenthesising either side that would otherwise bind differently.
pub fn extended_condition(
    source: &str,
    condition: Span,
    joint: &str,
    clause: &str,
) -> (Span, String) {
    extended_expression(source, condition.inside(), joint, clause)
}

/// `inner`, an expression, extended with `joint clause`, parenthesising
/// either side that would otherwise bind differently.
pub fn extended_expression(source: &str, inner: Span, joint: &str, clause: &str) -> (Span, String) {
    let existing = source[inner].trim();
    let loose = |text: &str| {
        !enclosed(text) && (text.contains('?') || (joint == "&&" && text.contains("||")))
    };
    let clause = if loose(clause) { format!("({clause})") } else { clause.to_owned() };
    if loose(existing) {
        (inner, format!("({existing}) {joint} {clause}"))
    } else {
        let end = inner.start + source[inner].trim_end().len();
        (Span::empty(end), format!(" {joint} {clause}"))
    }
}

/// `code` as statements before or after `statement`, at its indent.
pub fn beside(source: &str, statement: Span, code: &Code, after: bool) -> (Span, String) {
    let code = code.indented(line_indent(source, statement.start));
    if after {
        (Span::empty(statement.end), format!("\n{code}"))
    } else {
        let at = line_start(source, statement.start);
        (Span::empty(at), format!("{code}\n"))
    }
}

/// `code` in place of `statement`, its later lines at the statement's indent.
pub fn replacement(source: &str, code: &Code, statement: Span) -> String {
    code.indented(line_indent(source, statement.start)).trim_start().to_owned()
}

/// The span removing `statement`: its lines, when it has them to itself.
pub fn removal(source: &str, statement: Span) -> Span {
    let rest = &source[statement.end..];
    let line_end = rest.find('\n').map_or(source.len(), |e| statement.end + e + 1);
    let alone =
        !follows_code(source, statement.start) && source[statement.end..line_end].trim().is_empty();
    if alone {
        Span::new(line_start(source, statement.start), line_end)
    } else {
        statement
    }
}

/// The indent of the first line in `body`, a braced block, that is code.
pub fn inner_indent(source: &str, body: Span) -> Option<String> {
    let inner = &source[body.inside()];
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
    body: Span,
    code: &Code,
    start: Option<usize>,
    unit: &str,
) -> (Span, String) {
    let outer = line_indent(source, owner).to_owned();
    let indent = inner_indent(source, body).unwrap_or_else(|| format!("{outer}{unit}"));
    let code = code.indented(&indent);
    if source[body.inside()].trim().is_empty() {
        return (body, format!("{{\n{code}\n{outer}}}"));
    }
    if let Some(at) = start {
        return (Span::empty(at), format!("\n{code}"));
    }
    let close = body.end - 1;
    let start = line_start(source, close);
    if source[start..close].trim().is_empty() {
        (Span::empty(start - 1), format!("\n{code}"))
    } else {
        (Span::empty(close), format!("\n{code}\n{outer}"))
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
    use std::collections::BTreeSet;

    use super::{element_removals, snippet};
    use crate::span::Span;

    /// The elements of `[a, b, c]`: bytes 1, 4 and 7.
    fn abc() -> Vec<Span> {
        vec![Span::new(1, 2), Span::new(4, 5), Span::new(7, 8)]
    }

    fn removals(positions: &[usize]) -> Vec<(usize, usize)> {
        let positions: BTreeSet<usize> = positions.iter().copied().collect();
        element_removals(&abc(), &positions).iter().map(|s| (s.start, s.end)).collect()
    }

    #[test]
    fn a_first_element_takes_the_comma_after_it() {
        assert_eq!(removals(&[0]), [(1, 4)]);
    }

    #[test]
    fn a_later_element_takes_the_comma_before_it() {
        assert_eq!(removals(&[1]), [(2, 5)]);
        assert_eq!(removals(&[2]), [(5, 8)]);
    }

    #[test]
    fn the_first_two_elements_are_one_span() {
        assert_eq!(removals(&[0, 1]), [(1, 7)]);
        assert_eq!(removals(&[1, 0]), [(1, 7)]);
    }

    #[test]
    fn neighbours_after_the_first_do_not_overlap() {
        assert_eq!(removals(&[1, 2]), [(2, 5), (5, 8)]);
    }

    #[test]
    fn removing_every_element_is_one_span() {
        assert_eq!(removals(&[0, 1, 2]), [(1, 8)]);
    }

    #[test]
    fn a_leading_run_leaves_later_removals_apart() {
        assert_eq!(removals(&[0, 2]), [(1, 4), (5, 8)]);
    }

    #[test]
    fn a_lone_element_is_removed_whole() {
        let one = [Span::new(3, 6)];
        let positions = BTreeSet::from([0]);
        assert_eq!(element_removals(&one, &positions), [Span::new(3, 6)]);
    }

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
