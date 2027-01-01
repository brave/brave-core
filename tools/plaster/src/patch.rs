// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Phase 5: diffs the edited text against upstream into a patch, and reads
//! pristine upstream from the source checkout.

use std::path::Path;
use std::process::Command;

use anyhow::{ensure, Context, Result};

fn git(dir: &Path) -> Command {
    let mut command = Command::new("git");
    command
        .current_dir(dir)
        // Neither user nor system configuration or attributes may change
        // the patch bytes.
        .env("GIT_ATTR_NOSYSTEM", "1")
        .env("GIT_CONFIG_GLOBAL", "/dev/null")
        .env("GIT_CONFIG_NOSYSTEM", "1");
    command
}

fn run(mut command: Command) -> Result<String> {
    let output = command.output().context("running git")?;
    ensure!(output.status.success(), "git failed: {}", String::from_utf8_lossy(&output.stderr));
    Ok(String::from_utf8(output.stdout)?)
}

/// A file at the checkout's HEAD, which is pristine upstream.
pub struct Upstream {
    /// Its text.
    pub text: String,
    /// Whether it is executable, which its patch records.
    pub executable: bool,
    /// Its blob id, as a patch's `index` line names it.
    pub blob: String,
}

/// The pristine text of `file` in `checkout`, from the repository holding it.
pub fn read_upstream(checkout: &Path, file: &str) -> Result<Upstream> {
    let mut tree = git(checkout);
    tree.args(["ls-tree", "HEAD", "--", file]);
    let entry = run(tree).with_context(|| format!("listing upstream {file}"))?;
    let mut fields = entry.split_whitespace();
    let (Some(mode), Some(_), Some(blob)) = (fields.next(), fields.next(), fields.next()) else {
        anyhow::bail!("{file} is not in the checkout's HEAD");
    };
    let mut show = git(checkout);
    show.arg("show").arg(format!("HEAD:{file}"));
    Ok(Upstream {
        text: run(show).with_context(|| format!("reading upstream {file}"))?,
        executable: mode == "100755",
        blob: blob.to_owned(),
    })
}

/// The patch from `original` to `edited` for `file`, in the format of
/// `patches/*.patch`.
pub fn diff(file: &str, original: &Upstream, edited: &str, attributes: &Path) -> Result<String> {
    let dir = tempfile::tempdir()?;
    let path = dir.path().join(file);
    std::fs::create_dir_all(path.parent().expect("file has a parent"))?;

    let mut init = git(dir.path());
    init.args(["init", "--quiet"]);
    run(init)?;
    std::fs::write(&path, &original.text)?;
    let mut add = git(dir.path());
    add.args(["add", "--", file]);
    run(add)?;
    if original.executable {
        let mut chmod = git(dir.path());
        chmod.args(["update-index", "--chmod=+x", "--", file]);
        run(chmod)?;
    }
    std::fs::write(&path, edited)?;

    let mut diff = git(dir.path());
    // The mode comes from the index, which has upstream's.
    diff.args(["-c", "core.fileMode=false", "-c"]);
    diff.arg(format!("core.attributesFile={}", attributes.display())).args([
        "-c",
        "diff.algorithm=histogram",
        "diff",
        "--no-ext-diff",
        "--src-prefix=a/",
        "--dst-prefix=b/",
        "--default-prefix",
        "--full-index",
        "--",
        file,
    ]);
    run(diff)
}

/// The patch of `file`, as the working tree of `repository` holds it,
/// against the index: as `tools/cr/plaster.py` diffs a source it has
/// written, with the same attributes, algorithm and isolation from user and
/// system configuration, so both write the same patch bytes.
pub fn diff_worktree(repository: &Path, file: &str, attributes: &Path) -> Result<String> {
    let mut diff = git(repository);
    diff.arg("-c").arg(format!("core.attributesFile={}", attributes.display())).args([
        "-c",
        "diff.algorithm=histogram",
        "diff",
        "--no-ext-diff",
        "--src-prefix=a/",
        "--dst-prefix=b/",
        "--default-prefix",
        "--full-index",
        file,
    ]);
    run(diff).with_context(|| format!("diffing {file}"))
}

/// `original` with the patch `patch` for `file` applied.
pub fn apply(file: &str, original: &Upstream, patch: &str) -> Result<String> {
    let dir = tempfile::tempdir()?;
    let path = dir.path().join(file);
    std::fs::create_dir_all(path.parent().expect("file has a parent"))?;
    std::fs::write(&path, &original.text)?;
    std::fs::write(dir.path().join("change.patch"), patch)?;
    let mut apply = git(dir.path());
    apply.args(["apply", "--whitespace=nowarn", "change.patch"]);
    run(apply)?;
    Ok(std::fs::read_to_string(&path)?)
}
