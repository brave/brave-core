// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! `plaster`: evaluates plaster files and applies them to upstream, converts
//! YAML plasters, and documents the vocabulary; see `plaster help`.

use std::path::{Path, PathBuf};

use anyhow::{bail, Context, Result};

const USAGE: &str = "\
usage:
  plaster apply [--check] (--all | PLASTER...)
  plaster help [--markdown | NAMESPACE | NAME]
  plaster try PLASTER UPSTREAM
  plaster patch REWRITE_DIR CHROMIUM_SRC [FILE...]
  plaster explain REWRITE_DIR FILE
  plaster replay YAML_REWRITE_DIR CHROMIUM_SRC [REPORT]
  plaster convert YAML_REWRITE_DIR OUT_DIR [SRC]";

/// Prints the patch for each file, or for every plastered file.
fn patch(rewrite: &Path, chromium_src: &Path, files: &[&str]) -> Result<()> {
    let graph = plaster::build_graph(rewrite)?;
    let ast_grep = plaster::vendored_ast_grep();
    let all: Vec<&str> = graph.files().collect();
    for file in if files.is_empty() { &all } else { files } {
        let upstream = plaster::patch::read_upstream(chromium_src, file)?;
        let edited = plaster::apply(&ast_grep, &graph, file, &upstream.text)?;
        print!("{}", plaster::patch::diff(file, &upstream, &edited, &plaster::gitattributes())?);
    }
    Ok(())
}

/// Prints the ast-grep rules resolving `file` runs, to replay by hand.
fn explain(rewrite: &Path, file: &str) -> Result<()> {
    let graph = plaster::build_graph(rewrite)?;
    let rules = plaster::lang::cxx::rules(&graph, file);
    print!(
        "{}",
        plaster::ast_grep::documents(
            plaster::Language::of(file)
                .ok_or_else(|| anyhow::anyhow!("{file} has no ast-grep vocabulary"))?,
            &rules
        )?
    );
    Ok(())
}

/// Converts and applies every YAML plaster, and summarises how many patches
/// come out identical. `report` lists every file's outcome.
fn replay(rewrite: &Path, chromium_src: &Path, report: Option<&Path>) -> Result<()> {
    let outcomes = plaster::replay::replay(rewrite, chromium_src)?;
    print!("{}", plaster::replay::summary(&outcomes));
    if let Some(report) = report {
        let lines: Vec<String> = outcomes
            .iter()
            .map(|o| format!("{}\t{}\t{}", o.status.as_str(), o.file, o.detail))
            .collect();
        std::fs::write(report, lines.join("\n") + "\n")?;
    }
    Ok(())
}

/// Writes the `.star` conversion of every YAML plaster that converts, its
/// regexes scoped by upstream in `chromium_src` if given.
fn convert(rewrite: &Path, out: &Path, chromium_src: Option<&Path>) -> Result<()> {
    let mut written = 0;
    for outcome in plaster::replay::convert_all(rewrite, chromium_src)? {
        let Some(star) = outcome.star else {
            continue;
        };
        let path = out.join(format!("{}.star", outcome.file));
        std::fs::create_dir_all(path.parent().expect("plaster paths have a parent"))?;
        std::fs::write(path, star)?;
        written += 1;
    }
    println!("wrote {written} plaster files to {}", out.display());
    Ok(())
}

/// Prints the vocabulary's documentation: all of it, a namespace's, or one
/// scope, action or helper's; rendered in a terminal, Markdown otherwise.
fn help(name: Option<&str>) -> Result<()> {
    use std::io::IsTerminal;
    let markdown = match name {
        None => plaster::help::overview(None),
        Some(name) if plaster::help::is_namespace(name) => plaster::help::overview(Some(name)),
        Some(name) => match plaster::help::page(name) {
            Some(page) => page,
            None => match plaster::help::near(name).as_slice() {
                [] => bail!("plaster has no `{name}`; run `plaster help` for its vocabulary"),
                near => bail!("plaster has no `{name}`; did you mean {}?", near.join(", ")),
            },
        },
    };
    let terminal = std::io::stdout().is_terminal() && std::env::var_os("NO_COLOR").is_none();
    print!("{}", if terminal { plaster::help::render(&markdown) } else { markdown });
    Ok(())
}

/// Prints what the plaster file `star` makes of the file `upstream`, as a
/// diff; the language is `upstream`'s.
fn try_plaster(star: &Path, upstream: &Path) -> Result<()> {
    let read =
        |p: &Path| std::fs::read_to_string(p).with_context(|| format!("reading {}", p.display()));
    let file = upstream.file_name().and_then(|f| f.to_str()).unwrap_or("upstream");
    let before = read(upstream)?;
    let after = plaster::try_plaster(file, &read(star)?, &before)?;
    print!("{}", plaster::diff_lines(&before, &after));
    Ok(())
}

/// Applies `.star` plasters to brave-core, as `tools/cr/plaster.py` applies
/// YAML ones: every one with `--all`, or those named. With `--check`, nothing
/// is written, and it fails if any plaster's source or patch would change.
fn apply(args: &[&str]) -> Result<()> {
    let (check, args) = match args {
        ["--check", rest @ ..] => (true, rest),
        rest => (false, rest),
    };
    let selection = match args {
        ["--all"] => plaster::checkout::Selection::All,
        [] => bail!("apply: name the plasters to apply, or pass --all\n{USAGE}"),
        files if files.iter().any(|f| f.starts_with("--")) => bail!("{USAGE}"),
        files => plaster::checkout::Selection::Files(files.iter().map(PathBuf::from).collect()),
    };
    let outcomes = plaster::checkout::apply(&plaster::brave_dir(), selection, check)?;
    let stale: Vec<String> = outcomes
        .iter()
        .filter(|(_, outcome)| *outcome == plaster::checkout::Outcome::NeedsApply)
        .map(|(path, _)| path.clone())
        .collect();
    for (path, outcome) in &outcomes {
        if *outcome == plaster::checkout::Outcome::Applied {
            println!("Applied: {path}");
        }
    }
    if !stale.is_empty() {
        eprintln!("Plaster files need to be reapplied:\n{}", stale.join("\n"));
        std::process::exit(2);
    }
    Ok(())
}

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let args: Vec<&str> = args.iter().map(String::as_str).collect();
    match args.as_slice() {
        ["apply", rest @ ..] => apply(rest),
        ["help" | "--help" | "-h"] => help(None),
        ["help" | "--help" | "-h", "--markdown"] => {
            print!("{}", plaster::help::reference());
            Ok(())
        }
        ["help" | "--help" | "-h", name] => help(Some(name)),
        ["try", star, upstream] => try_plaster(Path::new(star), Path::new(upstream)),
        ["patch", rewrite, src, files @ ..] => patch(Path::new(rewrite), Path::new(src), files),
        ["explain", rewrite, file] => explain(Path::new(rewrite), file),
        ["convert", rewrite, out] => convert(Path::new(rewrite), Path::new(out), None),
        ["convert", rewrite, out, src] => {
            convert(Path::new(rewrite), Path::new(out), Some(Path::new(src)))
        }
        ["replay", rewrite, src] => replay(Path::new(rewrite), Path::new(src), None),
        ["replay", rewrite, src, report] => {
            replay(Path::new(rewrite), Path::new(src), Some(Path::new(report)))
        }
        _ => bail!("{USAGE}"),
    }
}
