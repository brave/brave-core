// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Phase 5: diffs the edited text against upstream into a patch, and reads
//! pristine upstream from the source checkout.

use std::path::Path;
use std::process::Command;

use anyhow::{Context, Result, ensure};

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
    ensure!(
        output.status.success(),
        "git failed: {}",
        String::from_utf8_lossy(&output.stderr)
    );
    Ok(String::from_utf8(output.stdout)?)
}

/// The text of `file` at the checkout's HEAD, which is pristine upstream.
pub fn read_upstream(checkout: &Path, file: &str) -> Result<String> {
    let mut command = git(checkout);
    command.arg("show").arg(format!("HEAD:{file}"));
    run(command).with_context(|| format!("reading upstream {file}"))
}

/// The patch from `original` to `edited` for `file`, in the format of
/// `patches/*.patch`.
pub fn diff(file: &str, original: &str, edited: &str, attributes: &Path) -> Result<String> {
    let dir = tempfile::tempdir()?;
    let path = dir.path().join(file);
    std::fs::create_dir_all(path.parent().expect("file has a parent"))?;

    let mut init = git(dir.path());
    init.args(["init", "--quiet"]);
    run(init)?;
    std::fs::write(&path, original)?;
    let mut add = git(dir.path());
    add.args(["add", "--", file]);
    run(add)?;
    std::fs::write(&path, edited)?;

    let mut diff = git(dir.path());
    diff.arg("-c")
        .arg(format!("core.attributesFile={}", attributes.display()))
        .args([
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
