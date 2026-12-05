// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Golden tests. Each directory under `testdata/cases/` is a small tree, its
//! files side by side:
//!
//! - `<path>.star`: a plaster file;
//! - `<path>`: the pristine upstream source it edits;
//! - `<path with .expected before its extension>`: the golden edited source,
//!   e.g. `foo.expected.h` for `foo.h`;
//! - `errors.expected.txt`: the golden errors, when the case fails.
//!
//! `cargo test --test golden [FILTER]` runs the cases whose name contains
//! FILTER; `PLASTER_REGEN=1` rewrites the goldens from the actual output.

use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

use anyhow::{Context, Result};

/// A case's output: file contents keyed by path relative to the case.
type Output = BTreeMap<String, String>;

const ERRORS: &str = "errors.expected.txt";

/// Where the golden for `file` lives: `.expected` before its extension.
fn expected_name(file: &str) -> String {
    let (dir, base) = file.rsplit_once('/').map_or(("", file), |(d, b)| (d, b));
    let golden = match base.rsplit_once('.') {
        Some((stem, extension)) if !stem.is_empty() => format!("{stem}.expected.{extension}"),
        _ => format!("{base}.expected"),
    };
    if dir.is_empty() {
        golden
    } else {
        format!("{dir}/{golden}")
    }
}

fn goldens(case: &Path) -> Result<Output> {
    let mut found = Output::new();
    let mut pending = vec![case.to_owned()];
    while let Some(dir) = pending.pop() {
        for entry in std::fs::read_dir(&dir)? {
            let path = entry?.path();
            if path.is_dir() {
                pending.push(path);
                continue;
            }
            let name = path.file_name().unwrap().to_string_lossy();
            if name.contains(".expected.") || name.ends_with(".expected") {
                let relative = path.strip_prefix(case)?.to_string_lossy().into_owned();
                found.insert(relative, std::fs::read_to_string(&path)?);
            }
        }
    }
    Ok(found)
}

/// Builds the case's graph and applies it to every plastered file, returning
/// the edited sources, or the errors.
fn actual_output(case: &Path) -> Output {
    let result = (|| -> Result<Output> {
        let graph = plaster::build_graph(case)?;
        let ast_grep = plaster::vendored_ast_grep();
        let mut edited = Output::new();
        let mut errors = Vec::new();
        for file in graph.files() {
            let upstream = std::fs::read_to_string(case.join(file))
                .with_context(|| format!("reading upstream {file}"))?;
            match plaster::apply(&ast_grep, &graph, file, &upstream) {
                Ok(output) => {
                    edited.insert(expected_name(file), output);
                }
                Err(error) => errors.push(format!("{error:#}")),
            }
        }
        if errors.is_empty() {
            Ok(edited)
        } else {
            anyhow::bail!("{}", errors.join("\n\n"))
        }
    })();
    result.unwrap_or_else(|error| Output::from([(ERRORS.to_owned(), format!("{error:#}\n"))]))
}

fn regenerate(case: &Path, old: &Output, actual: &Output) -> Result<()> {
    for relative in old.keys() {
        std::fs::remove_file(case.join(relative))?;
    }
    for (relative, text) in actual {
        std::fs::write(case.join(relative), text)?;
    }
    Ok(())
}

/// Describes how `actual` differs from `expected`, or `None` if it does not.
fn mismatch(expected: &Output, actual: &Output) -> Option<String> {
    let mut paths: Vec<&String> = expected.keys().chain(actual.keys()).collect();
    paths.sort();
    paths.dedup();
    let mut report = String::new();
    for path in paths {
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
        let expected = goldens(&case)?;
        let actual = actual_output(&case);
        if regen {
            regenerate(&case, &expected, &actual)?;
            println!("test {name} ... regenerated");
            continue;
        }
        match mismatch(&expected, &actual) {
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
