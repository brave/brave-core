// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

use std::path::Path;

use anyhow::{Result, bail};

const USAGE: &str = "\
usage:
  plaster patch REWRITE_DIR CHROMIUM_SRC [FILE...]
  plaster explain REWRITE_DIR FILE";

/// Prints the patch for each file, or for every plastered file.
fn patch(rewrite: &Path, chromium_src: &Path, files: &[&str]) -> Result<()> {
    let graph = plaster::build_graph(rewrite)?;
    let ast_grep = plaster::vendored_ast_grep();
    let all: Vec<&str> = graph.files().collect();
    for file in if files.is_empty() { &all } else { files } {
        let upstream = plaster::patch::read_upstream(chromium_src, file)?;
        let edited = plaster::apply(&ast_grep, &graph, file, &upstream)?;
        print!(
            "{}",
            plaster::patch::diff(file, &upstream, &edited, &plaster::gitattributes())?
        );
    }
    Ok(())
}

/// Prints the ast-grep rules resolving `file` runs, to replay by hand.
fn explain(rewrite: &Path, file: &str) -> Result<()> {
    let graph = plaster::build_graph(rewrite)?;
    let rules = plaster::cxx::rules(&graph, file);
    print!(
        "{}",
        plaster::ast_grep::documents(
            plaster::language_of(file)
                .ok_or_else(|| anyhow::anyhow!("{file} has no ast-grep vocabulary"))?,
            &rules
        )?
    );
    Ok(())
}

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let args: Vec<&str> = args.iter().map(String::as_str).collect();
    match args.as_slice() {
        ["patch", rewrite, src, files @ ..] => patch(Path::new(rewrite), Path::new(src), files),
        ["explain", rewrite, file] => explain(Path::new(rewrite), file),
        _ => bail!("{USAGE}"),
    }
}
