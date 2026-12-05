// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Golden tests. Each directory under `testdata/cases/` holds:
//!
//! - `rewrite/<path>.star`: the plaster files;
//! - `upstream/<path>`: the pristine sources they edit;
//! - `expected/`: the edited sources, or `errors.txt` when a plaster fails.
//!
//! `cargo test --test golden [FILTER]` runs the cases whose name contains
//! FILTER; `PLASTER_REGEN=1` rewrites `expected/` from the actual output.

use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

use anyhow::{Context, Result};

/// A case's output: file contents keyed by path relative to `expected/`.
type Output = BTreeMap<String, String>;

fn files_under(root: &Path) -> Result<Vec<PathBuf>> {
    let mut found = Vec::new();
    let mut pending = vec![root.to_owned()];
    while let Some(dir) = pending.pop() {
        if !dir.exists() {
            continue;
        }
        for entry in std::fs::read_dir(&dir)? {
            let path = entry?.path();
            if path.is_dir() {
                pending.push(path);
            } else {
                found.push(path);
            }
        }
    }
    found.sort();
    Ok(found)
}

fn read_tree(root: &Path) -> Result<Output> {
    let mut tree = Output::new();
    for path in files_under(root)? {
        let relative = path.strip_prefix(root)?.to_string_lossy().into_owned();
        tree.insert(relative, std::fs::read_to_string(&path)?);
    }
    Ok(tree)
}

/// Runs every plaster file of the case, returning the edited sources, or
/// the errors if any plaster failed.
fn actual_output(case: &Path) -> Result<Output> {
    let rewrite = case.join("rewrite");
    let mut edited = Output::new();
    let mut errors = Vec::new();
    for star in files_under(&rewrite)? {
        let result = (|| -> Result<(String, String)> {
            let batch = plaster::lower_file(&rewrite, &star)?;
            let upstream_path = case.join("upstream").join(&batch.file);
            let upstream = std::fs::read_to_string(&upstream_path)
                .with_context(|| format!("reading {}", upstream_path.display()))?;
            let output =
                plaster::execute::execute(&plaster::vendored_ast_grep(), &batch, &upstream)?;
            Ok((batch.file, output))
        })();
        match result {
            Ok((file, output)) => {
                edited.insert(file, output);
            }
            Err(error) => errors.push(format!("{error:#}")),
        }
    }
    if errors.is_empty() {
        return Ok(edited);
    }
    let mut text = errors.join("\n\n");
    text.push('\n');
    Ok(Output::from([("errors.txt".to_owned(), text)]))
}

fn regenerate(expected_root: &Path, actual: &Output) -> Result<()> {
    if expected_root.exists() {
        std::fs::remove_dir_all(expected_root)?;
    }
    for (relative, text) in actual {
        let path = expected_root.join(relative);
        std::fs::create_dir_all(path.parent().expect("expected files have a parent"))?;
        std::fs::write(path, text)?;
    }
    Ok(())
}

/// Describes how `actual` differs from `expected`, or `None` if it does not.
fn mismatch(expected: &Output, actual: &Output) -> Option<String> {
    let mut report = String::new();
    for path in expected.keys().chain(actual.keys()) {
        if report.contains(&format!("`{path}`")) {
            continue;
        }
        match (expected.get(path), actual.get(path)) {
            (Some(want), Some(got)) if want == got => {}
            (Some(want), Some(got)) => {
                let diff = similar::TextDiff::from_lines(want, got)
                    .unified_diff()
                    .header("expected", "actual")
                    .to_string();
                report += &format!("  `{path}` differs\n{diff}");
            }
            (Some(_), None) => report += &format!("  `{path}` was not produced\n"),
            (None, Some(got)) => report += &format!("  `{path}` is not expected\n{got}"),
            (None, None) => unreachable!(),
        }
    }
    (!report.is_empty()).then_some(report)
}

fn main() -> Result<()> {
    let filter: Vec<String> = std::env::args()
        .skip(1)
        .filter(|arg| !arg.starts_with('-'))
        .collect();
    let regen = std::env::var_os("PLASTER_REGEN").is_some();
    let cases_root = plaster::crate_dir().join("testdata/cases");
    let mut cases: Vec<PathBuf> = std::fs::read_dir(&cases_root)?
        .map(|entry| entry.map(|e| e.path()))
        .collect::<std::io::Result<_>>()?;
    cases.sort();

    let mut failures = 0;
    let mut ran = 0;
    for case in cases {
        let name = case.file_name().unwrap().to_string_lossy().into_owned();
        if !filter.is_empty() && !filter.iter().any(|f| name.contains(f.as_str())) {
            continue;
        }
        ran += 1;
        let actual = actual_output(&case)?;
        let expected_root = case.join("expected");
        if regen {
            regenerate(&expected_root, &actual)?;
            println!("test {name} ... regenerated");
            continue;
        }
        match mismatch(&read_tree(&expected_root)?, &actual) {
            None => println!("test {name} ... ok"),
            Some(report) => {
                failures += 1;
                println!("test {name} ... FAILED\n{report}");
            }
        }
    }
    println!(
        "\ngolden: {} passed; {failures} failed (PLASTER_REGEN=1 rewrites the goldens)",
        ran - failures
    );
    if failures > 0 {
        std::process::exit(1);
    }
    Ok(())
}
