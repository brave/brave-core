// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

use std::path::{Path, PathBuf};

use anyhow::{Context, Result, bail};

use plaster::batch::Batch;

const USAGE: &str = "\
usage:
  plaster generate [--check] REWRITE_DIR GENERATED_DIR
  plaster patch GENERATED_FILE CHROMIUM_SRC";

fn star_files(dir: &Path, found: &mut Vec<PathBuf>) -> Result<()> {
    for entry in std::fs::read_dir(dir).with_context(|| format!("reading {}", dir.display()))? {
        let path = entry?.path();
        if path.is_dir() {
            star_files(&path, found)?;
        } else if path.extension().is_some_and(|e| e == "star") {
            found.push(path);
        }
    }
    Ok(())
}

fn generate(rewrite_root: &Path, generated_root: &Path, check: bool) -> Result<()> {
    let mut stars = Vec::new();
    star_files(rewrite_root, &mut stars)?;
    stars.sort();
    let mut stale = Vec::new();
    for star in &stars {
        let batch = plaster::lower_file(rewrite_root, star)?;
        let text = plaster::render_batch(&batch)?;
        let path = plaster::generated_path(generated_root, &batch.file);
        if std::fs::read_to_string(&path).ok().as_deref() == Some(text.as_str()) {
            continue;
        }
        if check {
            stale.push(path);
            continue;
        }
        std::fs::create_dir_all(path.parent().expect("generated files have a parent"))?;
        std::fs::write(&path, text)?;
        println!("wrote {}", path.display());
    }
    if !stale.is_empty() {
        let list: Vec<String> = stale.iter().map(|p| p.display().to_string()).collect();
        bail!(
            "stale generated files, run `plaster generate`:\n  {}",
            list.join("\n  ")
        );
    }
    Ok(())
}

fn patch(generated: &Path, chromium_src: &Path) -> Result<()> {
    let text = std::fs::read_to_string(generated)
        .with_context(|| format!("reading {}", generated.display()))?;
    let batch: Batch = serde_yaml::from_str(&text)?;
    let upstream = plaster::patch::read_upstream(chromium_src, &batch.file)?;
    let edited = plaster::execute::execute(&plaster::vendored_ast_grep(), &batch, &upstream)?;
    print!(
        "{}",
        plaster::patch::diff(&batch.file, &upstream, &edited, &plaster::gitattributes())?
    );
    Ok(())
}

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let args: Vec<&str> = args.iter().map(String::as_str).collect();
    match args.as_slice() {
        ["generate", "--check", rewrite, generated] => {
            generate(Path::new(rewrite), Path::new(generated), true)
        }
        ["generate", rewrite, generated] => {
            generate(Path::new(rewrite), Path::new(generated), false)
        }
        ["patch", generated, src] => patch(Path::new(generated), Path::new(src)),
        _ => bail!("{USAGE}"),
    }
}
