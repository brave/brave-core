// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Replays the tree's YAML plasters through the prototype: converts each,
//! applies it to pristine upstream and compares the patch with the committed
//! one. The count of identical patches per rewriter measures how much of the
//! tree the prototype reproduces.

use std::collections::{BTreeMap, BTreeSet};
use std::path::{Path, PathBuf};
use std::sync::Mutex;

use anyhow::{Context, Result};

use crate::convert;
use crate::graph::Graph;

/// The repositories `patches/.repositories.cfg` lists inside Chromium's, as
/// path prefixes, innermost first. Their files are read with git in that
/// repository, and their patches are under `patches/<repository>/`.
fn repositories(chromium_src: &Path) -> Result<Vec<String>> {
    let config = std::fs::read_to_string(chromium_src.join("brave/patches/.repositories.cfg"))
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

/// How a YAML plaster replayed.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum Status {
    /// Its patch is the committed one.
    Identical,
    /// Its patch differs from the committed one.
    Different,
    /// The patches differ only in whitespace within lines.
    Whitespace,
    /// The committed patch is against an older upstream than the checkout's.
    Stale,
    /// It failed to convert or apply.
    Failed,
    /// It uses a rewriter plaster has no vocabulary for.
    Unsupported,
}

impl Status {
    /// Every status, in the order a summary lists them.
    pub const ALL: [Status; 6] = [
        Status::Identical,
        Status::Whitespace,
        Status::Different,
        Status::Stale,
        Status::Failed,
        Status::Unsupported,
    ];

    /// The status, as a report spells it.
    pub fn as_str(self) -> &'static str {
        match self {
            Status::Identical => "identical",
            Status::Different => "different",
            Status::Whitespace => "whitespace only",
            Status::Stale => "stale patch",
            Status::Failed => "failed",
            Status::Unsupported => "unsupported",
        }
    }
}

/// What replaying one YAML plaster gave.
pub struct Outcome {
    /// The upstream file it plasters.
    pub file: String,
    /// The rewriters it uses.
    pub rewriters: BTreeSet<String>,
    /// How it replayed.
    pub status: Status,
    /// Why it is not identical, if it is not.
    pub detail: String,
    /// Its `.star` conversion, if it converted.
    pub star: Option<String>,
}

/// Whether two texts are the same but for whitespace.
fn same_but_whitespace(a: &str, b: &str) -> bool {
    a.chars().filter(|c| !c.is_whitespace()).eq(b.chars().filter(|c| !c.is_whitespace()))
}

fn yaml_files(dir: &Path, found: &mut Vec<PathBuf>) -> Result<()> {
    for entry in std::fs::read_dir(dir).with_context(|| format!("reading {}", dir.display()))? {
        let path = entry?.path();
        if path.is_dir() {
            yaml_files(&path, found)?;
        } else if path.extension().is_some_and(|e| e == "yaml") {
            found.push(path);
        }
    }
    Ok(())
}

/// The line saying what went wrong: a Starlark error's `error:` line, past
/// its traceback, or else the first line.
fn first_line(error: &anyhow::Error) -> String {
    let text = format!("{error:#}");
    text.lines()
        .find(|line| line.starts_with("error: "))
        .or_else(|| text.lines().next())
        .unwrap_or_default()
        .to_owned()
}

fn replay_one(
    rewrite: &Path,
    yaml: &Path,
    chromium_src: &Path,
    repositories: &[String],
) -> Result<Outcome> {
    let relative = yaml.strip_prefix(rewrite)?.to_string_lossy().into_owned();
    let file = relative.trim_end_matches(".yaml").to_owned();
    let (repository, path) = match repositories.iter().find(|r| file.starts_with(r.as_str())) {
        Some(r) => (r.as_str(), &file[r.len()..]),
        None => ("", file.as_str()),
    };
    let ast_grep = crate::vendored_ast_grep();
    // Read first, so the conversion scopes regexes by what upstream holds.
    let upstream = crate::patch::read_upstream(&chromium_src.join(repository), path);
    let converted = {
        let yaml = std::fs::read_to_string(yaml)?;
        match &upstream {
            Ok(upstream) => convert::convert_in(
                &yaml,
                Some(&convert::Upstream {
                    file: &file,
                    source: &upstream.text,
                    ast_grep: &ast_grep,
                }),
            ),
            Err(_) => convert::convert(&yaml),
        }
    };
    let mut outcome = Outcome {
        file: file.clone(),
        rewriters: converted.rewriters,
        status: Status::Unsupported,
        detail: String::new(),
        star: None,
    };
    let star = match converted.star {
        Ok(star) => star,
        Err(error) => {
            outcome.detail = first_line(&error);
            return Ok(outcome);
        }
    };
    outcome.star = Some(star.clone());
    let result = (|| -> Result<(String, String, bool, bool)> {
        let label = format!("{file}.star");
        let decls = crate::declare::evaluate(&label, star)?;
        let graph = Graph::build(vec![(file.clone(), label, decls)])?;
        let upstream = upstream.map_err(|e| anyhow::anyhow!("{e:#}"))?;
        let edited = crate::apply(&ast_grep, &graph, &file, &upstream.text)?;
        let produced = crate::patch::diff(path, &upstream, &edited, &crate::gitattributes())?;
        let committed = std::fs::read_to_string(
            chromium_src
                .join("brave/patches")
                .join(repository)
                .join(format!("{}.patch", path.replace('/', "-"))),
        )
        .context("reading the committed patch")?;
        let stale = !committed
            .lines()
            .find(|l| l.starts_with("index "))
            .is_some_and(|l| l["index ".len()..].starts_with(&upstream.blob));
        // Whether the two results differ only in whitespace, comparing the
        // files the patches produce, as a line moved by indentation changes
        // a patch's lines but not the code.
        let whitespace = !stale
            && produced != committed
            && crate::patch::apply(path, &upstream, &committed)
                .is_ok_and(|theirs| same_but_whitespace(&edited, &theirs));
        Ok((produced, committed, stale, whitespace))
    })();
    match result {
        Ok((produced, committed, _, _)) if produced == committed => {
            outcome.status = Status::Identical
        }
        Ok((_, _, true, _)) => {
            outcome.status = Status::Stale;
            outcome.detail = "the committed patch is against an older upstream".to_owned();
        }
        Ok((_, _, false, true)) => outcome.status = Status::Whitespace,
        Ok((produced, committed, false, false)) => {
            outcome.status = Status::Different;
            let changed =
                produced.lines().zip(committed.lines()).position(|(a, b)| a != b).map_or_else(
                    || "length differs".to_owned(),
                    |n| format!("first differs at line {}", n + 1),
                );
            outcome.detail = changed;
        }
        Err(error) => {
            outcome.status = Status::Failed;
            outcome.detail = first_line(&error);
        }
    }
    Ok(outcome)
}

/// Converts every YAML plaster under `rewrite`, without applying them; with
/// `chromium_src`, each regex is scoped by what upstream holds.
pub fn convert_all(rewrite: &Path, chromium_src: Option<&Path>) -> Result<Vec<Outcome>> {
    let mut yamls = Vec::new();
    yaml_files(rewrite, &mut yamls)?;
    yamls.sort();
    let repositories = match chromium_src {
        Some(src) => repositories(src)?,
        None => Vec::new(),
    };
    let ast_grep = crate::vendored_ast_grep();
    yamls
        .iter()
        .map(|yaml| {
            let relative = yaml.strip_prefix(rewrite)?.to_string_lossy().into_owned();
            let file = relative.trim_end_matches(".yaml");
            let text = std::fs::read_to_string(yaml)?;
            let upstream = chromium_src.and_then(|src| {
                let (repository, path) =
                    match repositories.iter().find(|r| file.starts_with(r.as_str())) {
                        Some(r) => (r.as_str(), &file[r.len()..]),
                        None => ("", file),
                    };
                crate::patch::read_upstream(&src.join(repository), path).ok()
            });
            let converted = match &upstream {
                Some(upstream) => convert::convert_in(
                    &text,
                    Some(&convert::Upstream { file, source: &upstream.text, ast_grep: &ast_grep }),
                ),
                None => convert::convert(&text),
            };
            let (star, detail) = match converted.star {
                Ok(star) => (Some(star), String::new()),
                Err(error) => (None, first_line(&error)),
            };
            Ok(Outcome {
                file: relative.trim_end_matches(".yaml").to_owned(),
                rewriters: converted.rewriters,
                status: Status::Unsupported,
                detail,
                star,
            })
        })
        .collect()
}

/// Replays every YAML plaster under `rewrite` against `chromium_src`.
pub fn replay(rewrite: &Path, chromium_src: &Path) -> Result<Vec<Outcome>> {
    let mut yamls = Vec::new();
    yaml_files(rewrite, &mut yamls)?;
    yamls.sort();
    let repositories = repositories(chromium_src)?;
    let next = Mutex::new(yamls.iter());
    let outcomes = Mutex::new(Vec::new());
    let workers = std::thread::available_parallelism().map_or(4, |n| n.get());
    std::thread::scope(|scope| {
        for _ in 0..workers {
            scope.spawn(|| loop {
                let Some(yaml) = next.lock().expect("no worker panics holding it").next() else {
                    break;
                };
                let outcome = replay_one(rewrite, yaml, chromium_src, &repositories)
                    .unwrap_or_else(|error| Outcome {
                        file: yaml.display().to_string(),
                        rewriters: BTreeSet::new(),
                        status: Status::Failed,
                        detail: first_line(&error),
                        star: None,
                    });
                outcomes.lock().expect("no worker panics holding it").push(outcome);
            });
        }
    });
    let mut outcomes = outcomes.into_inner().expect("no worker panicked holding it");
    outcomes.sort_by(|a, b| a.file.cmp(&b.file));
    Ok(outcomes)
}

/// A table of statuses per rewriter, and in total.
pub fn summary(outcomes: &[Outcome]) -> String {
    let mut by_rewriter: BTreeMap<&str, BTreeMap<Status, usize>> = BTreeMap::new();
    let mut total: BTreeMap<Status, usize> = BTreeMap::new();
    for outcome in outcomes {
        *total.entry(outcome.status).or_default() += 1;
        for rewriter in &outcome.rewriters {
            *by_rewriter.entry(rewriter).or_default().entry(outcome.status).or_default() += 1;
        }
    }
    let header: Vec<&str> = Status::ALL.iter().map(|s| s.as_str()).collect();
    let mut out = format!(
        "| plasters using | {} |\n|---|{}\n",
        header.join(" | "),
        "---|".repeat(header.len())
    );
    let row = |name: &str, counts: &BTreeMap<Status, usize>| {
        let cells: Vec<String> =
            Status::ALL.iter().map(|s| counts.get(s).copied().unwrap_or(0).to_string()).collect();
        format!("| {name} | {} |\n", cells.join(" | "))
    };
    for (rewriter, counts) in &by_rewriter {
        out += &row(rewriter, counts);
    }
    out += &row("**all plasters**", &total);
    out
}
