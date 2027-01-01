// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Applying `.star` plasters to brave-core's checkout as `tools/cr/plaster.py`
//! applies YAML ones: the edited source written in place, its patch under
//! `patches/`, and the `.patchinfo` recording the checksums of all three, each
//! written only when its content changes.

use std::path::{Path, PathBuf};

use anyhow::{bail, ensure, Context, Result};
use sha2::{Digest, Sha256};

/// The extension of the plasters this crate applies.
const EXTENSION: &str = "star";

/// The plasters to apply.
pub enum Selection {
    /// Every `.star` plaster under `rewrite/`.
    All,
    /// These, as paths to `.star` files under `rewrite/`.
    Files(Vec<PathBuf>),
}

/// What applying a plaster did, or for a check, would do.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Outcome {
    /// Its source and patch already hold its edits.
    UpToDate,
    /// It wrote its source, its patch or its `.patchinfo`.
    Applied,
    /// A check found its source or patch would change.
    NeedsApply,
}

/// What a plaster edits: the repository holding its source, the source in
/// it, and its patch and `.patchinfo`.
struct Target {
    /// The plaster, relative to brave-core, as a `.patchinfo` records it.
    plaster: String,
    /// The source relative to Chromium's `src/`, as the graph names it.
    file: String,
    /// The repository holding the source.
    repository: PathBuf,
    /// The source, relative to `repository`.
    source: String,
    /// The patch.
    patch: PathBuf,
}

impl Target {
    /// The patch's `.patchinfo`.
    fn patchinfo(&self) -> PathBuf {
        self.patch.with_extension("patchinfo")
    }

    /// The target of `plaster`, a path under `brave`'s `rewrite/` named for
    /// its source with `.star` after it: `rewrite/base/foo.cc.star` for
    /// `base/foo.cc`, in the innermost of `repositories` holding it.
    fn resolve(brave: &Path, plaster: &Path, repositories: &[String]) -> Result<Target> {
        let relative = plaster
            .strip_prefix(brave)
            .ok()
            .and_then(|p| p.strip_prefix("rewrite").ok())
            .with_context(|| format!("{} is not under rewrite/", plaster.display()))?;
        ensure!(
            relative.extension().is_some_and(|e| e == EXTENSION),
            "{} is not a .star plaster",
            plaster.display()
        );
        let file = relative.with_extension("").to_string_lossy().replace('\\', "/");
        ensure!(
            !repositories.iter().any(|r| file == r.trim_end_matches('/')),
            "{} names the repository {file} but no source in it",
            plaster.display()
        );
        let (repository, source) = match repositories.iter().find(|r| file.starts_with(r.as_str()))
        {
            Some(r) => (r.trim_end_matches('/'), &file[r.len()..]),
            None => ("", file.as_str()),
        };
        let chromium_src = brave.join("..");
        Ok(Target {
            plaster: format!("rewrite/{file}.{EXTENSION}"),
            file: file.clone(),
            repository: chromium_src.join(repository),
            source: source.to_owned(),
            patch: brave
                .join("patches")
                .join(repository)
                .join(format!("{}.patch", source.replace('/', "-"))),
        })
    }
}

/// The SHA-256 checksum of `bytes`, in hex, as `plaster.py` records them.
fn checksum(bytes: &[u8]) -> String {
    Sha256::digest(bytes).iter().map(|b| format!("{b:02x}")).collect()
}

/// The checksum of the file at `path`, none if there is no file.
fn file_checksum(path: &Path) -> Result<Option<String>> {
    match std::fs::read(path) {
        Ok(bytes) => Ok(Some(checksum(&bytes))),
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => Ok(None),
        Err(error) => Err(error).with_context(|| format!("reading {}", path.display())),
    }
}

/// Writes `content` to `path` unless it holds it already, returning whether
/// it would change, and writing only when `write` says to.
fn save_if_changed(path: &Path, content: &str, write: bool) -> Result<bool> {
    if file_checksum(path)?.as_deref() == Some(checksum(content.as_bytes()).as_str()) {
        return Ok(false);
    }
    if write {
        std::fs::create_dir_all(path.parent().expect("files have a parent"))?;
        std::fs::write(path, content).with_context(|| format!("writing {}", path.display()))?;
    }
    Ok(true)
}

/// A `.patchinfo`, serialised as `plaster.py` writes it, so either tool can
/// tell from it that the other's patch is current.
fn patchinfo(target: &Target, patch: &str, source: &str, plaster: &str) -> String {
    let string = |s: &str| serde_json::to_string(s).expect("strings serialise");
    format!(
        "{{\"schemaVersion\": 1, \"patchChecksum\": {}, \"appliesTo\": [{{\"path\": {}, \"checksum\": {}}}], \"plaster\": {{\"path\": {}, \"checksum\": {}}}}}",
        string(&checksum(patch.as_bytes())),
        string(&target.source),
        string(&checksum(source.as_bytes())),
        string(&target.plaster),
        string(&checksum(plaster.as_bytes())),
    )
}

/// Applies the plaster at `path`, or with `check`, finds whether applying it
/// would change its source or patch, writing nothing.
fn apply_one(brave: &Path, path: &Path, repositories: &[String], check: bool) -> Result<Outcome> {
    let target = Target::resolve(brave, path, repositories)?;
    let star =
        std::fs::read_to_string(path).with_context(|| format!("reading {}", target.plaster))?;
    let upstream = crate::patch::read_upstream(&target.repository, &target.source)
        .with_context(|| format!("{}: the upstream file may have been moved", target.plaster))?;
    let graph = crate::build_graph_from_sources(vec![(target.file.clone(), star.clone())])?;
    let edited = crate::apply(&crate::vendored_ast_grep(), &graph, &target.file, &upstream.text)?;

    let source_path = target.repository.join(&target.source);
    let source_changed = save_if_changed(&source_path, &edited, !check)?;
    let patch =
        crate::patch::diff_worktree(&target.repository, &target.source, &crate::gitattributes())?;
    let patch_changed = save_if_changed(&target.patch, &patch, !check)?;
    if check {
        return Ok(match source_changed || patch_changed {
            true => Outcome::NeedsApply,
            false => Outcome::UpToDate,
        });
    }
    let info = patchinfo(&target, &patch, &edited, &star);
    let info_changed = save_if_changed(&target.patchinfo(), &info, true)?;
    Ok(match source_changed || patch_changed || info_changed {
        true => Outcome::Applied,
        false => Outcome::UpToDate,
    })
}

/// Every `.star` plaster under `dir`, in order.
fn star_files(dir: &Path, found: &mut Vec<PathBuf>) -> Result<()> {
    let mut entries: Vec<_> = std::fs::read_dir(dir)?.collect::<std::io::Result<_>>()?;
    entries.sort_by_key(|e| e.path());
    for entry in entries {
        let path = entry.path();
        if entry.file_type()?.is_dir() {
            star_files(&path, found)?;
        } else if path.extension().is_some_and(|e| e == EXTENSION) {
            found.push(path);
        }
    }
    Ok(())
}

/// Applies the `selection` of `brave`'s plasters, or with `check`, finds
/// which would change their source or patch. Each plaster's outcome is
/// returned by its path relative to `brave`, or every error, after trying
/// them all.
pub fn apply(brave: &Path, selection: Selection, check: bool) -> Result<Vec<(String, Outcome)>> {
    let brave = brave.canonicalize().context("finding brave-core")?;
    let repositories = crate::repositories(&brave)?;
    let plasters = match selection {
        Selection::All => {
            let mut found = Vec::new();
            star_files(&brave.join("rewrite"), &mut found)?;
            found
        }
        Selection::Files(files) => files
            .iter()
            .map(|f| f.canonicalize().with_context(|| format!("no plaster {}", f.display())))
            .collect::<Result<_>>()?,
    };
    let mut outcomes = Vec::new();
    let mut errors = Vec::new();
    for plaster in plasters {
        match apply_one(&brave, &plaster, &repositories, check) {
            Ok(outcome) => {
                let relative = plaster.strip_prefix(&brave).unwrap_or(&plaster);
                outcomes.push((relative.to_string_lossy().replace('\\', "/"), outcome))
            }
            Err(error) => errors.push(format!("{error:#}")),
        }
    }
    if !errors.is_empty() {
        bail!("{}", errors.join("\n"));
    }
    Ok(outcomes)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn repositories() -> Vec<String> {
        vec!["third_party/devtools-frontend/src/".to_owned(), "v8/".to_owned()]
    }

    #[test]
    fn a_plaster_targets_the_source_it_is_named_for() {
        let brave = Path::new("/src/brave");
        let target = Target::resolve(
            brave,
            &brave.join("rewrite/v8/src/codegen/compiler.cc.star"),
            &repositories(),
        )
        .expect("resolves");
        assert_eq!(target.plaster, "rewrite/v8/src/codegen/compiler.cc.star");
        assert_eq!(target.file, "v8/src/codegen/compiler.cc");
        assert_eq!(target.repository, Path::new("/src/brave/../v8"));
        assert_eq!(target.source, "src/codegen/compiler.cc");
        assert_eq!(target.patch, Path::new("/src/brave/patches/v8/src-codegen-compiler.cc.patch"));
        assert_eq!(
            target.patchinfo(),
            Path::new("/src/brave/patches/v8/src-codegen-compiler.cc.patchinfo")
        );
    }

    #[test]
    fn only_star_files_under_rewrite_are_plasters() {
        let brave = Path::new("/src/brave");
        for path in ["rewrite/base/foo.cc.yaml", "patches/base-foo.cc.patch", "rewrite/v8.star"] {
            assert!(Target::resolve(brave, &brave.join(path), &repositories()).is_err(), "{path}");
        }
    }

    #[test]
    fn patchinfo_is_written_as_plaster_py_writes_it() {
        let brave = Path::new("/src/brave");
        let target =
            Target::resolve(brave, &brave.join("rewrite/v8/src/a.cc.star"), &repositories())
                .expect("resolves");
        // Python's `json.dumps` of the same fields, with checksums of "".
        let empty = checksum(b"");
        assert_eq!(
            patchinfo(&target, "", "", ""),
            format!(
                "{{\"schemaVersion\": 1, \"patchChecksum\": \"{empty}\", \"appliesTo\": [{{\"path\": \"src/a.cc\", \"checksum\": \"{empty}\"}}], \"plaster\": {{\"path\": \"rewrite/v8/src/a.cc.star\", \"checksum\": \"{empty}\"}}}}"
            )
        );
        assert_eq!(empty, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    }
}
