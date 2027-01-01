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
pub mod checkout;
pub mod code;
pub mod conflict;
pub mod convert;
pub mod decl;
pub mod declare;
pub mod diagnostic;
pub mod edit;
pub mod graph;
pub mod help;
pub mod lang;
pub mod language;
pub mod lines;
pub mod patch;
pub mod replay;
pub mod resolver;
pub mod sequence;
pub mod shared;
pub mod span;
pub mod text;

use std::path::{Path, PathBuf};

use anyhow::{Context, Result};

use graph::Graph;
use lang::{cxx, gn, java, json5, py, ts};

/// The crate's directory, `brave/tools/plaster`.
pub fn crate_dir() -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
}

/// The brave-core checkout the crate is in, from which the vendored tools
/// are found.
pub fn brave_dir() -> PathBuf {
    crate_dir().join("../..")
}

/// The Chromium checkout brave-core is in.
pub fn chromium_src() -> PathBuf {
    brave_dir().join("..")
}

/// The ast-grep binary and config vendored in `brave/third_party/ast-grep`.
pub fn vendored_ast_grep() -> ast_grep::AstGrep {
    let platform = if cfg!(all(target_os = "macos", target_arch = "aarch64")) {
        "mac_arm64"
    } else if cfg!(target_os = "macos") {
        "mac"
    } else if cfg!(target_os = "windows") {
        "win"
    } else {
        "linux"
    };
    let dir = brave_dir().join("third_party/ast-grep").join(format!("ast-grep-{platform}"));
    ast_grep::AstGrep { binary: dir.join("bin/ast-grep"), config: dir.join("sgconfig.yml") }
}

/// The gitattributes file patches are diffed with: `tools/cr/plaster.py`'s,
/// so both tools write the same patch bytes.
pub fn gitattributes() -> PathBuf {
    brave_dir().join("tools/cr/plaster_gitattributes")
}

/// The repositories `brave`'s `patches/.repositories.cfg` lists inside
/// Chromium's, as path prefixes, innermost first. Their files are read with
/// git in that repository, and their patches are under
/// `patches/<repository>/`.
pub fn repositories(brave: &Path) -> Result<Vec<String>> {
    let config = std::fs::read_to_string(brave.join("patches/.repositories.cfg"))
        .context("reading patches/.repositories.cfg")?;
    let mut prefixes: Vec<String> = config
        .lines()
        .filter_map(|line| line.trim().strip_prefix("//"))
        .filter(|path| !path.is_empty())
        .map(|path| format!("{path}/"))
        .collect();
    prefixes.sort_by_key(|p| std::cmp::Reverse(p.len()));
    Ok(prefixes)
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
    let resolve = match Language::of(file) {
        Some(Language::Cxx) => cxx::resolve,
        Some(Language::Java) => java::resolve,
        Some(Language::TypeScript) => ts::resolve,
        Some(Language::Python) => py::resolve,
        Some(Language::Gn) => gn::resolve,
        Some(Language::Json5) => json5::resolve,
        // A file of no language holds only the vocabulary every language
        // shares.
        None => |_: &_, _: &_, _: &_, _: &_| Ok(graph::Resolution::default()),
    };
    let resolution = resolve(ast_grep, graph, file, source)?;
    let mut r = resolver::Resolver::resume(graph, source, resolution);
    text::resolve(&mut r, file)?;
    shared::resolve(ast_grep, &mut r, file)?;
    let placed = edit::place_moves(r.resolution, source);
    let checked = graph.check(file, placed, source)?;
    Ok(edit::apply(source, &checked))
}
