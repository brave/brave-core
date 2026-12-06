// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Checks against the real tree: applying `testdata/rewrite/` to pristine
//! upstream reproduces the committed patches, or for a plaster that edits
//! upstream differently on purpose, the patch recorded beside it.

use plaster::patch;

#[test]
fn reproduces_the_committed_patches() {
    let chromium_src = plaster::crate_dir().join("../..");
    if !chromium_src.join(".git").exists() {
        eprintln!("skipped: no Chromium checkout at {}", chromium_src.display());
        return;
    }
    let rewrite = plaster::crate_dir().join("testdata/rewrite");
    let graph = plaster::build_graph(&rewrite).unwrap();
    let ast_grep = plaster::vendored_ast_grep();
    let mut failures = Vec::new();
    for file in graph.files() {
        let upstream = patch::read_upstream(&chromium_src, file).unwrap();
        let produced = plaster::apply(&ast_grep, &graph, file, &upstream.text)
            .and_then(|edited| patch::diff(file, &upstream, &edited, &plaster::gitattributes()));
        let recorded = rewrite.join(format!("{file}.patch"));
        let committed = std::fs::read_to_string(if recorded.exists() {
            recorded
        } else {
            chromium_src.join("brave/patches").join(format!("{}.patch", file.replace('/', "-")))
        })
        .unwrap();
        match produced {
            Ok(produced) if produced == committed => {}
            Ok(produced) => {
                let diff = similar::TextDiff::from_lines(&committed, &produced)
                    .unified_diff()
                    .header("committed", "produced")
                    .to_string();
                failures.push(format!("{file} differs\n{diff}"));
            }
            Err(error) => failures.push(format!("{file} failed: {error:#}")),
        }
    }
    assert!(failures.is_empty(), "\n{}", failures.join("\n"));
}
