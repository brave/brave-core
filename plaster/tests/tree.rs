// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Checks against the real tree: the committed generated batch is current,
//! and executing it reproduces the committed patch.

use std::path::{Path, PathBuf};

use plaster::{execute, patch};

fn testdata() -> PathBuf {
    plaster::crate_dir().join("testdata")
}

#[test]
fn generated_files_are_fresh() {
    let rewrite = testdata().join("rewrite");
    let star = rewrite.join("base/test/launcher/test_launcher.h.star");
    let batch = plaster::lower_file(&rewrite, &star).unwrap();
    let generated = plaster::generated_path(&testdata().join("generated"), &batch.file);
    let committed = std::fs::read_to_string(&generated).unwrap();
    let fresh = plaster::render_batch(&batch).unwrap();
    assert_eq!(fresh, committed, "run `plaster generate testdata/rewrite testdata/generated`");
}

#[test]
fn reproduces_the_committed_patch() {
    let chromium_src = plaster::crate_dir().join("../..");
    if !chromium_src.join(".git").exists() {
        eprintln!("skipped: no Chromium checkout at {}", chromium_src.display());
        return;
    }
    let generated = testdata().join("generated/base/test/launcher/test_launcher.h.yaml");
    let batch: plaster::batch::Batch =
        serde_yaml::from_str(&std::fs::read_to_string(generated).unwrap()).unwrap();
    let upstream = patch::read_upstream(&chromium_src, &batch.file).unwrap();
    let edited = execute::execute(&plaster::vendored_ast_grep(), &batch, &upstream).unwrap();
    let produced = patch::diff(&batch.file, &upstream, &edited, &plaster::gitattributes()).unwrap();
    let committed = std::fs::read_to_string(
        Path::new(&chromium_src).join("brave/patches/base-test-launcher-test_launcher.h.patch"),
    )
    .unwrap();
    assert_eq!(produced, committed);
}
