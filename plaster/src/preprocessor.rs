// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! What C++ sources say to the preprocessor, read from their text: the
//! parser sees them blanked.

use std::ops::Range;

/// A directive: its keyword and, for conditionals, its condition, which
/// continued lines may carry on and a trailing comment ends.
#[derive(Clone, Debug)]
pub struct Directive {
    /// From the start of its first line to the end of its last, its line
    /// break excluded.
    pub range: Range<usize>,
    /// The directive's keyword, e.g. `if` or `define`.
    pub keyword: String,
    /// What follows the keyword, a trailing comment aside.
    pub argument: Range<usize>,
}

/// Every directive in `source`, in order.
pub fn directives(source: &str) -> Vec<Directive> {
    let mut found = Vec::new();
    let mut at = 0;
    while at < source.len() {
        let line_end = source[at..].find('\n').map_or(source.len(), |e| at + e);
        let line = &source[at..line_end];
        let Some(rest) = line.trim_start().strip_prefix('#') else {
            at = line_end + 1;
            continue;
        };
        // Continued lines belong to the directive.
        let mut end = line_end;
        while source[..end].ends_with('\\') && end < source.len() {
            end = source[end + 1..].find('\n').map_or(source.len(), |e| end + 1 + e);
        }
        let keyword_start = line_end - rest.len() + (rest.len() - rest.trim_start().len());
        let keyword_end = keyword_start
            + source[keyword_start..end]
                .find(|c: char| !c.is_ascii_alphanumeric() && c != '_')
                .unwrap_or(end - keyword_start);
        let argument = argument(source, keyword_end..end);
        found.push(Directive {
            range: at..end,
            keyword: source[keyword_start..keyword_end].to_owned(),
            argument,
        });
        at = end + 1;
    }
    found
}

/// The span of `span` holding code: without the blanks around it or a
/// trailing comment.
fn argument(source: &str, span: Range<usize>) -> Range<usize> {
    let text = &source[span.clone()];
    let comment = text.find("//").or_else(|| text.find("/*")).unwrap_or(text.len());
    let code = &text[..comment];
    let start = span.start + (code.len() - code.trim_start().len());
    start..span.start + code.trim_end().len()
}

/// A branch of a conditional: its `#if` or `#elif` directive, and what it
/// guards, up to the directive that ends it.
#[derive(Clone, Debug)]
pub struct Branch {
    /// The `#if` or `#elif` opening the branch.
    pub directive: Directive,
    /// From the directive's line to the next of its siblings, excluded.
    pub range: Range<usize>,
    /// The `#else` and `#endif` its conditional goes on to.
    pub closing: Vec<Directive>,
}

/// Every `#if` and `#elif` branch in `source`.
pub fn branches(source: &str) -> Vec<Branch> {
    let mut branches: Vec<Branch> = Vec::new();
    // The open conditionals: the branch each is in, and those it had.
    let mut open: Vec<(Option<Directive>, Vec<usize>)> = Vec::new();
    for directive in directives(source) {
        let close = |open: &mut Vec<(Option<Directive>, Vec<usize>)>,
                     branches: &mut Vec<Branch>| {
            if let Some((current, had)) = open.last_mut()
                && let Some(started) = current.take()
            {
                let range = started.range.start..line_start(source, directive.range.start);
                had.push(branches.len());
                branches.push(Branch { directive: started, range, closing: Vec::new() });
            }
        };
        let closes = |open: &[(Option<Directive>, Vec<usize>)], branches: &mut Vec<Branch>| {
            for &index in open.last().map_or(&[][..], |(_, had)| had.as_slice()) {
                branches[index].closing.push(directive.clone());
            }
        };
        match directive.keyword.as_str() {
            "if" => open.push((Some(directive.clone()), Vec::new())),
            "ifdef" | "ifndef" => open.push((None, Vec::new())),
            "elif" => {
                close(&mut open, &mut branches);
                if let Some((current, _)) = open.last_mut() {
                    *current = Some(directive.clone());
                }
            }
            "else" => {
                close(&mut open, &mut branches);
                closes(&open, &mut branches);
            }
            "endif" => {
                close(&mut open, &mut branches);
                closes(&open, &mut branches);
                open.pop();
            }
            _ => {}
        }
    }
    branches.sort_by_key(|b| b.range.start);
    branches
}

/// Where a directive's trailing `// ...` comment names `condition`,
/// optionally as `#if condition`: the span of the condition in it.
pub fn comment_naming(
    source: &str,
    directive: &Directive,
    condition: &str,
) -> Option<Range<usize>> {
    let line = &source[directive.range.clone()];
    let comment = line.find("//")? + 2;
    let text = &line[comment..];
    let named = text.trim_start();
    let named = named.strip_prefix("#if").map_or(named, str::trim_start);
    let start = directive.range.start + comment + (text.len() - named.len());
    let end = start + named.trim_end().len();
    let collapsed = named.split_whitespace().collect::<Vec<_>>().join(" ");
    (collapsed == condition).then_some(start..end)
}

fn line_start(source: &str, offset: usize) -> usize {
    source[..offset].rfind('\n').map_or(0, |i| i + 1)
}

/// A `#define` whose lines are entries of a list, each line but the last
/// continued.
#[derive(Clone, Debug)]
pub struct MacroList {
    /// From the `#define` to the end of its last line.
    pub range: Range<usize>,
    /// Each line after the `#define`'s, its line break excluded.
    pub entries: Vec<Range<usize>>,
}

/// The `#define` of `name` in `source`, if any.
pub fn macro_lists(source: &str, name: &str) -> Vec<MacroList> {
    directives(source)
        .into_iter()
        .filter(|d| d.keyword == "define")
        .filter(|d| {
            let defined = &source[d.argument.clone()];
            let end = defined
                .find(|c: char| !c.is_ascii_alphanumeric() && c != '_')
                .unwrap_or(defined.len());
            &defined[..end] == name
        })
        .map(|d| {
            let mut entries = Vec::new();
            let mut at = source[d.range.clone()].find('\n').map(|i| d.range.start + i + 1);
            while let Some(start) = at.filter(|&s| s < d.range.end) {
                let end = source[start..d.range.end].find('\n').map_or(d.range.end, |e| start + e);
                entries.push(start..end);
                at = Some(end + 1);
            }
            MacroList { range: d.range.clone(), entries }
        })
        .collect()
}

/// Each `BEGIN_METADATA(class...) ... END_METADATA` block in `source`.
pub fn metadata(source: &str, class: &str) -> Vec<Range<usize>> {
    let mut found = Vec::new();
    let mut at = 0;
    while let Some(begin) = source[at..].find("BEGIN_METADATA(").map(|i| at + i) {
        let named = source[begin + "BEGIN_METADATA(".len()..].trim_start();
        let rest = named.strip_prefix(class).filter(|r| r.trim_start().starts_with([',', ')']));
        let Some(end) =
            source[begin..].find("END_METADATA").map(|i| begin + i + "END_METADATA".len())
        else {
            break;
        };
        if rest.is_some() {
            found.push(line_start(source, begin)..end);
        }
        at = end;
    }
    found
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn branches_end_at_their_siblings() {
        let source = "#if A\na\n#elif B  // B.\nb\n#else\nc\n#endif\n";
        let found = branches(source);
        let conditions: Vec<&str> =
            found.iter().map(|b| &source[b.directive.argument.clone()]).collect();
        assert_eq!(conditions, ["A", "B"]);
        assert_eq!(&source[found[0].range.clone()], "#if A\na\n");
        assert_eq!(&source[found[1].range.clone()], "#elif B  // B.\nb\n");
    }

    #[test]
    fn conditions_continue_across_lines() {
        let source = "#if A && \\\n    B\nx\n#endif\n";
        let found = branches(source);
        assert_eq!(&source[found[0].directive.argument.clone()], "A && \\\n    B");
    }
}
