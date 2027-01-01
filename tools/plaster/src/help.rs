// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! `plaster help`: the vocabulary's documentation, taken from the doc
//! comments of the functions declaring each scope, action and helper, as
//! Markdown, rendered for a terminal with its code highlighted.

use std::sync::LazyLock;

use anstyle::{AnsiColor, Style};
use pulldown_cmark::{CodeBlockKind, Event, HeadingLevel, Parser, Tag, TagEnd};
use starlark::docs::{DocFunction, DocItem, DocMember, DocParam};
use syntect::easy::HighlightLines;
use syntect::highlighting::ThemeSet;
use syntect::parsing::SyntaxSet;

/// A function a plaster can call, by the name it calls it with.
pub struct Entry {
    /// The name it is called by.
    pub name: String,
    /// Its documentation.
    pub function: DocFunction,
}

/// Every function of the vocabulary, namespaced ones as `cxx.function`.
pub fn entries() -> Vec<Entry> {
    let mut found = Vec::new();
    for (name, item) in crate::declare::documentation().members {
        match item {
            DocItem::Member(DocMember::Function(function)) => found.push(Entry { name, function }),
            DocItem::Module(module) => {
                for (member, item) in module.members {
                    if let DocItem::Member(DocMember::Function(function)) = item {
                        found.push(Entry { name: format!("{name}.{member}"), function });
                    }
                }
            }
            _ => {}
        }
    }
    // Helpers first, then each namespace, each alphabetically.
    found.sort_by(|a, b| (a.name.contains('.'), &a.name).cmp(&(b.name.contains('.'), &b.name)));
    found
}

/// Each namespace's constants, grouped by their type, by name:
/// `("cxx", "cxx.Access", ["cxx.PRIVATE", ...])`.
pub fn constants() -> Vec<(String, String, Vec<String>)> {
    let mut found: Vec<(String, String, Vec<String>)> = Vec::new();
    for (space, item) in crate::declare::documentation().members {
        let DocItem::Module(module) = item else {
            continue;
        };
        for (name, item) in module.members {
            let DocItem::Member(DocMember::Property(property)) = item else {
                continue;
            };
            let typ = property.typ.to_string();
            let name = format!("{space}.{name}");
            match found.iter_mut().find(|(s, t, _)| *s == space && *t == typ) {
                Some((_, _, names)) => names.push(name),
                None => found.push((space.clone(), typ, vec![name])),
            }
        }
    }
    for (_, _, names) in &mut found {
        names.sort();
    }
    found.sort();
    found
}

/// The constants of `space`, a line per type, as Markdown list items.
fn constant_lines(space: &str) -> String {
    let mut out = String::new();
    for (_, typ, names) in constants().into_iter().filter(|(s, _, _)| s == space) {
        let names: Vec<String> = names.iter().map(|n| format!("`{n}`")).collect();
        out.push_str(&format!("- `{typ}`: {}\n", names.join(", ")));
    }
    if out.is_empty() {
        return out;
    }
    format!("\nConstants:\n\n{out}")
}

/// The parameters a function takes, as it is called: `*children` among
/// them, each with its default if it has one.
pub fn parameters(function: &DocFunction) -> Vec<(String, Option<String>)> {
    let params = &function.params;
    let plain = |p: &DocParam| (p.name.clone(), p.default_value.clone());
    params
        .pos_only
        .iter()
        .chain(&params.pos_or_named)
        .map(plain)
        .chain(params.args.iter().map(|p| (format!("*{}", p.name), None)))
        .chain(params.named_only.iter().map(plain))
        .collect()
}

fn signature(entry: &Entry) -> String {
    let parameters: Vec<String> = parameters(&entry.function)
        .into_iter()
        // starlark-rust gives `...` for a default it cannot spell: an
        // optional argument's, `None`.
        .map(|(name, default)| match default.as_deref() {
            Some("...") => format!("{name} = None"),
            Some(value) => format!("{name} = {value}"),
            None => name,
        })
        .collect();
    match parameters.join(", ") {
        joined if entry.name.len() + joined.len() < 78 => format!("{}({joined})", entry.name),
        _ => format!("{}(\n    {},\n)", entry.name, parameters.join(",\n    ")),
    }
}

/// The overview, of the whole vocabulary or one namespace: each function,
/// with its summary.
pub fn overview(namespace: Option<&str>) -> String {
    let mut out = String::from("# Plaster vocabulary\n\n");
    out.push_str("Run `plaster help NAME` for one of these, e.g. `plaster help cxx.function`.\n");
    let mut current: Option<Option<String>> = None;
    for entry in entries() {
        let space = entry.name.split_once('.').map(|(space, _)| space.to_owned());
        if namespace.is_some_and(|n| space.as_deref() != Some(n)) {
            continue;
        }
        if current.as_ref() != Some(&space) {
            if let Some(Some(previous)) = &current {
                out.push_str(&constant_lines(previous));
            }
            let title = space.clone().unwrap_or_else(|| "Helpers".to_owned());
            out.push_str(&format!("\n## {title}\n\n"));
            current = Some(space);
        }
        let summary = entry.function.docs.as_ref().map_or("", |d| d.summary.as_str());
        out.push_str(&format!("- `{}`: {summary}\n", entry.name));
    }
    if let Some(Some(last)) = &current {
        out.push_str(&constant_lines(last));
    }
    out
}

/// The whole vocabulary as one Markdown document: an index, then every
/// scope, action and helper's page, as `plaster/docs/reference.md` holds it.
pub fn reference() -> String {
    let mut out = String::from("# Plaster vocabulary reference\n\n");
    out.push_str("<!-- Generated by `plaster help --markdown`; do not edit. -->\n\n");
    out.push_str("Every scope, action and helper a plaster can call, from the doc comments of\n");
    out.push_str("the functions declaring them under `src/declare/`. `plaster help NAME` shows\n");
    out.push_str("one.\n\n");
    out.push_str("## Index\n");
    let entries = entries();
    let mut current: Option<Option<String>> = None;
    for entry in &entries {
        let space = entry.name.split_once('.').map(|(space, _)| space.to_owned());
        if current.as_ref() != Some(&space) {
            if let Some(Some(previous)) = &current {
                out.push_str(&constant_lines(previous));
            }
            let title = space.clone().unwrap_or_else(|| "Helpers".to_owned());
            out.push_str(&format!("\n### {title}\n\n"));
            current = Some(space);
        }
        let summary = entry.function.docs.as_ref().map_or("", |d| d.summary.as_str());
        let anchor = entry.name.replace('.', "");
        out.push_str(&format!("- [`{}`](#{anchor}): {summary}\n", entry.name));
    }
    if let Some(Some(last)) = &current {
        out.push_str(&constant_lines(last));
    }
    for entry in &entries {
        let page = page(&entry.name).expect("listed");
        // A level down, under the reference's title.
        let demoted: String = page
            .lines()
            .scan(false, |fenced, line| {
                if line.starts_with("```") {
                    *fenced = !*fenced;
                }
                Some(match !*fenced && line.starts_with('#') && !line.starts_with("```") {
                    true => format!("#{line}\n"),
                    false => format!("{line}\n"),
                })
            })
            .collect();
        out.push_str(&format!("\n{demoted}"));
    }
    out
}

/// Whether `name` is a namespace of the vocabulary, such as `cxx`.
pub fn is_namespace(name: &str) -> bool {
    entries().iter().any(|e| e.name.starts_with(&format!("{name}.")))
}

/// The file an example of `name` plasters, of its namespace's language.
pub fn example_file(name: &str) -> &'static str {
    match name.split_once('.').map_or(name, |(space, _)| space) {
        "gn_if" => "BUILD.gn",
        "java" => "Example.java",
        "ts" => "example.ts",
        "py" => "example.py",
        "gn" => "BUILD.gn",
        "json5" => "example.json5",
        "text" => "example.txt",
        _ => "example.cc",
    }
}

/// A plaster an example shows, and the upstream code it is shown editing
/// if it is: a block fenced as `` ```LANGUAGE upstream `` right after it.
pub struct Example {
    /// The plaster the example shows.
    pub plaster: String,
    /// The upstream code it is shown editing, if any.
    pub upstream: Option<String>,
    /// Where the example is in the text it is read from.
    pub range: std::ops::Range<usize>,
}

static EXAMPLE: LazyLock<regex::Regex> = LazyLock::new(|| {
    regex::Regex::new(
        r"(?s)```python\n(.*?)```(?:[ \t]*\n\s*```\w+[ \t]+upstream[ \t]*\n(.*?)```)?",
    )
    .expect("valid")
});

/// The examples in `text`, in order.
pub fn examples(text: &str) -> Vec<Example> {
    EXAMPLE
        .captures_iter(text)
        .map(|c| Example {
            plaster: c[1].to_owned(),
            upstream: c.get(2).map(|u| u.as_str().to_owned()),
            range: c.get(0).expect("whole match").range(),
        })
        .collect()
}

/// What an example of `name` does: the diff it makes on its upstream code.
pub fn effect(name: &str, example: &Example) -> Option<anyhow::Result<String>> {
    let upstream = example.upstream.as_ref()?;
    let file = example_file(name);
    Some(
        crate::try_plaster(file, &example.plaster, upstream)
            .map(|edited| crate::diff_lines(upstream, &edited)),
    )
}

/// `text`'s examples with the diffs they make in place of their upstream
/// code.
fn with_effects(name: &str, text: &str) -> String {
    let mut out = String::new();
    let mut at = 0;
    for example in examples(text) {
        out.push_str(&text[at..example.range.start]);
        out.push_str(&format!("```python\n{}```\n", example.plaster));
        match effect(name, &example) {
            Some(Ok(diff)) => out.push_str(&format!("\n```diff\n{diff}```\n")),
            Some(Err(error)) => out.push_str(&format!("\n```\n{error:#}\n```\n")),
            None => {}
        }
        at = example.range.end;
    }
    out.push_str(&text[at..]);
    out
}

/// One function's page, or `None` if the vocabulary has no `name`.
pub fn page(name: &str) -> Option<String> {
    let entry = entries().into_iter().find(|e| e.name == name)?;
    let mut out = format!("# {}\n\n```python\n{}\n```\n", entry.name, signature(&entry));
    if let Some(docs) = &entry.function.docs {
        out.push_str(&format!("\n{}\n", docs.summary));
        if let Some(details) = &docs.details {
            out.push_str(&format!("\n{details}\n"));
        }
        if let Some(examples) = &docs.examples {
            out.push_str(&format!("\n## Examples\n\n{}\n", with_effects(name, examples)));
        }
    }
    Some(out)
}

/// The vocabulary's names close to `name`, for one it does not have: those
/// holding its last part, or a couple of letters from it.
pub fn near(name: &str) -> Vec<String> {
    let last = name.rsplit('.').next().unwrap_or(name);
    entries()
        .into_iter()
        .map(|e| e.name)
        .filter(|n| n.contains(last) || distance(n, name) <= 2)
        .collect()
}

/// The Levenshtein distance between `a` and `b`.
fn distance(a: &str, b: &str) -> usize {
    let b: Vec<char> = b.chars().collect();
    let mut previous: Vec<usize> = (0..=b.len()).collect();
    for (i, x) in a.chars().enumerate() {
        let mut current = vec![i + 1];
        for (j, y) in b.iter().enumerate() {
            let substitution = previous[j] + usize::from(x != *y);
            current.push(substitution.min(previous[j + 1] + 1).min(current[j] + 1));
        }
        previous = current;
    }
    previous[b.len()]
}

static SYNTAXES: LazyLock<SyntaxSet> = LazyLock::new(SyntaxSet::load_defaults_newlines);
static THEMES: LazyLock<ThemeSet> = LazyLock::new(ThemeSet::load_defaults);

/// How many colours the terminal shows, for highlighting: 24-bit if `COLORTERM`
/// says so, else 256 if `TERM` does, as macOS Terminal's `xterm-256color` does
/// and SSH passes on, else the 16 of the ANSI palette.
#[derive(Clone, Copy, PartialEq)]
enum Depth {
    True,
    Palette256,
    Ansi16,
}

fn depth() -> Depth {
    let colorterm = std::env::var("COLORTERM").unwrap_or_default();
    let term = std::env::var("TERM").unwrap_or_default();
    match () {
        _ if colorterm == "truecolor" || colorterm == "24bit" => Depth::True,
        _ if term.ends_with("256color") => Depth::Palette256,
        _ => Depth::Ansi16,
    }
}

/// The nearest of the 256-colour palette's 6×6×6 cube and grey ramp.
fn palette_256(c: syntect::highlighting::Color) -> u8 {
    let level = |v: u8| -> u8 {
        match v {
            0..48 => 0,
            48..115 => 1,
            _ => (v - 35) / 40,
        }
    };
    let value = |l: u8| if l == 0 { 0 } else { 55 + 40 * l as i32 };
    let (r, g, b) = (level(c.r), level(c.g), level(c.b));
    let cube = 16 + 36 * r + 6 * g + b;
    let grey_level = ((c.r as u32 + c.g as u32 + c.b as u32) / 3).saturating_sub(3) / 10;
    let grey_level = grey_level.min(23) as u8;
    let grey = 232 + grey_level;
    let distance = |(x, y, z): (i32, i32, i32)| {
        (x - c.r as i32).pow(2) + (y - c.g as i32).pow(2) + (z - c.b as i32).pow(2)
    };
    let cube_rgb = (value(r), value(g), value(b));
    let grey_value = 8 + 10 * grey_level as i32;
    match distance(cube_rgb) <= distance((grey_value, grey_value, grey_value)) {
        true => cube,
        false => grey,
    }
}

/// The escape setting `c` as the foreground at `depth`; none at 16
/// colours, which keep the terminal's own.
fn colour(c: syntect::highlighting::Color, depth: Depth) -> String {
    match depth {
        Depth::True => format!("\x1b[38;2;{};{};{}m", c.r, c.g, c.b),
        Depth::Palette256 => format!("\x1b[38;5;{}m", palette_256(c)),
        Depth::Ansi16 => String::new(),
    }
}

/// `code` as a block: indented, under its language, dimmed, and
/// highlighted as the language says, Starlark as Python.
fn highlight(code: &str, language: &str) -> String {
    let extension = match language {
        "" | "python" | "py" | "starlark" | "star" => "py",
        "cxx" | "cc" | "cpp" | "c++" | "h" => "cpp",
        "ts" | "typescript" | "js" => "js",
        "diff" | "patch" => "diff",
        "gn" | "gni" => "py",
        other => other,
    };
    let syntax = SYNTAXES
        .find_syntax_by_extension(extension)
        .unwrap_or_else(|| SYNTAXES.find_syntax_plain_text());
    let depth = depth();
    let label = match language {
        "" => "python",
        other => other,
    };
    let dim = Style::new().dimmed().render();
    let reset = anstyle::Reset.render();
    let mut out = format!("    {dim}{label}{reset}\n");
    let mut lines = HighlightLines::new(syntax, &THEMES.themes["base16-ocean.dark"]);
    for line in syntect::util::LinesWithEndings::from(code) {
        let ranges = lines.highlight_line(line, &SYNTAXES).unwrap_or_default();
        out.push_str("    ");
        for (style, part) in ranges {
            out.push_str(&colour(style.foreground, depth));
            out.push_str(part.trim_end_matches('\n'));
        }
        out.push_str(&format!("{reset}\n"));
    }
    out
}

/// `markdown` for a terminal: headings, emphasis and inline code styled,
/// lists bulleted and code blocks highlighted.
pub fn render(markdown: &str) -> String {
    let heading = Style::new().bold().underline();
    let strong = Style::new().bold();
    let emphasis = Style::new().italic();
    let code = Style::new().fg_color(Some(AnsiColor::Cyan.into()));
    let mut out = String::new();
    let mut styles: Vec<Style> = Vec::new();
    let mut lists: Vec<Option<u64>> = Vec::new();
    let mut block: Option<(String, String)> = None;
    let restyle = |out: &mut String, styles: &[Style]| {
        out.push_str(&anstyle::Reset.render().to_string());
        for style in styles {
            out.push_str(&style.render().to_string());
        }
    };
    for event in Parser::new(markdown) {
        if let Some((language, text)) = &mut block {
            match event {
                Event::Text(t) => text.push_str(&t),
                Event::End(TagEnd::CodeBlock) => {
                    out.push_str(&highlight(text, language));
                    out.push('\n');
                    block = None;
                }
                _ => {}
            }
            continue;
        }
        match event {
            Event::Start(Tag::Heading { level, .. }) => {
                if level == HeadingLevel::H1 {
                    out.push('\n');
                }
                styles.push(heading);
                restyle(&mut out, &styles);
            }
            Event::End(TagEnd::Heading(_)) => {
                styles.pop();
                restyle(&mut out, &styles);
                out.push_str("\n\n");
            }
            Event::End(TagEnd::Paragraph) => {
                out.push_str(if lists.is_empty() { "\n\n" } else { "\n" })
            }
            Event::Start(Tag::List(start)) => lists.push(start),
            Event::End(TagEnd::List(_)) => {
                lists.pop();
                if lists.is_empty() {
                    out.push('\n');
                }
            }
            Event::Start(Tag::Item) => {
                let depth = lists.len().saturating_sub(1);
                let bullet = match lists.last_mut() {
                    Some(Some(n)) => {
                        *n += 1;
                        format!("{}.", *n - 1)
                    }
                    _ => "•".to_owned(),
                };
                out.push_str(&format!("{}{bullet} ", "  ".repeat(depth + 1)));
            }
            Event::End(TagEnd::Item) => {
                if !out.ends_with('\n') {
                    out.push('\n');
                }
            }
            Event::Start(Tag::Strong) => {
                styles.push(strong);
                restyle(&mut out, &styles);
            }
            Event::Start(Tag::Emphasis) => {
                styles.push(emphasis);
                restyle(&mut out, &styles);
            }
            Event::End(TagEnd::Strong | TagEnd::Emphasis) => {
                styles.pop();
                restyle(&mut out, &styles);
            }
            Event::Start(Tag::CodeBlock(kind)) => {
                let language = match kind {
                    CodeBlockKind::Fenced(info) => {
                        info.split_whitespace().next().unwrap_or("").to_owned()
                    }
                    CodeBlockKind::Indented => String::new(),
                };
                block = Some((language, String::new()));
            }
            Event::Code(text) => {
                out.push_str(&code.render().to_string());
                out.push_str(&text);
                restyle(&mut out, &styles);
            }
            Event::Text(text) => out.push_str(&text),
            Event::SoftBreak => out.push(' '),
            Event::HardBreak => out.push('\n'),
            _ => {}
        }
    }
    out.push_str(&anstyle::Reset.render().to_string());
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Every scope, action and helper is documented where it is declared:
    /// a summary sentence, each argument it takes named, and an example.
    #[test]
    fn the_vocabulary_is_documented() {
        let mut missing = Vec::new();
        for entry in entries() {
            let Some(docs) = &entry.function.docs else {
                missing.push(format!("{}: no doc comment", entry.name));
                continue;
            };
            if !docs.summary.ends_with('.') {
                missing.push(format!("{}: the summary is not a sentence", entry.name));
            }
            let text = format!("{}\n{}", docs.summary, docs.details.as_deref().unwrap_or_default());
            for (name, _) in parameters(&entry.function) {
                let name = name.trim_start_matches('*');
                if name != "children" && !text.contains(&format!("`{name}`")) {
                    missing.push(format!("{}: `{name}` is not described", entry.name));
                }
            }
            if !docs.examples.as_deref().is_some_and(|e| e.contains("```")) {
                missing.push(format!("{}: no example", entry.name));
            }
        }
        assert!(missing.is_empty(), "{} gaps:\n{}", missing.len(), missing.join("\n"));
    }

    /// Each example is a plaster: it builds a graph, each call that edits
    /// described, and shows what it does to upstream code, applying cleanly
    /// and changing it.
    #[test]
    fn examples_are_plasters() {
        let mut failures = Vec::new();
        for entry in entries() {
            let Some(text) = entry.function.docs.as_ref().and_then(|d| d.examples.clone()) else {
                continue;
            };
            let examples = examples(&text);
            for (i, example) in examples.iter().enumerate() {
                if example.upstream.is_none() {
                    failures.push(format!(
                        "{} example {}: shows no effect on upstream code",
                        entry.name,
                        i + 1
                    ));
                }
            }
            for (i, example) in examples.iter().enumerate() {
                let file = example_file(&entry.name);
                let built = crate::build_graph_from_sources(vec![(
                    file.to_owned(),
                    example.plaster.clone(),
                )]);
                if let Err(error) = built {
                    failures.push(format!("{} example {}: {error:#}", entry.name, i + 1));
                    continue;
                }
                match effect(&entry.name, example) {
                    Some(Err(error)) => {
                        failures.push(format!("{} example {}: {error:#}", entry.name, i + 1))
                    }
                    Some(Ok(diff)) if !diff.lines().any(|l| l.starts_with(['+', '-'])) => {
                        failures.push(format!("{} example {}: changes nothing", entry.name, i + 1))
                    }
                    _ => {}
                }
            }
        }
        assert!(failures.is_empty(), "{} failures:\n{}", failures.len(), failures.join("\n"));
    }

    /// Every optional argument, and every `remove()`-style modifier a page
    /// describes, is used by one of its examples. The modifiers every scope
    /// takes are shown once, on their own pages and in the guide.
    #[test]
    fn examples_use_every_argument() {
        const SHARED: [&str; 5] = ["remove()", "disable()", "insert_before", "insert_after", "nth"];
        let modifier = regex::Regex::new(r"`(\w+\(\))`:").expect("valid");
        let mut gaps = Vec::new();
        for entry in entries() {
            let Some(docs) = &entry.function.docs else { continue };
            let plasters: String = docs
                .examples
                .as_deref()
                .map(|text| examples(text).into_iter().map(|e| e.plaster).collect())
                .unwrap_or_default();
            for (name, default) in parameters(&entry.function) {
                let positional = entry.function.params.pos_only.iter().any(|p| p.name == name);
                if default.is_some()
                    && !positional
                    && !SHARED.contains(&name.as_str())
                    && !plasters.contains(&format!("{name} ="))
                {
                    gaps.push(format!("{}: no example uses `{name}`", entry.name));
                }
            }
            let text = format!("{}\n{}", docs.summary, docs.details.as_deref().unwrap_or_default());
            for found in modifier.captures_iter(&text) {
                if !SHARED.contains(&&found[1]) && !plasters.contains(&found[1]) {
                    gaps.push(format!("{}: no example uses `{}`", entry.name, &found[1]));
                }
            }
        }
        assert!(gaps.is_empty(), "{} gaps:\n{}", gaps.len(), gaps.join("\n"));
    }

    /// Each example is introduced by a bold label, so stacked examples read
    /// as separate ones.
    #[test]
    fn examples_are_labelled() {
        let label = regex::Regex::new(r"\*\*[^*]+\*\*\s*$").expect("valid");
        let mut unlabelled = Vec::new();
        for entry in entries() {
            let Some(text) = entry.function.docs.as_ref().and_then(|d| d.examples.clone()) else {
                continue;
            };
            let mut at = 0;
            for (i, example) in examples(&text).iter().enumerate() {
                if !label.is_match(&text[at..example.range.start]) {
                    unlabelled.push(format!("{} example {}", entry.name, i + 1));
                }
                at = example.range.end;
            }
        }
        assert!(
            unlabelled.is_empty(),
            "{} without a `**label**` line before them:\n{}",
            unlabelled.len(),
            unlabelled.join("\n")
        );
    }

    /// `plaster/docs/reference.md` is the reference as the doc comments give
    /// it; `PLASTER_REGEN=1` rewrites it.
    #[test]
    fn the_reference_is_current() {
        let path = crate::crate_dir().join("docs/reference.md");
        let generated = reference();
        if std::env::var_os("PLASTER_REGEN").is_some() {
            std::fs::create_dir_all(path.parent().expect("in docs")).expect("docs directory");
            std::fs::write(&path, &generated).expect("written");
            return;
        }
        let checked_in = std::fs::read_to_string(&path).unwrap_or_default();
        assert!(
            checked_in == generated,
            "{} is stale: run `PLASTER_REGEN=1 tools/plaster/run_plaster.py --test` to regenerate it",
            path.display()
        );
    }

    #[test]
    fn pages_render() {
        let page = page("cxx.function").expect("documented");
        assert!(page.starts_with("# cxx.function\n"));
        assert!(render(&page).contains("cxx.function"));
    }
}
