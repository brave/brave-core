// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Golden tests, in the flat directory `testdata/cases/`. A case is every
//! file whose name starts with `<case>.`:
//!
//! - `<case>.h.star`: a plaster file, for the upstream file `<case>.h`;
//! - or `<case>.h.yaml`: a YAML plaster, whose conversion is the golden
//!   `<case>.h.expected.star` and is then applied like a `.star` file;
//! - `<case>.h`: the pristine upstream source it edits;
//! - `<case>.expected.h`: the golden edited source;
//! - `<case>.errors.expected.txt`: the golden errors, when the case fails.
//!
//! Each case is its own graph. `cargo test --test golden [FILTER]` runs the
//! cases whose name contains FILTER; `PLASTER_REGEN=1` rewrites the goldens
//! from the actual output.

use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

use anyhow::{Context, Result};

/// A case's output: file contents keyed by file name.
type Output = BTreeMap<String, String>;

/// The case a file belongs to: its name up to the first `.`.
fn case_of(name: &str) -> &str {
    name.split_once('.').map_or(name, |(case, _)| case)
}

/// Where the golden for `file` lives: `.expected` before its extension.
fn expected_name(file: &str) -> String {
    match file.rsplit_once('.') {
        Some((stem, extension)) => format!("{stem}.expected.{extension}"),
        None => format!("{file}.expected"),
    }
}

/// Builds the case's graph and applies it to every plastered file, returning
/// the edited sources, or the errors.
fn actual_output(dir: &Path, case: &str, plasters: &[PathBuf]) -> Output {
    let mut edited = Output::new();
    let result = (|| -> Result<()> {
        let mut sources = Vec::new();
        for path in plasters {
            let name = path.file_name().unwrap().to_string_lossy().into_owned();
            let text = std::fs::read_to_string(path)?;
            if let Some(file) = name.strip_suffix(".yaml") {
                // Scoped by the case's upstream, when it has one.
                let upstream = std::fs::read_to_string(dir.join(file)).ok();
                let ast_grep = plaster::vendored_ast_grep();
                let star = match &upstream {
                    Some(source) => plaster::convert::convert_in(
                        &text,
                        Some(&plaster::convert::Upstream { file, source, ast_grep: &ast_grep }),
                    ),
                    None => plaster::convert::convert(&text),
                }
                .star?;
                edited.insert(expected_name(&format!("{file}.star")), star.clone());
                sources.push((file.to_owned(), star));
            } else {
                let file = name.strip_suffix(".star").expect("plasters are .star or .yaml");
                sources.push((file.to_owned(), text));
            }
        }
        let graph = plaster::build_graph_from_sources(sources)?;
        let ast_grep = plaster::vendored_ast_grep();
        let mut errors = Vec::new();
        for file in graph.files() {
            let upstream = std::fs::read_to_string(dir.join(file))
                .with_context(|| format!("reading upstream {file}"))?;
            match plaster::apply(&ast_grep, &graph, file, &upstream) {
                Ok(output) => {
                    edited.insert(expected_name(file), output);
                }
                Err(error) => errors.push(format!("{error:#}")),
            }
        }
        if errors.is_empty() {
            Ok(())
        } else {
            anyhow::bail!("{}", errors.join("\n\n"))
        }
    })();
    if let Err(error) = result {
        // A conversion that succeeded stays a golden, so the errors it leads
        // to are read next to it.
        edited.retain(|name, _| name.ends_with(".expected.star"));
        edited.insert(format!("{case}.errors.expected.txt"), format!("{error:#}\n"));
    }
    edited
}

/// Describes how `actual` differs from `expected`, or `None` if it does not.
fn mismatch(expected: &Output, actual: &Output) -> Option<String> {
    let mut names: Vec<&String> = expected.keys().chain(actual.keys()).collect();
    names.sort();
    names.dedup();
    let mut report = String::new();
    for name in names {
        match (expected.get(name), actual.get(name)) {
            (Some(want), Some(got)) if want == got => {}
            (Some(want), Some(got)) => {
                let diff = similar::TextDiff::from_lines(want, got)
                    .unified_diff()
                    .header("expected", "actual")
                    .to_string();
                report += &format!("  `{name}` differs\n{diff}");
            }
            (Some(_), None) => report += &format!("  `{name}` was not produced\n"),
            (None, Some(got)) => report += &format!("  `{name}` is not expected\n{got}"),
            (None, None) => unreachable!(),
        }
    }
    (!report.is_empty()).then_some(report)
}

/// The case's plaster files and goldens.
#[derive(Default)]
struct Case {
    stars: Vec<PathBuf>,
    goldens: Output,
}

fn read_cases(dir: &Path) -> Result<BTreeMap<String, Case>> {
    let mut cases: BTreeMap<String, Case> = BTreeMap::new();
    for entry in std::fs::read_dir(dir)? {
        let path = entry?.path();
        let name = path.file_name().unwrap().to_string_lossy().into_owned();
        let case = cases.entry(case_of(&name).to_owned()).or_default();
        if name.contains(".expected.") || name.ends_with(".expected") {
            case.goldens.insert(name, std::fs::read_to_string(&path)?);
        } else if name.ends_with(".star") || name.ends_with(".yaml") {
            case.stars.push(path);
        }
    }
    for case in cases.values_mut() {
        case.stars.sort();
    }
    Ok(cases)
}

fn main() -> Result<()> {
    let filter: Vec<String> =
        std::env::args().skip(1).filter(|arg| !arg.starts_with('-')).collect();
    let regen = std::env::var_os("PLASTER_REGEN").is_some();
    let dir = plaster::crate_dir().join("testdata/cases");

    let mut passed = 0;
    let mut failures = 0;
    for (name, case) in read_cases(&dir)? {
        if !filter.is_empty() && !filter.iter().any(|f| name.contains(f.as_str())) {
            continue;
        }
        if case.stars.is_empty() {
            println!("test {name} ... FAILED\n  no `{name}.*.star` or `.yaml` plaster file");
            failures += 1;
            continue;
        }
        let actual = actual_output(&dir, &name, &case.stars);
        if regen {
            for golden in case.goldens.keys() {
                std::fs::remove_file(dir.join(golden))?;
            }
            for (golden, text) in &actual {
                std::fs::write(dir.join(golden), text)?;
            }
            println!("test {name} ... regenerated");
            continue;
        }
        match mismatch(&case.goldens, &actual) {
            None => {
                passed += 1;
                println!("test {name} ... ok");
            }
            Some(report) => {
                failures += 1;
                println!("test {name} ... FAILED\n{report}");
            }
        }
    }
    println!("\ngolden: {passed} passed; {failures} failed (PLASTER_REGEN=1 rewrites the goldens)");
    if failures > 0 {
        std::process::exit(1);
    }
    Ok(())
}
