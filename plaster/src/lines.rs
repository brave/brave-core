// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Text as lines: where the line holding an offset starts and ends, its
//! indentation, and code indented line by line.

/// Where the line holding `offset` starts.
pub fn line_start(source: &str, offset: usize) -> usize {
    source[..offset].rfind('\n').map_or(0, |i| i + 1)
}

/// Where the line holding `offset` ends, past its line break.
pub fn next_line(source: &str, offset: usize) -> usize {
    source[offset..].find('\n').map_or(source.len(), |e| offset + e + 1)
}

/// Whether code precedes `offset` on its line.
pub fn follows_code(source: &str, offset: usize) -> bool {
    !source[line_start(source, offset)..offset].trim().is_empty()
}

/// The indentation of the line `offset` is on.
pub fn line_indent(source: &str, offset: usize) -> &str {
    let line = &source[line_start(source, offset)..];
    &line[..line.len() - line.trim_start_matches([' ', '\t']).len()]
}

/// `code` with `indent` before each of its non-blank lines. A trailing line
/// break, as a YAML or triple-quoted block carries, is not a line.
pub fn indent_lines(code: &str, indent: &str) -> String {
    code.lines()
        .map(|line| if line.trim().is_empty() { String::new() } else { format!("{indent}{line}") })
        .collect::<Vec<_>>()
        .join("\n")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lines_are_found_around_offsets() {
        let source = "a\n  bc\nd";
        assert_eq!(line_start(source, 5), 2);
        assert_eq!(next_line(source, 5), 7);
        assert_eq!(next_line(source, 8), 8);
        assert_eq!(line_indent(source, 5), "  ");
        assert!(follows_code(source, 5));
        assert!(!follows_code(source, 4));
    }

    #[test]
    fn code_is_indented_but_its_blank_lines() {
        assert_eq!(indent_lines("a\n\n  b\n", "  "), "  a\n\n    b");
    }
}
