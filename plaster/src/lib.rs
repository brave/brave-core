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

pub mod ast_grep;
pub mod blank;
pub mod convert;
pub mod cxx;
pub mod decl;
pub mod declare;
pub mod edit;
pub mod gn;
pub mod gn_list;
pub mod graph;
pub mod include;
pub mod patch;
pub mod replay;
pub mod sequence;
pub mod text;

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
    let dir = crate_dir()
        .join("../third_party/ast-grep")
        .join(format!("ast-grep-{platform}"));
    ast_grep::AstGrep {
        binary: dir.join("bin/ast-grep"),
        config: dir.join("sgconfig.yml"),
    }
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
        for entry in std::fs::read_dir(&dir).with_context(|| format!("reading {}", dir.display()))? {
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
        let source = std::fs::read_to_string(star)
            .with_context(|| format!("reading {}", star.display()))?;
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

/// The ast-grep language of an upstream file, if plaster has vocabulary for
/// it. Files without one can only be edited with regexes.
pub fn language_of(file: &str) -> Option<&'static str> {
    let extension = file.rsplit_once('.').map(|(_, e)| e).unwrap_or("");
    match extension {
        "h" | "cc" | "cpp" | "mm" => Some("cpp"),
        "gn" | "gni" => Some("gn"),
        _ => None,
    }
}

/// Applies the graph's edits for `file` to `source`, its pristine upstream.
pub fn apply(ast_grep: &ast_grep::AstGrep, graph: &Graph, file: &str, source: &str) -> Result<String> {
    let language = language_of(file);
    let mut resolution = match language {
        Some("gn") => gn::resolve(ast_grep, graph, file, source)?,
        Some(language) => {
            let rules = cxx::rules(graph, file);
            let matches = ast_grep.scan(language, &rules, &blank::for_parsing(source))?;
            cxx::resolve(ast_grep, language, graph, file, source, &matches)?
        }
        None => {
            if let Some(&id) = graph
                .file_nodes(file)
                .iter()
                .find(|&&id| graph.nodes[id].kind != decl::Kind::Regex)
            {
                let node = &graph.nodes[id];
                anyhow::bail!("{}: {} has no vocabulary for {file}", node.origin, node.describe());
            }
            graph::Resolution::default()
        }
    };
    text::resolve(graph, file, source, &mut resolution)?;
    graph.check(file, &resolution, source)?;
    Ok(edit::apply(source, &resolution.edits))
}
