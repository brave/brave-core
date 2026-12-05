// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Phase 4: runs a batch against pristine upstream text.
//!
//! Every matcher runs before any edit is applied, in one `ast-grep scan`, so
//! no matcher ever sees another edit's output.

use std::collections::HashMap;
use std::io::Write;
use std::ops::Range;
use std::path::PathBuf;
use std::process::{Command, Stdio};

use anyhow::{Context, Result, bail, ensure};
use serde::Deserialize;

use crate::batch::{Anchor, Batch, Edit, Expect, IndentOf, Matcher, Position, Segment};

/// The vendored ast-grep binary and the project config that registers its
/// custom languages.
pub struct AstGrep {
    pub binary: PathBuf,
    pub config: PathBuf,
}

#[derive(Debug)]
struct Match {
    range: Range<usize>,
    captures: HashMap<String, Range<usize>>,
}

#[derive(Deserialize)]
struct JsonMatch {
    #[serde(rename = "ruleId")]
    rule_id: String,
    range: JsonRange,
    #[serde(rename = "metaVariables", default)]
    meta_variables: JsonMetaVariables,
}

#[derive(Deserialize)]
struct JsonRange {
    #[serde(rename = "byteOffset")]
    byte_offset: JsonOffsets,
}

#[derive(Deserialize)]
struct JsonOffsets {
    start: usize,
    end: usize,
}

#[derive(Default, Deserialize)]
struct JsonMetaVariables {
    single: HashMap<String, JsonCapture>,
}

#[derive(Deserialize)]
struct JsonCapture {
    range: JsonRange,
}

impl AstGrep {
    /// Runs every matcher of `batch` over `source`, returning each matcher's
    /// matches in source order.
    fn scan(&self, batch: &Batch, source: &str) -> Result<HashMap<String, Vec<Match>>> {
        let utils: serde_yaml::Mapping = batch
            .matchers
            .iter()
            .map(|m| (m.id.clone().into(), m.rule.clone()))
            .collect();
        let mut documents = Vec::new();
        for matcher in &batch.matchers {
            let mut document = serde_yaml::Mapping::new();
            document.insert("id".into(), matcher.id.clone().into());
            document.insert("language".into(), batch.language.clone().into());
            document.insert("utils".into(), utils.clone().into());
            document.insert("rule".into(), matcher.rule.clone());
            documents.push(serde_yaml::to_string(&document)?);
        }
        let output = self.run(&documents.join("---\n"), source)?;

        let mut matches: HashMap<String, Vec<Match>> = batch
            .matchers
            .iter()
            .map(|m| (m.id.clone(), Vec::new()))
            .collect();
        for line in output.lines() {
            let found: JsonMatch = serde_json::from_str(line)
                .with_context(|| format!("parsing ast-grep output: {line}"))?;
            let captures = found
                .meta_variables
                .single
                .into_iter()
                .map(|(name, capture)| {
                    let offsets = capture.range.byte_offset;
                    (name, offsets.start..offsets.end)
                })
                .collect();
            let offsets = found.range.byte_offset;
            matches.entry(found.rule_id).or_default().push(Match {
                range: offsets.start..offsets.end,
                captures,
            });
        }
        for list in matches.values_mut() {
            list.sort_by_key(|m| (m.range.start, m.range.end));
        }
        Ok(matches)
    }

    /// Counts the syntax errors tree-sitter finds in `source`.
    fn count_errors(&self, language: &str, source: &str) -> Result<usize> {
        let rule = format!("id: errors\nlanguage: {language}\nrule:\n  kind: ERROR\n");
        Ok(self.run(&rule, source)?.lines().count())
    }

    fn run(&self, rules: &str, source: &str) -> Result<String> {
        let mut child = Command::new(&self.binary)
            .arg("scan")
            .arg("--config")
            .arg(&self.config)
            .arg("--inline-rules")
            .arg(rules)
            .arg("--stdin")
            .arg("--json=stream")
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .with_context(|| format!("running {}", self.binary.display()))?;
        child
            .stdin
            .take()
            .expect("stdin is piped")
            .write_all(source.as_bytes())?;
        let output = child.wait_with_output()?;
        ensure!(
            output.status.success(),
            "ast-grep failed: {}",
            String::from_utf8_lossy(&output.stderr)
        );
        Ok(String::from_utf8(output.stdout)?)
    }
}

/// A resolved edit: replace `range` (empty for an insertion) with `text`.
struct Planned {
    range: Range<usize>,
    text: String,
    origin: String,
}

struct Plan<'a> {
    source: &'a str,
    matches: &'a HashMap<String, Vec<Match>>,
    planned: Vec<Planned>,
}

impl Plan<'_> {
    fn matches_of(&self, matcher: &str) -> &[Match] {
        self.matches.get(matcher).map(Vec::as_slice).unwrap_or(&[])
    }

    fn resolve(&mut self, edit: &Edit) -> Result<()> {
        match edit {
            Edit::Insert { at, text, origin } => {
                let offset = self.anchor(at, origin)?;
                let text = self.render(text, offset);
                self.planned.push(Planned {
                    range: offset..offset,
                    text,
                    origin: origin.clone(),
                });
            }
            Edit::Replace {
                matcher,
                text,
                origin,
            } => {
                let found: Vec<Range<usize>> = self
                    .matches_of(matcher)
                    .iter()
                    .map(|m| m.range.clone())
                    .collect();
                ensure!(!found.is_empty(), "{origin}: `{matcher}` matched nothing");
                for range in found {
                    let text = self.render(text, range.start);
                    ensure!(
                        self.source[range.clone()] != text,
                        "{origin}: replacing `{text}` with itself changes nothing"
                    );
                    self.planned.push(Planned {
                        range,
                        text,
                        origin: origin.clone(),
                    });
                }
            }
            Edit::FirstOf { alternatives } => {
                let chosen = alternatives
                    .iter()
                    .find(|alternative| {
                        alternative
                            .matcher()
                            .is_some_and(|m| !self.matches_of(m).is_empty())
                    })
                    .context("no alternative of a first_of edit matched")?;
                self.resolve(chosen)?;
            }
        }
        Ok(())
    }

    fn anchor(&self, at: &Anchor, origin: &str) -> Result<usize> {
        let found = self.matches_of(&at.matcher);
        let [found] = found else {
            bail!(
                "{origin}: the anchor `{}` needs exactly one match, found {}",
                at.matcher,
                found.len()
            );
        };
        let range = match &at.capture {
            Some(name) => found
                .captures
                .get(name)
                .with_context(|| format!("{origin}: `{}` bound no `${name}`", at.matcher))?,
            None => &found.range,
        };
        let mut offset = match at.position {
            Position::Start => range.start,
            Position::End => range.end,
        };
        if let Some(past) = &at.past {
            ensure!(
                self.source[offset..].starts_with(past.as_str()),
                "{origin}: expected `{past}` after `{}`",
                at.matcher
            );
            offset += past.len();
        }
        Ok(offset)
    }

    fn render(&self, segments: &[Segment], offset: usize) -> String {
        segments
            .iter()
            .map(|segment| match segment {
                Segment::Text(text) => text.clone(),
                Segment::Newlines { newlines } => "\n".repeat(*newlines),
                Segment::Indent { indent } => self.indent(*indent, offset).to_owned(),
            })
            .collect()
    }

    fn indent(&self, of: IndentOf, offset: usize) -> &str {
        let line_start = self.source[..offset].rfind('\n').map_or(0, |i| i + 1);
        let line = match of {
            IndentOf::Line => &self.source[line_start..],
            IndentOf::NextLine => {
                let rest = &self.source[offset..];
                let next = rest.find('\n').map_or(rest.len(), |i| i + 1);
                rest[next..]
                    .split_inclusive('\n')
                    .find(|line| !line.trim().is_empty())
                    .unwrap_or("")
            }
        };
        let width = line.len() - line.trim_start_matches([' ', '\t']).len();
        &line[..width]
    }
}

fn check_matches(matcher: &Matcher, found: &mut Vec<Match>) -> Result<()> {
    let count = found.len();
    let ok = match matcher.expect {
        Expect::One => count == 1,
        Expect::AtLeastOne => count >= 1,
        Expect::Any => true,
    };
    ensure!(
        ok,
        "{}: `{}` expects {:?} match, found {count}",
        matcher.origin,
        matcher.id,
        matcher.expect
    );
    if matcher.first {
        found.truncate(1);
    }
    Ok(())
}

/// Applies `batch` to `source`, the pristine upstream text of `batch.file`.
pub fn execute(ast_grep: &AstGrep, batch: &Batch, source: &str) -> Result<String> {
    let mut matches = ast_grep.scan(batch, source)?;
    for matcher in &batch.matchers {
        let found = matches.get_mut(&matcher.id).expect("every matcher has an entry");
        check_matches(matcher, found)?;
    }
    for matcher in &batch.matchers {
        let Some(parent) = &matcher.inside else {
            continue;
        };
        let parents = &matches[parent];
        for found in &matches[&matcher.id] {
            ensure!(
                parents
                    .iter()
                    .any(|p| p.range.start <= found.range.start && found.range.end <= p.range.end),
                "{}: a match of `{}` lies outside `{parent}`",
                matcher.origin,
                matcher.id
            );
        }
    }

    let mut plan = Plan {
        source,
        matches: &matches,
        planned: Vec::new(),
    };
    for edit in &batch.edits {
        plan.resolve(edit)?;
    }
    let mut planned = plan.planned;
    // Stable, so insertions at the same offset keep declaration order.
    planned.sort_by_key(|p| p.range.start);
    for (i, a) in planned.iter().enumerate() {
        for b in &planned[i + 1..] {
            let overlaps = a.range.start < b.range.end && b.range.start < a.range.end;
            let inside = |p: &Planned, q: &Planned| {
                p.range.start < q.range.start && q.range.start < p.range.end
            };
            ensure!(
                !overlaps && !inside(a, b) && !inside(b, a),
                "edits overlap: {} and {}",
                a.origin,
                b.origin
            );
        }
    }

    let mut output = String::with_capacity(source.len());
    let mut cursor = 0;
    for edit in &planned {
        output.push_str(&source[cursor..edit.range.start]);
        output.push_str(&edit.text);
        cursor = edit.range.end;
    }
    output.push_str(&source[cursor..]);

    let before = ast_grep.count_errors(&batch.language, source)?;
    let after = ast_grep.count_errors(&batch.language, &output)?;
    ensure!(
        after <= before,
        "{}: the edited file has {after} syntax errors, upstream has {before}",
        batch.file
    );
    Ok(output)
}
