// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Prototype of plaster's Starlark frontend and ast-grep backend.
//!
//! `patches = apply(Graph::build(evaluate(.star files)), pristine upstream)`:
//! evaluation is pure, and every invariant is a check on the graph.
//!
//! Modules depend on each other in one direction only: `decl` on nothing;
//! `graph` on `decl`; `text` on `graph`; `declare` on `decl` and `text`;
//! `edit` on `graph`; `cxx` on `graph`, `edit` and `ast_grep`. `ast_grep`
//! and `patch` stand alone.

#![warn(missing_docs)]

pub use language::Language;

pub mod ast_grep;
pub mod blank;
pub mod cases;
pub mod code;
pub mod conflict;
pub mod convert;
pub mod cxx;
pub mod decl;
pub mod declare;
pub mod edit;
pub mod gn;
pub mod gn_list;
pub mod graph;
pub mod help;
pub mod include;
pub mod java;
pub mod json5;
pub mod language;
pub mod lines;
pub mod patch;
pub mod preprocessor;
pub mod py;
pub mod replay;
pub mod resolver;
pub mod sequence;
pub mod shared;
pub mod span;
pub mod text;
pub mod ts;

use std::path::{Path, PathBuf};

use anyhow::{Context, Result};

use graph::Graph;

/// The crate's directory, from which the vendored tools are found.
pub fn crate_dir() -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
}

/// The ast-grep binary and config vendored in `brave/third_party/ast-grep`.
pub fn vendored_ast_grep() -> ast_grep::AstGrep {
    let platform = if cfg!(target_os = "macos") {
        "mac"
    } else if cfg!(target_os = "windows") {
        "win"
    } else {
        "linux"
    };
    let dir = crate_dir().join("../third_party/ast-grep").join(format!("ast-grep-{platform}"));
    ast_grep::AstGrep { binary: dir.join("bin/ast-grep"), config: dir.join("sgconfig.yml") }
}

/// The gitattributes file patches are diffed with.
pub fn gitattributes() -> PathBuf {
    crate_dir().join("plaster.gitattributes")
}

/// The `.star` files under `dir`, sorted.
pub fn star_files(dir: &Path) -> Result<Vec<PathBuf>> {
    let mut found = Vec::new();
    let mut pending = vec![dir.to_owned()];
    while let Some(dir) = pending.pop() {
        for entry in
            std::fs::read_dir(&dir).with_context(|| format!("reading {}", dir.display()))?
        {
            let path = entry?.path();
            if path.is_dir() {
                pending.push(path);
            } else if path.extension().is_some_and(|e| e == "star") {
                found.push(path);
            }
        }
    }
    found.sort();
    Ok(found)
}

/// The upstream file a plaster file at `star` (under `rewrite_root`) edits.
pub fn upstream_file(rewrite_root: &Path, star: &Path) -> Result<String> {
    let relative = star
        .strip_prefix(rewrite_root)
        .with_context(|| format!("{} is not under {}", star.display(), rewrite_root.display()))?;
    let relative = relative.to_str().context("plaster paths are UTF-8")?;
    relative
        .strip_suffix(".star")
        .map(str::to_owned)
        .with_context(|| format!("{relative} is not a .star file"))
}

/// Evaluates every plaster file under `rewrite_root` and builds their graph.
pub fn build_graph(rewrite_root: &Path) -> Result<Graph> {
    build_graph_from(rewrite_root, &star_files(rewrite_root)?)
}

/// Evaluates the plaster files `stars`, under `rewrite_root`, and builds
/// their graph.
pub fn build_graph_from(rewrite_root: &Path, stars: &[PathBuf]) -> Result<Graph> {
    let mut sources = Vec::new();
    for star in stars {
        let file = upstream_file(rewrite_root, star)?;
        let source =
            std::fs::read_to_string(star).with_context(|| format!("reading {}", star.display()))?;
        sources.push((file, source));
    }
    build_graph_from_sources(sources)
}

/// Evaluates plaster files given as (upstream file, `.star` source), and
/// builds their graph.
pub fn build_graph_from_sources(sources: Vec<(String, String)>) -> Result<Graph> {
    let mut files = Vec::new();
    for (file, source) in sources {
        // Labelled by the rewrite-relative path, so messages do not depend
        // on where plaster runs from.
        let label = format!("{file}.star");
        let decls = declare::evaluate(&label, source)?;
        files.push((file, label, decls));
    }
    Graph::build(files)
}

/// What the plaster `star` makes of `upstream`, as `file`: to try a plaster
/// on a piece of code, as `plaster try` and the help's examples do.
pub fn try_plaster(file: &str, star: &str, upstream: &str) -> Result<String> {
    let graph = build_graph_from_sources(vec![(file.to_owned(), star.to_owned())])?;
    apply(&vendored_ast_grep(), &graph, file, upstream)
}

/// The lines `before` and `after` differ in, with three of context around
/// each change, as a diff body: `+` added, `-` removed, ` ` kept.
pub fn diff_lines(before: &str, after: &str) -> String {
    let diff = similar::TextDiff::from_lines(before, after);
    let mut out = String::new();
    for (i, group) in diff.grouped_ops(3).iter().enumerate() {
        if i > 0 {
            out.push_str(" ...\n");
        }
        for op in group {
            for change in diff.iter_changes(op) {
                let sign = match change.tag() {
                    similar::ChangeTag::Equal => ' ',
                    similar::ChangeTag::Insert => '+',
                    similar::ChangeTag::Delete => '-',
                };
                out.push(sign);
                out.push_str(change.value().trim_end_matches('\n'));
                out.push('\n');
            }
        }
    }
    out
}

/// Applies the graph's edits for `file` to `source`, its pristine upstream.
pub fn apply(
    ast_grep: &ast_grep::AstGrep,
    graph: &Graph,
    file: &str,
    source: &str,
) -> Result<String> {
    let mut resolution = match Language::of(file) {
        Some(Language::Gn) => gn::resolve(ast_grep, graph, file, source)?,
        Some(Language::Python) => py::resolve(ast_grep, graph, file, source)?,
        Some(Language::TypeScript) => ts::resolve(ast_grep, graph, file, source)?,
        Some(Language::Json5) => json5::resolve(ast_grep, graph, file, source)?,
        Some(Language::Java) => java::resolve(ast_grep, graph, file, source)?,
        Some(Language::Cxx) => {
            let rules = cxx::rules(graph, file);
            let matches =
                ast_grep.scan(Language::Cxx, &rules, &Language::Cxx.parse_text(source))?;
            cxx::resolve(ast_grep, graph, file, source, &matches)?
        }
        // `Graph::build` allows only regexes in other files.
        _ => graph::Resolution::default(),
    };
    text::resolve(graph, file, source, &mut resolution)?;
    shared::resolve(ast_grep, graph, file, source, &mut resolution)?;
    edit::apply_moves(&mut resolution, source);
    graph.check(file, &resolution, source)?;
    Ok(edit::apply(source, &resolution.edits))
}
